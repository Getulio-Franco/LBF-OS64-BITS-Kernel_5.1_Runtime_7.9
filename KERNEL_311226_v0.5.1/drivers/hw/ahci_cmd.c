/**
 * ============================================================================
 * AHCI_CMD.C - COMANDOS SATA DE LEITURA E ESCRITA
 * LBF-OS64  |  v2.4
 * ============================================================================
 *
 * ---------------------------------------------------------------------------
 * [FIX v2.4] UNICA MUDANCA: OS SPINS CEDEM CPU
 * ---------------------------------------------------------------------------
 * Havia quatro loops de espera que giravam milhoes de 'pause' sem nunca
 * chamar force_reschedule(). Como o tick nao preempta dentro deles, cada
 * comando monopolizava o CPU ate terminar — o Explorer, o rato e todos
 * os outros processos ficavam congelados durante o I/O.
 *
 * Agora cada um desses loops cede CPU a cada YIELD_CADA voltas.
 *
 *   ahci_espera_slot_livre      500 000 pauses  -> com yield
 *   recuperar_porta (CR)        500 000 pauses  -> com yield
 *   recuperar_porta (assenta)     2 000 pauses  -> curto, mantido
 *   loop principal do comando 5 000 000 pauses  -> com yield
 *
 * YIELD_CADA = 4096. Valor escolhido para dar fluidez ao sistema sem
 * penalizar a vazao: a cada ~4096 pauses (dezenas de microssegundos)
 * cedemos uma vez. Uma versao anterior usava 64 e ficou 3x mais lenta
 * por excesso de context switches.
 *
 * TUDO O RESTO ESTA IDENTICO A v2.3:
 *   mesmas constantes de timeout (contadas em iteracoes)
 *   mesma estrutura de K_TRY / flags / abortar
 *   mesma logica de recovery e verificacao de CLB/CTBA
 *   mesmos contadores e mensagens
 *   mesma API publica
 *
 * ---------------------------------------------------------------------------
 * CORRECCOES v2.3 (mantidas)
 * ---------------------------------------------------------------------------
 * [FIX A] Enderecos esperados vem de ahci_mem_clb_phys()/ahci_mem_ct_phys().
 * [FIX B] Diagnostico com VALORES no CTBA/CLB divergente.
 * [FIX C] ahci_recuperar_porta() repoe TODOS os campos do header.
 *
 * ---------------------------------------------------------------------------
 * LICOES MANTIDAS (nao voltar a cometer)
 * ---------------------------------------------------------------------------
 * 1. CR e FR sao indicadores de ENGINE LIGADO, nao de comando em voo.
 *    Quem indica comando e PxCI. Exigir CR=0 bloqueava TODO o I/O.
 *
 * 2. NUNCA roubar a trava. Se o dono nao liberou, a operacao FALHA LIMPO.
 *
 * 3. NAO recuperar a porta com comando alheio em voo.
 *
 * 4. PxCI e write-1-to-set. Escrever 0 nao limpa nada.
 *
 * 5. Sem return dentro do K_TRY: saida por flags.
 *
 * 6. A espera CEDE CPU (force_reschedule), nunca gira com cli.
 * ============================================================================
 */

#include "ahci_cmd.h"
#include "ahci_mem.h"
#include "../../util/string.h"
#include "../../drivers/video.h"
#include "../../drivers/kernel_try.h"
#include "../../drivers/proc.h"
#include "../../drivers/io.h"

/* ============================================================================
   [1] ESTRUTURAS DE HARDWARE
============================================================================ */

typedef struct {
    uint32_t dba;       /* endereco fisico do buffer, low */
    uint32_t dbau;      /* high */
    uint32_t rsv0;
    uint32_t dbc:22;    /* byte count MENOS UM, max 4 MB */
    uint32_t rsv1:9;
    uint32_t i:1;       /* interrupt on completion */
} __attribute__((packed)) ahci_prdt_entry_t;

typedef struct {
    uint8_t  cfis[64];
    uint8_t  acmd[16];
    uint8_t  rsv[48];
    ahci_prdt_entry_t prdt_entry[1];
} __attribute__((packed)) ahci_cmd_table_t;

typedef struct {
    uint32_t cfl:5; uint32_t a:1; uint32_t w:1; uint32_t p:1;
    uint32_t r:1;   uint32_t b:1; uint32_t c:1; uint32_t rsv0:1;
    uint32_t pmp:4; uint32_t prdtl:16;
    uint32_t prdbc;
    uint32_t ctba;
    uint32_t ctbau;
    uint32_t rsv1[4];
} __attribute__((packed)) ahci_cmd_header_t;

