/**
 * ============================================================================
 * VIRTUAL MEMORY MANAGER - VERSÃO 1.6
 * ============================================================================
 *
 * ---------------------------------------------------------------------------
 * [FIX 1.6] REGRESSAO CONTROLADA A v1.4 + API DE FLUSH PARA DMA
 * ---------------------------------------------------------------------------
 * A v1.5 tentou resolver o EHCI mexendo no VMM. PARTIU O SISTEMA:
 *
 *   os_debug2.txt: GP Fault no arranque, rbp=0x0620062006FF0653
 *                  (pilha corrompida com dados de texto VGA)
 *   os_debug_1.txt: PF em vmm_map_user, Explorer nao arranca
 *
 * Dois erros meus na v1.5:
 *
 *   1. vmm_kernel_begin() passou a fazer vmm_flush_tlb_all(), que
 *      recarrega CR3. Isso invalida o TLB incluindo a pilha do kernel
 *      onde esta o frame de interrupcao. Chamado de dentro do #PF
 *      (via vmm_map_page_4kb -> get_next_table), rebenta o iretq.
 *      A v1.4 tinha isto correcto e eu desfiz.
 *
 *   2. Removi o write_cr3(PML4_ADDR) do vmm_map_user alegando que
 *      "o identity map cobre 4 GB". Isso so e verdade NO CR3 DO KERNEL.
 *      As tabelas do processo destino estao em memoria fisica baixa e
 *      o CR3 do processo activo nao as mapeia (entradas 0-3 privadas).
 *      Sem a troca, o memset escreve no sitio errado.
 *
 * CONCLUSAO: o EHCI nunca precisou de mudancas no VMM. Os logs mostram
 * EHCI_XFER: cr3=0x1000 mapped=1 — o CR3 ja e o do kernel. O que falta
 * e SINCRONIZACAO DE CACHE, e isso resolve-se no driver.
 *
 * Esta versao:
 *   - restaura INTEGRALMENTE a logica da v1.4 (que funcionava)
 *   - acrescenta APENAS quatro funcoes publicas de flush/sync
 *   - NAO as chama internamente em lado nenhum
 *   - o EHCI chama vmm_sync_dma() nos pontos criticos
 *
 * ---------------------------------------------------------------------------
 * MANTIDO DA v1.4 (tudo o que estava certo)
 * ---------------------------------------------------------------------------
 * [A] TODA troca de CR3 acontece DENTRO do K_TRY.
 * [B] O handler de #PF NAO troca CR3 nem faz flush.
 * [C] get_next_table PURO: sem troca, sem return no meio do K_TRY.
 * [D] Profundidade de contexto: so o nivel externo troca e restaura.
 * [E] pmm_free_block no caminho de erro do handle_page_fault.
 * [F] g_vmm_ready durante o bringup.
 * [G] Saidas unicas em todos os K_TRY.
 *
 * ---------------------------------------------------------------------------
 * NAO MEXIDO
 * ---------------------------------------------------------------------------
 * Layout do identity map (4 GB em huge pages de 2 MB), framebuffer de
 * 32 MB com PCD lido de 0x508, limites de pilha do DSG, flags das paginas.
 * ============================================================================
 */

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include "vmm.h"
#include "pmm.h"
#include "util/string.h"
#include "drivers/proc.h"
#include "drivers/video.h"
#include "drivers/kernel_try.h"
#include "spinlock.h"
#include "../drivers/smp.h"
#include "../drivers/apic.h"

/* ============================================================================
   [1] ESTADO
============================================================================ */

static int g_vmm_ready = 0;

/* Profundidade de contexto de kernel.
   vmm_map_area -> vmm_map_page_4kb formam chamadas aninhadas.
   So o nivel mais externo troca o CR3 e o restaura. */
static int      g_ctx_depth = 0;
static uint64_t g_ctx_cr3_salvo = 0;

/* [SMP] Um lock serializa todo o mapeamento, incluindo a troca de CR3.
   g_ctx_depth/g_ctx_cr3_salvo eram globais partilhadas: dois CPUs a
   mapear ao mesmo tempo corrompiam o CR3 um do outro.
   
   RECURSIVO: vmm_map_area chama vmm_map_page_4kb em ciclo. O dono e'
   reconhecido pelo indice de CPU, e so o nivel mais externo liberta.
   ORDEM: heap -> vmm -> pmm. O VMM chama o PMM; nunca o contrario. */
