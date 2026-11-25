#include <stdint.h>
// Absolute address definitions based on RTC_BASE = 0xA0710000
#define REG_RTC_BBPU        (*(volatile uint16_t *)(0xA0710000))
#define REG_RTC_POWERKEY1   (*(volatile uint16_t *)(0xA0710050))
#define REG_RTC_POWERKEY2   (*(volatile uint16_t *)(0xA0710054))
#define REG_RTC_PROT        (*(volatile uint16_t *)(0xA0710068))
#define REG_RTC_WRTGR       (*(volatile uint16_t *)(0xA0710074))

// Macro bitmasks and magic authorization keys
#define KEY_BBPU            0x4300
#define PWREN               (1 << 0)
#define BBPU                (1 << 2)
#define AUTO                (1 << 3)
#define CBUSY               (1 << 6)
#define WRTGR               (1 << 0)

#define PROT1               0x586A
#define PROT2               0x9136
#define POWERKEY1           0xA357
#define POWERKEY2           0x67D2
#define TEST_CON0              (*(volatile uint16_t *)(PMU_BASE + 0x0F00))

#define RG_PWRKEY_RST_EN       (1u << 0)
#define RG_PWRKEY_RST_FUNC_SET (1u << 4)
#define RG_LNGP_SHUTDOWN_SEL   (1u << 6)

typedef enum
{
    LPF_REBOOT = 0,
    LPF_SHUTDOWN = 1
} TLPFUNC;

void PMU_SetPWRKEYLongPressFunction(TLPFUNC Function, uint8_t Enabled)
{
    if (Function == LPF_REBOOT)
        TEST_CON0 &= ~RG_LNGP_SHUTDOWN_SEL;
    else
        TEST_CON0 |= RG_LNGP_SHUTDOWN_SEL;

    if (Enabled)
        TEST_CON0 |= RG_PWRKEY_RST_EN;
    else
        TEST_CON0 &= ~RG_PWRKEY_RST_EN;

    TEST_CON0 &= ~RG_PWRKEY_RST_FUNC_SET;
    TEST_CON0 |= RG_PWRKEY_RST_FUNC_SET;
    TEST_CON0 &= ~RG_PWRKEY_RST_FUNC_SET;
}

//Low-level hardware synchronization helper
static void Inline_RTC_UpdateContext(void)
{
    REG_RTC_WRTGR = WRTGR;
    while (REG_RTC_BBPU & CBUSY) {
        __asm__("nop"); // Wait for transaction completion
    }
}

void Force_Battery_Power_Hold(void)
{
    // 1. Clear the Master Write Protection (RTC_Unprotect)
    REG_RTC_PROT = PROT1;
    Inline_RTC_UpdateContext();
    REG_RTC_PROT = PROT2;
    Inline_RTC_UpdateContext();

    // 2. Set the authorized Power Keys (RTC_SetPowerkey)
    REG_RTC_POWERKEY1 = POWERKEY1;
    REG_RTC_POWERKEY2 = POWERKEY2;
    Inline_RTC_UpdateContext();

    // 3. Force the hardware latch configuration (KEY_BBPU | AUTO | BBPU | PWREN -> 0x430D)
    REG_RTC_BBPU = KEY_BBPU | AUTO | ((REG_RTC_BBPU | BBPU | PWREN) & 0xFF);
    Inline_RTC_UpdateContext();
}/*
void Release_Battery_Power_Hold(void)
{
    REG_RTC_PROT = PROT1;
    Inline_RTC_UpdateContext();

    REG_RTC_PROT = PROT2;
    Inline_RTC_UpdateContext();

    REG_RTC_BBPU = KEY_BBPU |
                   AUTO |
                   ((REG_RTC_BBPU & 0xFF) & ~PWREN);

    Inline_RTC_UpdateContext();
}
*/
void Release_Battery_Power_Hold(void)
{
    REG_RTC_BBPU = KEY_BBPU |
                   ((REG_RTC_BBPU & ~BBPU) & 0xFF);

    Inline_RTC_UpdateContext();

    //return (REG_RTC_BBPU & BBPU) ? false : true;
}