typedef struct {
    uint8_t  fis_type;   /* 0x27 = RegH2D */
    uint8_t  pmport:4;
    uint8_t  rsv0:3;
    uint8_t  c:1;
    uint8_t  command;
    uint8_t  featuresl;
    uint8_t  lba0;
    uint8_t  lba1;
    uint8_t  lba2;
    uint8_t  device;
    uint8_t  lba3;
    uint8_t  lba4;
    uint8_t  lba5;
    uint8_t  featuresh;
    uint8_t  countl;
    uint8_t  counth;
    uint8_t  rsv1;
    uint8_t  control;
    uint8_t  rsv2[4];
} __attribute__((packed)) fis_reg_h2d_t;

/* ============================================================================
   [2] CONSTANTES
   
   Identicas a v2.3. Acrescentada apenas YIELD_CADA.
============================================================================ */

#define AHCI_SLOT           0

#define PxCMD_ST    (1U << 0)
#define PxCMD_FRE   (1U << 4)
#define PxCMD_FR    (1U << 14)
#define PxCMD_CR    (1U << 15)

#define PxIS_TFES   (1U << 30)
#define PxTFD_ERR   (1U << 0)

#define ATA_READ_DMA        0xC8
#define ATA_READ_DMA_EXT    0x25
#define ATA_WRITE_DMA       0xCA
#define ATA_WRITE_DMA_EXT   0x35

#define PRDT_MAX_BYTES      (4ULL * 1024ULL * 1024ULL)
#define TIMEOUT_COMANDO     5000000UL
#define TIMEOUT_SLOT        500000UL
#define TIMEOUT_ENGINE      500000UL
#define LOCK_MAX_TENTATIVAS 400000UL

/* [FIX v2.4] De quantas em quantas voltas do spin cedemos CPU.
   
   4096 da fluidez ao sistema sem penalizar a vazao do disco.
   Valores pequenos (64) causam excesso de context switches e
   tornam a leitura varias vezes mais lenta. */
#define YIELD_CADA          4096UL

/* ============================================================================
   [3] CONTADORES DE DIAGNOSTICO
============================================================================ */

static volatile uint64_t g_stat_comandos    = 0;
static volatile uint64_t g_stat_timeouts    = 0;
static volatile uint64_t g_stat_lock_falhas = 0;
static volatile uint64_t g_stat_recovery    = 0;
static volatile uint64_t g_stat_erros_dev   = 0;
static volatile uint64_t g_stat_ctba_div    = 0;
static volatile uint64_t g_stat_clb_div     = 0;

/* ============================================================================
   [4] TRAVA GLOBAL DO SLOT
   
   Protege a Command Table compartilhada.
   Timeout RETORNA FALHA, nunca rouba. Release verifica ownership.
   A espera CEDE CPU para o dono poder progredir.
   
   Inalterada em relacao a v2.3 — ja cedia CPU correctamente.
============================================================================ */

static volatile int      g_ahci_lock  = 0;
static volatile uint64_t g_ahci_owner = 0;

static int ahci_lock_acquire(void) {
    uint64_t meu_pid = get_current_pid();
    uint32_t tentativas = 0;

    while (1) {
        uint64_t flags = cli_save();

        if (g_ahci_lock == 0) {
            g_ahci_lock  = 1;
            g_ahci_owner = meu_pid;
            sti_restore(flags);
            return 1;
        }

        sti_restore(flags);
        force_reschedule();

        if (++tentativas > LOCK_MAX_TENTATIVAS) {
            g_stat_lock_falhas++;
            vga_print_string("\n[AHCI] timeout na trava: comando recusado.", 0, 39);
            return 0;
        }
    }
}

static void ahci_lock_release(void) {
    uint64_t flags = cli_save();
    if (g_ahci_lock && g_ahci_owner == get_current_pid()) {
        g_ahci_owner = 0;
        g_ahci_lock  = 0;
    }
    sti_restore(flags);
}

/* ============================================================================
   [5] DIAGNOSTICO DE DIVERGENCIA  —  [FIX B]
   
   Imprime os valores reais. Sem isto o aviso era inutil para localizar
   quem escreveu no sitio errado.
============================================================================ */

static void ahci_reporta_divergencia(const char* qual,
                                     uint64_t lido,
                                     uint64_t esperado,
                                     uint32_t ci) {
    char n[24];
    terminal_print("\n[AHCI] ");
    terminal_print(qual);
    terminal_print(" divergente: leu=");
    hex_to_string(lido, n);      terminal_print(n);
    terminal_print(" esperado=");
    hex_to_string(esperado, n);  terminal_print(n);
    terminal_print(" ci=");
    hex_to_string((uint64_t)ci, n); terminal_print(n);
    terminal_print("\n");
}

