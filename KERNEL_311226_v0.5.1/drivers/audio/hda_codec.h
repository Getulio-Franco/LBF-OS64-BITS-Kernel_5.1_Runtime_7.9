/**
 * ============================================================================
 * HDA_CODEC.H — DESCOBERTA E CONFIGURACAO DO CODEC INTEL HDA
 * LBF-OS64  |  v2.0
 * ============================================================================
 *
 * ---------------------------------------------------------------------------
 * O QUE ESTE MODULO FAZ
 * ---------------------------------------------------------------------------
 * O codec HDA e uma arvore de WIDGETS (nodes). Para sair som precisamos
 * de encontrar e ligar tres coisas:
 *
 *   AFG (Audio Function Group)  o contentor dos widgets de audio
 *     |
 *     +-- DAC (Audio Output)    converte digital -> analogico
 *     |                         recebe o stream do DMA
 *     +-- PIN (Pin Complex)     a saida fisica (jack, speaker)
 *                               tem de estar ligado ao DAC certo
 *
 * A sequencia obrigatoria:
 *   1. Vendor ID (handshake — prova que o codec responde)
 *   2. Descobrir o AFG
 *   3. Varrer widgets, encontrar DAC e PIN com saida
 *   4. Power state D0 em todos
 *   5. PIN widget control: OUT enable (bit 6)
 *   6. EAPD se suportado (amplificador externo)
 *   7. Connection select: dizer ao PIN qual entrada escutar
 *   8. Amplificadores unmute com ganho
 *
 * Depois, o hda_dma_init chama hda_setup_dac_stream() para atribuir
 * stream tag e formato ao DAC. Sem isso o conversor nao sabe de que
 * stream ler — o DMA corre mas o codec ignora.
 *
 * ---------------------------------------------------------------------------
 * FORMATO DOS VERBOS
 * ---------------------------------------------------------------------------
 * Um verbo de 32 bits tem dois formatos, conforme o tamanho:
 *
 *   4-bit (verb <= 0xF):
 *     [31:28] CAD  [27:20] node  [19:16] verb  [15:0] payload
 *
 *   12-bit (verb > 0xF):
 *     [31:28] CAD  [27:20] node  [19:8] verb   [7:0] payload
 *
 * O CAD (codec address) e acrescentado pela camada CORB, nao aqui.
 * ============================================================================
 */

#ifndef HDA_CODEC_H
#define HDA_CODEC_H

#include <stdint.h>
#include <stdbool.h>
#include "hda_corb_rirb.h"
#include "drivers/video.h"

/* ============================================================================
   [1] DIAGNOSTICO
   
   HDA_CODEC_DBG      0 = silencioso (producao)
                      1 = regista cada fase da descoberta e configuracao
   
   HDA_CODEC_VERBOSE  1 = imprime CADA widget varrido (muito verboso,
                          util quando o DAC/PIN escolhido parece errado)
   
   HDA_CODEC_VERIFY   1 = le de volta os registos depois de configurar,
                          confirmando que o hardware aceitou
============================================================================ */

#define HDA_CODEC_DBG      0
#define HDA_CODEC_VERBOSE  0
#define HDA_CODEC_VERIFY   0

/* ============================================================================
   [2] PARAMETROS DO CODEC (verb GET_PARAMETER = 0xF00)
============================================================================ */

#define HDA_PAR_VENDOR_ID        0x00
#define HDA_PAR_REVISION_ID      0x02
#define HDA_PAR_NODE_COUNT       0x04   /* [31:16] start, [7:0] count */
#define HDA_PAR_FG_TYPE          0x05   /* [6:0] tipo: 0x01 = Audio */
#define HDA_PAR_WIDGET_CAP       0x09   /* [23:20] tipo de widget */
#define HDA_PAR_PIN_CAP          0x0C   /* bit4 = OUT, bit16 = EAPD */
#define HDA_PAR_AMP_CAP          0x0D
#define HDA_PAR_CONN_LIST        0x0E   /* bit7 = long form, [6:0] count */
#define HDA_PAR_POWER_STATE      0x0F

/* ============================================================================
   [3] VERBOS
============================================================================ */

/* --- SET de 4 bits (payload 16 bits) --- */
#define HDA_VERB_SET_FORMAT      0x2    /* formato do stream no conversor */
#define HDA_VERB_SET_AMP_GAIN    0x3    /* ganho/mute do amplificador */

/* --- GET de 12 bits (payload 8 bits) --- */
#define HDA_VERB_GET_FORMAT      0xA00
#define HDA_VERB_GET_CONNECT     0xF02  /* connection list entry */
#define HDA_VERB_GET_STREAM      0xF06  /* stream/channel do conversor */
#define HDA_VERB_GET_PIN_CTL     0xF07
#define HDA_VERB_GET_CONN_SEL    0xF01
#define HDA_VERB_GET_POWER       0xF05
#define HDA_VERB_GET_PARAM       0xF00

