/**
 * ============================================================================
 * STORAGE.C - GERENCIADOR UNIFICADO DE DISCOS (v3.0)
 * ============================================================================
 *
 * ---------------------------------------------------------------------------
 * [FIX v3.0] DUAS MUDANCAS
 * ---------------------------------------------------------------------------
 *
 * 1. DIAGNOSTICO DESLIGADO POR OMISSAO
 *    Os STORAGE_DIAG_* estavam todos a 1. Cada leitura imprimia texto
 *    no VGA com dump de registos e analise de buffer. Isso sozinho
 *    deixava o sistema arrastado durante I/O intensivo — dezenas de
 *    linhas por segundo, cada uma com desenho de caracteres e scroll.
 *    Agora todos a 0. Ligar so para investigar um problema especifico.
 *
 * 2. CACHE DE LEITURA À FRENTE (READ-AHEAD)
 *    Um cache de 64 KB por unidade. Quando chega um pedido pequeno
 *    (<= 64 sectores), lemos 128 sectores de uma vez e guardamos.
 *    Os pedidos seguintes dentro dessa janela sao servidos por memcpy,
 *    sem tocar no disco.
 *
 *    Isto resolve o gargalo do FAT32 com spc=1: em vez de 8192 comandos
 *    para ler 4 MB, fazemos ~64. Ganho de duas ordens de grandeza num
 *    ficheiro pouco fragmentado.
 *
 *    INVALIDACAO: toda a escrita invalida o cache da unidade. Sem isso,
 *    ler depois de escrever devolveria dados velhos. A invalidacao e
 *    total (simples e segura) — escritas sao raras face às leituras.
 *
 *    CONTEXTO: chamado de dentro do fat32_vol_lock(dev), que serializa
 *    o acesso por unidade. O cache nao toma lock proprio.
 *
 * ---------------------------------------------------------------------------
 * MANTIDO DA v2.2
 * ---------------------------------------------------------------------------
 * Escrita USB habilitada (STORAGE_USB_WRITE_ENABLED = 1).
 * Traducao de convencoes: AHCI 0=ok -> 1=ok; EHCI ja devolve 1=ok.
 * Validacao de dev_id e argumentos antes de tocar no driver.
 * Instrumentacao completa disponivel, desligada por omissao.
 *
 * ---------------------------------------------------------------------------
 * PENDENCIA: dev_id vs addr USB
 * ---------------------------------------------------------------------------
 * As funcoes do ehci_storage recebem o ENDERECO USB como primeiro
 * parametro, nao o dev_id. Passamos dev_id directamente, o que funciona
 * porque o bringup atribui addr=1 ao primeiro pendrive (= dev 1).
 * Com dois pendrives isto parte. A correcao exige um mapa dev->addr
 * preenchido na enumeracao, ainda nao implementado.
 * ============================================================================
 */

#include "storage.h"
#include "../video.h"
#include "../../util/string.h"
#include "../hw/ahci_hal.h"
#include "ehci_storage.h"

static block_device_t devices[STORAGE_MAX_DEVICES];

extern int ahci_hal_ler(uint8_t dev_id, uint64_t lba, uint32_t count, void* buffer);
extern int ahci_hal_escrever(uint8_t dev_id, uint64_t lba, uint32_t count, const void* buffer);
extern int ehci_storage_read_sectors(uint8_t addr, uint32_t lba, uint32_t count, void* buffer);
extern int ehci_storage_write_sectors(uint8_t addr, uint32_t lba, uint32_t count, const void* buffer);

/* ============================================================================
   INTERRUPTORES
============================================================================ */

/* Escrita USB: 0 = bloqueada (modo validacao), 1 = habilitada */
#define STORAGE_USB_WRITE_ENABLED   1

/* [FIX v3.0] Diagnostico DESLIGADO. Cada linha impressa no VGA custa
   desenho de caracteres e possivel scroll. Com I/O intensivo eram
   dezenas por segundo — o sistema ficava arrastado.
   Ligar apenas para investigar um problema especifico. */
