/* ============================================================================
   EHCI_STORAGE.C — USB MASS STORAGE / BULK-ONLY TRANSPORT
   LBF-OS64 · drivers/pd  (v3.2)
   
   ---------------------------------------------------------------------------
   [FIX 3.2] SEM cli, SEM TROCA DE CR3 — SINCRONIZACAO EXPLICITA
   ---------------------------------------------------------------------------
   Os logs provaram duas coisas:
   
     EHCI_XFER: cr3=0x1000 mapped=1
   
   1. O CR3 JA E o do kernel (PML4_ADDR=0x1000) em todas as chamadas.
      O bulk_ctx_begin() da v3.1 nunca trocava nada — o ramo
      "if (antes != PML4_ADDR)" era sempre falso.
   
   2. O cli durante toda a transferencia era PERIGOSO: o loop de espera
      chama ehci_wait_ms(1), que pode depender do timer IRQ. Com
      interrupcoes desligadas o tempo nao avanca e o timeout esgota por
      contagem cega, nao por tempo real.
   
   O que realmente fazia a diferenca na versao antiga era o FLUSH DE TLB
   que write_cr3() provoca como efeito colateral. Sem ele, o hardware le
   descritores velhos do cache e as copias falham.
   
   Agora a sincronizacao e EXPLICITA e nos pontos certos:
   
     vmm_sync_dma()  antes de ligar o QH na lista assincrona
                     (garante que QH/qTD escritos chegam a RAM)
   
     vmm_sync_dma()  depois de o hardware limpar o bit ACTIVE
                     (invalida cache antes de ler token e dados)
   
     mfence          nas transicoes de ponteiros (barato)
   
   Nada de cli. Nada de trocar CR3. O bloco DMA em 0x4000000 esta no
   identity map do kernel, que e o CR3 activo — sempre acessivel.
   
   ---------------------------------------------------------------------------
   MANTIDO DA v3.1 (o que funcionava)
   ---------------------------------------------------------------------------
   - Bloco permanente de ehci_dma_get(), sem PMM/VMM por transferencia
   - Trava adquirida ANTES de tocar o bloco
   - Trava libertada em TODOS os caminhos (saida unica)
   - Layout 0x00/0x80/0x100, tokens, buffer[0..4], DTC=1
   - Limite 3500 bytes, fracionamento em 6 setores
   - Ciclo CBW/dados/CSW completo por pedaco
============================================================================ */

#include "ehci_storage.h"
#include "ehci_core.h"
#include "../timer.h"
#include "../video.h"
#include "../../util/string.h"
#include "../../mem/vmm.h"

extern ehci_qh_t* async_head_virt;

/* ============================================================================
   [1] CONSTANTES
============================================================================ */

/* O dado comeca em offset 0x100 dentro de um bloco de 4 KB, restando
   3840 bytes. Com 3500 ha folga e a transferencia nunca cruza a
   fronteira de pagina — so buffer[0] do qTD e usado. */
#define EHCI_BULK_MAX_BYTES    3500u

/* 6 * 512 = 3072, abaixo do limite */
#define EHCI_SETORES_POR_VEZ   6u

/* ============================================================================
   [2] ESTADO GLOBAL
============================================================================ */

static uint32_t global_cbw_tag = 0x99000001;

static uint8_t usb_bulk_in_ep  = 0x81;
static uint8_t usb_bulk_out_ep = 0x02;

static uint8_t toggle_out = 0;
static uint8_t toggle_in  = 0;

static bool ehci_hardware_inicializado = false;

/* ============================================================================
   [3] HELPERS
============================================================================ */

static uint32_t gerar_proximo_tag(void) {
    return global_cbw_tag++;
}

/* D: = dev_id 1 -> addr 1 | E: = dev_id 2 -> addr 2 */
static uint8_t obter_endereco_usb_por_dev_id(uint8_t dev_id) {
    if (dev_id == 1) return 1;
    if (dev_id == 2) return 2;
    return 0;
}

