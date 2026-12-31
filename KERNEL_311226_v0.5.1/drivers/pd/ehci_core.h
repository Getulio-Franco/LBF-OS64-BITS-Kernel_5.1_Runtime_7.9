/* ============================================================================
   EHCI_CORE.H — USB 2.0 HOST CONTROLLER
   LBF-OS64 · drivers/pd
   
   ---------------------------------------------------------------------------
   PAPEL
   ---------------------------------------------------------------------------
   Controlador EHCI: reset, portas, lista assincrona, transferencias de
   controlo. O bulk (mass storage) esta em ehci_storage.c e partilha o
   mesmo bloco DMA e a mesma trava.
   
   ---------------------------------------------------------------------------
   MEMORIA DMA
   
   Bloco fixo em 0x04000000 (64 MB), head em 0x04001000. Reservado no PMM
   no arranque. Nenhuma transferencia aloca ou mapeia.
   
   ---------------------------------------------------------------------------
   CONTEXTO
   
   O bloco esta no identity map do kernel. Chamadas vindas de Ring 3 podem
   ter outro CR3, por isso ehci_ctx_begin() troca para PML4_ADDR com cli,
   e ehci_ctx_end() restaura CR3 e RFLAGS.
============================================================================ */

#ifndef EHCI_CORE_H
#define EHCI_CORE_H

#include <stdint.h>
#include <stdbool.h>

/* ============================================================================
   [1] CONSTANTES DE TEMPO USB
   
   Microsegundos aproximados, conforme a especificacao.
============================================================================ */

#define EHCI_RESET_DELAY_MS         50      /* pulso de reset */
#define EHCI_TRSTRCY_DELAY_MS       10      /* reset recovery */
#define EHCI_PORT_RESET_RECOVERY    200000  /* ~200 ms recovery */
#define EHCI_SETUP_RETRIES          3

/* ============================================================================
   [2] ESTADO DA PORTA (PORTSC)
============================================================================ */

#define EHCI_PORT_CONNECTED         (1 << 0)
#define EHCI_PORT_ENABLE            (1 << 2)
#define EHCI_PORT_RESET             (1 << 8)
#define EHCI_PORT_SUSPEND           (1 << 12)
#define EHCI_PORT_POWER             (1 << 12)
#define EHCI_PORT_OWNER             (1 << 13)
#define EHCI_PORT_CHANGE_CONNECT    (1 << 17)
#define EHCI_PORT_CHANGE_ENABLE     (1 << 18)
#define EHCI_PORT_LINE_STATUS       (3 << 10)

/* ============================================================================
   [3] ENDERECOS USB
============================================================================ */

#define USB_DEVICE_ADDRESS_DEFAULT  0
#define USB_DEVICE_ADDRESS_MAX      127

/* ============================================================================
   [4] TOKEN DO qTD
   
   PIDs de 2 bits. DATA0/DATA1 seleccionam o toggle.
============================================================================ */

#define EHCI_PID_OUT                0x00
#define EHCI_PID_IN                 0x01
#define EHCI_PID_SETUP              0x02

#define EHCI_T_DATA0                (0U << 31)
#define EHCI_T_DATA1                (1U << 31)
#define EHCI_T_IOC                  (1 << 15)   /* Interrupt On Complete */
#define EHCI_T_ACTIVE               (1 << 7)
#define EHCI_T_HALTED               (1 << 6)
#define EHCI_T_XACTERR              (1 << 3)

/* ============================================================================
   [5] TIMEOUTS DE TRANSFERENCIA
   
   O valor antigo (EHCI_TRANSFER_TIMEOUT = 10000000 iteracoes, cada uma
   com ehci_wait_ms(1)) dava ~10000 segundos. Um dispositivo mudo prendia
   o chamador praticamente para sempre.
   
   Agora medimos TEMPO REAL com timer_get_ticks(), independente da
   calibracao do spin loop.
   
   Controlo: SET_ADDRESS e GET_DESCRIPTOR respondem em poucos ms.
   Bulk:     um pendrive pode demorar a acordar no primeiro comando SCSI,
             por isso a margem e maior.
============================================================================ */

#define EHCI_CTRL_TIMEOUT_MS        500u
#define EHCI_BULK_TIMEOUT_MS        2000u

#ifdef PIT_HZ
#define EHCI_CTRL_TIMEOUT_TICKS ((uint64_t)(EHCI_CTRL_TIMEOUT_MS * PIT_HZ / 1000u))
#define EHCI_BULK_TIMEOUT_TICKS ((uint64_t)(EHCI_BULK_TIMEOUT_MS * PIT_HZ / 1000u))
#else
/* sem constante de frequencia exposta: assume ~1000 Hz.
   O log do arranque mostrava PIT 1004 Hz, portanto ticks ≈ ms. */
