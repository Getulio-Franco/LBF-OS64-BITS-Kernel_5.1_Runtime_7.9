/* ============================================================================
   VP_CONFIG.H — LIMITES E GEOMETRIA DO VIDPLAY
   LBF-OS64  |  v1.0
   
   Separado do codigo para poder ajustar sem tocar na logica.
   Mesma convencao do WP_CONFIG.H do leitor de audio.
============================================================================ */

#ifndef VP_CONFIG_H
#define VP_CONFIG_H

#define CFG_NOME_APP   "VID PLAYER"
#define CFG_VERSAO     "1.0"

/* ---------------------------------------------------------------------------
   JANELA
   
   900x620: area de video 640x360 (16:9) mais painel direito de 220.
--------------------------------------------------------------------------- */
#define WIN_W       900
#define WIN_H       620

/* area util (dentro da moldura) */
#define GX          16
#define GY          40
#define GW          640
#define GH          540

/* area de desenho do video */
#define VID_X       (GX+8)
#define VID_Y       (GY+8)
#define VID_W       624
#define VID_H       352

/* lista de ficheiros, abaixo do video */
#define LIST_X      (GX+8)
#define LIST_Y      (VID_Y+VID_H+26)
#define LIST_W      624
#define LIST_LINHAS 5
#define LIST_LH     17

/* barra de transporte */
#define TRANS_X     (GX+8)
#define TRANS_Y     (LIST_Y+LIST_LINHAS*LIST_LH+10)
#define TRANS_W     624
#define TRANS_H     44

/* painel direito */
#define PX          (GX+GW+12)
#define PY          GY
#define PW          220

/* ---------------------------------------------------------------------------
   LIMITES DE FICHEIROS E FRAMES
--------------------------------------------------------------------------- */
#define VP_MAX_FICH     64
#define VP_NOME_MAX     64

/* frames de video no indice. 4500 = 5 min a 15 fps.
   Cada entrada 8 bytes -> 36 KB. */
#define VP_MAX_FRAMES   4500
#define VP_MAX_AUDIO    9000

/* tecto do video em RAM. 12 MB chega para ~1 min de MJPEG 320x180 q6.
   Acima disto usamos leitura por frame do disco. */
#define VP_RAM_MAX      (12u*1024u*1024u)

/* tecto do audio em RAM. 8 MB = ~45 s a 44.1k stereo 16-bit. */
#define VP_AUD_RAM_MAX  (8u*1024u*1024u)

/* ---------------------------------------------------------------------------
   AUDIO — identico ao WavPlay, saida fixa para o HDA
--------------------------------------------------------------------------- */
#define VP_SAIDA_HZ     48000
#define VP_BLOCO_FRAMES 1920            /* 40 ms */
#define VP_OUT_FRAMES   2048
#define VP_MAX_BLOCOS   2

/* bloco de carga: 32 KB, igual ao WavPlay */
#define VP_CARGA_BLOCO  (32u*1024u)

/* adiantamento inicial do ring */
#define VP_ARRANQUE_BLOCOS 3
#define VP_SOLUCO_MAX_MS   300u

/* ---------------------------------------------------------------------------
   DEBOUNCE — copiado do WavPlay v2.0, que ficou aprovado
--------------------------------------------------------------------------- */
#define CLIQUE_MS       220u
#define CLIQUE_DIST     12
#define ACAO_MS         200u

/* ---------------------------------------------------------------------------
   VELOCIDADE
--------------------------------------------------------------------------- */
#define VEL_MIN         25
#define VEL_MAX         200
#define VEL_PASSO       5
#define VEL_NORMAL        100

/* ---------------------------------------------------------------------------
   PALETA BASE
   
   As cores vivas vem do VP_RUNTIME.H (Cfg). Aqui ficam as estruturais.
--------------------------------------------------------------------------- */
#define COR_FUNDO       0x0A0E18
#define COR_PAINEL      0x101828
#define COR_VIDEO_BG    0x000000
#define COR_BORDA       0x304050
#define COR_TEXTO       0xC0D0E0
#define COR_TEXTO_DIM   0x607080
#define COR_OK          0x40E0A0
#define COR_AVISO       0xFFC040
#define COR_ERRO        0xFF6040

#endif /* VP_CONFIG_H */
