/**
 * ============================================================================
 * AHCI_HAL.C - CAMADA DE ABSTRACAO SATA
 * LBF-OS64  |  v2.4
 * ============================================================================
 *
 * ---------------------------------------------------------------------------
 * [FIX v2.4] TRES CORRECCOES
 * ---------------------------------------------------------------------------
 *
 * 1. VALIDACAO DE dev_id CONTRA MAX_SATA_DISKS, nao contra total_discos.
 *    A comparacao antiga estava correcta por acidente (total_discos e o
 *    numero de entradas preenchidas), mas confundia indice logico com
 *    numero de porta. Agora a intencao e explicita e ha helpers de
 *    consulta para diagnostico.
 *
 * 2. FRACCIONAMENTO CONFIGURAVEL. O limite de 64 sectores por comando
 *    era fixo. Agora e um define no topo, para poder experimentar valores
 *    maiores sem tocar na logica. O tecto real e imposto pelo PRDT de
 *    uma entrada (4 MB) e pelo que o controlador aceita.
 *
 * 3. SEM MENSAGENS NO CAMINHO QUENTE. Cada erro de E/S imprimia texto
 *    no VGA. Num ficheiro com muitos blocos isso podia inundar o ecra
 *    e custar tempo real. Agora so a primeira falha de cada operacao
 *    e reportada, e apenas se AHCI_HAL_VERBOSE estiver ligado.
 *
 * ---------------------------------------------------------------------------
 * O QUE NAO MUDOU
 * ---------------------------------------------------------------------------
 * O count JA era passado inteiro ao ahci_cmd_ler_setores (ate 64),
 * nao havia um comando por sector. O fracionamento existe apenas para
 * respeitar o bounce buffer e o limite do controlador.
 *
 * Reserva da regiao no PMM antes de configurar as portas (v2.3).
 * Bounce buffer fisico fixo, memcpy para o destino do caller.
 * Mapeamento do ABAR com cache disable.
 * ---------------------------------------------------------------------------
 */

#include "ahci_hal.h"
#include "ahci_pci.h"
#include "ahci_vmm.h"
#include "ahci_reset.h"
#include "ahci_mem.h"
#include "ahci_cmd.h"
#include "../../util/string.h"
#include "../../drivers/video.h"

/* ============================================================================
   CONSTANTES DE AFINACAO
============================================================================ */

#define MAX_SATA_DISKS                  4

/* Sectores por comando. O bounce buffer tem de acomodar este valor.
   64 sectores = 32 KB. Subir para 128 (64 KB) reduz o numero de
   comandos a metade, se o controlador e o bounce aceitarem. */
#define AHCI_MAX_SECTORS_PER_TRANSFER   64u

/* 1 = imprime a primeira falha de cada operacao.
   0 = silencioso (recomendado em producao). */
#define AHCI_HAL_VERBOSE                0

/* ============================================================================
   ESTADO
============================================================================ */

typedef struct {
    volatile ahci_port_reg_t* regs;
    int  numero_porta;
    bool presente;
} ahci_disk_t;

static struct {
    ahci_disk_t discos[MAX_SATA_DISKS];
    int  total_discos;
    bool inicializado;
} g_ahci_system = {{{0, 0, false}}, 0, false};

/* ============================================================================
   HELPERS
============================================================================ */

static void hal_aviso(const char* msg) {
#if AHCI_HAL_VERBOSE
    terminal_print(msg);
#else
    (void)msg;
#endif
}

/* Valida o indice logico e devolve o disco, ou NULL. */
static ahci_disk_t* hal_disco(uint8_t dev_id) {
    if (!g_ahci_system.inicializado) return NULL;
    if (dev_id >= MAX_SATA_DISKS) return NULL;
    if (dev_id >= (uint8_t)g_ahci_system.total_discos) return NULL;
    if (!g_ahci_system.discos[dev_id].presente) return NULL;
    return &g_ahci_system.discos[dev_id];
}

int ahci_hal_total_discos(void) {
    return g_ahci_system.inicializado ? g_ahci_system.total_discos : 0;
}

int ahci_hal_porta_de(uint8_t dev_id) {
    ahci_disk_t* d = hal_disco(dev_id);
    return d ? d->numero_porta : -1;
}

/* ============================================================================
   INICIALIZACAO
============================================================================ */