#define STORAGE_DIAG_IO             0
#define STORAGE_DIAG_REGS           0
#define STORAGE_DIAG_ANALISE        0
#define STORAGE_DIAG_FAILONLY       1
#define STORAGE_DIAG_WRITE_BLOCK    0

/* ---------------------------------------------------------------------------
   CACHE READ-AHEAD
--------------------------------------------------------------------------- */

/* 1 = cache activo, 0 = passa tudo directo (para comparar desempenho) */
#define STORAGE_CACHE_ENABLED       1

/* Sectores lidos de uma vez em cada miss. 128 * 512 = 64 KB.
   O controlador aceita confortavelmente; acima disso alguns recusam. */
#define ST_CACHE_JANELA             256u

/* Pedidos maiores que isto passam directo, sem cache. Copiar 64 KB
   para servir um pedido de 64 KB nao poupa nada. */
#define ST_CACHE_MAX_PEDIDO         128u

/* ============================================================================
   [0] HELPERS DE DIAGNOSTICO
   
   Com os interruptores a 0 as funcoes ficam vazias e o compilador
   elimina-as — zero overhead em producao.
============================================================================ */

#if (STORAGE_DIAG_IO || STORAGE_DIAG_REGS || STORAGE_DIAG_ANALISE || STORAGE_DIAG_WRITE_BLOCK)
#  define STOR_TEM_DIAG 1
#else
#  define STOR_TEM_DIAG 0
#endif

#if STOR_TEM_DIAG

static void st_str(const char* s) { vga_print_string((char*)s, 0, 39); }

static void st_dec(uint64_t v) {
    char b[24];
    int_to_string((int)v, b);
    vga_print_string(b, 0, 39);
}

static void st_hex(uint64_t v) {
    static const char hx[] = "0123456789ABCDEF";
    char b[20];
    b[0]='0'; b[1]='x';
    for (int i = 0; i < 16; i++)
        b[2+i] = hx[(v >> ((15-i)*4)) & 0xF];
    b[18] = 0;
    vga_print_string(b, 0, 39);
}

typedef struct {
    uint64_t rax, rbx, rcx, rdx;
    uint64_t rsi, rdi, rbp, rsp;
    uint64_t r8, r9, r10, r11;
    uint64_t r12, r13, r14, r15;
    uint64_t cr3, rflags;
} st_regs_t;

static void st_captura_regs(st_regs_t* r) {
    __asm__ volatile(
        "mov %%rax, %0\n\t"
        "mov %%rbx, %1\n\t"
        "mov %%rcx, %2\n\t"
        "mov %%rdx, %3\n\t"
        "mov %%rsi, %4\n\t"
        "mov %%rdi, %5\n\t"
        "mov %%rbp, %6\n\t"
        "mov %%rsp, %7\n\t"
        : "=m"(r->rax), "=m"(r->rbx), "=m"(r->rcx), "=m"(r->rdx),
          "=m"(r->rsi), "=m"(r->rdi), "=m"(r->rbp), "=m"(r->rsp)
    );
    __asm__ volatile(
        "mov %%r8,  %0\n\t"
        "mov %%r9,  %1\n\t"
        "mov %%r10, %2\n\t"
        "mov %%r11, %3\n\t"
        "mov %%r12, %4\n\t"
        "mov %%r13, %5\n\t"
        "mov %%r14, %6\n\t"
        "mov %%r15, %7\n\t"
        : "=m"(r->r8), "=m"(r->r9), "=m"(r->r10), "=m"(r->r11),
          "=m"(r->r12), "=m"(r->r13), "=m"(r->r14), "=m"(r->r15)
    );
    __asm__ volatile("mov %%cr3, %0" : "=r"(r->cr3));
    __asm__ volatile("pushfq; pop %0" : "=r"(r->rflags));
}

#endif /* STOR_TEM_DIAG */

#if STORAGE_DIAG_ANALISE

