! The module kit's header and entry, for a module in C in the card firmware's module slot. The
! entry moves to a stack of the module's own, since the card firmware lends a module 32 bytes of task
! 9's, then calls module_main. The frame is ../card-firmwares/card-firmware-c/boundary.s's. The
! import table names every service, 1 to 12, so module.h can call any of them: the load replaces
! each number with the service's address, and fails with reason 5 on a firmware without them, one
! before protocol 4.

    .equ    stack_bytes, 512                ! the deepest call and an interrupt's frame, 80 bytes, on top
    .equ    service_count, 12

    .section .header,"ax"
    .global module_start
module_start:
    .long   0x444f534d                      ! +0 "DOSM"
    .word   0                               ! +4
    .word   service_count                   ! +6 the imports
    .long   module_bytes                    ! +8 the image's bytes, from the linker script
    .long   module_bss_bytes                ! +12 BSS
    .long   0                               ! +16 none of the caller's stack
    .long   module_entry                    ! +20
    .long   _module_services                ! +24
    .long   module_link_word                ! +28 where it is linked, 0 for the slot's start
    .global _module_services
_module_services:
    .set    n, 1
    .rept   service_count
    .long   n
    .set    n, n + 1
    .endr

! r4 the pass, r5 the argument, r6 the result word's address, on to module_main as they are. The
! old SP is kept at the new stack's end, PR below it. r8..r13 are C's to keep, r14 C leaves alone.
module_entry:
    mov.l   stack_end,r0
    mov.l   r15,@-r0
    mov     r0,r15
    sts.l   pr,@-r15
    mov.l   main_address,r0
    jsr     @r0
    nop
    lds.l   @r15+,pr
    rts
    mov.l   @r15,r15

    .balign 4
stack_end:
    .long   module_stack + stack_bytes
main_address:
    .long   _module_main

! The image's last longword, the CRC the package tool writes.
    .section .crc,"a"
    .long   0

    .section .bss
    .balign 4
module_stack:
    .space  stack_bytes
