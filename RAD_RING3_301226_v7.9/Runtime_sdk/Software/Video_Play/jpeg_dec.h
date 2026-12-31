/* ============================================================================
   JPEG_DEC.H — DECODER JPEG BASELINE SEQUENCIAL
   LBF-OS64  |  v1.0
   
   ---------------------------------------------------------------------------
   SUPORTADO
   ---------------------------------------------------------------------------
   Baseline sequencial (SOF0), Huffman, 8 bits por componente.
   1 componente  (grayscale)
   3 componentes (YCbCr) com subsampling 4:4:4, 4:2:2, 4:2:0
   
   E o que o ffmpeg produz com "-c:v mjpeg -pix_fmt yuvj420p".
   
   ---------------------------------------------------------------------------
   NAO SUPORTADO (recusa limpo, nao corrompe)
   ---------------------------------------------------------------------------
   Progressivo (SOF2), aritmetico, lossless, 12 bits,
   hierarquico, restart markers frequentes (suportados mas raros em MJPEG)
   
   ---------------------------------------------------------------------------
   CONTRATO
   ---------------------------------------------------------------------------
   jpeg_decode() recebe os bytes comprimidos e escreve RGB888 no buffer
   do caller. O buffer tem de ter largura*altura*3 bytes.
   
   Devolve 1 em sucesso, 0 em falha. Em falha o buffer fica indefinido.
   
   ---------------------------------------------------------------------------
   MEMORIA
   ---------------------------------------------------------------------------
   O contexto e grande (~110 KB): usar static ou heap, nunca na pilha.
   Os MCUs sao descodificados para buffers de componentes e depois
   convertidos linha a linha, sem alocar a imagem YCbCr inteira.
============================================================================ */

#ifndef JPEG_DEC_H
#define JPEG_DEC_H

#include <stdint.h>

#define JPEG_MAX_COMP     3
#define JPEG_MAX_BLOCOS   4      /* max H*V por componente (2x2) */

/* codigos de erro para diagnostico */
enum {
    JPEG_OK = 0,
    JPEG_ERR_SOI,           /* nao comeca com FFD8 */
    JPEG_ERR_SOF,           /* SOF ausente ou tipo nao suportado */
    JPEG_ERR_PRECISAO,      /* nao e 8 bits */
    JPEG_ERR_COMPONENTES,   /* numero de componentes invalido */
    JPEG_ERR_SAMPLING,      /* factores de sampling invalidos */
    JPEG_ERR_DHT,           /* tabela Huffman ausente ou invalida */
    JPEG_ERR_DQT,           /* tabela de quantizacao ausente */
    JPEG_ERR_SOS,           /* SOS ausente */
    JPEG_ERR_ENTROPY,       /* erro na descodificacao Huffman */
    JPEG_ERR_DIMENSAO,      /* dimensoes fora do limite */
    JPEG_ERR_BUFFER         /* buffer de saida insuficiente */
};

typedef struct {
    uint32_t largura;
    uint32_t altura;
    int      n_comp;
    int      ultimo_erro;
} jpeg_info_t;

/**
 * @brief Le apenas os headers e devolve as dimensoes.
 *        Rapido, nao descodifica. Util para validar antes de alocar.
 */
int jpeg_probe(const uint8_t* data, uint32_t size, jpeg_info_t* out);

/**
 * @brief Descodifica para RGB888.
 *
 * @param data    Bytes do JPEG completo (SOI ... EOI)
 * @param size    Tamanho em bytes
 * @param rgb     Saida, largura*altura*3 bytes
 * @param rgb_cap Capacidade do buffer de saida
 * @param info    Saida opcional com dimensoes e erro. Pode ser NULL.
 * @return 1 sucesso, 0 falha (ver info->ultimo_erro)
 */
int jpeg_decode(const uint8_t* data, uint32_t size,
                uint8_t* rgb, uint32_t rgb_cap, jpeg_info_t* info);

/** @brief Texto curto do codigo de erro, para mensagens. */
const char* jpeg_erro_str(int err);

#endif /* JPEG_DEC_H */
