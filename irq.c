/*
 * irq.c - basic IRQ support for ALTROM (MT6261, ARM7EJ-S).  Include after watchdog.c.
 *
 *   irq_init();                            vectors + IRQ stack + interrupt controller reset
 *   irq_attach(IRQ_GPT, handler, 0);       run handler() on that source (0 = edge, 1 = level)
 *   irq_enable();                          let the CPU take interrupts (irq_init leaves them off)
 *   f = irq_disable(); ... irq_restore(f); critical section
 *   irq_detach(src);
 *
 * How it works on this chip (checked against the MT6261M datasheet and DZ09):
 *   - The ARM7 has no vector-base register, so exceptions always fetch from address 0, which is
 *     PSRAM.  irq_init() writes the vector table there: bytes 0x00-0x3F belong to it.  An app
 *     linked at PSRAM 0 must start its image at 0x40 or later.
 *   - Interrupts go through the CIRQ controller at 0xA0060000.  Every source is masked at start,
 *     the handler for a source is looked up in irq_table[], and the source is acknowledged by
 *     writing its number to the EOI register after the handler returns.  A handler must also
 *     clear the interrupt in its own peripheral (for the GPT, reading GPT_STA does that).
 *   - Handlers run with interrupts off (no nesting), on their own 1 KB stack, and should be short.
 *   - Undefined instruction, SWI, aborts and FIQ land in irq_fault(); set irq_fault_hook to see
 *     what happened (mode 0x17 = abort: faulting instruction is at lr - 8 for a data abort).
 *
 */

#define CIRQ_BASE       0xA0060000u
#define CIRQ(off)       (*(volatile uint32_t *)(CIRQ_BASE + (off)))
#define CIRQ_MASK_SET0  CIRQ(0x020)
#define CIRQ_MASK_SET1  CIRQ(0x024)
#define CIRQ_MASK_CLR0  CIRQ(0x040)
#define CIRQ_MASK_CLR1  CIRQ(0x044)
#define CIRQ_SENS_SET0  CIRQ(0x080)      /* level */
#define CIRQ_SENS_SET1  CIRQ(0x084)
#define CIRQ_SENS_CLR0  CIRQ(0x0A0)      /* edge  */
#define CIRQ_SENS_CLR1  CIRQ(0x0A4)
#define CIRQ_FSEL0      CIRQ(0x180)      /* bit set = FIQ, clear = IRQ */
#define CIRQ_FSEL1      CIRQ(0x184)
#define CIRQ_STA2       CIRQ(0x1A0)      /* number of the pending source, 0x100 = none */
#define CIRQ_EOI2       CIRQ(0x1A8)      /* write the source number to acknowledge */
#define CIRQ_SEL(n)     CIRQ(0x200 + 4 * ((n) >> 2))

#define IRQ_NONE        0x100u
#define IRQ_SOURCES     0x35

/* source numbers (from DZ09's table); more are in its nvic.h */
#define IRQ_GPT         0x17

typedef void (*irq_fn)(void);

static irq_fn   irq_table[IRQ_SOURCES];
static void   (*irq_fault_hook)(uint32_t mode, uint32_t lr, uint32_t spsr);
static uint32_t irq_stack[256];          /* 1 KB */
static uint32_t fault_stack[128];        /* 512 B */

extern void irq_entry(void);
extern void fault_entry(void);
extern void irq_enable(void);
extern uint32_t irq_disable(void);
extern void irq_restore(uint32_t flags);
extern void irq_set_sp_irq(uint32_t sp);

/* ARM-state entry points: mrs/msr and the exception returns do not exist in Thumb */
__asm__(
	".syntax unified\n"
	".arm\n"
	".align 2\n"

	".global irq_entry\n"
	".type irq_entry, %function\n"
	"irq_entry:\n"
	"	stmfd	sp!, {r0}\n"                /* ARM7 erratum: an IRQ can fire just as the I bit */
	"	mrs	r0, spsr\n"                      /* is being set; if it was already set, go back    */
	"	tst	r0, #0x80\n"
	"	ldmfd	sp!, {r0}\n"
	"	subsne	pc, lr, #4\n"
	"	sub	lr, lr, #4\n"
	"	stmfd	sp!, {r0-r3, r12, lr}\n"
	"	ldr	r0, =irq_dispatch\n"
	"	blx	r0\n"
	"	ldmfd	sp!, {r0-r3, r12, pc}^\n"
	"	.ltorg\n"

	".global fault_entry\n"
	".type fault_entry, %function\n"
	"fault_entry:\n"
	"	ldr	sp, =fault_stack_top\n"
	"	ldr	sp, [sp]\n"
	"	mrs	r0, cpsr\n"
	"	and	r0, r0, #0x1F\n"                /* mode we were in when it happened */
	"	mov	r1, lr\n"
	"	mrs	r2, spsr\n"
	"	ldr	r3, =irq_fault\n"
	"	blx	r3\n"
	"1:	b	1b\n"
	"	.ltorg\n"

	".global irq_enable\n"
	".type irq_enable, %function\n"
	"irq_enable:\n"
	"	mrs	r0, cpsr\n"
	"	bic	r0, r0, #0x80\n"
	"	msr	cpsr_c, r0\n"
	"	bx	lr\n"

	".global irq_disable\n"
	".type irq_disable, %function\n"
	"irq_disable:\n"
	"	mrs	r0, cpsr\n"
	"	orr	r1, r0, #0x80\n"
	"	msr	cpsr_c, r1\n"
	"	bx	lr\n"

	".global irq_restore\n"
	".type irq_restore, %function\n"
	"irq_restore:\n"
	"	msr	cpsr_c, r0\n"
	"	bx	lr\n"

	".global irq_set_sp_irq\n"
	".type irq_set_sp_irq, %function\n"
	"irq_set_sp_irq:\n"
	"	mrs	r1, cpsr\n"
	"	msr	cpsr_c, #0xD2\n"                /* IRQ mode, I and F set */
	"	mov	sp, r0\n"
	"	msr	cpsr_c, r1\n"                    /* back to where we were */
	"	bx	lr\n"
	".thumb\n"
);