/* ============================================================================
   [4] MOTOR BULK
   
   Usa o bloco permanente do core. Layout e tokens identicos ao antigo.
   
   Sem cli, sem troca de CR3. Sincronizacao DMA explicita nos dois pontos
   criticos: antes de submeter, depois de completar.
   Saida UNICA para a trava ser sempre libertada.
   
   [FIX] TIMEOUT EM TEMPO REAL
   O contador EHCI_TRANSFER_TIMEOUT foi removido do core: 10 milhoes de
   iteracoes davam horas. Agora usamos ticks e EHCI_BULK_TIMEOUT_TICKS.
============================================================================ */

int ehci_enviar_bulk(uint8_t addr, uint8_t endpoint, void* data_buf,
                     uint32_t data_len, int direction_in) {
    if (!async_head_virt) return 0;

    if (data_len > EHCI_BULK_MAX_BYTES) {
        terminal_print("EHCI_BULK: Erro - buffer excedido!\n");
        return 0;
    }

    /* bloco permanente: sem alocar, sem mapear */
    uint32_t bloco_phys = 0;
    void*    bloco_virt = NULL;
    if (!ehci_dma_get(&bloco_phys, &bloco_virt)) return 0;

    /* trava ANTES de tocar o bloco compartilhado */
    if (!ehci_async_lock()) return 0;

    /* ------------------------------------------------------------------
       NAO ha cli nem troca de CR3.
       O CR3 activo ja e o do kernel (provado pelos logs: cr3=0x1000).
       O bloco em 0x4000000 esta no identity map — sempre acessivel.
    ------------------------------------------------------------------ */

    memset(bloco_virt, 0, 4096);

    ehci_qh_t*  qh          = (ehci_qh_t*)bloco_virt;
    ehci_qtd_t* qtd_bulk    = (ehci_qtd_t*)((uint8_t*)bloco_virt + 0x80);
    uint32_t    buffer_phys = bloco_phys + 0x100;
    void*       buffer_virt = (void*)((uint8_t*)bloco_virt + 0x100);

    uint32_t ep_num = endpoint & 0x0F;

    /* --- QH: DTC=1 para controle manual do Data Toggle --- */
    uint32_t ep_char = (addr & 0x7F) | (ep_num << 8) | (2 << 12)
                     | (512 << 16) | (1 << 14);
    qh->horizontal_link      = 1;
    qh->endpoint_char        = ep_char;
    qh->endpoint_caps        = (1 << 30);
    qh->overlay.next_qtd     = 1;
    qh->overlay.alt_next_qtd = 1;
    qh->overlay.token        = 0;

    uint8_t pid_data = direction_in ? EHCI_PID_IN : EHCI_PID_OUT;

    if (!direction_in && data_buf && data_len > 0)
        memcpy(buffer_virt, data_buf, data_len);

    /* --- qTD unico --- */
    qtd_bulk->next_qtd     = 1;
    qtd_bulk->alt_next_qtd = 1;

    uint32_t p_addr = buffer_phys;
    for (int i = 0; i < 5; i++) {
        qtd_bulk->buffer[i] = p_addr;
        p_addr = (p_addr + 4096) & 0xFFFFF000;
    }

    uint32_t current_toggle = direction_in ? toggle_in : toggle_out;
    qtd_bulk->token = EHCI_T_IOC | (data_len << 16) | (pid_data << 8)
                    | (3 << 10) | (current_toggle << 31) | EHCI_T_ACTIVE;

    qh->overlay.next_qtd = bloco_phys + 0x80;

    /* ------------------------------------------------------------------
       SINCRONIZAR ANTES DE SUBMETER
       O hardware le QH/qTD da RAM fisica, nao do cache do CPU.
    ------------------------------------------------------------------ */
    vmm_sync_dma();

    /* --- insercao na lista assincrona --- */
    uint32_t original_link = async_head_virt->horizontal_link;
    qh->horizontal_link = original_link;
    __asm__ volatile("mfence" ::: "memory");
    async_head_virt->horizontal_link = bloco_phys | (1 << 1);
    __asm__ volatile("mfence" ::: "memory");

    /* ------------------------------------------------------------------
       [FIX] ESPERA COM TIMEOUT EM TEMPO REAL
       
       O token e actualizado pelo HARDWARE via DMA, nao por IRQ.
       ehci_wait_ms cede o CPU (force_reschedule), por isso o resto do
       sistema corre enquanto esperamos.
       
       Um pendrive mudo falha em EHCI_BULK_TIMEOUT_MS, nao em horas.
    ------------------------------------------------------------------ */
    uint64_t t_inicio = timer_get_ticks();
    int expirou = 0;

    while (qtd_bulk->token & EHCI_T_ACTIVE) {
        ehci_wait_ms(1);
        if ((timer_get_ticks() - t_inicio) > EHCI_BULK_TIMEOUT_TICKS) {
            expirou = 1;
            break;
        }
    }

    /* --- remocao da lista --- */
    async_head_virt->horizontal_link = original_link;
    __asm__ volatile("mfence" ::: "memory");

    /* ------------------------------------------------------------------
       SINCRONIZAR ANTES DE LER O RESULTADO
       O hardware ESCREVEU no token e no buffer.
    ------------------------------------------------------------------ */
    vmm_sync_dma();

    uint32_t status_token = qtd_bulk->token;

    /* resultado numa variavel: SEM return no meio */
    int ok = 1;
    if (expirou)                             ok = 0;
    else if (status_token & EHCI_T_HALTED)   ok = 0;
    else if (status_token & EHCI_T_XACTERR)  ok = 0;

    if (ok) {
        /* sucesso: inverte o Data Toggle se numero impar de pacotes */
        uint32_t num_packets = (data_len == 0) ? 1 : (data_len + 511) / 512;
        if (num_packets % 2 != 0) {
            if (direction_in) toggle_in ^= 1;
            else              toggle_out ^= 1;
        }

        if (direction_in && data_buf && data_len > 0) {
            uint32_t bytes_restantes = (status_token >> 16) & 0x7FFF;
            uint32_t lidos = (bytes_restantes <= data_len)
                           ? (data_len - bytes_restantes) : 0;
            if (lidos > 0) memcpy(data_buf, buffer_virt, lidos);
        }
    }

    /* --- UNICO ponto de saida --- */
    ehci_async_unlock();

    /* relatorio fora da seccao critica */
    if (expirou)                           terminal_print("EHCI: TIMEOUT\n");
    else if (status_token & EHCI_T_HALTED) terminal_print("EHCI: STALL\n");
    /* XactErr silenciado: nao suja a tela durante o fallback de endpoints */

    return ok;
}

