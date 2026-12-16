/* MPK mini IV DoggedUp: startup for the AT32F402/405 at 0x0800C000, behind Akai's bootloader. */
#include <stdint.h>
#include <string.h>
#include "at32f402_405.h"
#include "board.h"

extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss, _estack, __vectors_start;
int main(void);

uint32_t g_reset_flags;

void Default_Handler(void) { for (;;) { } }
#define WEAK __attribute__((weak, alias("Default_Handler")))
void Reset_Handler(void);
WEAK void NMI_Handler(void);       WEAK void HardFault_Handler(void); WEAK void MemManage_Handler(void);
WEAK void BusFault_Handler(void);  WEAK void UsageFault_Handler(void); WEAK void SVC_Handler(void);
WEAK void DebugMon_Handler(void);  WEAK void PendSV_Handler(void);    WEAK void SysTick_Handler(void);
WEAK void TMR3_GLOBAL_IRQHandler(void);
WEAK void OTGFS1_IRQHandler(void);

/* 16 system entries + 104 interrupts = the F402/405's 120-entry table. Unused interrupts all go to Default_Handler
 * (they are never enabled). */
#define IRQ(n) (16 + (n))
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Woverride-init"
__attribute__((section(".isr_vector"), used))
void (*const vectors[120])(void) = {
    [0] = (void (*)(void))&_estack, [1] = Reset_Handler, [2] = NMI_Handler, [3] = HardFault_Handler,
    [4] = MemManage_Handler, [5] = BusFault_Handler, [6] = UsageFault_Handler, [11] = SVC_Handler,
    [12] = DebugMon_Handler, [14] = PendSV_Handler, [15] = SysTick_Handler,
    [16 ... 119] = Default_Handler,
    [IRQ(TMR3_GLOBAL_IRQn)] = TMR3_GLOBAL_IRQHandler,
    [IRQ(OTGFS1_IRQn)] = OTGFS1_IRQHandler,
};
#pragma GCC diagnostic pop

/* The bootloader jumps here with `cpsid i; bx` and keeps its own stack pointer, which points into our RAM.
 * Load our stack before anything touches memory. */
__attribute__((naked)) void Reset_Handler(void)
{
    __asm volatile ("cpsid i\n ldr r0, =_estack\n mov sp, r0\n b reset_c\n");
}

static void pulse_resets(void)
{
    /* The bootloader can leave USB (attached to the host), the LCD's SPI2, DMA and SysTick running. Reset every
     * peripheral we use so each starts from its documented reset state. Resetting OTGFS1 also drops the D+ pull-up,
     * so the host sees a fresh device. */
    CRM->ahbrst1 |= (1u << 22) | (1u << 24);            /* DMA1, DMA2 */
    CRM->ahbrst2 |= (1u << 7);                          /* OTGFS1 */
    CRM->apb1rst |= (1u << 1) | (1u << 14);             /* TMR3, SPI2 */
    CRM->apb2rst |= (1u << 4) | (1u << 8) | (1u << 12); /* USART1, ADC, SPI1 */
    __DSB();
    CRM->ahbrst1 &= ~((1u << 22) | (1u << 24));
    CRM->ahbrst2 &= ~(1u << 7);
    CRM->apb1rst &= ~((1u << 1) | (1u << 14));
    CRM->apb2rst &= ~((1u << 4) | (1u << 8) | (1u << 12));
}

__attribute__((used, noreturn)) void reset_c(void)
{
    SysTick->CTRL = 0;
    for (int i = 0; i < 8; i++) { NVIC->ICER[i] = 0xFFFFFFFFu; NVIC->ICPR[i] = 0xFFFFFFFFu; }
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk | SCB_ICSR_PENDSVCLR_Msk;
    SCB->VTOR = (uint32_t)&__vectors_start;
    SCB->CPACR |= (0xFu << 20);                          /* FPU on (CP10, CP11) before any float code */
    __DSB(); __ISB();
    /* Remember why we reset, then clear the flags: Akai's bootloader enters update mode on a software reset that has
     * no power-on flag (SysEx 0x74 relies on that), and the power-on flag stays set until someone clears it. */
    uint32_t flags = CRM->ctrlsts;
    CRM->ctrlsts_bit.rstfc = 1;
    memcpy(&_sdata, &_sidata, (size_t)((char *)&_edata - (char *)&_sdata));
    memset(&_sbss, 0, (size_t)((char *)&_ebss - (char *)&_sbss));
    g_reset_flags = flags;                               /* after .bss is cleared, or it would be wiped */
    pulse_resets();
    main();
    for (;;) { }
}
