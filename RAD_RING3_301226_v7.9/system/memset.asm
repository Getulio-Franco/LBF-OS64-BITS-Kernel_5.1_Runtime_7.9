global memset

section .text

; void* memset(void* s, int c, size_t n);
; System V ABI: RDI = s, RSI = c, RDX = n -> retorna RAX = s
;
; BUG CORRIGIDO: a versao anterior fazia 'pop rax' antes do rep stosb.
; O stosb usa AL (byte baixo de RAX), que nessa altura ja era o ponteiro
; original, nao o valor de preenchimento. Os ultimos n%8 bytes ficavam
; com o byte baixo do endereco em vez de c.
;
; Agora AL e carregado com c imediatamente antes do stosb.

memset:
    mov     r9, rdi             ; guarda o ponteiro de retorno

    movzx   eax, sil            ; EAX = c (byte isolado)
    mov     r8, rax
    mov     r10, rax
    shl     r10, 8
    or      r8, r10             ; 16 bits replicados
    mov     r10, r8
    shl     r10, 16
    or      r8, r10             ; 32 bits replicados
    mov     r10, r8
    shl     r10, 32
    or      r8, r10             ; 64 bits replicados

    mov     rcx, rdx
    shr     rcx, 3              ; n / 8
    mov     rax, r8             ; RAX = padrao de 64 bits
    cld
    rep stosq                   ; preenche os qwords

    mov     rcx, rdx
    and     rcx, 7              ; n % 8
    movzx   eax, sil            ; ← AL = c, outra vez
    rep stosb                   ; agora preenche com o valor certo

    mov     rax, r9             ; retorna s
    ret

section .note.GNU-stack noalloc noexec nowrite progbits
