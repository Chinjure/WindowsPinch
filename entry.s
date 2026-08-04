/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *
 * entry.s — x64 stack-aligned entry point for WindowPinch
 *
 * When the Windows loader calls the entry point directly (no CRT startup),
 * RSP is 8 mod 16 due to the pushed return address.  On some Windows builds,
 * API functions use SSE movaps/movdqa which fault on misaligned stacks.
 *
 * This stub forces 16-byte alignment before handing off to unfuckWinMain.
 * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * */

    .text
    .globl  EntryPoint

EntryPoint:
    pushq   %rbp                /* RSP becomes 16-byte aligned (8 + 8 = 16) */
    movq    %rsp, %rbp          /* standard frame pointer             */
    subq    $0x20, %rsp         /* 32-byte shadow space for Win64 ABI */
    andq    $-16, %rsp          /* force alignment (safety net)       */
    call    unfuckWinMain       /* hand off to the real entry logic   */
    leave                       /* restore rsp, pop rbp               */
    ret