/* ============================================================================
   [6] CONTROLE DO ENGINE
============================================================================ */

/* Espera o SLOT ficar livre. Verifica APENAS PxCI.
   
   [FIX v2.4] Cede CPU a cada YIELD_CADA voltas. Antes girava 500 mil
   pauses seguidos, monopolizando o processador. */
static int ahci_espera_slot_livre(volatile ahci_port_reg_t* port) {
    uint32_t t = TIMEOUT_SLOT;
    uint32_t desde_yield = 0;

    while (t--) {
        if (!(port->ci & (1U << AHCI_SLOT))) return 1;
        __asm__ volatile("pause");

        if (++desde_yield >= YIELD_CADA) {
            desde_yield = 0;
            force_reschedule();
        }
    }
    return 0;
}

/* Para o engine, restaura ponteiros e header, limpa erros, religa.
   
   [FIX C] Repoe TODOS os campos do header, nao apenas ctba/prdtl/cfl.
   [FIX v2.4] A espera do CR tambem cede CPU. */
static void ahci_recuperar_porta(volatile ahci_port_reg_t* port,
                                 uint64_t expected_clb,
                                 uint64_t expected_ct) {
    g_stat_recovery++;

    /* 1. para o engine de comandos */
    uint32_t cmd_salvo = port->cmd;
    port->cmd = cmd_salvo & ~PxCMD_ST;
    __asm__ volatile("mfence" ::: "memory");

    /* 2. espera CR cair (com ST=0 ele realmente zera)
          [FIX v2.4] com cedencia de CPU */
    {
        uint32_t t = TIMEOUT_ENGINE;
        uint32_t desde_yield = 0;
        while (t--) {
            if (!(port->cmd & PxCMD_CR)) break;
            __asm__ volatile("pause");

            if (++desde_yield >= YIELD_CADA) {
                desde_yield = 0;
                force_reschedule();
            }
        }
    }

    /* 3. restaura o Command List Base */
    port->clb  = (uint32_t)(expected_clb & 0xFFFFFFFF);
    port->clbu = (uint32_t)(expected_clb >> 32);

    /* 4. repoe o header COMPLETO  [FIX C] */
    ahci_cmd_header_t* hdr =
        &((ahci_cmd_header_t*)(uintptr_t)expected_clb)[AHCI_SLOT];

    hdr->cfl   = 5;
    hdr->a     = 0;
    hdr->w     = 0;
    hdr->p     = 0;
    hdr->r     = 0;
    hdr->b     = 0;
    hdr->c     = 0;
    hdr->rsv0  = 0;
    hdr->pmp   = 0;
    hdr->prdtl = 1;
    hdr->prdbc = 0;
    hdr->ctba  = (uint32_t)(expected_ct & 0xFFFFFFFF);
    hdr->ctbau = (uint32_t)(expected_ct >> 32);
    hdr->rsv1[0] = 0;
    hdr->rsv1[1] = 0;
    hdr->rsv1[2] = 0;
    hdr->rsv1[3] = 0;

    /* 5. limpa status e erros. PxCI e write-1-to-set: nao tocar. */
    port->is   = 0xFFFFFFFF;
    port->serr = 0xFFFFFFFF;
    __asm__ volatile("mfence" ::: "memory");

    /* 6. religa FRE e ST */
    port->cmd = cmd_salvo | PxCMD_FRE | PxCMD_ST;
    __asm__ volatile("mfence" ::: "memory");

    /* 7. assentamento curto. CR vai subir de novo porque ligamos ST.
          2000 pauses sao dezenas de microssegundos — nao precisa de yield. */
    for (int k = 0; k < 2000; k++) __asm__ volatile("pause");
}

/* ============================================================================
   [7] NUCLEO COMUM DE COMANDO
   
   Leitura e escrita diferem so no bit W e no opcode ATA.
============================================================================ */

