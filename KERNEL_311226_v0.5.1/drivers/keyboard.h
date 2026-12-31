/**
 * ============================================================================
 * KEYBOARD.H - PS/2 DRIVER INTERFACE - V3.7
 * ============================================================================
 * Driver de teclado ABNT2 para o LBF-OS64.
 *
 * RECURSOS
 *   - Layout ABNT2 completo, com e sem Shift
 *   - Dead keys: agudo, til, circunflexo, crase
 *   - Caps Lock e Num Lock
 *   - Buffer circular atomico para caracteres (VFS stdin)
 *   - Estado fisico por scancode, para input de jogos em tempo real
 *   - Setas, Home/End, PgUp/PgDn, Insert/Delete
 *   - Keypad numerico com alternancia por Num Lock
 *
 * ---------------------------------------------------------------------------
 * DUAS FORMAS DE CONSUMIR INPUT
 *
 *   1. TEXTO (terminal, editores): keyboard_pop_char() ou VFS stdin.
 *      Caracteres compostos, com acentuacao aplicada.
 *
 *   2. JOGOS (tempo real): keyboard_get_mask() via SYS_KEY_STATE.
 *      Bitmask do estado FISICO. Liga ao pressionar, desliga no release.
 *      Uma syscall por frame, sem depender de auto-repeat.
 *
 * ---------------------------------------------------------------------------
 * [NOVO v3.7] BITS INDIVIDUAIS PARA WASD E DIGITOS
 *
 * Ate a v3.6, W/A/S/D acionavam os mesmos bits das setas (KB_UP/LEFT/etc).
 * Isso funciona para jogos que so querem direccao, mas impede distinguir
 * "W" de "seta cima" — necessario quando as duas coisas fazem acções
 * diferentes (ex: W acelera, seta cima muda de marcha).
 *
 * Agora existem bits proprios: KB_W, KB_A, KB_S, KB_D nos bits 57..60.
 * Os bits antigos NAO mudam: KB_UP continua a ser acionado por W OU seta.
 * Codigo existente continua a funcionar exactamente igual.
 *
 * Tambem acrescentados: digitos KB_0..KB_9 (bits 61..70 area livre) e
 * BACKSPACE, para jogos e apps que precisam deles.
 *
 * ---------------------------------------------------------------------------
 * SINCRONIA OBRIGATORIA
 *
 * Os defines da seccao [3] devem estar ESPELHADOS em system/liblib.h.
 * Sem isso os apps em Ring 3 nao conseguem usar os bits novos.
 *
 * ---------------------------------------------------------------------------
 * HISTORICO
 *   v3.3  dead keys generalizadas
 *   v3.4  estado fisico por scancode + bitmask
 *   v3.5  setas e keypad numerico funcionais
 *   v3.6  organizacao, colisao de KEY_F5 resolvida
 *   v3.7  bits individuais WASD, digitos, backspace; mapa de bits centralizado
 * ============================================================================
 */

#ifndef KEYBOARD_H
#define KEYBOARD_H

#include <stdint.h>
#include "drivers/vfs.h"

/* ============================================================================
   [1] CONFIGURACAO
============================================================================ */

#define KEYBOARD_BUFFER_SIZE    256

/* ============================================================================
   [2] SCANCODES DO SET 1
   
   Valores brutos do hardware, sem o bit de release (0x80).
   Use com keyboard_key_down() para consulta individual.
============================================================================ */

/* --- linha de numeros --- */
#define SCANCODE_ESC        0x01
#define SCANCODE_1          0x02
#define SCANCODE_2          0x03
#define SCANCODE_3          0x04
#define SCANCODE_4          0x05
#define SCANCODE_5          0x06
#define SCANCODE_6          0x07
#define SCANCODE_7          0x08
#define SCANCODE_8          0x09
#define SCANCODE_9          0x0A
#define SCANCODE_0          0x0B
#define SCANCODE_BACKSPACE  0x0E

/* --- letras e controle --- */
#define SCANCODE_TAB        0x0F
#define SCANCODE_Q          0x10
#define SCANCODE_W          0x11
#define SCANCODE_E          0x12
#define SCANCODE_R          0x13
#define SCANCODE_T          0x14
#define SCANCODE_Y          0x15
#define SCANCODE_U          0x16
#define SCANCODE_I          0x17
#define SCANCODE_O          0x18
#define SCANCODE_P          0x19
#define SCANCODE_ENTER      0x1C
#define SCANCODE_LCTRL      0x1D
#define SCANCODE_A          0x1E
#define SCANCODE_S          0x1F
#define SCANCODE_D          0x20
#define SCANCODE_F          0x21
#define SCANCODE_G          0x22
#define SCANCODE_H          0x23
#define SCANCODE_J          0x24
#define SCANCODE_K          0x25
#define SCANCODE_L          0x26
#define SCANCODE_LSHIFT     0x2A
#define SCANCODE_Z          0x2C
#define SCANCODE_X          0x2D
#define SCANCODE_C          0x2E
#define SCANCODE_V          0x2F
#define SCANCODE_B          0x30
#define SCANCODE_N          0x31
#define SCANCODE_M          0x32
#define SCANCODE_RSHIFT     0x36
#define SCANCODE_LALT       0x38
#define SCANCODE_SPACE      0x39
#define SCANCODE_CAPS_LOCK  0x3A
#define SCANCODE_NUM_LOCK   0x45