static void st_analise_buf(const void* buf, uint32_t count, uint64_t cr3) {
    uint64_t a = (uint64_t)(uintptr_t)buf;

    st_str("    buf faixa=");
    if (a == 0)                     st_str("NULL!");
    else if (a < 0x1000)            st_str("pagina zero!");
    else if (a < 0x4000000ULL)      st_str("PMM BAIXO — perigo em Ring3");
    else if (a < 0x8000000ULL)      st_str("BLOCO DMA EHCI");
    else if (a >= 0xC0000000ULL && a < 0xD0000000ULL)
                                    st_str("heap kernel (ok)");
    else if (a >= 0x0000700000000000ULL && a < 0x0000800000000000ULL)
                                    st_str("ESPACO USER — driver pode nao ver");
    else if (a >= 0xFFFF800000000000ULL)
                                    st_str("canonico alto");
    else                            st_str("outra");
    st_str("\n");

    if (a & 0x3) {
        st_str("    AVISO: buf desalinhado (mod4=");
        st_dec(a & 0x3);
        st_str(")\n");
    }

    st_str("    cr3=");
    st_hex(cr3);
    if (cr3 == 0x1000) st_str(" (kernel)");
    else               st_str(" (PROCESSO — buffer tem de ser visivel aqui)");
    st_str("\n");

    uint64_t bytes = (uint64_t)count * 512ULL;
    st_str("    pedido=");
    st_dec(bytes);
    st_str(" bytes");
    if (bytes > 65536ULL) st_str("  (>64KB, invulgar)");
    st_str("\n");
}

static void st_analise_lba(uint8_t dev, uint32_t lba, uint32_t count) {
    if (dev == STORAGE_DEV_SATA) return;
    if (dev >= STORAGE_MAX_DEVICES) return;
    if (!devices[dev].active) return;

    uint32_t total = devices[dev].total_sectors;
    if (total == 0) return;

    uint64_t fim = (uint64_t)lba + (uint64_t)count;
    if (fim > total) {
        st_str("    ERRO: LBA+count=");
        st_dec(fim);
        st_str(" excede capacidade=");
        st_dec(total);
        st_str("\n");
    }

    if (devices[dev].block_size != 0 && devices[dev].block_size != 512) {
        st_str("    AVISO: block_size=");
        st_dec(devices[dev].block_size);
        st_str(" (nao 512)\n");
    }
}

#endif /* STORAGE_DIAG_ANALISE */

#if STORAGE_DIAG_REGS
static void st_dump_regs(const st_regs_t* r) {
    st_str("    regs: rax="); st_hex(r->rax);
    st_str(" rbx="); st_hex(r->rbx); st_str("\n");
    st_str("          rcx="); st_hex(r->rcx);
    st_str(" rdx="); st_hex(r->rdx); st_str("\n");
    st_str("          rsi="); st_hex(r->rsi);
    st_str(" rdi="); st_hex(r->rdi); st_str("\n");
    st_str("          rbp="); st_hex(r->rbp);
    st_str(" rsp="); st_hex(r->rsp); st_str("\n");
    st_str("          r8=");  st_hex(r->r8);
    st_str(" r9=");  st_hex(r->r9); st_str("\n");
    st_str("          r10="); st_hex(r->r10);
    st_str(" r11="); st_hex(r->r11); st_str("\n");
    st_str("          r12="); st_hex(r->r12);
    st_str(" r13="); st_hex(r->r13); st_str("\n");
    st_str("          r14="); st_hex(r->r14);
    st_str(" r15="); st_hex(r->r15); st_str("\n");
    st_str("          rflags="); st_hex(r->rflags);
    if (!(r->rflags & 0x200)) st_str("  (IF=0, interrupcoes desligadas)");
    st_str("\n");
}
#endif

/* ============================================================================
   [1] CACHE READ-AHEAD
   
   Um cache por unidade. Serve pedidos pequenos sem ir ao disco,
   lendo ST_CACHE_JANELA sectores de uma vez em cada miss.
   
   Protegido pelo fat32_vol_lock(dev) que o caller ja segura.
   Buffers estaticos em .bss do kernel — visiveis em qualquer CR3.
============================================================================ */