static klock_t           vmm_lock  = KLOCK_INIT;
static volatile uint32_t vmm_owner = 0xFFFFFFFFu;
static uint64_t          g_ctx_flags = 0;

int vmm_is_ready(void) { return g_vmm_ready; }

/* ============================================================================
   [2] CR3 — primitivas
============================================================================ */

uint64_t read_cr3(void) {
    uint64_t cr3;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    return cr3;
}

void write_cr3(uint64_t cr3) {
    __asm__ volatile("mov %0, %%cr3" :: "r"(cr3) : "memory");
}

/* ============================================================================
   [3] API DE FLUSH E SINCRONIZACAO DMA
   
   ATENCAO: estas funcoes sao para uso EXTERNO (drivers DMA).
   NENHUMA delas e chamada internamente pelo VMM.
   
   NAO chamar de dentro de handlers de excepcao (#PF, #GP): invalidar
   o TLB ali pode deixar o iretq sem acesso ao frame de interrupcao.
   
   vmm_flush_tlb_all()  recarrega o CR3 actual. Invalida o TLB sem
                        mudar de espaco de enderecamento.
   vmm_flush_tlb_page() invlpg num endereco.
   vmm_sync_dma()       mfence + wbinvd + flush. Para drivers DMA,
                        antes de submeter descritores e depois de
                        o hardware completar.
   vmm_sync_dma_light() so mfence. Para caminhos quentes.
============================================================================ */

void vmm_flush_tlb_all(void) {
    uint64_t atual = read_cr3();
    __asm__ volatile("mov %0, %%cr3" :: "r"(atual) : "memory");
}

void vmm_flush_tlb_page(uint64_t virt_addr) {
    __asm__ volatile("invlpg (%0)" :: "r"(virt_addr) : "memory");
}

void vmm_sync_dma(void) {
    __asm__ volatile("mfence" ::: "memory");
    __asm__ volatile("wbinvd" ::: "memory");
    vmm_flush_tlb_all();
}

void vmm_sync_dma_light(void) {
    __asm__ volatile("mfence" ::: "memory");
}

/* ============================================================================
   [4] HELPERS DE CONTEXTO
   
   IDENTICOS A v1.4. Trocam para PML4_ADDR quando necessario.
   SEM flush de TLB aqui — isso foi o erro da v1.5.
   
   Quem os chama TEM de estar dentro de um K_TRY, porque a troca de
   CR3 pode gerar fault.
   
   Devolvem 1 se este nivel fez a troca efectiva, 0 caso contrario.
============================================================================ */

static inline int vmm_kernel_begin(void) {
    uint32_t me = (uint32_t)smp_cpu_index();

    /* ja somos donos: nivel aninhado, so conta profundidade */
    if (vmm_owner == me) { g_ctx_depth++; return 0; }

    g_ctx_flags     = klock_acquire_irqsave(&vmm_lock);
    vmm_owner       = me;
    g_ctx_depth     = 1;
    g_ctx_cr3_salvo = 0;

    if (!g_vmm_ready) return 0;

    uint64_t antes = read_cr3() & ~0xFFFULL;
    if (antes == (uint64_t)PML4_ADDR) return 0;

    g_ctx_cr3_salvo = antes;
    write_cr3((uint64_t)PML4_ADDR);
    return 1;
}

static inline void vmm_kernel_end(int fez_troca) {
    if (g_ctx_depth > 1) { g_ctx_depth--; return; }

    if (fez_troca && g_ctx_cr3_salvo != 0) write_cr3(g_ctx_cr3_salvo);
    g_ctx_cr3_salvo = 0;
    g_ctx_depth     = 0;
    vmm_owner       = 0xFFFFFFFFu;
    klock_release_irqrestore(&vmm_lock, g_ctx_flags);
}

