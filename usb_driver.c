/*
 * usb_driver.c - MT6261 USB 1.1 full-speed device, CDC-ACM serial.
 * Polling only (no IRQ/NVIC), one file, no libc. Call usb_poll() often.
 *
 *   usb_init();
 *   for (;;) { usb_poll(); n = usb_read(b, sizeof b); if (n) usb_write(b, n); }
 *
 * Endpoints: EP0 control, EP1 OUT bulk (0x01), EP1 IN bulk (0x81),
 *            EP3 IN interrupt (0x83, notifications - declared, never used).
 * Register map: MT6261M datasheet 3.14; clock/PHY/PLL bits from DZ09 (MediatekInfo).
 */
#include <stdint.h>

#define R8(a)   (*(volatile uint8_t  *)(a))
#define R16(a)  (*(volatile uint16_t *)(a))
#define R32(a)  (*(volatile uint32_t *)(a))

/* ---- chip addresses ---- */
#define USB         0xA0900000u
#define USB_PHY     0xA0910000u                 /* SIFSLV: PHY control block   */
#define VUSB_CON0   (0xA0700000u + 0x0160)      /* PMU: bit0 = VUSB 3.3V LDO   */
#define PDN_CLR1    (0xA0010000u + 0x0324)      /* CNFG_PDN_CON1_CLR           */
#define PD_USB_BIT  (1u << 2)                   /* PD_USB = 0x12 = con1, bit 2 */
#define UPLL_CON0   (0xA0170000u + 0x0140)      /* bit0 = enable 48 MHz UPLL   */

/* ---- USB core registers (byte wide) ---- */
#define FADDR       R8(USB + 0x00)
#define POWER       R8(USB + 0x01)
#define INTRUSB     R8(USB + 0x06)              /* clear-on-read               */
#define INTRINE     R8(USB + 0x07)
#define INTROUTE    R8(USB + 0x09)
#define INTRUSBE    R8(USB + 0x0B)
#define INDEX       R8(USB + 0x0E)
#define RSTCTRL     R8(USB + 0x0F)
#define INMAXP      R8(USB + 0x10)
#define CSR0        R8(USB + 0x11)              /* EP0 CSR / IN CSR1           */
#define INCSR1      R8(USB + 0x11)
#define INCSR2      R8(USB + 0x12)
#define OUTMAXP     R8(USB + 0x13)
#define OUTCSR1     R8(USB + 0x14)
#define OUTCSR2     R8(USB + 0x15)
#define COUNT       R8(USB + 0x16)              /* EP0 / OUT byte count (low)  */
#define FIFO(ep)    R8(USB + 0x20 + 4 * (ep))
#define PHYCTL      R8(USB + 0x0240)            /* bit0 = D+ pull-up           */
#define PHYCR0      R32(USB_PHY + 0x08C0)       /* bit11 = FSLS_ENBGRI (bias)  */
#define PHYCR1      R32(USB_PHY + 0x08C4)       /* bit15 = PHY_REV_7           */

#define FADDR_UPD   0x80
#define PWR_SWRSTEN 0x10
#define RST_SW      0x80
#define INT_RESET   0x04

#define E0_OUTRDY   0x01
#define E0_INRDY    0x02
#define E0_SENTSTL  0x04
#define E0_DATAEND  0x08
#define E0_SETUPEND 0x10
#define E0_SENDSTL  0x20
#define E0_SVCOUT   0x40                        /* "serviced OUTPKTRDY"        */
#define E0_SVCSETUP 0x80

#define IN_INRDY    0x01
#define IN_FLUSH    0x08
#define IN_CLRTOG   0x40
#define IN_ABORT    0x80
#define OUT_OUTRDY  0x01
#define OUT_FLUSH   0x10
#define OUT_CLRTOG  0x80

/* ---- descriptors ---- */
static const uint8_t dev_desc[18] = {
    18, 1, 0x10, 0x01,          /* USB 1.10                         */
    0x02, 0, 0, 64,             /* class CDC, EP0 max packet 64     */
    0x09, 0x12, 0xEE, 0xFF,     /* VID 0x1209 / PID 0x0001 (pid.codes test - change it) */
    0x00, 0x01, 0, 0, 0, 1      /* bcdDevice, no strings, 1 config  */
};

static const uint8_t cfg_desc[67] = {
    9, 2, 67, 0, 2, 1, 0, 0x80, 50,                 /* config: 2 ifaces, bus powered, 100 mA */
    9, 4, 0, 0, 1, 0x02, 0x02, 0x01, 0,             /* iface 0: CDC comm, ACM, AT cmds       */
    5, 0x24, 0x00, 0x10, 0x01,                      /*   header, CDC 1.10                    */
    5, 0x24, 0x01, 0x00, 1,                         /*   call mgmt -> data iface 1           */
    4, 0x24, 0x02, 0x02,                            /*   ACM: line coding + ctrl line state  */
    5, 0x24, 0x06, 0, 1,                            /*   union: master 0, slave 1            */
    7, 5, 0x83, 0x03, 16, 0, 255,                   /*   EP3 IN interrupt                    */
    9, 4, 1, 0, 2, 0x0A, 0, 0, 0,                   /* iface 1: CDC data                     */
    7, 5, 0x01, 0x02, 64, 0, 0,                     /*   EP1 OUT bulk                        */
    7, 5, 0x81, 0x02, 64, 0, 0                      /*   EP1 IN bulk                         */
};