#if STORAGE_CACHE_ENABLED

typedef struct {
    uint32_t lba_base;      /* primeiro sector da janela */
    uint32_t n_sectors;     /* quantos sectores validos */
    uint8_t  valido;
    uint8_t  dados[ST_CACHE_JANELA * 512u];
} st_cache_t;

/* 4 * 64 KB = 256 KB em .bss. Alinhado a 16 para copias rapidas. */
static st_cache_t g_cache[STORAGE_MAX_DEVICES] __attribute__((aligned(16)));

static uint64_t g_ca_hits     = 0;
static uint64_t g_ca_misses   = 0;
static uint64_t g_ca_directos = 0;
static uint64_t g_ca_sectores = 0;

#endif /* STORAGE_CACHE_ENABLED */

void storage_cache_invalidar(uint8_t dev_id) {
#if STORAGE_CACHE_ENABLED
    if (dev_id == 0xFF) {
        for (int i = 0; i < STORAGE_MAX_DEVICES; i++) {
            g_cache[i].valido    = 0;
            g_cache[i].n_sectors = 0;
            g_cache[i].lba_base  = 0xFFFFFFFFu;
        }
        return;
    }
    if (dev_id >= STORAGE_MAX_DEVICES) return;
    g_cache[dev_id].valido    = 0;
    g_cache[dev_id].n_sectors = 0;
    g_cache[dev_id].lba_base  = 0xFFFFFFFFu;
#else
    (void)dev_id;
#endif
}

void storage_cache_reset_stats(void) {
#if STORAGE_CACHE_ENABLED
    g_ca_hits     = 0;
    g_ca_misses   = 0;
    g_ca_directos = 0;
    g_ca_sectores = 0;
#endif
}

void storage_cache_dump_stats(void) {
#if STORAGE_CACHE_ENABLED
    char n[24];

    terminal_print("\n[STORAGE CACHE]\n");

    terminal_print("  sectores pedidos: ");
    int_to_string((uint64_t)g_ca_sectores, n); terminal_print(n);
    terminal_print("\n");

    terminal_print("  hits:             ");
    int_to_string((uint64_t)g_ca_hits, n); terminal_print(n);
    terminal_print("\n");

    terminal_print("  misses:           ");
    int_to_string((uint64_t)g_ca_misses, n); terminal_print(n);
    terminal_print("\n");

    terminal_print("  directos:         ");
    int_to_string((uint64_t)g_ca_directos, n); terminal_print(n);
    terminal_print("\n");

    uint64_t total = g_ca_hits + g_ca_misses;
    if (total > 0) {
        terminal_print("  taxa de acerto:   ");
        int_to_string((uint64_t)((g_ca_hits * 100ULL) / total), n);
        terminal_print(n); terminal_print("%\n");

        uint64_t cmds = g_ca_misses + g_ca_directos;
        if (cmds > 0) {
            terminal_print("  sect/comando:     ");
            int_to_string((uint64_t)(g_ca_sectores / cmds), n);
            terminal_print(n); terminal_print("\n");
        }
    }
#else
    terminal_print("[STORAGE CACHE] desligado nesta build\n");
#endif
}

/* ============================================================================
   [2] INICIALIZACAO E REGISTRO
============================================================================ */