/* ============================================================================
   [5] NAVEGACAO DE TABELAS
   
   PURO: nao troca CR3, nao faz flush, nao faz return no meio do K_TRY.
   Quem chama ja garantiu o contexto correcto via vmm_kernel_begin.
============================================================================ */

uint64_t* get_next_table(uint64_t* table, uint64_t index) {
    uint64_t* result = 0;

    K_TRY {
        if (table[index] & PAGE_PRESENT) {
            if (table[index] & PAGE_HUGE) {
                result = 0;
            } else {
                table[index] |= PAGE_USER | PAGE_WRITE;
                result = (uint64_t*)(table[index] & 0x000FFFFFFFFFF000ULL);
            }
        } else {
            void* new_table_phys = pmm_alloc_block();
            if (!new_table_phys) {
                vga_print_string("\n[VMM ERROR] PMM sem pagina para nova tabela!", 0, 39);
                result = 0;
            } else {
                uint64_t* new_table_ptr = (uint64_t*)new_table_phys;
                memset(new_table_ptr, 0, 4096);
                table[index] = ((uint64_t)new_table_phys)
                             | PAGE_PRESENT | PAGE_WRITE | PAGE_USER;
                result = new_table_ptr;
            }
        }
    }
    K_EXCEPT {
        char n[24];
        vga_print_string("\n[VMM Fault] get_next_table table=", 0, 39);
        hex_to_string((uint64_t)table, n); vga_print_string(n, 0, 39);
        vga_print_string(" idx=", 0, 39);
        int_to_string(index, n); vga_print_string(n, 0, 39);
        vga_print_string(" cr3=", 0, 39);
        hex_to_string(read_cr3() & ~0xFFFULL, n); vga_print_string(n, 0, 39);
        vga_print_string("\n", 0, 39);
        result = 0;
    }
    K_END_TRY

    return result;
}

/* ============================================================================
   [6] MAPEAMENTO DE 2 MB
============================================================================ */

void vmm_map_page_2mb_ext(uint64_t virt_addr, uint64_t phys_addr, uint64_t flags) {
    int fez_troca = 0;

    K_TRY {
        fez_troca = vmm_kernel_begin();

        uint64_t pml4_idx = (virt_addr >> 39) & 0x1FF;
        uint64_t pdpt_idx = (virt_addr >> 30) & 0x1FF;
        uint64_t pd_idx   = (virt_addr >> 21) & 0x1FF;

        uint64_t* pml4 = (uint64_t*)PML4_ADDR;

        uint64_t* pdpt = get_next_table(pml4, pml4_idx);
        if (pdpt) {
            uint64_t* pd = get_next_table(pdpt, pdpt_idx);
            if (pd) {
                pd[pd_idx] = (phys_addr & ~0x1FFFFFULL) | flags | PAGE_HUGE;
                __asm__ volatile("invlpg (%0)" :: "r"(virt_addr) : "memory");
            }
        }
    }
    K_EXCEPT {
        vga_print_string("\n[VMM Fault] vmm_map_page_2mb_ext!", 0, 39);
    }
    K_END_TRY

    vmm_kernel_end(fez_troca);
}

/* ============================================================================
   [7] MAPEAMENTO DE 4 KB
============================================================================ */

void vmm_map_page_4kb(uint64_t virt_addr, uint64_t phys_addr, uint64_t flags) {
    virt_addr &= ~0xFFFULL;
    phys_addr &= ~0xFFFULL;

    int fez_troca = 0;

    K_TRY {
        fez_troca = vmm_kernel_begin();

        uint64_t pml4_idx = (virt_addr >> 39) & 0x1FF;
        uint64_t pdpt_idx = (virt_addr >> 30) & 0x1FF;
        uint64_t pd_idx   = (virt_addr >> 21) & 0x1FF;
        uint64_t pt_idx   = (virt_addr >> 12) & 0x1FF;

        uint64_t* pml4 = (uint64_t*)PML4_ADDR;

        uint64_t* pdpt = get_next_table(pml4, pml4_idx);
        if (pdpt) {
            uint64_t* pd = get_next_table(pdpt, pdpt_idx);
            if (pd) {
                uint64_t* pt = get_next_table(pd, pd_idx);
                if (pt) {
                    pt[pt_idx] = phys_addr | flags;
                    __asm__ volatile("invlpg (%0)" :: "r"(virt_addr) : "memory");
                }
            }
        }
    }
    K_EXCEPT {
        vga_print_string("\n[VMM Fault] vmm_map_page_4kb!", 0, 39);
    }
    K_END_TRY

    vmm_kernel_end(fez_troca);
}

