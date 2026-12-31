/**
 * ============================================================================
 * AHCI_MEM.C — GESTAO DE MEMORIA DAS PORTAS SATA
 * LBF-OS64  |  v2.3
 * ============================================================================
 *
 * CORRECCOES v2.3
 * ---------------------------------------------------------------------------
 * [FIX A] ahci_mem_reservar_regiao(): marca a regiao inteira no PMM.
 *         Sem isto, pmm_alloc_block() podia entregar estas paginas a
 *         outro modulo, que escreveria por cima da Command List.
 *
 * [FIX B] Inicializacao COMPLETA dos 32 command headers.
 *         A versao anterior so escrevia ctba/ctbau/prdtl/cfl e confiava
 *         no memset para os restantes bits. Agora todos os campos sao
 *         explicitamente postos a zero, incluindo w/a/p/r/b/c.
 *
 * [FIX C] Helpers publicos ahci_mem_ct_phys() / ahci_mem_clb_phys().
 *         O ahci_cmd.c passa a usar estes em vez de recalcular, para
 *         nao haver duas formulas que possam divergir.
 *
 * MANTIDO
 * ---------------------------------------------------------------------------
 * Sequencia de paragem dos motores, espera CR/FR, POD/SUD para o
 * VirtualBox, ordem FRE antes de ST. Tudo como estava e funcionava.
 * ============================================================================
 */

#include "ahci_mem.h"
#include "../../util/string.h"
#include "../../drivers/video.h"
#include "../../mem/pmm.h"

/* ============================================================================
   [1] ESTRUTURA DO COMMAND HEADER
   
   Identica a do ahci_cmd.c. Duplicada aqui porque cada unidade precisa
   dela para escrever os campos, e nao ha um header comum de estruturas.
============================================================================ */

typedef struct {
    uint32_t cfl:5;      /* command FIS length em dwords */
    uint32_t a:1;        /* ATAPI */
    uint32_t w:1;        /* write: 1=host->device */
    uint32_t p:1;        /* prefetchable */
    uint32_t r:1;        /* reset */
    uint32_t b:1;        /* BIST */
    uint32_t c:1;        /* clear busy upon R_OK */
    uint32_t rsv0:1;
    uint32_t pmp:4;      /* port multiplier */
    uint32_t prdtl:16;   /* numero de entradas PRDT */
    uint32_t prdbc;      /* bytes transferidos (escrito pelo hardware) */
    uint32_t ctba;       /* command table base, low */
    uint32_t ctbau;      /* command table base, high */
    uint32_t rsv1[4];
} __attribute__((packed)) ahci_cmd_header_t;

/* Bits do PxCMD usados aqui */
#define PxCMD_ST    (1U << 0)
#define PxCMD_SUD   (1U << 1)
#define PxCMD_FRE   (1U << 4)
#define PxCMD_FR    (1U << 14)
#define PxCMD_CR    (1U << 15)
#define PxCMD_POD   (1U << 23)

/* ============================================================================
   [2] HELPERS PUBLICOS DE ENDERECO
============================================================================ */

uint64_t ahci_mem_clb_phys(int port_no) {
    return AHCI_MEM_SAFE_BASE + ((uint64_t)port_no * AHCI_MEM_PORT_STRIDE);
}

uint64_t ahci_mem_ct_phys(int port_no, int slot) {
    return ahci_mem_clb_phys(port_no)
         + AHCI_MEM_CT_OFF
         + ((uint64_t)slot * AHCI_MEM_CT_STRIDE);
}

/* ============================================================================
   [3] RESERVA DA REGIAO NO PMM  —  [FIX A]
   
   Chamada ANTES de configurar qualquer porta. Marca cada pagina de 4 KB
   como usada e limpa a regiao inteira.
   
   Sem isto, o PMM nao sabia que 0x02000000..0x0240FFFF pertencia ao AHCI
   e podia entrega-la a quem pedisse memoria. O sintoma era CTBA
   divergente durante actividade intensa de disco.
============================================================================ */

bool ahci_mem_reservar_regiao(void) {
    uint64_t base = AHCI_MEM_SAFE_BASE;
    uint64_t fim  = base + AHCI_MEM_REGION_BYTES;

    terminal_print("AHCI_MEM: a reservar regiao no PMM...\n");

    for (uint64_t a = base; a < fim; a += 4096ULL) {
        pmm_mark_block((void*)(uintptr_t)a);
    }

    /* limpa tudo: CLB, FB, CT e bounce */
    volatile uint8_t* p = (volatile uint8_t*)(uintptr_t)base;
    for (uint64_t k = 0; k < AHCI_MEM_REGION_BYTES; k++) p[k] = 0;
    __asm__ volatile("mfence" ::: "memory");

    char n[24];
    terminal_print("AHCI_MEM: base=");
    hex_to_string(base, n); terminal_print(n);
    terminal_print(" bytes=");
    int_to_string((uint64_t)AHCI_MEM_REGION_BYTES, n); terminal_print(n);
    terminal_print(" reservada e limpa\n");

    return true;
}

