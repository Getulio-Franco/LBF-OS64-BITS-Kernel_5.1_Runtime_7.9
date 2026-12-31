; ============================================================================
;  SMP TRAMPOLINE — acorda um Application Processor
;  LBF-OS64
;
;  O BSP copia este blob para SMP_TRAMP_PHYS (0x8000) e envia um SIPI
;  com vector = 0x08. O AP arranca em modo real com CS=0x0800, IP=0.
;
;  Percurso: 16-bit real -> 32-bit protegido -> 64-bit long -> C
;
;  Todas as referencias absolutas usam ABS(rotulo), que soma a base
;  de carga ao deslocamento dentro do blob. NAO usar addresses
;  link-time: o codigo corre noutra morada.
;
;  Layout da pagina (escrito pelo BSP):
;    +0x000  este codigo
;    +0xE00  GDT temporaria (5 descritores)
;    +0xF00  bloco de dados
;    +0xF40  GDTR temporario (limit16 + base32)
; ============================================================================

%define TRAMP_BASE  0x6000
%define TD          (TRAMP_BASE + 0xF00)
%define TGDTR       (TRAMP_BASE + 0xF40)

%define TD_GDTR     0x00
%define TD_IDTR     0x08
%define TD_CR3      0x10
%define TD_STACK    0x18
%define TD_ENTRY    0x20
%define TD_INDEX    0x28
%define TD_MAGIC    0x2C
%define TD_KCS      0x30
%define TD_KDS      0x34

%define ABS(l)      (TRAMP_BASE + ((l) - smp_trampoline_start))

section .smp_tramp progbits alloc exec nowrite align=16

global smp_trampoline_start
global smp_trampoline_end

; ---------------------------------------------------------------------------
;  MODO REAL — 16 bits
; ---------------------------------------------------------------------------
[BITS 16]
smp_trampoline_start:
    cli
    cld
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x5000

    ; A20 pela porta rapida (sem tocar no bit0, que e reset)
    in  al, 0x92
    or  al, 0x02
    and al, 0xFE
    out 0x92, al

    ; GDT temporaria: o32 faz o lgdt ler base de 32 bits
    o32 lgdt [TGDTR]

    ; entra em modo protegido, paging desligado
    mov eax, cr0
    or  eax, 0x00000001
    and eax, 0x7FFFFFFF
    mov cr0, eax

    ; salto far para codigo de 32 bits (hand-encoded: 66 EA off32 sel16)
    db 0x66, 0xEA
    dd ABS(pm32)
    dw 0x08

; ---------------------------------------------------------------------------
;  MODO PROTEGIDO — 32 bits
; ---------------------------------------------------------------------------
[BITS 32]
pm32:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov fs, ax
    mov gs, ax
    mov esp, 0x5000 ; era 0x7000

    ; PAE obrigatorio para long mode
    mov eax, cr4
    or  eax, (1 << 5)
    mov cr4, eax

    ; PML4 do kernel (identity map, abaixo de 4 GB)
    mov eax, [TD + TD_CR3]
    mov cr3, eax

    ; EFER.LME = 1
    mov ecx, 0xC0000080
    rdmsr
    or  eax, (1 << 8)
    wrmsr

    ; liga paging (PE ja esta a 1)
    mov eax, cr0
    or  eax, 0x80000001
    mov cr0, eax

    ; salto far para codigo de 64 bits (EA off32 sel16)
    db 0xEA
    dd ABS(pm64)
    dw 0x18

; ---------------------------------------------------------------------------
;  LONG MODE — 64 bits
; ---------------------------------------------------------------------------
[BITS 64]
pm64:
    mov ax, 0x20
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov fs, ax
    mov gs, ax

    mov ebx, TD                  ; rbx = base do bloco de dados

    ; GDT e IDT reais do kernel
    mov rax, [rbx + TD_GDTR]
    lgdt [rax]
    mov rax, [rbx + TD_IDTR]
    lidt [rax]

    ; recarregar CS com o selector do kernel via retfq
    mov eax, [rbx + TD_KCS]
    push rax
    mov rax, ABS(.cs_ok)
    push rax
    o64 retf
.cs_ok:
    mov eax, [rbx + TD_KDS]
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov fs, ax
    mov gs, ax

    ; stack propria deste AP
    mov rsp, [rbx + TD_STACK]
    xor rbp, rbp
    and rsp, -16

    ; confirma o magic antes de saltar para C
    mov eax, [rbx + TD_MAGIC]
    cmp eax, 0x534D5031
    jne .park

    mov edi, [rbx + TD_INDEX]     ; argumento: indice da CPU
    mov rax, [rbx + TD_ENTRY]
    call rax

.park:
    cli
    hlt
    jmp .park

smp_trampoline_end:

; NASM: marca a stack como nao-executavel (link sem GNU_STACK executavel)
section .note.GNU-stack noalloc noexec nowrite progbits
