/**
 * ============================================================================
 * PHYSICAL MEMORY MANAGER (PMM) — BITMAP + SPINLOCK
 * LBF-OS64
   
 * [SMP] Todo o acesso ao bitmap passa por pmm_lock.
   
 * PORQUÊ UM LOCK E NÃO ATÓMICOS POR BIT
 * pmm_alloc_block faz scan -> BSF -> set. Mesmo com atomic_or no set,
 * dois CPUs podiam escolher o mesmo bit livre antes de qualquer um o
 * marcar. A operação inteira tem de ser atómica, não só a escrita.
   
 * PORQUÊ irqsave
 * Se um handler de interrupção chegar a alocar/libertar páginas, e
 * interromper um detentor do lock, havia deadlock imediato. irqsave
 * custa um pushfq/popfq e elimina a classe inteira de bugs.
   
 * ORDEM DE AQUISIÇÃO:  heap -> pmm -> vmm
 * O PMM NÃO chama o heap nem o vmm. Nunca inverter.
   
 * PRINTS FORA DA SECÇÃO CRÍTICA
 * vga_print_string é lento. Escrever no VGA com IRQs desligadas e o
 * lock tomado bloqueia os outros CPUs. Os avisos são diferidos para
 * depois do unlock.
 * ============================================================================
 */

#include "pmm.h"
#include "spinlock.h"
#include "util/string.h"
#include "drivers/video.h"
#include "drivers/kernel_try.h"

static uint32_t* bitmap       = NULL;
static size_t    total_blocks = 0;
static size_t    bitmap_size  = 0;
static uint32_t  last_bit_index = 0;

/* Um único lock para todo o PMM. Inicializador estático: usável desde
   o primeiro instruction, antes de qualquer init. */
static klock_t pmm_lock = KLOCK_INIT;

/* diagnóstico barato, incrementado dentro do lock */
static uint64_t pmm_n_alloc = 0;
static uint64_t pmm_n_free  = 0;

/* ---------------------------------------------------------------------------
   popcount sem libgcc
   
   __builtin_popcount sem -mpopcnt gera chamada a __popcountsi2, que
   vive na libgcc — e nós linkamos com ld puro, sem libgcc.
   SWAR é aritmética pura: 5 operações, sem dependências.
--------------------------------------------------------------------------- */
static inline uint32_t popcount32(uint32_t x){
    x = x - ((x >> 1) & 0x55555555u);
    x = (x & 0x33333333u) + ((x >> 2) & 0x33333333u);
    x = (x + (x >> 4)) & 0x0F0F0F0Fu;
    return (x * 0x01010101u) >> 24;
}

/* ---------------------------------------------------------------------------
   INIT
--------------------------------------------------------------------------- */
void pmm_init(size_t mem_size, void* bitmap_addr){
    uint64_t f = klock_acquire_irqsave(&pmm_lock);
    K_TRY {
        bitmap       = (uint32_t*)bitmap_addr;
        total_blocks = mem_size / PAGE_SIZE;
        bitmap_size  = (total_blocks + 31) / 32;

        /* tudo ocupado; o E820 liberta as regiões usáveis */
        for (size_t i = 0; i < bitmap_size; i++)
            bitmap[i] = 0xFFFFFFFFu;

        /* cauda: bits além de total_blocks ficam ocupados para sempre.
           Assim o alloc nunca devolve uma página fora da RAM. */
        uint32_t sobra = (uint32_t)(total_blocks % 32);
        if (sobra && bitmap_size) {
            uint32_t validos = (1u << sobra) - 1u;
            bitmap[bitmap_size - 1] |= ~validos;
        }

        last_bit_index = 0;
        pmm_n_alloc = 0;
        pmm_n_free  = 0;
    }
    K_EXCEPT {
        vga_print_string("\n[PMM Fault] Excecao fatal na inicializacao do PMM!", 0, 39);
    }
    K_END_TRY
    klock_release_irqrestore(&pmm_lock, f);

    vga_print_string("\n[PMM] Gerenciador de memoria fisica inicializado.", 0, 39);
}