/* ============================================================================
   [4] REBASE DE UMA PORTA
============================================================================ */

bool ahci_mem_configurar_porta(volatile ahci_port_reg_t* port, int port_no) {
    if (!port) return false;
    if (port_no < 0 || port_no >= (int)AHCI_MEM_MAX_PORTS) {
        terminal_print("AHCI_MEM: port_no fora do limite suportado.\n");
        return false;
    }

    /* --- 1. para os motores para aceitar nova memoria --- */
    port->cmd &= ~PxCMD_ST;
    port->cmd &= ~PxCMD_FRE;
    __asm__ volatile("mfence" ::: "memory");

    uint32_t timeout = 100000;
    while (timeout--) {
        if (!(port->cmd & (PxCMD_CR | PxCMD_FR))) break;
        __asm__ volatile("pause");
    }
    if (timeout == 0) {
        terminal_print("AHCI_MEM: motores nao pararam.\n");
        return false;
    }

    uint64_t porta_base = ahci_mem_clb_phys(port_no);

    /* --- 2. Command List: 1024 bytes, alinhamento 1 KB --- */
    uint64_t clb_phys = porta_base + AHCI_MEM_CLB_OFF;
    void*    clb_virt = (void*)(uintptr_t)clb_phys;
    memset(clb_virt, 0, 1024);

    port->clb  = (uint32_t)(clb_phys & 0xFFFFFFFF);
    port->clbu = (uint32_t)(clb_phys >> 32);

    /* --- 3. FIS Receive Area: 256 bytes, alinhamento 256 --- */
    uint64_t fb_phys = porta_base + AHCI_MEM_FB_OFF;
    void*    fb_virt = (void*)(uintptr_t)fb_phys;
    memset(fb_virt, 0, 256);

    port->fb  = (uint32_t)(fb_phys & 0xFFFFFFFF);
    port->fbu = (uint32_t)(fb_phys >> 32);

    /* --- 4. Command Tables + headers COMPLETOS  [FIX B] --- */
    ahci_cmd_header_t* hdr = (ahci_cmd_header_t*)clb_virt;

    for (int slot = 0; slot < 32; slot++) {
        uint64_t ct_phys = ahci_mem_ct_phys(port_no, slot);
        void*    ct_virt = (void*)(uintptr_t)ct_phys;
        memset(ct_virt, 0, AHCI_MEM_CT_STRIDE);

        /* Todos os campos explicitamente. O memset ja zerou, mas ser
           explicito evita depender disso se alguem mudar o layout. */
        hdr[slot].cfl   = 5;      /* FIS de 20 bytes = 5 dwords */
        hdr[slot].a     = 0;
        hdr[slot].w     = 0;
        hdr[slot].p     = 0;
        hdr[slot].r     = 0;
        hdr[slot].b     = 0;
        hdr[slot].c     = 0;
        hdr[slot].rsv0  = 0;
        hdr[slot].pmp   = 0;
        hdr[slot].prdtl = 1;
        hdr[slot].prdbc = 0;
        hdr[slot].ctba  = (uint32_t)(ct_phys & 0xFFFFFFFF);
        hdr[slot].ctbau = (uint32_t)(ct_phys >> 32);
        hdr[slot].rsv1[0] = 0;
        hdr[slot].rsv1[1] = 0;
        hdr[slot].rsv1[2] = 0;
        hdr[slot].rsv1[3] = 0;
    }
    __asm__ volatile("mfence" ::: "memory");

    /* --- 5. energia: exigido pelo VirtualBox para acordar o link --- */
    port->cmd |= PxCMD_POD;
    port->cmd |= PxCMD_SUD;
    __asm__ volatile("mfence" ::: "memory");

    /* --- 6. FRE primeiro, depois ST (ordem obrigatoria) --- */
    port->cmd |= PxCMD_FRE;
    __asm__ volatile("mfence" ::: "memory");

    port->cmd |= PxCMD_ST;
    __asm__ volatile("mfence" ::: "memory");

    char num[8];
    terminal_print("AHCI_MEM: rebase ok, motores ligados na porta ");
    int_to_string((uint64_t)port_no, num);
    terminal_print(num);
    terminal_print("\n");

    return true;
}
