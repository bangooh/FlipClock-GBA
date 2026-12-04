@ Minimal GBA startup: header, stacks, section copy, IRQ handler.
    .section .crt0, "ax"
    .arm
    .global _start
_start:
    b       rom_start
    .space  0xBC            @ header (logo, title, code, checksum) - filled by gbafix

    @ 0xC0-0xDF: keep zero. 0x080000C4-0x080000C9 is the cartridge GPIO port
    @ (RTC). Without an RTC, reads there return these zeros -> "no RTC".
    .space  0x20

rom_start:
    mov     r0, #0x12           @ IRQ mode
    msr     cpsr_c, r0
    ldr     sp, =0x03007FA0
    mov     r0, #0x1F           @ System mode
    msr     cpsr_c, r0
    ldr     sp, =0x03007F00

    ldr     r0, =__iwram_lma
    ldr     r1, =__iwram_start
    ldr     r2, =__iwram_end
    bl      copy_words
    ldr     r0, =__data_lma
    ldr     r1, =__data_start
    ldr     r2, =__data_end
    bl      copy_words

    ldr     r1, =__bss_start
    ldr     r2, =__bss_end
    mov     r0, #0
1:  cmp     r1, r2
    strlo   r0, [r1], #4
    blo     1b

    ldr     r0, =0x03007FFC     @ BIOS IRQ vector
    ldr     r1, =irq_handler
    str     r1, [r0]

    ldr     r0, =main
    mov     lr, pc
    bx      r0
2:  b       2b

copy_words:
    cmp     r1, r2
    ldrlo   r3, [r0], #4
    strlo   r3, [r1], #4
    blo     copy_words
    bx      lr

@ Acknowledge interrupts so BIOS VBlankIntrWait can return.
irq_handler:
    ldr     r0, =0x04000200
    ldrh    r1, [r0]            @ IE
    ldrh    r2, [r0, #2]        @ IF
    and     r1, r1, r2
    strh    r1, [r0, #2]
    ldr     r0, =0x03007FF8     @ BIOS interrupt flags
    ldrh    r2, [r0]
    orr     r2, r2, r1
    strh    r2, [r0]
    @ latch new presses (down now, up at the last look), so a press during a
    @ long draw isn't missed, even a second press of a key still counted down
    ldr     r0, =0x04000130
    ldrh    r2, [r0]
    mvn     r2, r2
    ldr     r3, =0x3FF
    and     r2, r2, r3
    ldr     r0, =key_irq_prev
    ldrh    r1, [r0]
    strh    r2, [r0]
    bic     r2, r2, r1
    ldr     r0, =key_latch
    ldrh    r3, [r0]
    orr     r3, r3, r2
    strh    r3, [r0]
    bx      lr

    .pool