/* ---------------------------------------------------------------------------
   FREE
--------------------------------------------------------------------------- */
void pmm_free_block(void* addr){
    uint32_t block_id = (uint32_t)((uintptr_t)addr / PAGE_SIZE);
    if (block_id >= total_blocks) return;      /* total_blocks é imutável */

    uint32_t wi = block_id / 32;
    uint32_t bi = block_id % 32;

    uint64_t f = klock_acquire_irqsave(&pmm_lock);
    K_TRY {
        bitmap[wi] &= ~(1u << bi);
        /* reutiliza os buracos do início antes de avançar */
        if (wi < last_bit_index) last_bit_index = wi;
        pmm_n_free++;
    }
    K_EXCEPT {
        vga_print_string("\n[PMM Fault] Excecao em pmm_free_block!", 0, 39);
    }
    K_END_TRY
    klock_release_irqrestore(&pmm_lock, f);
}

/* ---------------------------------------------------------------------------
   MARK (reserva manual: kernel, LFB, DMA, IOAPIC)
--------------------------------------------------------------------------- */
void pmm_mark_block(void* addr){
    uint32_t block_id = (uint32_t)((uintptr_t)addr / PAGE_SIZE);
    if (block_id >= total_blocks) return;

    uint64_t f = klock_acquire_irqsave(&pmm_lock);
    K_TRY {
        bitmap[block_id / 32] |= (1u << (block_id % 32));
    }
    K_EXCEPT {
        vga_print_string("\n[PMM Fault] Excecao em pmm_mark_block!", 0, 39);
    }
    K_END_TRY
    klock_release_irqrestore(&pmm_lock, f);
}

/* ---------------------------------------------------------------------------
   ALLOC — Next-Fit circular
   
   O scan inteiro, o BSF e o set correm sob o mesmo lock. É isso que
   impede dois CPUs de receber a mesma página.
   
   volatile nos locais lidos depois do K_END_TRY: se o K_TRY for
   implementado com setjmp/longjmp, um local não-volatile modificado
   dentro do K_TRY tem valor indeterminado depois do salto.
--------------------------------------------------------------------------- */
void* pmm_alloc_block(void){
    void* volatile bloco = NULL;
    volatile int sem_bitmap = 0;
    volatile int oom        = 0;

    uint64_t f = klock_acquire_irqsave(&pmm_lock);
    K_TRY {
        if (!bitmap || bitmap_size == 0) {
            sem_bitmap = 1;
        } else {
            uint32_t index = last_bit_index;

            for (uint32_t i = 0; i < bitmap_size; i++) {
                uint32_t word = bitmap[index];

                if (word != 0xFFFFFFFFu) {
                    uint32_t livre;
                    /* BSF acha o primeiro bit 0 instantaneamente.
                       ~word != 0 porque word != 0xFFFFFFFF. */
                    __asm__ volatile("bsf %1, %0"
                                     : "=r"(livre)
                                     : "r"(~word));

                    uint32_t block_id = index * 32u + livre;

                    if (block_id < total_blocks) {
                        /* usa o word já lido: ninguém mais escreve aqui */
                        bitmap[index]  = word | (1u << livre);
                        last_bit_index = index;
                        bloco = (void*)((uintptr_t)block_id * PAGE_SIZE);
                        pmm_n_alloc++;
                        break;
                    }
                }

                /* wrap sem divisão: o módulo por bitmap_size custava
                   um div de 32 bits por iteração */
                index++;
                if (index >= bitmap_size) index = 0;
            }

            if (!bloco) oom = 1;
        }
    }
    K_EXCEPT {
        bloco = NULL;
        vga_print_string("\n[PMM Fault] Excecao em pmm_alloc_block!", 0, 39);
    }
    K_END_TRY
    klock_release_irqrestore(&pmm_lock, f);

    /* avisos fora do lock */
    if (sem_bitmap)
        vga_print_string("\n[PMM ERROR] Bitmap nao inicializado!", 0, 39);
    else if (oom)
        vga_print_string("\n[PMM ERROR] Out of Memory! Sem blocos livres.", 0, 39);

    return bloco;
}

/* ---------------------------------------------------------------------------
   CONSULTA
--------------------------------------------------------------------------- */
size_t pmm_get_total_blocks(void){
    return total_blocks;          /* imutável após init: sem lock */
}

size_t pmm_get_free_blocks(void){
    size_t livres = 0;
    uint64_t f = klock_acquire_irqsave(&pmm_lock);
    K_TRY {
        for (size_t i = 0; i < bitmap_size; i++) {
            uint32_t w = bitmap[i];
            if (w == 0xFFFFFFFFu) continue;
            livres += 32u - popcount32(w);
        }
    }
    K_EXCEPT { }
    K_END_TRY
    klock_release_irqrestore(&pmm_lock, f);
    return livres;
}