#define EHCI_CTRL_TIMEOUT_TICKS ((uint64_t)EHCI_CTRL_TIMEOUT_MS)
#define EHCI_BULK_TIMEOUT_TICKS ((uint64_t)EHCI_BULK_TIMEOUT_MS)
#endif

/* ============================================================================
   [6] ESTRUTURAS DE HARDWARE
   
   Layout exacto da especificacao. packed + aligned(32) porque o
   controlador le estes descritores por DMA.
============================================================================ */

/* Queue Element Transfer Descriptor — 32 bytes */
typedef struct ehci_qtd {
    volatile uint32_t next_qtd;      /* endereco fisico do proximo */
    volatile uint32_t alt_next_qtd;  /* alternativo em erro/short */
    volatile uint32_t token;         /* status, bytes, PID, toggle */
    volatile uint32_t buffer[5];     /* paginas fisicas, ate 4 KB cada */
} __attribute__((packed, aligned(32))) ehci_qtd_t;

/* Queue Head — cabecalho + overlay de 32 bytes */
typedef struct ehci_qh {
    volatile uint32_t horizontal_link;
    volatile uint32_t endpoint_char;
    volatile uint32_t endpoint_caps;
    volatile uint32_t current_qtd;
    ehci_qtd_t        overlay;
} __attribute__((packed, aligned(32))) ehci_qh_t;

/* Pacote SETUP — 8 bytes */
typedef struct {
    uint8_t  bmRequestType;
    uint8_t  bRequest;
    uint16_t wValue;
    uint16_t wIndex;
    uint16_t wLength;
} __attribute__((packed)) usb_setup_packet_t;

/* Device Descriptor — 18 bytes */
typedef struct {
    uint8_t  bLength;
    uint8_t  bDescriptorType;
    uint16_t bcdUSB;
    uint8_t  bDeviceClass;
    uint8_t  bDeviceSubClass;
    uint8_t  bDeviceProtocol;
    uint8_t  bMaxPacketSize0;
    uint16_t idVendor;
    uint16_t idProduct;
    uint16_t bcdDevice;
    uint8_t  iManufacturer;
    uint8_t  iProduct;
    uint8_t  iSerialNumber;
    uint8_t  bNumConfigurations;
} __attribute__((packed)) usb_device_descriptor_t;

/* ============================================================================
   [7] BLOCO PERMANENTE DE DMA
   
   Chamar ehci_dma_alloc() UMA VEZ no bringup, antes de init_async_list.
   Depois disso nenhuma transferencia chama pmm_alloc_block nem
   vmm_map_area.
============================================================================ */

int  ehci_dma_alloc(void);
int  ehci_dma_get(uint32_t* out_phys, void** out_virt);

/* ============================================================================
   [8] TRAVA DO BLOCO COMPARTILHADO
   
   O core (controlo) e o storage (bulk) partilham o bloco. A trava
   serializa o acesso.
============================================================================ */

int  ehci_async_lock(void);
void ehci_async_unlock(void);

/* ============================================================================
   [9] TEMPO
============================================================================ */

void ehci_wait_ms(uint32_t ms);

/* ============================================================================
   [10] CONTROLADOR E PORTAS
============================================================================ */

int ehci_core_init(void);
int ehci_detectar_dispositivos(void);
int ehci_reset_porta(uint8_t porta_idx);
int ehci_reset_porta_idx(uint8_t porta_idx);
int ehci_init_async_list(void);

/* ============================================================================
   [11] TRANSFERENCIAS E ENUMERACAO
============================================================================ */

int ehci_enviar_controle(uint8_t addr, usb_setup_packet_t* setup,
                         void* data_buf, uint16_t data_len);

int ehci_set_address(uint8_t old_addr, uint8_t new_addr);
int ehci_ler_identificacao(void);
int ehci_ler_identificacao_addr(uint8_t new_addr);

/* ============================================================================
   [12] BRINGUP DO BARRAMENTO — CONTEXTO DE KERNEL
   
   O trabalho fisico (PCI, core reset, DMA, async list, reset de porta,
   enumeracao) era feito dentro de SYS_SET_DRIVE numa syscall Ring 3,
   com MMIO e esperas longas sob o CR3 do processo. Agora corre blindado
   e idempotente, separado do mount por unidade.
============================================================================ */

int     ehci_bus_ready(void);
void    ehci_bus_retry(void);
uint8_t ehci_bus_addr(void);

/* ============================================================================
   [13] DIAGNOSTICO
============================================================================ */

void ehci_dump_qh(const char* name, ehci_qh_t* qh);
void ehci_dump_qtd(const char* name, ehci_qtd_t* qtd);
void ehci_dump_stats(void);

/* ============================================================================
   [14] UTILITARIOS
============================================================================ */

static inline uint32_t ehci_ptr_to_32(void* ptr) {
    return (uint32_t)(uint64_t)ptr;
}

#endif /* EHCI_CORE_H */
