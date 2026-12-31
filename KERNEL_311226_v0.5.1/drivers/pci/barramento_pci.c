/**
 * ============================================================================
   BARRAMENTO PCI — varrimento e espaco de configuracao
   LBF-OS64
   
   ARRANQUE SILENCIOSO
   O varrimento nao escreve nada no terminal. O resultado fica em
   pci_device_list / pci_device_count, que os gerenciadores consultam.
   
   VARRIMENTO RAPIDO
   Em vez de 256 x 32 x 8 = 65536 leituras de porto, le-se primeiro a
   funcao 0 de cada slot. Se estiver vazia (vendor 0xFFFF) o slot inteiro
   e saltado. Se existir, o bit 7 do Header Type (registo 0x0C) diz se
   ha mais funcoes. Passa para ~8200 leituras — 8x menos I/O no boot.
   
   ORDEM NO FIM DE pci_iniciar_barramento()
   ahci -> ehci -> xhci -> serial. Cada um le a tabela JA preenchida.
   Nao mover estas chamadas para dentro do ciclo.
============================================================================ */

#include "barramento_pci.h"
#include "../io.h"
#include "ahci_pci_gerenciador.h"
#include "ehci_pci_gerenciador.h"
#include "xhci_pci_gerenciador.h"
#include "serial_pci_gerenciador.h"
#include <stdbool.h>

/* ---------------------------------------------------------------------------
   [1] TABELA DE DISPOSITIVOS
--------------------------------------------------------------------------- */
pci_device_t pci_device_list[MAX_PCI_DEVICES];
int          pci_device_count = 0;

/* ---------------------------------------------------------------------------
   [2] ESPACO DE CONFIGURACAO — portos 0xCF8 / 0xCFC
   
   Formato do endereco:
     bit 31      enable
     bits 23:16  bus
     bits 15:11  slot
     bits 10:8   funcao
     bits 7:2    registo (offset alinhado a 4 bytes)
--------------------------------------------------------------------------- */
static inline uint32_t pci_endereco(uint8_t bus, uint8_t slot,
                                    uint8_t func, uint8_t offset)
{
    return 0x80000000u
         | ((uint32_t)bus    << 16)
         | ((uint32_t)slot   << 11)
         | ((uint32_t)func   <<  8)
         | ((uint32_t)offset & 0xFCu);
}

uint32_t pci_read_config_info(uint8_t bus, uint8_t slot,
                              uint8_t func, uint8_t offset)
{
    outl(0xCF8, pci_endereco(bus, slot, func, offset));
    return inl(0xCFC);
}

void pci_write_config_info(uint8_t bus, uint8_t slot,
                           uint8_t func, uint8_t offset, uint32_t value)
{
    outl(0xCF8, pci_endereco(bus, slot, func, offset));
    outl(0xCFC, value);
}

/* ---------------------------------------------------------------------------
   [3] PROCURA POR CLASSE
   
   prog_if_filtro = -1 aceita qualquer interface.
   Devolve 1 e preenche dev_out; 0 se nao encontrar.
--------------------------------------------------------------------------- */
uint8_t pci_procurar_dispositivo(uint8_t class_id, uint8_t subclass_id,
                                 int prog_if_filtro, pci_device_t* dev_out)
{
    for (int i = 0; i < pci_device_count; i++) {
        if (pci_device_list[i].class_id    != class_id)    continue;
        if (pci_device_list[i].subclass_id != subclass_id) continue;
        if (prog_if_filtro != -1 &&
            pci_device_list[i].prog_if != (uint8_t)prog_if_filtro) continue;

        if (dev_out) *dev_out = pci_device_list[i];
        return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------------------
   [4] REGISTO DE UM DISPOSITIVO
   
   vendor_device ja foi lido pelo varrimento — nao se repete a leitura.
--------------------------------------------------------------------------- */
static void pci_registar(uint8_t bus, uint8_t slot, uint8_t func,
                         uint32_t vendor_device)
{
    if (pci_device_count >= MAX_PCI_DEVICES) return;

    uint32_t reg08 = pci_read_config_info(bus, slot, func, 0x08);

    pci_device_t* dev = &pci_device_list[pci_device_count++];
    dev->bus         = bus;
    dev->slot        = slot;
    dev->func        = func;
    dev->vendor_id   = (uint16_t)(vendor_device & 0xFFFFu);
    dev->device_id   = (uint16_t)(vendor_device >> 16);
    dev->class_id    = (uint8_t)(reg08 >> 24);
    dev->subclass_id = (uint8_t)(reg08 >> 16);
    dev->prog_if     = (uint8_t)(reg08 >> 8);
    dev->encontrado  = true;
}

/* ---------------------------------------------------------------------------
   [5] VARRIMENTO
   
   1. le a funcao 0 do slot. Vazia -> salta o slot inteiro (8 leituras
      poupadas por slot vazio, que e' a esmagadora maioria).
   2. Header Type bit 7 = dispositivo multi-funcao -> varre 1..7.
   3. tabela cheia -> salta directo para os gerenciadores.
--------------------------------------------------------------------------- */
void pci_iniciar_barramento(void)
{
    pci_device_count = 0;

    for (int bus = 0; bus < 256; bus++) {
        for (int slot = 0; slot < 32; slot++) {

            uint8_t b = (uint8_t)bus;
            uint8_t s = (uint8_t)slot;

            /* funcao 0: existe? */
            uint32_t vd0 = pci_read_config_info(b, s, 0, 0x00);
            if ((vd0 & 0xFFFFu) == 0xFFFFu) continue;

            pci_registar(b, s, 0, vd0);
            if (pci_device_count >= MAX_PCI_DEVICES) goto tabela_cheia;

            /* multi-funcao?  Header Type (0x0C), bit 7 */
            uint32_t hdr = pci_read_config_info(b, s, 0, 0x0C);
            if (!(hdr & 0x00800000u)) continue;

            for (int func = 1; func < 8; func++) {
                uint8_t f = (uint8_t)func;
                uint32_t vd = pci_read_config_info(b, s, f, 0x00);
                if ((vd & 0xFFFFu) == 0xFFFFu) continue;

                pci_registar(b, s, f, vd);
                if (pci_device_count >= MAX_PCI_DEVICES) goto tabela_cheia;
            }
        }
    }

tabela_cheia:
    /* gerenciadores: leem a tabela ja preenchida.
       Correm SEMPRE, mesmo que a tabela tenha enchido. */
    ahci_pci_detectar_info();
    ehci_pci_init_info();
    xhci_pci_init_info();
    serial_pci_init_info();
}