/* ============================================================================
   [8] MAPEAMENTO DE AREA CONTIGUA
============================================================================ */

void vmm_map_area(uint64_t virt_addr, uint64_t phys_addr, size_t size, uint64_t flags) {
    size_t aligned_size = (size + 0xFFF) & ~0xFFFULL;
    int fez_troca = 0;

    K_TRY {
        fez_troca = vmm_kernel_begin();

        for (size_t i = 0; i < aligned_size; i += 4096) {
            vmm_map_page_4kb(virt_addr + i, phys_addr + i, flags);
        }
    }
    K_EXCEPT {
        vga_print_string("\n[VMM Fault] vmm_map_area!", 0, 39);
    }
    K_END_TRY

    vmm_kernel_end(fez_troca);
}

/* ============================================================================
   [9] INICIALIZACAO DO IDENTITY MAP
============================================================================ */

void vmm_init_identity(void) {
    g_vmm_ready     = 0;
    g_ctx_depth     = 0;
    g_ctx_cr3_salvo = 0;

    K_TRY {
        uint64_t* pml4 = (uint64_t*)PML4_ADDR;
        for (int i = 0; i < 512; i++) pml4[i] = 0;

        for (uint64_t addr = 0; addr < 0x100000000ULL; addr += 0x200000) {
            vmm_map_page_2mb_ext(addr, addr, PAGE_PRESENT | PAGE_WRITE | PAGE_USER);
        }

        uint32_t fb_address = *((uint32_t*)0x508);
        uint64_t fb_aligned = (uint64_t)fb_address & ~0x1FFFFFULL;

        for (uint64_t i = 0; i < 0x2000000; i += 0x200000) {
            uint64_t v_addr = fb_aligned + i;
            vmm_map_page_2mb_ext(v_addr, v_addr,
                                 PAGE_PRESENT | PAGE_WRITE | PAGE_PCD | PAGE_USER);
        }

        __asm__ volatile("mov %0, %%cr3" :: "r"((uint64_t)PML4_ADDR) : "memory");

        g_vmm_ready = 1;

        vga_print_string("\n[VMM] Paginacao Identity e Framebuffer inicializados.", 0, 39);
    }
    K_EXCEPT {
        vga_print_string("\n[VMM CRITICAL] vmm_init_identity!", 0, 39);
        g_vmm_ready = 1;
    }
    K_END_TRY
}

/* ============================================================================
   [10] CONSULTA NO CR3 ACTIVO
============================================================================ */

int vmm_is_mapped(uint64_t virt_addr) {
    int status = 0;

    K_TRY {
        uint64_t* pml4 = (uint64_t*)(read_cr3() & ~0xFFFULL);

        uint64_t pml4_idx = (virt_addr >> 39) & 0x1FF;
        uint64_t pdpt_idx = (virt_addr >> 30) & 0x1FF;
        uint64_t pd_idx   = (virt_addr >> 21) & 0x1FF;
        uint64_t pt_idx   = (virt_addr >> 12) & 0x1FF;

        if (pml4[pml4_idx] & PAGE_PRESENT) {
            uint64_t* pdpt = (uint64_t*)(pml4[pml4_idx] & ~0xFFFULL);
            if (pdpt[pdpt_idx] & PAGE_PRESENT) {
                uint64_t* pd = (uint64_t*)(pdpt[pdpt_idx] & ~0xFFFULL);
                if (pd[pd_idx] & PAGE_PRESENT) {
                    if (pd[pd_idx] & PAGE_HUGE) {
                        status = 1;
                    } else {
                        uint64_t* pt = (uint64_t*)(pd[pd_idx] & ~0xFFFULL);
                        if (pt[pt_idx] & PAGE_PRESENT) status = 1;
                    }
                }
            }
        }
    }
    K_EXCEPT {
        status = 0;
    }
    K_END_TRY

    return status;
}