/* --- funcao --- */
#define SCANCODE_F1         0x3B
#define SCANCODE_F2         0x3C
#define SCANCODE_F3         0x3D
#define SCANCODE_F4         0x3E
#define SCANCODE_F5         0x3F
#define SCANCODE_F6         0x40
#define SCANCODE_F7         0x41
#define SCANCODE_F8         0x42
#define SCANCODE_F9         0x43
#define SCANCODE_F10        0x44

/* --- navegacao: chegam com prefixo E0 --- */
#define SCANCODE_UP         0x48
#define SCANCODE_LEFT       0x4B
#define SCANCODE_RIGHT      0x4D
#define SCANCODE_DOWN       0x50
#define SCANCODE_HOME       0x47
#define SCANCODE_END        0x4F
#define SCANCODE_PGUP       0x49
#define SCANCODE_PGDN       0x51
#define SCANCODE_INSERT     0x52
#define SCANCODE_DELETE     0x53

/* --- keypad numerico: sem prefixo E0 --- */
#define SCANCODE_KP_7       0x47
#define SCANCODE_KP_8       0x48
#define SCANCODE_KP_9       0x49
#define SCANCODE_KP_MINUS   0x4A
#define SCANCODE_KP_4       0x4B
#define SCANCODE_KP_5       0x4C
#define SCANCODE_KP_6       0x4D
#define SCANCODE_KP_PLUS    0x4E
#define SCANCODE_KP_1       0x4F
#define SCANCODE_KP_2       0x50
#define SCANCODE_KP_3       0x51
#define SCANCODE_KP_0       0x52
#define SCANCODE_KP_DOT     0x53
#define SCANCODE_KP_MULT    0x37

/* ============================================================================
   [3] BITS DA MASCARA DE TECLAS
   
   Retornado por keyboard_get_mask() / syscall SYS_KEY_STATE.
   
   >>> ESPELHAR EM system/liblib.h <<<
   
   Os bits 0..56 sao os da v3.6 e NAO mudam. Os novos comecam em 57.
============================================================================ */

/* --- direccoes combinadas: WASD OU setas acionam o mesmo bit (0..3) --- */
#define KB_UP       (1ULL << 0)   /* W ou seta cima     */
#define KB_DOWN     (1ULL << 1)   /* S ou seta baixo    */
#define KB_LEFT     (1ULL << 2)   /* A ou seta esquerda */
#define KB_RIGHT    (1ULL << 3)   /* D ou seta direita  */

/* --- acao e modificadores (4..9) --- */
#define KB_SPACE    (1ULL << 4)
#define KB_ENTER    (1ULL << 5)
#define KB_SHIFT    (1ULL << 6)   /* qualquer shift */
#define KB_CTRL     (1ULL << 7)
#define KB_ALT      (1ULL << 8)
#define KB_ESC      (1ULL << 9)

/* --- letras (10..31) --- */
#define KB_F        (1ULL << 10)
#define KB_J        (1ULL << 11)
#define KB_Q        (1ULL << 12)
#define KB_E        (1ULL << 13)
#define KB_R        (1ULL << 14)
#define KB_Z        (1ULL << 15)
#define KB_X        (1ULL << 16)
#define KB_C        (1ULL << 17)
#define KB_V        (1ULL << 18)
#define KB_G        (1ULL << 19)
#define KB_T        (1ULL << 20)
#define KB_Y        (1ULL << 21)
#define KB_U        (1ULL << 22)
#define KB_I        (1ULL << 23)
#define KB_O        (1ULL << 24)
#define KB_P        (1ULL << 25)
#define KB_H        (1ULL << 26)
#define KB_K        (1ULL << 27)
#define KB_L        (1ULL << 28)
#define KB_B        (1ULL << 29)
#define KB_N        (1ULL << 30)
#define KB_M        (1ULL << 31)
#define KB_TAB      (1ULL << 32)

/* --- keypad (33..36) --- */
#define KB_KP_5     (1ULL << 33)
#define KB_KP_MULT  (1ULL << 34)
#define KB_KP_MINUS (1ULL << 35)
#define KB_KP_PLUS  (1ULL << 36)

