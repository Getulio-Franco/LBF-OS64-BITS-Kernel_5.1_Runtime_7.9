/**
 * ============================================================================
 * AHCI_MEM.H — GESTAO DE MEMORIA DAS PORTAS SATA
 * LBF-OS64  |  v2.3
 * ============================================================================
 *
 * ---------------------------------------------------------------------------
 * MAPA DA REGIAO
 * ---------------------------------------------------------------------------
 *   0x02000000  porta 0: CLB(1K) + FB(256) + 32 CT(256 cada)
 *   0x02100000  porta 1
 *   0x02200000  porta 2
 *   0x02300000  porta 3
 *   0x02080000  bounce buffer (dentro do espaco da porta 0, fora das tabelas)
 *
 * Total reservado: 4 MB + 64 KB de folga = 0x410000
 *
 * ---------------------------------------------------------------------------
 * [FIX v2.3] RESERVA EXPLICITA NO PMM
 * ---------------------------------------------------------------------------
 * Os logs do MEMTEST mostravam verificacao do HDA e do EHCI, mas NENHUMA
 * do AHCI. Se o PMM nao conhecia esta faixa, pmm_alloc_block() podia
 * devolve-la a outro modulo — que escreveria por cima da Command List.
 *
 * Sintoma compativel: "[AHCI] CTBA divergente" intermitente, sempre
 * durante carregamento de ELF (actividade intensa de disco + heap).
 *
 * ahci_mem_reservar_regiao() marca todos os blocos no PMM ANTES de
 * qualquer porta ser configurada.
 * ============================================================================
 */

#ifndef AHCI_MEM_H
#define AHCI_MEM_H

#include "ahci_reset.h"
#include <stdint.h>
#include <stdbool.h>

/* Base fisica/virtual da regiao segura (identity map cobre os 4 GB) */
#define AHCI_MEM_SAFE_BASE      0x02000000ULL

/* Espacamento por porta: 1 MB garante alinhamento de 4 KB */
#define AHCI_MEM_PORT_STRIDE    0x100000ULL

/* Maximo de portas suportadas pelo driver */
#define AHCI_MEM_MAX_PORTS      4

/* Bounce buffer: offset dentro do espaco da porta 0.
   Fica em 0x02080000, longe da CLB (0x02000000) e das CT (0x02002000+). */
#define AHCI_MEM_BOUNCE_OFF     0x80000ULL
#define AHCI_MEM_BOUNCE_PHYS    (AHCI_MEM_SAFE_BASE + AHCI_MEM_BOUNCE_OFF)

/* Tamanho total a reservar: 4 portas * 1 MB + 64 KB de folga */
#define AHCI_MEM_REGION_BYTES   (AHCI_MEM_PORT_STRIDE * AHCI_MEM_MAX_PORTS \
                                 + 0x10000ULL)

/* Layout interno de cada porta */
#define AHCI_MEM_CLB_OFF        0u       /* Command List: 1024 bytes */
#define AHCI_MEM_FB_OFF         4096u    /* FIS receive: 256 bytes   */
#define AHCI_MEM_CT_OFF         8192u    /* Command Tables: 32 * 256 */
#define AHCI_MEM_CT_STRIDE      256u

/**
 * @brief Reserva toda a regiao do AHCI no PMM e limpa-a.
 *
 * DEVE ser chamada ANTES de ahci_mem_configurar_porta().
 * Marca cada pagina de 4 KB como usada, para nenhum outro modulo
 * receber esta memoria via pmm_alloc_block().
 *
 * @return true se reservou e limpou, false se parametro invalido.
 */
bool ahci_mem_reservar_regiao(void);

/**
 * @brief Configura o Rebase de uma porta SATA activa.
 *
 * Para os motores, instala CLB/FB/CT, inicializa TODOS os campos dos
 * 32 command headers, e religa FRE + ST.
 *
 * @param port     Ponteiro volatil para os registadores da porta.
 * @param port_no  Numero fisico da porta (0..31).
 * @return true se o rebase foi bem-sucedido.
 */
bool ahci_mem_configurar_porta(volatile ahci_port_reg_t* port, int port_no);

/**
 * @brief Devolve o endereco fisico esperado da Command Table de um slot.
 *
 * Usado pelo ahci_cmd.c para verificar coerencia sem duplicar aritmetica.
 */
uint64_t ahci_mem_ct_phys(int port_no, int slot);

/**
 * @brief Devolve o endereco fisico esperado da Command List de uma porta.
 */
uint64_t ahci_mem_clb_phys(int port_no);

#endif /* AHCI_MEM_H */