bool ahci_hal_inicializar(void) {
    terminal_print("AHCI_HAL: iniciando driver SATA...\n");

    g_ahci_system.total_discos = 0;
    g_ahci_system.inicializado = false;
    for (int i = 0; i < MAX_SATA_DISKS; i++) {
        g_ahci_system.discos[i].presente     = false;
        g_ahci_system.discos[i].regs         = NULL;
        g_ahci_system.discos[i].numero_porta = -1;
    }

    /* --- 1. PCI --- */
    ahci_pci_info_t pci = ahci_pci_detectar();
    if (!pci.encontrado) {
        terminal_print("AHCI_HAL: nenhuma controladora PCI encontrada.\n");
        return false;
    }

    /* --- 2. mapeia BAR5 com cache disable --- */
    void* abar = ahci_vmm_mapear_abar(pci.bar5_phys);
    if (!abar) {
        terminal_print("AHCI_HAL: falha no mapeamento do ABAR.\n");
        return false;
    }

    /* --- 3. RESERVA A REGIAO NO PMM ANTES DE TUDO --- */
    if (!ahci_mem_reservar_regiao()) {
        terminal_print("AHCI_HAL: falha ao reservar regiao de memoria.\n");
        return false;
    }

    /* --- 4. reset global + COMRESET --- */
    volatile ahci_hba_reg_t* hba = (volatile ahci_hba_reg_t*)abar;
    int discos_detectados = ahci_reset_controladora(abar);
    if (discos_detectados <= 0) {
        terminal_print("AHCI_HAL: nenhum disco respondeu ao COMRESET.\n");
        return false;
    }

    /* --- 5. configura cada porta com disco --- */
    for (int p = 0; p < 32; p++) {
        if (!(hba->pi & (1u << p))) continue;
        if (hba->ports[p].sig != 0x00000101) continue;

        if (!ahci_mem_configurar_porta(&hba->ports[p], p)) continue;

        int idx = g_ahci_system.total_discos;
        if (idx >= MAX_SATA_DISKS) break;

        g_ahci_system.discos[idx].regs         = &hba->ports[p];
        g_ahci_system.discos[idx].numero_porta = p;
        g_ahci_system.discos[idx].presente     = true;
        g_ahci_system.total_discos++;
    }

    if (g_ahci_system.total_discos > 0) {
        g_ahci_system.inicializado = true;
        terminal_print("AHCI_HAL: driver SATA operacional.\n");
        return true;
    }

    terminal_print("AHCI_HAL: nenhuma porta configurada com sucesso.\n");
    return false;
}

/* ============================================================================
   LEITURA
   
   Fracciona em blocos de AHCI_MAX_SECTORS_PER_TRANSFER por causa do
   bounce buffer. O count de cada bloco vai INTEIRO ao ahci_cmd — nao
   ha um comando por sector.
============================================================================ */

int ahci_hal_ler(uint8_t dev_id, uint64_t lba, uint32_t count, void* buffer) {
    ahci_disk_t* d = hal_disco(dev_id);
    if (!d) return -1;
    if (count == 0 || buffer == NULL) return -2;

    uint64_t bounce = AHCI_MEM_BOUNCE_PHYS;
    uint8_t* dest   = (uint8_t*)buffer;
    uint32_t restam = count;
    uint64_t lba_at = lba;
    int      avisou = 0;

    while (restam > 0) {
        uint32_t n = (restam > AHCI_MAX_SECTORS_PER_TRANSFER)
                   ? AHCI_MAX_SECTORS_PER_TRANSFER : restam;

        bool ok = ahci_cmd_ler_setores(d->regs, d->numero_porta,
                                       lba_at, n, bounce);
        if (!ok) {
            if (!avisou) {
                hal_aviso("AHCI_HAL: erro de E/S na leitura.\n");
                avisou = 1;
            }
            return -3;
        }

        memcpy(dest, (void*)(uintptr_t)bounce, n * 512u);

        restam -= n;
        lba_at += n;
        dest   += n * 512u;
    }

    return 0;
}

/* ============================================================================
   ESCRITA
============================================================================ */

int ahci_hal_escrever(uint8_t dev_id, uint64_t lba, uint32_t count,
                      const void* buffer) {
    ahci_disk_t* d = hal_disco(dev_id);
    if (!d) return -1;
    if (count == 0 || buffer == NULL) return -2;

    uint64_t bounce = AHCI_MEM_BOUNCE_PHYS;
    const uint8_t* src = (const uint8_t*)buffer;
    uint32_t restam = count;
    uint64_t lba_at = lba;
    int      avisou = 0;

    while (restam > 0) {
        uint32_t n = (restam > AHCI_MAX_SECTORS_PER_TRANSFER)
                   ? AHCI_MAX_SECTORS_PER_TRANSFER : restam;

        memcpy((void*)(uintptr_t)bounce, src, n * 512u);

        bool ok = ahci_cmd_escrever_setores(d->regs, d->numero_porta,
                                            lba_at, n, bounce);
        if (!ok) {
            if (!avisou) {
                hal_aviso("AHCI_HAL: erro de E/S na escrita.\n");
                avisou = 1;
            }
            return -3;
        }

        restam -= n;
        lba_at += n;
        src    += n * 512u;
    }

    return 0;
}