static bool ahci_comando(volatile ahci_port_reg_t* port, int port_no,
                         uint64_t lba, uint32_t count, uint64_t buffer_phys,
                         int eh_escrita) {
    /* --- validacao fora do K_TRY --- */
    if (!port || port_no != 0) return false;
    if (count == 0) return false;
    if (buffer_phys == 0) return false;

    uint64_t total_bytes = (uint64_t)count * 512ULL;
    if (total_bytes > PRDT_MAX_BYTES) {
        vga_print_string("\n[AHCI] requisicao excede 4 MB por PRDT.", 0, 39);
        return false;
    }

    /* [FIX A] enderecos vem do modulo de memoria, formula unica */
    const uint64_t expected_clb = ahci_mem_clb_phys(port_no);
    const uint64_t expected_ct  = ahci_mem_ct_phys(port_no, AHCI_SLOT);

    if (!ahci_lock_acquire()) return false;

    g_stat_comandos++;

    bool success = false;
    int  abortar = 0;

    K_TRY {
        /* --- 7.1 Command List Base --- */
        uint64_t clb_phys = ((uint64_t)port->clbu << 32) | port->clb;
        if (clb_phys != expected_clb) {
            g_stat_clb_div++;
            ahci_reporta_divergencia("CLB", clb_phys, expected_clb, port->ci);

            if (port->ci & (1U << AHCI_SLOT)) {
                vga_print_string("[AHCI] slot activo: abortando sem reset.\n", 0, 39);
                abortar = 1;
            } else {
                ahci_recuperar_porta(port, expected_clb, expected_ct);
                clb_phys = expected_clb;
            }
        }

        if (!abortar) {
            ahci_cmd_header_t* cmd_header =
                &((ahci_cmd_header_t*)(uintptr_t)clb_phys)[AHCI_SLOT];

            /* --- 7.2 slot livre? So PxCI, nunca CR --- */
            if (!ahci_espera_slot_livre(port)) {
                vga_print_string("\n[AHCI] slot ocupado apos espera.", 0, 39);
                ahci_recuperar_porta(port, expected_clb, expected_ct);

                if (!ahci_espera_slot_livre(port)) {
                    vga_print_string("\n[AHCI] slot nao liberou: abortando.", 0, 39);
                    abortar = 1;
                }
            }

            if (!abortar) {
                /* --- 7.3 Command Table Base --- */
                uint64_t ct_phys = ((uint64_t)cmd_header->ctbau << 32)
                                 | cmd_header->ctba;

                if (ct_phys != expected_ct) {
                    g_stat_ctba_div++;
                    ahci_reporta_divergencia("CTBA", ct_phys, expected_ct, port->ci);

                    if (port->ci & (1U << AHCI_SLOT)) {
                        vga_print_string("[AHCI] slot activo: abortando sem reset.\n", 0, 39);
                        abortar = 1;
                    } else {
                        ahci_recuperar_porta(port, expected_clb, expected_ct);
                        ct_phys = expected_ct;
                    }
                }

                if (!abortar) {
                    /* --- 7.4 monta a Command Table --- */
                    ahci_cmd_table_t* cmd_table =
                        (ahci_cmd_table_t*)(uintptr_t)ct_phys;
                    memset(cmd_table, 0, sizeof(ahci_cmd_table_t));

                    cmd_table->prdt_entry[0].dba  =
                        (uint32_t)(buffer_phys & 0xFFFFFFFF);
                    cmd_table->prdt_entry[0].dbau =
                        (uint32_t)(buffer_phys >> 32);
                    cmd_table->prdt_entry[0].dbc =
                        (uint32_t)(total_bytes - 1);
                    cmd_table->prdt_entry[0].i   = 1;

                    cmd_header->prdtl = 1;
                    cmd_header->cfl   = 5;
                    cmd_header->w     = eh_escrita ? 1 : 0;
                    cmd_header->prdbc = 0;
                    cmd_header->a     = 0;
                    cmd_header->p     = 0;
                    cmd_header->r     = 0;
                    cmd_header->b     = 0;
                    cmd_header->c     = 0;

                    /* --- 7.5 FIS --- */
                    fis_reg_h2d_t* fis = (fis_reg_h2d_t*)cmd_table->cfis;
                    fis->fis_type = 0x27;
                    fis->c        = 1;

                    bool lba48 = (lba > 0x0FFFFFFFULL) || (count > 256);
                    if (lba48) {
                        fis->command = eh_escrita ? ATA_WRITE_DMA_EXT
                                                  : ATA_READ_DMA_EXT;
                        fis->device  = 0x40;
                        fis->lba3    = (uint8_t)(lba >> 24);
                        fis->lba4    = (uint8_t)(lba >> 32);
                        fis->lba5    = (uint8_t)(lba >> 40);
                    } else {
                        fis->command = eh_escrita ? ATA_WRITE_DMA
                                                  : ATA_READ_DMA;
                        fis->device  = 0xE0 | ((lba >> 24) & 0x0F);
                    }

                    fis->lba0   = (uint8_t)(lba >> 0);
                    fis->lba1   = (uint8_t)(lba >> 8);
                    fis->lba2   = (uint8_t)(lba >> 16);
                    fis->countl = (uint8_t)(count & 0xFF);
                    fis->counth = (uint8_t)((count >> 8) & 0xFF);

                    /* --- 7.6 limpa status e dispara --- */
                    port->is   = 0xFFFFFFFF;
                    port->serr = 0xFFFFFFFF;
                    __asm__ volatile("mfence" ::: "memory");

                    port->ci = (1U << AHCI_SLOT);
                    __asm__ volatile("mfence" ::: "memory");

                    /* ------------------------------------------------------
                       7.7 ESPERA — [FIX v2.4]
                       
                       SEM cli: o tick continua a correr.
                       
                       A diferenca para a v2.3 e apenas o contador
                       desde_yield: a cada YIELD_CADA voltas chamamos
                       force_reschedule(), letting the rest of the system
                       run while the disk does DMA.
                       
                       Antes eram 5 MILHOES de pauses seguidos sem ceder,
                       o que congelava o Explorer e o rato.
                    ------------------------------------------------------ */
                    uint32_t timeout = TIMEOUT_COMANDO;
                    uint32_t desde_yield = 0;
                    int concluiu = 0;

                    while (timeout--) {
                        if (!(port->ci & (1U << AHCI_SLOT))) {
                            concluiu = 1;
                            break;
                        }

                        if ((port->is & PxIS_TFES) || (port->tfd & PxTFD_ERR)) {
                            g_stat_erros_dev++;
                            vga_print_string("\n[AHCI] erro de dispositivo.", 0, 39);
                            port->is   = 0xFFFFFFFF;
                            port->serr = 0xFFFFFFFF;
                            ahci_recuperar_porta(port, expected_clb, expected_ct);
                            abortar = 1;
                            break;
                        }

                        __asm__ volatile("pause");

                        if (++desde_yield >= YIELD_CADA) {
                            desde_yield = 0;
                            force_reschedule();
                        }
                    }

                    if (!abortar) {
                        if (concluiu) {
                            success = true;
                        } else {
                            g_stat_timeouts++;
                            vga_print_string("\n[AHCI] timeout de comando.", 0, 39);
                            ahci_recuperar_porta(port, expected_clb, expected_ct);
                        }
                    }
                }
            }
        }
    }
    K_EXCEPT {
        vga_print_string("\n[AHCI Fault] excecao durante comando!", 0, 39);
        success = false;
        ahci_recuperar_porta(port, expected_clb, expected_ct);
    }
    K_END_TRY

    ahci_lock_release();
    return success;
}

