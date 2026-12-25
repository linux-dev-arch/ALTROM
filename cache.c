/*
 * cache.c - L1 cache for ALTROM (MT6261).  Include after watchdog.c.
 *
 *   cache_init();                          32 KB cache, every region cleared, cache still off
 *   cache_region(start, end, 1);           make [start, end) cacheable (4 KB granularity); the first
 *                                          region also switches the cache on.  16 regions in total.
 *   cache_psram();                         the usual: free PSRAM, 0x00000000 .. 0x003D6000
 *   cache_enable(); cache_disable();       disable returns the old state (1 = it was on)
 *   cache_flush_all(); cache_inv_all();
 *   cache_flush_range(p, n); cache_inv_range(p, n);
 *
 * The ARM7EJ-S has no CP15, so there are no cache instructions.  The cache is a memory-mapped
 * controller (cache at 0xA0530000, region table "MPU" at 0xA0540000) that sits between the core
 * and the external memory.  Only addresses inside a cacheable region are cached; everything
 * else (SRAM at 0x70000000, all peripherals) is untouched.  ARM7 has one bus for code and data,
 * so one cache serves both and the CPU always sees its own writes: loading a program with the
 * CPU and then running it needs no maintenance.
 *
 * Only bus masters other than the CPU need care.  Keep DMA buffers out of cacheable regions (the
 * display buffer and the SD/FAT buffers at 0x003DA200 and up are already outside cache_psram()),
 * or call cache_flush_range() before a device reads them and cache_inv_range() before the CPU
 * reads what a device wrote.
 *
 * The register layout comes from the DZ09 project, which runs on a real MT6261 (it caches the
 * SPI-flash image); the MT6261M datasheet does not describe this block.  Caching PSRAM, and the
 * write-back / flush operations, are not exercised by DZ09: run cache_test.c first.
 */

#define CACHE_BASE      0xA0530000u
#define MPU_BASE        0xA0540000u

#define CACHE_CON       (*(volatile uint16_t *)(CACHE_BASE + 0x0000))
#define CACHE_MCEN      (1u << 0)        /* cache on */
#define CACHE_MPEN      (1u << 1)        /* region table on */
#define CACHE_SIZE(v)   (((v) & 3u) << 8)   /* 0 none, 1 8 KB, 2 16 KB, 3 32 KB */
#define CACHE_OP_REG    (*(volatile uint32_t *)(CACHE_BASE + 0x0004))
#define CACHE_CMDEN     (1u << 0)
#define CACHE_OPC(v)    (((v) & 0xFu) << 1)
#define CACHE_INVALL    0x01u
#define CACHE_INVADDR   0x02u
#define CACHE_FLSALL    0x09u
#define CACHE_FLSADDR   0x0Au
#define CACHE_EN        (*(volatile uint16_t *)(CACHE_BASE + 0x002C))   /* bit n = region n active */
#define MPU_RSTART(i)   (*(volatile uint32_t *)(MPU_BASE + 0x0000 + 4 * (i)))
#define MPU_REND(i)     (*(volatile uint32_t *)(MPU_BASE + 0x0040 + 4 * (i)))
#define MPU_CACHEABLE   (1u << 8)

#define CACHE_REGIONS   16
#define CACHE_LINE      32u
#define CACHE_BYTES     32768u

#define CACHE_PSRAM_END 0x003D6000u      /* PSRAM below the stubs, the SD buffers and the display */

static uint8_t cache_used;               /* regions handed out; set by cache_init() */

static void cache_cmd(uint32_t v)
{
	uint32_t t = 200000;

	CACHE_OP_REG = v | CACHE_CMDEN;
	while ((CACHE_OP_REG & CACHE_CMDEN) && --t) { }       /* the controller clears CMDEN when done */
}

void cache_inv_all(void)   { cache_cmd(CACHE_OPC(CACHE_INVALL)); }
void cache_flush_all(void) { cache_cmd(CACHE_OPC(CACHE_FLSALL)); }

void cache_flush_range(const void *p, uint32_t n)
{
	uint32_t a = (uint32_t)p, end = a + n;

	if (n >= CACHE_BYTES) { cache_flush_all(); return; }
	for (a &= ~(CACHE_LINE - 1); a < end; a += CACHE_LINE)
		cache_cmd((a & 0xFFFFFFE0u) | CACHE_OPC(CACHE_FLSADDR));
}

void cache_inv_range(const void *p, uint32_t n)
{
	uint32_t a = (uint32_t)p, end = a + n;

	if (n >= CACHE_BYTES) { cache_inv_all(); return; }
	for (a &= ~(CACHE_LINE - 1); a < end; a += CACHE_LINE)
		cache_cmd((a & 0xFFFFFFE0u) | CACHE_OPC(CACHE_INVADDR));
}

void cache_init(void)
{
	int i;

	CACHE_CON = CACHE_SIZE(3);                            /* 32 KB, cache and region table off (same order as DZ09) */
	cache_inv_all();
	CACHE_EN = 0;
	for (i = 0; i < CACHE_REGIONS; i++) { MPU_RSTART(i) = 0; MPU_REND(i) = 0; }
	cache_used = 0;
}

int cache_region(uint32_t start, uint32_t end, int cacheable)
{
	int i;

	start &= ~0xFFFu;
	end = (end + 0xFFFu) & ~0xFFFu;
	if (start >= end || cache_used >= CACHE_REGIONS) return -1;
	i = cache_used++;
	CACHE_EN &= ~(1u << i);
	MPU_RSTART(i) = start | (cacheable ? MPU_CACHEABLE : 0);     /* attribute 0: no access limits */
	MPU_REND(i) = end;
	cache_inv_all();
	CACHE_EN |= 1u << i;
	CACHE_CON |= CACHE_MPEN | CACHE_MCEN;
	return i;
}

int cache_psram(void) { return cache_region(0, CACHE_PSRAM_END, 1); }

void cache_enable(void)  { cache_inv_all(); CACHE_CON |= CACHE_MCEN; }

int cache_disable(void)
{
	int was = !!(CACHE_CON & CACHE_MCEN);

	cache_flush_all();                                    /* nothing dirty is left behind */
	CACHE_CON &= ~CACHE_MCEN;
	return was;
}