/* ============================================================================
   [5] BULK-ONLY TRANSPORT
   
   Ciclo completo: CBW -> dados (opcional) -> CSW.
   
   Valida ANTES de enviar o CBW: se os dados nao cabem, recusa sem tocar
   no dispositivo. Um CBW orfao dessincroniza o pendrive e exige
   reconexao fisica.
============================================================================ */

static int ehci_bot_transfer(uint8_t addr, ehci_cbw_t* cbw,
                             void* data_buf, uint16_t data_len) {
    if (data_len > EHCI_BULK_MAX_BYTES) {
        terminal_print("EHCI_BOT: dados excedem limite, CBW nao enviado\n");
        return 0;
    }

    /* --- 1. CBW pelo endpoint OUT --- */
    if (!ehci_enviar_bulk(addr, usb_bulk_out_ep, cbw, sizeof(ehci_cbw_t), 0))
        return 0;

    /* --- 2. fase de dados --- */
    if (data_len > 0 && data_buf != NULL) {
        if (cbw->flags & CBW_DIR_IN) {
            if (!ehci_enviar_bulk(addr, usb_bulk_in_ep, data_buf, data_len, 1))
                return 0;
        } else {
            if (!ehci_enviar_bulk(addr, usb_bulk_out_ep, data_buf, data_len, 0))
                return 0;
        }
    }

    /* --- 3. CSW pelo endpoint IN --- */
    ehci_csw_t csw;
    memset(&csw, 0, sizeof(ehci_csw_t));

    if (!ehci_enviar_bulk(addr, usb_bulk_in_ep, &csw, sizeof(ehci_csw_t), 1))
        return 0;

    if (csw.signature != CSW_SIGNATURE || csw.status != 0) return 0;

    return 1;
}

/* ============================================================================
   [6] READ CAPACITY
============================================================================ */

