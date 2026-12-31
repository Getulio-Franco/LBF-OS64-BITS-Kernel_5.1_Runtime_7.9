/**
 * ============================================================================
 * EHCI_STORAGE.H — USB MASS STORAGE / BULK-ONLY TRANSPORT
 * LBF-OS64  |  v3.2
 * ============================================================================
 */

#ifndef EHCI_STORAGE_H
#define EHCI_STORAGE_H

#include <stdint.h>

/* ---------------------------------------------------------------------------
   CLASSE USB MASS STORAGE
--------------------------------------------------------------------------- */
#define USB_MSC_CLASS            0x08
#define USB_MSC_SUBCLASS_SCSI    0x06
#define USB_MSC_PROTO_BOT        0x50

/* ---------------------------------------------------------------------------
   ASSINATURAS BOT
--------------------------------------------------------------------------- */
#define CBW_SIGNATURE            0x43425355u   /* "USBC" */
#define CSW_SIGNATURE            0x53425355u   /* "USBS" */

/* ---------------------------------------------------------------------------
   COMANDOS SCSI
--------------------------------------------------------------------------- */
#define SCSI_CMD_INQUIRY          0x12
#define SCSI_CMD_TEST_UNIT_READY  0x00
#define SCSI_CMD_READ_CAPACITY_10 0x25
#define SCSI_CMD_READ_10          0x28
#define SCSI_CMD_WRITE_10         0x2A

/* ---------------------------------------------------------------------------
   DIRECCAO DO CBW
--------------------------------------------------------------------------- */
#define CBW_DIR_OUT               0x00
#define CBW_DIR_IN                0x80

/* ---------------------------------------------------------------------------
   ESTRUTURAS BOT
--------------------------------------------------------------------------- */

/* Command Block Wrapper — 31 bytes obrigatorios */
typedef struct {
    uint32_t signature;
    uint32_t tag;
    uint32_t data_transfer_len;
    uint8_t  flags;
    uint8_t  lun;
    uint8_t  cb_length;
    uint8_t  cb[16];
} __attribute__((packed)) ehci_cbw_t;

/* Command Status Wrapper — 13 bytes obrigatorios */
typedef struct {
    uint32_t signature;
    uint32_t tag;
    uint32_t data_residue;
    uint8_t  status;      /* 0=ok, 1=falha, 2=erro de fase */
} __attribute__((packed)) ehci_csw_t;

/* ---------------------------------------------------------------------------
   API
   
   dev_id : ID logico do SO (1 = D:, 2 = E:)
   addr   : endereco fisico USB (usado internamente)
--------------------------------------------------------------------------- */

int ehci_storage_init(uint8_t addr, uint32_t* out_max_lba,
                      uint32_t* out_block_size);

int ehci_storage_read_capacity(uint8_t addr, uint32_t* max_lba,
                               uint32_t* block_size);

int ehci_storage_read_sectors(uint8_t dev_id, uint32_t lba,
                              uint32_t count, void* buffer);

int ehci_storage_write_sectors(uint8_t dev_id, uint32_t lba,
                               uint32_t count, const void* buffer);

int ehci_enviar_bulk(uint8_t addr, uint8_t endpoint, void* data_buf,
                     uint32_t data_len, int direction_in);

#endif /* EHCI_STORAGE_H */
