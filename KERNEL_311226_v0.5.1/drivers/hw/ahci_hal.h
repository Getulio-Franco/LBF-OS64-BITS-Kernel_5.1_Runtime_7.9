/**
 * ============================================================================
 * AHCI_HAL.H - CAMADA DE ABSTRACAO SATA (v2.4)
 * ============================================================================
 *
 * Convencao de retorno: 0 = sucesso, negativo = erro.
 * O storage.c traduz para 1 = sucesso antes de expor ao resto do sistema.
 *
 * dev_id e o INDICE LOGICO do disco na ordem de deteccao, nao o numero
 * da porta fisica. Com um disco (o caso actual) dev_id=0 serve.
 * ============================================================================
 */

#ifndef AHCI_HAL_H
#define AHCI_HAL_H

#include <stdint.h>
#include <stdbool.h>

/**
 * @brief Inicializa o subsistema SATA/AHCI: PCI, ABAR, reserva de memoria,
 *        reset global, COMRESET e configuracao de cada porta com disco.
 * @return true se ha pelo menos um disco pronto.
 */
bool ahci_hal_inicializar(void);

/**
 * @brief Le sectores de um disco SATA.
 * @param dev_id Indice logico (0 para o primeiro disco detectado).
 * @param lba    Sector logico inicial.
 * @param count  Quantidade de sectores de 512 bytes.
 * @param buffer Destino virtual. Deve ser visivel no CR3 activo.
 * @return 0 sucesso, -1 dispositivo invalido, -2 argumentos, -3 erro de I/O.
 */
int ahci_hal_ler(uint8_t dev_id, uint64_t lba, uint32_t count, void* buffer);

/**
 * @brief Escreve sectores num disco SATA. Mesmos parametros e retornos.
 */
int ahci_hal_escrever(uint8_t dev_id, uint64_t lba, uint32_t count,
                      const void* buffer);

/**
 * @brief Quantos discos foram detectados e estao prontos.
 */
int ahci_hal_total_discos(void);

/**
 * @brief Numero da porta fisica de um disco logico, ou -1 se invalido.
 *        Util para diagnostico.
 */
int ahci_hal_porta_de(uint8_t dev_id);

#endif /* AHCI_HAL_H */