void storage_init(void) {
    for (int i = 0; i < STORAGE_MAX_DEVICES; i++) {
        devices[i].active        = 0;
        devices[i].id            = i;
        devices[i].name          = "Vazio";
        devices[i].read_sectors  = NULL;
        devices[i].write_sectors = NULL;
        devices[i].total_sectors = 0;
        devices[i].block_size    = 0;
    }

    storage_cache_invalidar(0xFF);
    storage_cache_reset_stats();

    terminal_print("[STORAGE] Gerenciador unificado de discos online.\n");

#if STORAGE_USB_WRITE_ENABLED
    terminal_print("[STORAGE] Escrita USB: HABILITADA\n");
#else
    terminal_print("[STORAGE] Escrita USB: bloqueada (modo validacao)\n");
#endif

#if STORAGE_CACHE_ENABLED
    terminal_print("[STORAGE] Cache read-ahead: 64 KB/unidade, janela 128 sectores\n");
#else
    terminal_print("[STORAGE] Cache read-ahead: DESLIGADO\n");
#endif

#if STOR_TEM_DIAG
    terminal_print("[STORAGE] Diagnostico:");
#if STORAGE_DIAG_IO
    terminal_print(" IO");
#endif
#if STORAGE_DIAG_REGS
    terminal_print(" REGS");
#endif
#if STORAGE_DIAG_ANALISE
    terminal_print(" ANALISE");
#endif
#if STORAGE_DIAG_FAILONLY
    terminal_print(" (so falhas)");
#else
    terminal_print(" (tudo)");
#endif
    terminal_print("\n");
#endif
}

int storage_register_device(uint8_t id, const char* name, uint32_t total_sectors,
                            uint32_t block_size, storage_read_func_t read_f,
                            storage_write_func_t write_f) {
    if (id >= STORAGE_MAX_DEVICES) return 0;

    char local_buf[32];

    devices[id].name          = name;
    devices[id].total_sectors = total_sectors;
    devices[id].block_size    = block_size;
    devices[id].read_sectors  = read_f;
    devices[id].write_sectors = write_f;
    devices[id].active        = 1;

    /* dispositivo novo (ou re-registado): cache velho nao serve */
    storage_cache_invalidar(id);

    terminal_print("[STORAGE] Novo dispositivo registrado: [Disco ");
    int_to_string(id, local_buf); terminal_print(local_buf);
    terminal_print("] -> "); terminal_print(name);
    terminal_print("\n");

#if STORAGE_DIAG_IO
    st_str("[STOR] reg dev=");
    st_dec(id);
    st_str(" sectores=");
    st_dec(total_sectors);
    st_str(" bsize=");
    st_dec(block_size);
    st_str(" read_fn=");
    st_hex((uint64_t)(uintptr_t)read_f);
    st_str(" write_fn=");
    st_hex((uint64_t)(uintptr_t)write_f);
    st_str("\n");
#endif

    return 1;
}

void storage_unregister_device(uint8_t id) {
    if (id >= STORAGE_MAX_DEVICES) return;

    char local_buf[32];

    devices[id].active        = 0;
    devices[id].name          = "Vazio";
    devices[id].read_sectors  = NULL;
    devices[id].write_sectors = NULL;
    devices[id].total_sectors = 0;
    devices[id].block_size    = 0;

    storage_cache_invalidar(id);

    terminal_print("[STORAGE] Dispositivo ");
    int_to_string(id, local_buf); terminal_print(local_buf);
    terminal_print(" desconectado.\n");
}

/* ============================================================================
   [3] VALIDACAO
============================================================================ */

static int storage_dev_valido(uint8_t dev_id) {
    if (dev_id >= STORAGE_MAX_DEVICES) return 0;
    if (dev_id == STORAGE_DEV_SATA) return 1;
    return devices[dev_id].active ? 1 : 0;
}

int storage_dev_pronto(uint8_t dev_id) {
    return storage_dev_valido(dev_id);
}

int storage_usb_write_habilitada(void) {
#if STORAGE_USB_WRITE_ENABLED
    return 1;
#else
    return 0;
#endif
}

/* ============================================================================
   [4] LEITURA DIRECTA — sem cache
   
   A traducao de convencoes vive aqui. O cache chama esta funcao
   nos misses; os pedidos grandes vem ca directamente.
============================================================================ */