/* --- SET de 12 bits (payload 8 bits) --- */
#define HDA_VERB_SET_CONNECT     0x701  /* connection select no PIN */
#define HDA_VERB_SET_POWER_STATE 0x705
#define HDA_VERB_SET_STREAM      0x706  /* [7:4] stream, [3:0] channel */
#define HDA_VERB_SET_PIN_CTL     0x707
#define HDA_VERB_SET_EAPD        0x70C

/* ============================================================================
   [4] TIPOS DE WIDGET (bits 23:20 do WIDGET_CAP)
============================================================================ */

#define WIDGET_TYPE_AUDIO_OUTPUT 0x0   /* DAC */
#define WIDGET_TYPE_AUDIO_INPUT  0x1   /* ADC */
#define WIDGET_TYPE_AUDIO_MIXER  0x2
#define WIDGET_TYPE_AUDIO_SELECT 0x3
#define WIDGET_TYPE_PIN_COMPLEX  0x4
#define WIDGET_TYPE_POWER        0x5
#define WIDGET_TYPE_VOLUME_KNOB  0x6
#define WIDGET_TYPE_BEEP_GEN     0x7

/* ============================================================================
   [5] BITS DE CAPACIDADE E CONTROLE
============================================================================ */

/* PIN_CAP */
#define PIN_CAP_OUTPUT           (1u << 4)
#define PIN_CAP_INPUT            (1u << 5)
#define PIN_CAP_HEADPHONE        (1u << 2)
#define PIN_CAP_EAPD             (1u << 16)
#define PIN_CAP_HDMI             (1u << 24)

/* PIN widget control */
#define PIN_CTL_OUT_ENABLE       (1u << 6)
#define PIN_CTL_IN_ENABLE        (1u << 5)
#define PIN_CTL_HP_ENABLE        (1u << 7)
#define PIN_CTL_VREF_MASK        0x07u

/* SET_AMP_GAIN_MUTE payload (16 bits) */
#define AMP_SET_OUTPUT           (1u << 15)
#define AMP_SET_INPUT            (1u << 14)
#define AMP_SET_LEFT             (1u << 13)
#define AMP_SET_RIGHT            (1u << 12)
#define AMP_MUTE                 (1u << 7)
#define AMP_GAIN_MASK            0x7Fu

/* Payload composto usado no boot: output + ambos canais, sem mute.
   0xB000 = SET_OUTPUT | SET_LEFT | SET_RIGHT */
#define AMP_PAYLOAD_BOTH_OUT     0xB000u

/* ============================================================================
   [6] ESTRUTURA DO CODEC
============================================================================ */

typedef struct {
    hda_corb_rirb_t* ring;
    uint8_t  codec_addr;         /* CAD: 0..14 */
    uint32_t vendor_id;
    uint8_t  afg_node;
    uint8_t  dac_node;
    uint8_t  pin_node;
    bool     is_initialized;

    /* ---- diagnostico ---- */
    uint8_t  widgets_varridos;
    uint8_t  dacs_encontrados;
    uint8_t  pins_saida;
    uint8_t  conn_index_usado;
    bool     pin_foi_inventado;   /* fallback dac+1 usado */
    bool     eapd_aplicado;
    uint8_t  volume_actual;
    uint32_t verbs_enviados;
    uint32_t verbs_falhados;
} hda_codec_t;

/* ============================================================================
   [7] API PUBLICA
============================================================================ */

/* Constroi o verbo de 32 bits (sem o CAD, que a camada CORB acrescenta). */
uint32_t hda_make_verb(uint32_t node, uint32_t verb, uint32_t payload);

/* Descobre e configura o caminho de saida completo. */
bool hda_codec_init(hda_codec_t* codec_ctx, hda_corb_rirb_t* ring_ctx,
                    uint8_t codec_addr);

/* Atribui stream tag e formato ao DAC. Chamado pelo hda_dma_init. */
bool hda_setup_dac_stream(hda_codec_t* codec, uint8_t stream_id, uint16_t format);

/* Volume 0..100% nos amplificadores do DAC e do PIN. */
void hda_codec_set_volume(hda_codec_t* codec, uint8_t volume_percent);

/* Imprime o estado e le os registos do hardware para confirmar.
   Disponivel mesmo com DBG=0, para diagnostico pontual. */
void hda_codec_dump(const hda_codec_t* codec, const char* momento);

#endif /* HDA_CODEC_H */
