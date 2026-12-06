#define LOG_SZ 1024                       /* power of 2 */
static char     logb[LOG_SZ];
static uint16_t lw, lr;                   /* free-running counters */

void uart_print(const char *s)
{
    while (*s) {
        logb[lw++ & (LOG_SZ - 1)] = *s++;
        if ((uint16_t)(lw - lr) > LOG_SZ) lr++;       /* full: drop oldest */
    }
}

static void log_flush(void)
{
    uint8_t n = 0;
    if (!dtr || lw == lr) return;                      /* wait for a terminal */
    INDEX = 1;
    if (INCSR1 & IN_INRDY) return;                     /* last packet not taken yet */
    while (lr != lw && n < 64) { FIFO(1) = logb[lr++ & (LOG_SZ - 1)]; n++; }
    INCSR1 = IN_INRDY;
}