/* ============================================================================
   [11] CONSULTA NUM PML4 ARBITRARIO
   
   [FIX 1.4-A] NAO troca CR3 nem faz flush. Chamada de dentro do #PF.
   O chamador garante que o PML4 e visivel.
============================================================================ */

int vmm_is_mapped_pml4(uint64_t* pml4, uint64_t virt_addr) {
    int status = 0;

    K_TRY {
        uint64_t pml4_idx = (virt_addr >> 39) & 0x1FF;
        uint64_t pdpt_idx = (virt_addr >> 30) & 0x1FF;
        uint64_t pd_idx   = (virt_addr >> 21) & 0x1FF;
        uint64_t pt_idx   = (virt_addr >> 12) & 0x1FF;

        if (pml4[pml4_idx] & PAGE_PRESENT) {
            uint64_t* pdpt = (uint64_t*)(pml4[pml4_idx] & ~0xFFFULL);
            if (pdpt[pdpt_idx] & PAGE_PRESENT) {
                uint64_t* pd = (uint64_t*)(pdpt[pdpt_idx] & ~0xFFFULL);
                if (pd[pd_idx] & PAGE_PRESENT) {
                    if (pd[pd_idx] & PAGE_HUGE) {
                        status = 1;
                    } else {
                        uint64_t* pt = (uint64_t*)(pd[pd_idx] & ~0xFFFULL);
                        if (pt[pt_idx] & PAGE_PRESENT) status = 1;
                    }
                }
            }
        }
    }
    K_EXCEPT {
        status = 0;
    }
    K_END_TRY

    return status;
}

/* ============================================================================
   [12] MAPEAMENTO EM PML4 ESPECIFICO
============================================================================ */

void vmm_map_page_to_pml4(uint64_t* pml4, uint64_t virt_addr,
                          uint64_t phys_addr, uint64_t flags) {
    virt_addr &= ~0xFFFULL;
    phys_addr &= ~0xFFFULL;

    int fez_troca = 0;

    K_TRY {
        fez_troca = vmm_kernel_begin();

        uint64_t pml4_idx = (virt_addr >> 39) & 0x1FF;
        uint64_t pdpt_idx = (virt_addr >> 30) & 0x1FF;
        uint64_t pd_idx   = (virt_addr >> 21) & 0x1FF;
        uint64_t pt_idx   = (virt_addr >> 12) & 0x1FF;

        uint64_t* pdpt = get_next_table(pml4, pml4_idx);
        if (pdpt) {
            uint64_t* pd = get_next_table(pdpt, pdpt_idx);
            if (pd) {
                uint64_t* pt = get_next_table(pd, pd_idx);
                if (pt) {
                    pt[pt_idx] = phys_addr | flags;
                    if ((uint64_t)pml4 == (read_cr3() & ~0xFFFULL)) {
                        __asm__ volatile("invlpg (%0)" :: "r"(virt_addr) : "memory");
                    }
                }
            }
        }
    }
    K_EXCEPT {
        vga_print_string("\n[VMM Fault] vmm_map_page_to_pml4!", 0, 39);
    }
    K_END_TRY

    vmm_kernel_end(fez_troca);
}

/* ============================================================================
   [13] MAPEAMENTO USER
   
   [RESTAURADO DA v1.4] A troca para PML4_ADDR e NECESSARIA: as tabelas
   do processo destino estao em memoria fisica baixa e o CR3 do processo
   activo nao as mapeia (entradas 0-3 sao privadas).
   
   A troca esta DENTRO do K_TRY. Saida unica.
============================================================================ */

