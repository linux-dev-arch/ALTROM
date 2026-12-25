#include <stdint.h>

//TORCH LED DRIVER FOR NOKIA 130 MUSIC 2023

#define REG32(addr) (*(volatile uint32_t *)(addr))

#define GPIO_DIR0_SET   REG32(0xA0020004)
#define GPIO_DOUT0      REG32(0xA0020300)
#define GPIO_DOUT0_SET  REG32(0xA0020304)
#define GPIO_DOUT0_CLR  REG32(0xA0020308)
#define GPIO_MODE0_CLR  REG32(0xA0020C08)

#define TORCH_BIT       (1u << 2)
#define TORCH_MODE_MASK (7u << 8)

void torch_init(void)
{
    // Select GPIO mode for GPIO 2
    GPIO_MODE0_CLR = TORCH_MODE_MASK;

    // Start with output LOW
    GPIO_DOUT0_CLR = TORCH_BIT;

    // Configure GPIO 2 as output
    GPIO_DIR0_SET = TORCH_BIT;
}

void torch_on(void)
{
    GPIO_DOUT0_SET = TORCH_BIT;
}

void torch_off(void)
{
    GPIO_DOUT0_CLR = TORCH_BIT;
}

void torch_toggle(void)
{
    if (GPIO_DOUT0 & TORCH_BIT)
        torch_off();
    else
        torch_on();
}
bool torch_get(void)
{
    return (GPIO_DOUT0 & TORCH_BIT) != 0;
}