/* ---- state ---- */
enum { S_IDLE, S_TX, S_RXLC };
static uint8_t        st, configured, dtr;
static const uint8_t *tx_p;
static uint16_t       tx_n;
static uint8_t        lc[7] = { 0x00, 0xC2, 0x01, 0x00, 0, 0, 8 };   /* 115200 8N1 */
static uint8_t        rx[64], rx_n, rx_i;
static const uint8_t  zero2[2];

static void udelay(uint32_t us) { for (volatile uint32_t i = us * 8; i; i--) ; }   /* crude; only needs to be >= */

static void fifo_wr(uint8_t ep, const uint8_t *p, uint32_t n) { while (n--) FIFO(ep) = *p++; }
static void fifo_rd(uint8_t ep, uint8_t *p, uint32_t n)       { while (n--) { uint8_t b = FIFO(ep); if (p) *p++ = b; } }

static void core_reset(void)
{
    POWER   = PWR_SWRSTEN;
    RSTCTRL = RST_SW;
    RSTCTRL = 0;
    FADDR    = FADDR_UPD;
    INTRINE  = 0;
    INTROUTE = 0;
    INTRUSBE = INT_RESET;       /* so the reset flag latches in INTRUSB */
    st = S_IDLE; configured = 0; dtr = 0; rx_n = rx_i = 0;
}

static void set_cfg(uint8_t c)
{
    configured = (c == 1);
    rx_n = rx_i = 0;

    INDEX = 1;
    if (INCSR1 & IN_INRDY)    INCSR1 = IN_ABORT | IN_FLUSH;
    INMAXP = 64;  INCSR1 = IN_CLRTOG;  INCSR2 = 0;
    if (OUTCSR1 & OUT_OUTRDY) OUTCSR1 = OUT_FLUSH;
    OUTMAXP = 64; OUTCSR1 = OUT_CLRTOG; OUTCSR2 = 0;

    INDEX = 3;
    INMAXP = 16;  INCSR1 = IN_CLRTOG;  INCSR2 = 0;
    INDEX = 0;
}

/* ---- EP0 ---- */
static void ep0_tx(void)
{
    uint16_t n = tx_n > 64 ? 64 : tx_n;
    fifo_wr(0, tx_p, n);
    tx_p += n;
    tx_n -= n;
    if (tx_n) { CSR0 = E0_INRDY; }
    else      { CSR0 = E0_INRDY | E0_DATAEND; st = S_IDLE; }
    /* note: no ZLP if a descriptor is an exact multiple of 64 (ours aren't) */
}

static void ep0_setup(const uint8_t *s)
{
    uint8_t  t = s[0], r = s[1];
    uint16_t v = s[2] | (s[3] << 8), l = s[6] | (s[7] << 8);
    enum { A_STALL, A_ACK, A_IN, A_OUT } a = A_STALL;
    const uint8_t *p = 0;
    uint16_t n = 0;

    if ((t & 0x60) == 0x00) {                           /* standard */
        switch (r) {
        case 0:  p = zero2;     n = 2; a = A_IN;  break;        /* GET_STATUS      */
        case 1: case 3: case 11: a = A_ACK;       break;        /* CLR/SET_FEATURE, SET_INTERFACE */
        case 5:  FADDR = v & 0x7F;     a = A_ACK; break;        /* SET_ADDRESS     */
        case 6:                                                  /* GET_DESCRIPTOR  */
            if ((v >> 8) == 1)      { p = dev_desc; n = sizeof dev_desc; a = A_IN; }
            else if ((v >> 8) == 2) { p = cfg_desc; n = sizeof cfg_desc; a = A_IN; }
            break;
        case 8:  p = &configured; n = 1; a = A_IN; break;      /* GET_CONFIGURATION */
        case 9:  if ((v & 0xFF) <= 1) { set_cfg(v & 0xFF); a = A_ACK; } break;
        case 10: p = zero2;     n = 1; a = A_IN;  break;        /* GET_INTERFACE   */
        }
    } else if ((t & 0x60) == 0x20) {                    /* class (CDC) */
        switch (r) {
        case 0x20: a = A_OUT;                          break;   /* SET_LINE_CODING */
        case 0x21: p = lc; n = 7; a = A_IN;            break;   /* GET_LINE_CODING */
        case 0x22: dtr = v & 1;   a = A_ACK;           break;   /* SET_CONTROL_LINE_STATE */
        case 0x23: a = A_ACK;                          break;   /* SEND_BREAK      */
        }
    }

    switch (a) {
    case A_ACK:   CSR0 = E0_SVCOUT | E0_DATAEND;           break;
    case A_OUT:   CSR0 = E0_SVCOUT; st = S_RXLC;           break;
    case A_IN:    CSR0 = E0_SVCOUT;
                  tx_p = p; tx_n = n < l ? n : l; st = S_TX; ep0_tx(); break;
    default:      CSR0 = E0_SVCOUT | E0_SENDSTL;           break;
    }
}