/* ============================================================================
   [8] API PUBLICA
============================================================================ */

bool ahci_cmd_ler_setores(volatile ahci_port_reg_t* port, int port_no,
                          uint64_t lba, uint32_t count, uint64_t buffer_phys) {
    return ahci_comando(port, port_no, lba, count, buffer_phys, 0);
}

bool ahci_cmd_escrever_setores(volatile ahci_port_reg_t* port, int port_no,
                               uint64_t lba, uint32_t count, uint64_t buffer_phys) {
    return ahci_comando(port, port_no, lba, count, buffer_phys, 1);
}

void ahci_cmd_dump_stats(void) {
    char n[24];

    terminal_print("\n[AHCI STATS]\n");

    terminal_print("  comandos:        ");
    int_to_string((uint64_t)g_stat_comandos, n);
    terminal_print(n); terminal_print("\n");

    terminal_print("  timeouts cmd:    ");
    int_to_string((uint64_t)g_stat_timeouts, n);
    terminal_print(n); terminal_print("\n");

    terminal_print("  falhas de trava: ");
    int_to_string((uint64_t)g_stat_lock_falhas, n);
    terminal_print(n); terminal_print("\n");

    terminal_print("  recoveries:      ");
    int_to_string((uint64_t)g_stat_recovery, n);
    terminal_print(n); terminal_print("\n");

    terminal_print("  erros device:    ");
    int_to_string((uint64_t)g_stat_erros_dev, n);
    terminal_print(n); terminal_print("\n");

    terminal_print("  CLB divergente:  ");
    int_to_string((uint64_t)g_stat_clb_div, n);
    terminal_print(n); terminal_print("\n");

    terminal_print("  CTBA divergente: ");
    int_to_string((uint64_t)g_stat_ctba_div, n);
    terminal_print(n); terminal_print("\n");
}