int ehci_storage_read_capacity(uint8_t addr, uint32_t* max_lba,
                               uint32_t* block_size) {
    ehci_cbw_t cbw;
    memset(&cbw, 0, sizeof(ehci_cbw_t));

    uint8_t buffer_retorno[8];
    memset(buffer_retorno, 0, 8);

    char b[32];

    cbw.signature         = CBW_SIGNATURE;
    cbw.tag               = gerar_proximo_tag();
    cbw.data_transfer_len = 8;
    cbw.flags             = CBW_DIR_IN;
    cbw.lun               = 0;
    cbw.cb_length         = 10;
    cbw.cb[0]             = SCSI_CMD_READ_CAPACITY_10;

    if (!ehci_bot_transfer(addr, &cbw, buffer_retorno, 8)) return 0;

    uint32_t lba = ((uint32_t)buffer_retorno[0] << 24)
                 | ((uint32_t)buffer_retorno[1] << 16)
                 | ((uint32_t)buffer_retorno[2] << 8)
                 |  (uint32_t)buffer_retorno[3];

    uint32_t tamanho = ((uint32_t)buffer_retorno[4] << 24)
                     | ((uint32_t)buffer_retorno[5] << 16)
                     | ((uint32_t)buffer_retorno[6] << 8)
                     |  (uint32_t)buffer_retorno[7];

    if (max_lba)    *max_lba    = lba;
    if (block_size) *block_size = tamanho;

    terminal_print(" -> Max LBA: "); int_to_string(lba, b); terminal_print(b);
    terminal_print(" | Bloco: ");    int_to_string(tamanho, b); terminal_print(b);
    terminal_print(" bytes\n");

    return 1;
}

/* ============================================================================
   [7] INICIALIZACAO — descoberta de endpoints por tentativa
============================================================================ */

int ehci_storage_init(uint8_t addr, uint32_t* out_max_lba,
                      uint32_t* out_block_size) {
    terminal_print("[USB STORAGE] Acordando endpoints com SET_CONFIGURATION...\n");

    usb_setup_packet_t setup;
    setup.bmRequestType = 0x00;
    setup.bRequest      = 0x09;   /* SET_CONFIGURATION */
    setup.wValue        = 0x0001;
    setup.wLength       = 0x0000;
    setup.wIndex        = 0x0000;

    if (!ehci_enviar_controle(addr, &setup, NULL, 0)) {
        terminal_print("[USB STORAGE] FALHA: Nao foi possivel definir a configuracao.\n");
        return 0;
    }

    ehci_wait_ms(50);

    terminal_print("[USB STORAGE] Buscando portas Mass Storage...\n");

    uint32_t max_lba = 0;
    uint32_t block_size = 0;
    uint8_t ep_pairs[3][2] = { {0x01, 0x81}, {0x02, 0x81}, {0x01, 0x82} };

    for (int p = 0; p < 3; p++) {
        usb_bulk_out_ep = ep_pairs[p][0];
        usb_bulk_in_ep  = ep_pairs[p][1];

        toggle_out = 0;
        toggle_in  = 0;

        for (int i = 0; i < 3; i++) {
            if (ehci_storage_read_capacity(addr, &max_lba, &block_size)) {
                char b[8];
                terminal_print("[USB STORAGE] Capacidade detectada nos EPs: OUT=");
                int_to_string(usb_bulk_out_ep, b); terminal_print(b);
                terminal_print(" IN=");
                int_to_string(usb_bulk_in_ep, b); terminal_print(b);
                terminal_print("\n");

                if (out_max_lba)    *out_max_lba    = max_lba;
                if (out_block_size) *out_block_size = block_size;
                return 1;
            }
            ehci_wait_ms(50);
        }
    }

    terminal_print("[USB STORAGE] FALHA: Pendrive nao respondeu aos comandos SCSI.\n");
    return 0;
}

/* ============================================================================
   [8] LEITURA DE SECTORES — COM FRACIONAMENTO
   
   Cada pedaco tem seu proprio ciclo CBW -> dados -> CSW completo.
   Nenhum CBW fica orfao. 6 setores = 3072 bytes, abaixo dos 3500.
============================================================================ */