static void ep0_poll(void)
{
    uint8_t c, n, buf[8];

    INDEX = 0;
    c = CSR0;
    if (c & E0_SENTSTL)  CSR0 = 0;
    if (c & E0_SETUPEND) { CSR0 = E0_SVCSETUP; st = S_IDLE; c = CSR0; }

    if (st == S_TX) {
        if (!(c & E0_INRDY)) ep0_tx();
    } else if (st == S_RXLC) {
        if (c & E0_OUTRDY) {
            n = COUNT;
            fifo_rd(0, lc, n > 7 ? 7 : n);
            if (n > 7) fifo_rd(0, 0, n - 7);
            CSR0 = E0_SVCOUT | E0_DATAEND;
            st = S_IDLE;
        }
    } else if (c & E0_OUTRDY) {
        n = COUNT;
        if (n == 8) { fifo_rd(0, buf, 8); ep0_setup(buf); }
        else        { fifo_rd(0, 0, n);   CSR0 = E0_SVCOUT | E0_SENDSTL; }
    }
}

/* ---- log: uart_print() buffers, usb_poll() drains to the host ---- */
#define LOG_SZ 1024                             /* power of 2 */
static char     logb[LOG_SZ];
static uint16_t lw, lr;                         /* free-running counters */

void uart_print(const char *s)
{
    while (*s) {
        logb[lw++ & (LOG_SZ - 1)] = *s++;
        if ((uint16_t)(lw - lr) > LOG_SZ) lr++;         /* full: drop oldest */
    }
}

void uart_hex(uint32_t v)                       /* prints 8 hex digits */
{
    char s[9];
    for (int i = 7; i >= 0; i--, v >>= 4) s[i] = "0123456789ABCDEF"[v & 15];
    s[8] = 0;
    uart_print(s);
}

static void log_flush(void)
{
    uint8_t n = 0;
    if (!dtr || lw == lr) return;               /* wait for a terminal    */
    INDEX = 1;
    if (INCSR1 & IN_INRDY) return;              /* last packet not taken  */
    while (lr != lw && n < 64) { FIFO(1) = logb[lr++ & (LOG_SZ - 1)]; n++; }
    INCSR1 = IN_INRDY;
}

/* ---- public API ---- */
void usb_init(void)
{
    lw = lr = 0;                 /* empty the log buffer */
    R16(VUSB_CON0) |= 1;                        /* VUSB 3.3 V on          */
    R16(PDN_CLR1)   = PD_USB_BIT;               /* USB AHB clock on       */
    if (!(R16(UPLL_CON0) & 1)) R16(UPLL_CON0) |= 1;     /* 48 MHz PLL     */
    udelay(100);                                /* datasheet: >= 50 us    */
    PHYCR1 &= ~(1u << 15);
    PHYCR0 |=  (1u << 11);                      /* PHY bias               */
    udelay(20);                                 /* datasheet: >= 10 us    */
    core_reset();
    PHYCTL = 1;                                 /* D+ pull-up: host sees us */
}

void usb_poll(void)
{
    if (INTRUSB & INT_RESET) core_reset();      /* bus reset              */
    ep0_poll();
    log_flush();                                /* send buffered log text */
}

int usb_configured(void) { return configured; }
int usb_dtr(void)        { return dtr; }        /* host opened the port   */

int usb_write(const void *buf, int len)
{
    const uint8_t *p = buf;
    int sent = 0;

    if (!configured) return 0;
    while (sent < len) {
        uint32_t t = 300000;
        int n = len - sent > 64 ? 64 : len - sent;

        INDEX = 1;
        while (INCSR1 & IN_INRDY) if (!--t) return sent;   /* host not reading */
        fifo_wr(1, p + sent, n);
        INCSR1 = IN_INRDY;
        sent += n;
    }
    return sent;
}

int usb_read(void *buf, int max)
{
    uint8_t *o = buf;
    int n = 0;

    if (!configured) return 0;
    if (rx_i == rx_n) {
        INDEX = 1;
        if (!(OUTCSR1 & OUT_OUTRDY)) return 0;
        rx_n = COUNT;
        rx_i = 0;
        fifo_rd(1, rx, rx_n);
        OUTCSR1 = 0;                            /* release the packet     */
    }
    while (n < max && rx_i < rx_n) o[n++] = rx[rx_i++];
    return n;
}

void usb_puts(const char *s)
{
    int n = 0;
    while (s[n]) n++;
    usb_write(s, n);
}
int usb_log_pending(void) { return lw != lr; }
int uart_read(char *buf, int max)
{
    int len = 0;
    uint8_t ch;

    if (!buf || max < 2)
        return -1;

    while (len < max - 1)
    {
        if (usb_read(&ch, 1) <= 0)
            continue;

        if (ch == '\r' || ch == '\n')
            break;

        buf[len++] = ch;
    }

    buf[len] = '\0';
    return len;
}
void wait_poll(void){
        while (usb_log_pending()) {
                usb_poll();
                watchdog_feed();
        }
}
