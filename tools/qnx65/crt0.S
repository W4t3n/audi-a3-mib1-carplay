@ SPDX-License-Identifier: GPL-3.0-or-later
@ mib1-carplay - arranque minimo para QNX 6.5 ARM (armle, EABI5, softfp)
@ Imita el _start de los binarios de la MMI: _init_libc(argc, argv, envp, auxv, exitfn)
@ y luego exit(main(argc, argv, envp)). Sin constructores C++.
    .syntax unified
    .arm
    .text
    .global _start
    .type   _start, %function
_start:
    mov     r4, r0              @ funcion de salida del cargador (ldqnx)
    ldr     r0, [sp]            @ argc
    add     r1, sp, #4          @ argv
    add     r2, r1, r0, lsl #2
    add     r2, r2, #4          @ envp
    mov     r3, r2
1:  ldr     r12, [r3], #4       @ saltar entorno hasta NULL -> auxv
    teq     r12, #0
    bne     1b
    str     r4, [sp, #-4]!      @ 5o argumento en pila
    mov     r4, r0
    mov     r5, r1
    mov     r6, r2
    bl      _init_libc
    add     sp, sp, #4
    mov     r0, r4
    mov     r1, r5
    mov     r2, r6
    bl      main
    bl      exit
2:  b       2b
    .size   _start, .-_start

@ Nota QNX "stack" (igual que la de io-usb: tamano por defecto, 4 KiB reservados)
    .section .note.qnx,"a",%note
    .p2align 2
    .long   4, 8, 3
    .asciz  "QNX"
    .long   0, 0x1000