/* the fault stack top lives in a variable so the asm above can load it position-independently */
uint32_t fault_stack_top;

void irq_fault(uint32_t mode, uint32_t lr, uint32_t spsr)
{
	if (irq_fault_hook) irq_fault_hook(mode, lr, spsr);
	for (;;) watchdog_feed();
}

static void irq_mask_src(uint32_t s)
{
	if (s < 32) CIRQ_MASK_SET0 = 1u << s;
	else        CIRQ_MASK_SET1 = 1u << (s - 32);
}

void irq_dispatch(void)
{
	uint32_t s;

	while ((s = CIRQ_STA2) != IRQ_NONE) {
		s &= 0x3F;
		if (s < IRQ_SOURCES && irq_table[s]) irq_table[s]();
		else                                 irq_mask_src(s);     /* nobody home: silence it */
		CIRQ_EOI2 = s;
	}
}

void irq_init(void)
{
	volatile uint32_t *v = (volatile uint32_t *)0;
	uint32_t i;

	irq_disable();
	CIRQ_MASK_SET0 = 0xFFFFFFFFu;                             /* everything masked */
	CIRQ_MASK_SET1 = 0xFFFFFFFFu;
	for (i = 0; i < 0x12; i++)                                /* source selection: identity */
		CIRQ_SEL(i) = (CIRQ_SEL(i) & ~(0xFFu << (8 * (i & 3)))) | (i << (8 * (i & 3)));
	for (i = 0; i < IRQ_SOURCES; i++) irq_table[i] = 0;
	irq_fault_hook = 0;
	while ((i = CIRQ_STA2) != IRQ_NONE) CIRQ_EOI2 = i & 0x3F; /* drop anything left over */

	fault_stack_top = (uint32_t)&fault_stack[128];
	irq_set_sp_irq((uint32_t)&irq_stack[256]);

	for (i = 0; i < 8; i++) v[i] = 0xE59FF018u;               /* ldr pc, [pc, #0x18] -> v[i + 8] */
	v[8]  = (uint32_t)fault_entry;                            /* reset (unused)  */
	v[9]  = (uint32_t)fault_entry;                            /* undefined       */
	v[10] = (uint32_t)fault_entry;                            /* SWI             */
	v[11] = (uint32_t)fault_entry;                            /* prefetch abort  */
	v[12] = (uint32_t)fault_entry;                            /* data abort      */
	v[13] = (uint32_t)fault_entry;                            /* reserved        */
	v[14] = (uint32_t)irq_entry;                              /* IRQ             */
	v[15] = (uint32_t)fault_entry;                            /* FIQ (unused)    */
}

int irq_attach(uint32_t src, irq_fn fn, int level)
{
	uint32_t f, bit = 1u << (src & 31);

	if (src >= IRQ_SOURCES || !fn) return -1;
	f = irq_disable();
	irq_table[src] = fn;
	if (src < 32) {
		if (level) CIRQ_SENS_SET0 = bit; else CIRQ_SENS_CLR0 = bit;
		CIRQ_FSEL0 &= ~bit;                                   /* deliver as IRQ, not FIQ */
		CIRQ_MASK_CLR0 = bit;
	} else {
		if (level) CIRQ_SENS_SET1 = bit; else CIRQ_SENS_CLR1 = bit;
		CIRQ_FSEL1 &= ~bit;
		CIRQ_MASK_CLR1 = bit;
	}
	irq_restore(f);
	return 0;
}

void irq_detach(uint32_t src)
{
	uint32_t f;

	if (src >= IRQ_SOURCES) return;
	f = irq_disable();
	irq_mask_src(src);
	irq_table[src] = 0;
	irq_restore(f);
}