int ehci_storage_read_sectors(uint8_t dev_id, uint32_t lba,
                              uint32_t count, void* buffer) {
    if (!buffer || count == 0) return 0;

    if (!ehci_hardware_inicializado) {
        uint32_t mlba = 0, bsize = 0;
        if (ehci_storage_init(1, &mlba, &bsize)) {
            ehci_hardware_inicializado = true;
        } else {
            return 0;
        }
    }

    uint8_t addr = obter_endereco_usb_por_dev_id(dev_id);
    if (addr == 0) return 0;

    uint8_t* dst       = (uint8_t*)buffer;
    uint32_t lba_atual = lba;
    uint32_t restantes = count;

    while (restantes > 0) {
        uint32_t n     = (restantes > EHCI_SETORES_POR_VEZ)
                       ? EHCI_SETORES_POR_VEZ : restantes;
        uint32_t bytes = n * 512u;

        ehci_cbw_t cbw;
        memset(&cbw, 0, sizeof(ehci_cbw_t));
        cbw.signature         = CBW_SIGNATURE;
        cbw.tag               = gerar_proximo_tag();
        cbw.data_transfer_len = bytes;
        cbw.flags             = CBW_DIR_IN;
        cbw.lun               = 0;
        cbw.cb_length         = 10;
        cbw.cb[0]             = SCSI_CMD_READ_10;
        cbw.cb[2] = (lba_atual >> 24) & 0xFF;
        cbw.cb[3] = (lba_atual >> 16) & 0xFF;
        cbw.cb[4] = (lba_atual >> 8)  & 0xFF;
        cbw.cb[5] =  lba_atual        & 0xFF;
        cbw.cb[7] = (n >> 8) & 0xFF;
        cbw.cb[8] =  n       & 0xFF;

        if (!ehci_bot_transfer(addr, &cbw, dst, (uint16_t)bytes))
            return 0;

        dst       += bytes;
        lba_atual += n;
        restantes -= n;
    }

    return 1;
}

/* ============================================================================
   [9] ESCRITA DE SECTORES — COM FRACIONAMENTO
   
   Mesmo padrao da leitura: um ciclo BOT completo por pedaco.
============================================================================ */

int ehci_storage_write_sectors(uint8_t dev_id, uint32_t lba,
                               uint32_t count, const void* buffer) {
    if (!buffer || count == 0) return 0;

    if (!ehci_hardware_inicializado) {
        uint32_t mlba = 0, bsize = 0;
        if (ehci_storage_init(1, &mlba, &bsize)) {
            ehci_hardware_inicializado = true;
        } else {
            return 0;
        }
    }

    uint8_t addr = obter_endereco_usb_por_dev_id(dev_id);
    if (addr == 0) return 0;

    const uint8_t* src = (const uint8_t*)buffer;
    uint32_t lba_atual = lba;
    uint32_t restantes = count;

    while (restantes > 0) {
        uint32_t n     = (restantes > EHCI_SETORES_POR_VEZ)
                       ? EHCI_SETORES_POR_VEZ : restantes;
        uint32_t bytes = n * 512u;

        ehci_cbw_t cbw;
        memset(&cbw, 0, sizeof(ehci_cbw_t));
        cbw.signature         = CBW_SIGNATURE;
        cbw.tag               = gerar_proximo_tag();
        cbw.data_transfer_len = bytes;
        cbw.flags             = CBW_DIR_OUT;
        cbw.lun               = 0;
        cbw.cb_length         = 10;
        cbw.cb[0]             = SCSI_CMD_WRITE_10;
        cbw.cb[2] = (lba_atual >> 24) & 0xFF;
        cbw.cb[3] = (lba_atual >> 16) & 0xFF;
        cbw.cb[4] = (lba_atual >> 8)  & 0xFF;
        cbw.cb[5] =  lba_atual        & 0xFF;
        cbw.cb[7] = (n >> 8) & 0xFF;
        cbw.cb[8] =  n       & 0xFF;

        if (!ehci_bot_transfer(addr, &cbw, (void*)src, (uint16_t)bytes))
            return 0;

        src       += bytes;
        lba_atual += n;
        restantes -= n;
    }

    return 1;
}
