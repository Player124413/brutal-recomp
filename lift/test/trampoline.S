/* void run_orig(void): load g_in, call g_target natively, store into g_out.
   The return address slot at g_in.esp must hold &orig_return.
   Register order in State: eax ecx edx ebx esp ebp esi edi, then xmm0-7, then fnsave area. */
    .text
    .globl run_orig, orig_return
run_orig:
    pushl %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    movl %esp, host_esp
    fninit
    .irp i,0,1,2,3,4,5,6,7
    movups g_in+32+16*\i, %xmm\i
    .endr
    pushl $2            /* clear all arithmetic flags and DF (on the host stack) */
    popfl
    movl g_in+0, %eax
    movl g_in+4, %ecx
    movl g_in+8, %edx
    movl g_in+12, %ebx
    movl g_in+20, %ebp
    movl g_in+24, %esi
    movl g_in+28, %edi
    movl g_in+16, %esp
    jmp *g_target
orig_return:
    movl %eax, g_out+0
    movl %ecx, g_out+4
    movl %edx, g_out+8
    movl %ebx, g_out+12
    movl %esp, g_out+16
    movl %ebp, g_out+20
    movl %esi, g_out+24
    movl %edi, g_out+28
    movl host_esp, %esp
    .irp i,0,1,2,3,4,5,6,7
    movups %xmm\i, g_out+32+16*\i
    .endr
    fnsave g_out+160
    fninit
    cld
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret
    .section .note.GNU-stack,"",@progbits