static int storage_read_raw(uint8_t dev_id, uint32_t lba,
                            uint32_t count, void* buffer) {
    if (dev_id == STORAGE_DEV_SATA) {
        /* AHCI: 0 = sucesso -> normaliza para 1 */
        return (ahci_hal_ler(dev_id, lba, count, buffer) == 0) ? 1 : 0;
    }
    if (dev_id == STORAGE_DEV_USB || dev_id == STORAGE_DEV_USB2) {
        /* EHCI: ja devolve 1 = sucesso.
           NOTA: o primeiro parametro e o addr USB. Ver pendencia no topo. */
        return ehci_storage_read_sectors(dev_id, lba, count, buffer);
    }
    return 0;
}

/* ============================================================================
   [5] LEITURA PUBLICA — com cache read-ahead
============================================================================ */

int storage_read_sectors(uint8_t dev_id, uint32_t lba, uint32_t count, void* buffer) {
#if STOR_TEM_DIAG
    st_regs_t regs;
    uint64_t cr3_at = 0;
#if (STORAGE_DIAG_REGS || STORAGE_DIAG_ANALISE)
    st_captura_regs(&regs);
    cr3_at = regs.cr3;
#endif
#endif

    /* ---- validacao basica ---- */
    if (!buffer || count == 0) {
#if STORAGE_DIAG_IO
        st_str("[STOR-R] REJEITADO args: dev=");
        st_dec(dev_id);
        st_str(" lba="); st_dec(lba);
        st_str(" count="); st_dec(count);
        st_str(" buf="); st_hex((uint64_t)(uintptr_t)buffer);
        st_str("\n");
#endif
        return 0;
    }

    if (!storage_dev_valido(dev_id)) {
#if STORAGE_DIAG_IO
        st_str("[STOR-R] REJEITADO dev invalido/inactivo: ");
        st_dec(dev_id);
        st_str("\n");
#endif
        return 0;
    }

    int rc = 0;

#if STORAGE_CACHE_ENABLED
    g_ca_sectores += count;

    /* ---- pedido grande: directo, sem poluir o cache ---- */
    if (count > ST_CACHE_MAX_PEDIDO) {
        g_ca_directos++;
        rc = storage_read_raw(dev_id, lba, count, buffer);
    }
    else {
        st_cache_t* e = &g_cache[dev_id];

        /* ---- HIT: esta dentro da janela? ---- */
        if (e->valido &&
            lba >= e->lba_base &&
            (lba + count) <= (e->lba_base + e->n_sectors)) {
            g_ca_hits++;
            uint32_t off = (lba - e->lba_base) * 512u;
            memcpy(buffer, e->dados + off, count * 512u);
            rc = 1;
        }
        else {
            /* ---- MISS: le a janela inteira ---- */
            g_ca_misses++;
            e->valido = 0;

            uint32_t n = ST_CACHE_JANELA;

            /* nao ler alem do fim do dispositivo conhecido */
            if (dev_id != STORAGE_DEV_SATA && devices[dev_id].total_sectors) {
                uint32_t total = devices[dev_id].total_sectors;
                if (lba < total && (lba + n) > total) n = total - lba;
            }
            if (n < count) n = count;

            if (storage_read_raw(dev_id, lba, n, e->dados)) {
                e->lba_base  = lba;
                e->n_sectors = n;
                e->valido    = 1;
                memcpy(buffer, e->dados, count * 512u);
                rc = 1;
            }
            else {
                /* janela grande falhou (fim do disco ou controlador
                   recusou). Tenta metade, depois o pedido exacto. */
                n = ST_CACHE_JANELA / 2;
                if (n >= count && storage_read_raw(dev_id, lba, n, e->dados)) {
                    e->lba_base  = lba;
                    e->n_sectors = n;
                    e->valido    = 1;
                    memcpy(buffer, e->dados, count * 512u);
                    rc = 1;
                } else {
                    /* ultimo recurso: exactamente o pedido, sem cachear */
                    rc = storage_read_raw(dev_id, lba, count, buffer);
                }
            }
        }
    }
#else
    rc = storage_read_raw(dev_id, lba, count, buffer);
#endif

#if STORAGE_DIAG_IO
#if STORAGE_DIAG_FAILONLY
    if (rc == 0)
#endif
    {
        st_str("[STOR-R] dev=");
        st_dec(dev_id);
        st_str(" lba="); st_dec(lba);
        st_str(" count="); st_dec(count);
        st_str(" buf="); st_hex((uint64_t)(uintptr_t)buffer);
        st_str(" rc="); st_dec((uint64_t)rc);
        st_str(rc ? " OK\n" : " FALHA\n");

#if STORAGE_DIAG_ANALISE
        st_analise_buf(buffer, count, cr3_at);
        st_analise_lba(dev_id, lba, count);
#endif
#if STORAGE_DIAG_REGS
        st_dump_regs(&regs);
#endif
    }
#endif

    return rc;
}