bool vmm_map_user(uint64_t cr3, uint64_t virt, uint64_t phys) {
    bool result = false;
    int trocou = 0;

    K_TRY {
        trocou = vmm_kernel_begin();

        uint64_t pml4_idx = (virt >> 39) & 0x1FF;
        uint64_t pdpt_idx = (virt >> 30) & 0x1FF;
        uint64_t pd_idx   = (virt >> 21) & 0x1FF;
        uint64_t pt_idx   = (virt >> 12) & 0x1FF;

        uint64_t* pml4 = (uint64_t*)(cr3 & ~0xFFFULL);
        int ok = 1;

        /* --- Nivel 1: PML4 -> PDPT --- */
        if (!(pml4[pml4_idx] & PAGE_PRESENT)) {
            void* new_tab = pmm_alloc_block();
            if (!new_tab) {
                vga_print_string("\n[VMM ERROR] sem PDPT em vmm_map_user!", 0, 39);
                ok = 0;
            } else {
                memset(new_tab, 0, 4096);
                pml4[pml4_idx] = (uint64_t)new_tab
                               | PAGE_PRESENT | PAGE_WRITE | PAGE_USER;
            }
        }

        if (ok) {
            uint64_t* pdpt = (uint64_t*)(pml4[pml4_idx] & ~0xFFFULL);

            /* --- Nivel 2: PDPT -> PD --- */
            if (!(pdpt[pdpt_idx] & PAGE_PRESENT)) {
                void* new_tab = pmm_alloc_block();
                if (!new_tab) {
                    vga_print_string("\n[VMM ERROR] sem PD em vmm_map_user!", 0, 39);
                    ok = 0;
                } else {
                    memset(new_tab, 0, 4096);
                    pdpt[pdpt_idx] = (uint64_t)new_tab
                                   | PAGE_PRESENT | PAGE_WRITE | PAGE_USER;
                }
            }

            if (ok) {
                uint64_t* pd = (uint64_t*)(pdpt[pdpt_idx] & ~0xFFFULL);

                /* --- Nivel 3: PD -> PT --- */
                if (!(pd[pd_idx] & PAGE_PRESENT)) {
                    void* new_tab = pmm_alloc_block();
                    if (!new_tab) {
                        vga_print_string("\n[VMM ERROR] sem PT em vmm_map_user!", 0, 39);
                        ok = 0;
                    } else {
                        memset(new_tab, 0, 4096);
                        pd[pd_idx] = (uint64_t)new_tab
                                   | PAGE_PRESENT | PAGE_WRITE | PAGE_USER;
                    }
                }

                if (ok) {
                    uint64_t* pt = (uint64_t*)(pd[pd_idx] & ~0xFFFULL);
                    pt[pt_idx] = (phys & ~0xFFFULL)
                               | PAGE_PRESENT | PAGE_WRITE | PAGE_USER;
                    result = true;
                }
            }
        }
    }
    K_EXCEPT {
        vga_print_string("\n[VMM Fault] vmm_map_user!", 0, 39);
        result = false;
    }
    K_END_TRY

    vmm_kernel_end(trocou);

    if (result) {
        __asm__ volatile("invlpg (%0)" :: "r"(virt) : "memory");
    }

    return result;
}

/* ============================================================================
   [14] PAGE FAULT DE RING 3 — EXPANSAO DINAMICA DA PILHA (DSG)
   
   [FIX 1.4-A] SEM troca de CR3, SEM flush de TLB aqui.
   Estamos dentro do handler de #PF: o frame de interrupcao esta na
   pilha do kernel do contexto actual. Mexer no TLB rebenta o iretq.
   
   O identity map cobre os primeiros 4 GB, portanto o frame devolvido
   pelo PMM ja e acessivel — memset directo.
   
   [FIX 1.4-C] Se o mapeamento falhar, devolve o frame ao PMM.
============================================================================ */

int handle_page_fault(uint64_t user_cr3, uint64_t fault_address) {
    int result = 0;

    K_TRY {
        process_t* current = get_current_process();
        if (current) {
            if (fault_address >= USER_STACK_BOTTOM_LIMIT &&
                fault_address <  USER_STACK_TOP) {

                uint64_t page_to_alloc = fault_address & ~0xFFFULL;
                uint64_t* process_pml4 = (uint64_t*)(user_cr3 & ~0xFFFULL);

                if (!vmm_is_mapped_pml4(process_pml4, page_to_alloc)) {
                    void* phys_frame = pmm_alloc_block();
                    if (phys_frame) {
                        memset(phys_frame, 0, 4096);

                        if (vmm_map_user(user_cr3, page_to_alloc,
                                         (uint64_t)phys_frame)) {
                            result = 1;
                        } else {
                            pmm_free_block(phys_frame);
                        }
                    }
                }
            }
        }
    }
    K_EXCEPT {
        vga_print_string("\n[VMM Fault] handle_page_fault!", 0, 39);
        result = 0;
    }
    K_END_TRY

    return result;
}