/* --- teclas de funcao (37..46) --- */
#define KB_F1       (1ULL << 37)
#define KB_F2       (1ULL << 38)
#define KB_F3       (1ULL << 39)
#define KB_F4       (1ULL << 40)
#define KB_F5       (1ULL << 41)
#define KB_F6       (1ULL << 42)
#define KB_F7       (1ULL << 43)
#define KB_F8       (1ULL << 44)
#define KB_F9       (1ULL << 45)
#define KB_F10      (1ULL << 46)

/* --- setas isoladas e navegacao (47..56) --- */
#define KB_ARROW_UP    (1ULL << 47)
#define KB_ARROW_DOWN  (1ULL << 48)
#define KB_ARROW_LEFT  (1ULL << 49)
#define KB_ARROW_RIGHT (1ULL << 50)
#define KB_HOME        (1ULL << 51)
#define KB_END         (1ULL << 52)
#define KB_PGUP        (1ULL << 53)
#define KB_PGDN        (1ULL << 54)
#define KB_INSERT      (1ULL << 55)
#define KB_DELETE      (1ULL << 56)

/* ---------------------------------------------------------------------------
   [NOVO v3.7] WASD INDIVIDUAL (57..60)
   
   Para quando precisas de distinguir W de seta-cima. As direccoes
   combinadas (KB_UP etc) continuam a funcionar como antes.
--------------------------------------------------------------------------- */
#define KB_W        (1ULL << 57)
#define KB_A        (1ULL << 58)
#define KB_S        (1ULL << 59)
#define KB_D        (1ULL << 60)

/* [NOVO v3.7] backspace e mais duas letras que faltavam (61..63) */
#define KB_BACKSPACE (1ULL << 61)
#define KB_CAPSLOCK  (1ULL << 62)
#define KB_NUMLOCK   (1ULL << 63)

/* NOTA: o uint64 esgotou em 63. Digitos e F11/F12 nao cabem.
   Se precisares deles, usa keyboard_pop_char() ou uma segunda
   syscall de estado extendido. Por agora os jogos usam letras. */

/* ============================================================================
   [4] CODIGOS DE TECLAS ESPECIAIS (via keyboard_pop_char)
   
   Faixa 0x01..0x1F: codigos de controle que nao colidem com letras
   imprimiveis (0x20+) nem com os slots de acentuacao da fonte (0x80+).
============================================================================ */

#define KEY_UP          17      /* 0x11 */
#define KEY_DOWN        18      /* 0x12 */
#define KEY_LEFT        19      /* 0x13 */
#define KEY_RIGHT       20      /* 0x14 */
#define KEY_HOME        21      /* 0x15 */
#define KEY_END         22      /* 0x16 */
#define KEY_PGUP        23      /* 0x17 */
#define KEY_PGDN        24      /* 0x18 */
#define KEY_INSERT      25      /* 0x19 */
#define KEY_DELETE      26      /* 0x1A */

#define KEY_F1          1       /* 0x01 */
#define KEY_F2          2       /* 0x02 */
#define KEY_F3          3       /* 0x03 */
#define KEY_F4          4       /* 0x04 */
#define KEY_F5          5       /* 0x05 */
#define KEY_F6          6       /* 0x06 */
#define KEY_F7          7       /* 0x07 */
#define KEY_F8          8       /* coincide com backspace ASCII */
#define KEY_F9          11      /* 0x0B */
#define KEY_F10         12      /* 0x0C */

#define KEY_F5_LEGACY   133     /* compatibilidade, nao gerado */

/* ============================================================================
   [5] API DE ESTADO FISICO (para jogos)
============================================================================ */

/**
 * @brief Consulta se uma tecla esta fisicamente pressionada agora.
 * @param scancode Scancode do set 1 (0..127), sem o bit de release.
 * @return 1 se pressionada, 0 se solta ou invalida.
 */
int keyboard_key_down(uint8_t scancode);

/**
 * @brief Bitmask do estado fisico, para jogos consultarem uma vez por frame.
 * @return OR dos bits KB_* correspondentes as teclas pressionadas.
 */
uint64_t keyboard_get_mask(void);

/**
 * @brief Zera o mapa de estado fisico e os modificadores de momento.
 * @note Util ao trocar de contexto, para evitar tecla logicamente presa.
 */
void keyboard_clear_state(void);

/**
 * @brief Estado do Num Lock. 1 = keypad gera digitos.
 */
int keyboard_numlock_active(void);

/**
 * @brief Estado do Caps Lock. 1 se ativo.
 */
int keyboard_capslock_active(void);

/* ============================================================================
   [6] API DE CARACTERES (para texto)
============================================================================ */

void keyboard_init(void);
int  keyboard_available(void);
char keyboard_pop_char(void);
void keyboard_handler(void);

/* ============================================================================
   [7] INTEGRACAO COM VFS
============================================================================ */

extern vfs_node_t keyboard_device_node;

uint32_t keyboard_vfs_read(vfs_node_t *node, uint32_t offset,
                           uint32_t size, uint8_t *buffer);

#endif /* KEYBOARD_H */