/* ============================================================================
   [6] ESCRITA
   
   [FIX v3.0] INVALIDA o cache da unidade ANTES de escrever.
   Sem isto, uma leitura seguinte devolveria dados velhos do cache.
============================================================================ */

int storage_write_sectors(uint8_t dev_id, uint32_t lba, uint32_t count, const void* buffer) {
#if STOR_TEM_DIAG
    st_regs_t regs;
    uint64_t cr3_at = 0;
#if (STORAGE_DIAG_REGS || STORAGE_DIAG_ANALISE)
    st_captura_regs(&regs);
    cr3_at = regs.cr3;
#endif
#endif

    if (!buffer || count == 0) {
#if STORAGE_DIAG_IO
        st_str("[STOR-W] REJEITADO args: dev=");
        st_dec(dev_id);
        st_str(" lba="); st_dec(lba);
        st_str(" count="); st_dec(count);
        st_str(" buf="); st_hex((uint64_t)(uintptr_t)buffer);
        st_str("\n");
#endif
        return 0;
    }

    if (!storage_dev_valido(dev_id)) {
#if STORAGE_DIAG_IO
        st_str("[STOR-W] REJEITADO dev invalido/inactivo: ");
        st_dec(dev_id);
        st_str("\n");
#endif
        return 0;
    }

    /* [CRITICO] invalida ANTES de escrever. Se esperassemos pelo fim,
       uma leitura concorrente poderia servir dados velhos entretanto. */
    storage_cache_invalidar(dev_id);

    int rc = 0;

    if (dev_id == STORAGE_DEV_SATA) {
        rc = (ahci_hal_escrever(dev_id, lba, count, buffer) == 0) ? 1 : 0;
    }
    else if (dev_id == STORAGE_DEV_USB || dev_id == STORAGE_DEV_USB2) {
#if STORAGE_USB_WRITE_ENABLED
        rc = ehci_storage_write_sectors(dev_id, lba, count, buffer);
#else
#if STORAGE_DIAG_WRITE_BLOCK
        st_str("[STOR-W] BLOQUEADA (define=0) dev=");
        st_dec(dev_id);
        st_str(" lba="); st_dec(lba);
        st_str(" count="); st_dec(count);
        st_str("\n");
#endif
        return 0;
#endif
    }

    /* invalida outra vez depois: a escrita pode ter falhado a meio e
       deixado o disco num estado intermedio */
    storage_cache_invalidar(dev_id);

#if STORAGE_DIAG_IO
#if STORAGE_DIAG_FAILONLY
    if (rc == 0)
#endif
    {
        st_str("[STOR-W] dev=");
        st_dec(dev_id);
        st_str(" lba="); st_dec(lba);
        st_str(" count="); st_dec(count);
        st_str(" buf="); st_hex((uint64_t)(uintptr_t)buffer);
        st_str(" rc="); st_dec((uint64_t)rc);
        st_str(rc ? " OK\n" : " FALHA\n");

#if STORAGE_DIAG_ANALISE
        st_analise_buf(buffer, count, cr3_at);
        st_analise_lba(dev_id, lba, count);
#endif
#if STORAGE_DIAG_REGS
        st_dump_regs(&regs);
#endif
    }
#endif

    return rc;
}