/* ============================================================================
   [15] TLB SHOOTDOWN
   
   INERTE por omissao. Enquanto os APs estao em cli;hlt nao recebem IPIs:
   um fixed-IPI ficaria pendente no IRR para sempre e o emissor esperaria
   ate ao timeout. So ligar quando os APs correrem com IF=1 e a IDT tiver
   o handler do vector 0xF2.
   
   Protocolo: o emissor publica (va, npages, seq), envia IPI a cada CPU
   online, e espera que cada uma escreva ack[cpu] = seq.
============================================================================ */
#define VMM_SD_VEC   0xF2
#define VMM_SD_MAXP  512

static volatile int      g_sd_on  = 0;
static volatile uint64_t g_sd_va  = 0;
static volatile uint32_t g_sd_n   = 0;
static volatile uint32_t g_sd_seq = 0;
static volatile uint32_t g_sd_ack[SMP_MAX_CPUS];
static volatile uint64_t g_sd_hits = 0;
uint64_t vmm_shootdown_hits(void){ return g_sd_hits; }

void vmm_shootdown_enable(int on) {
    for (int i = 0; i < SMP_MAX_CPUS; i++) g_sd_ack[i] = 0;
    g_sd_seq = 0;
    klock_mb();
    g_sd_on = on ? 1 : 0;
}

static volatile uint32_t g_sd_busy = 0;   /* um emissor de cada vez */

/* atende um pedido pendente; chamar com IF=0 */
static void vmm_sd_service(int me) {
    if (me < 0 || me >= SMP_MAX_CPUS) return;
    uint32_t seq = __atomic_load_n(&g_sd_seq, __ATOMIC_ACQUIRE);
    if (g_sd_ack[me] == seq) return;
    uint64_t va = g_sd_va;
    uint32_t n  = g_sd_n;
    for (uint32_t i = 0; i < n; i++)
        __asm__ volatile("invlpg (%0)" :: "r"(va + i*4096ULL) : "memory");
    __atomic_store_n(&g_sd_ack[me], seq, __ATOMIC_RELEASE);
}

/* Corre no CPU alvo, chamado pelo stub da IDT (vector 0xF2). */
void vmm_tlb_shootdown_handler(void) {
    g_sd_hits++;
    vmm_sd_service(smp_cpu_index());
    lapic_eoi();
}

void vmm_tlb_shootdown(uint64_t virt_addr, uint32_t npages) {
    if (npages == 0) npages = 1;
    if (npages > VMM_SD_MAXP) npages = VMM_SD_MAXP;

    /* local, sempre */
    for (uint32_t i = 0; i < npages; i++)
        __asm__ volatile("invlpg (%0)" :: "r"(virt_addr + i*4096) : "memory");

    if (!g_sd_on) return;

    uint64_t f = klock_irq_save();
    int me = smp_cpu_index();

    while (__atomic_exchange_n(&g_sd_busy, 1u, __ATOMIC_ACQUIRE)) {
        vmm_sd_service(me);          /* responde enquanto espera a vez */
        klock_relax();
    }

    g_sd_va = virt_addr;
    g_sd_n  = npages;
    klock_mb();
    uint32_t seq = ++g_sd_seq;
    klock_mb();

    int n = smp_cpu_count();
    if (n > SMP_MAX_CPUS) n = SMP_MAX_CPUS;

    for (int i = 0; i < n; i++) {
        if (i == me) continue;
        smp_percpu_t* pc = smp_percpu(i);
        if (!pc || !pc->started) continue;

        lapic_send_fixed((uint8_t)pc->apic_id, VMM_SD_VEC);
        for (int t = 0; t < 200000 && g_sd_ack[i] != seq; t++) klock_relax();
    }

    __atomic_store_n(&g_sd_busy, 0u, __ATOMIC_RELEASE);
    klock_irq_restore(f);
}
