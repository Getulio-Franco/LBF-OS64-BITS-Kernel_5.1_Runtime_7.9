/* ============================================================================
   SN_CONFIG.H — PAINEL DE CONTROLO (limites de compilacao)
   
   SNAKE LBF  ·  base LBF-OS v3.0
   
   Unico ficheiro a mexer para mudar o jogo base.
   O menu de runtime escolhe DENTRO destes limites.
   
   NAO depende de mais nada. Incluido no topo do snake.c.
============================================================================ */
#ifndef SN_CONFIG_H
#define SN_CONFIG_H

/* ---------------------------------------------------------------------------
   [1] IDENTIDADE
--------------------------------------------------------------------------- */
#define CFG_VERSAO          "3.0"
#define CFG_NOME_JOGO       "SNAKE LBF"

/* ---------------------------------------------------------------------------
   [2] GEOMETRIA DA JANELA E DO TABULEIRO
--------------------------------------------------------------------------- */
#define WIN_W       900
#define WIN_H       680

#define GX          20
#define GY          60
#define GW          640
#define GH          560

#define PX          (GX + GW + 20)
#define PY          GY
#define PW          (WIN_W - PX - 20)

#define TILE        20
#define COLS        32
#define ROWS        28

/* ---------------------------------------------------------------------------
   [3] LIMITES DE ENTIDADES
--------------------------------------------------------------------------- */
#define SN_MAX_CORPO    240
#define SN_MAX_PARTS    140
#define SN_N_FASES      8

/* ---------------------------------------------------------------------------
   [4] VELOCIDADE
   
   passo = frames entre movimentos da cobra. Menor = mais rapido.
--------------------------------------------------------------------------- */
#define CFG_DEF_PASSO_INI   45      /* x10: 70 = 7.0 frames */
#define CFG_PASSO_MIN       20
#define CFG_PASSO_MAX       90

#define CFG_PASSO_POR_FASE  45      /* x100: 0.45 descontado por fase */
#define CFG_PASSO_PISO      2      /* x10: limite inferior absoluto */

/* ---------------------------------------------------------------------------
   [5] VIDAS E META
--------------------------------------------------------------------------- */
#define CFG_DEF_VIDAS       3
#define CFG_VIDAS_MIN       1
#define CFG_VIDAS_MAX       9

#define CFG_DEF_META_BASE   10      /* coletas na fase 1 */
#define CFG_META_POR_FASE   2

/* ---------------------------------------------------------------------------
   [6] VOLUMES DEFAULT (0..100)
--------------------------------------------------------------------------- */
#define CFG_VOL_COME        70
#define CFG_VOL_DOURADA     85
#define CFG_VOL_PODER       80
#define CFG_VOL_ESCUDO      75
#define CFG_VOL_MORTE       90
#define CFG_VOL_FASE        85
#define CFG_VOL_COMBO       70
#define CFG_VOL_MUSICA      40

/* ---------------------------------------------------------------------------
   [7] COR DA COBRA (paleta esta em SN_RUNTIME.H)
--------------------------------------------------------------------------- */
#define CFG_CORES_MAX       12
#define CFG_DEF_COR         0

/* ---------------------------------------------------------------------------
   [8] DIFICULDADE
   
   1 FACIL    cobra lenta, mais vidas uteis, poderes duram mais
   2 NORMAL   o equilibrio classico
   3 DIFICIL  cobra rapida, menos margem, poderes curtos
--------------------------------------------------------------------------- */
#define CFG_DIF_MAX         3
#define CFG_DEF_DIFICULDADE 2

#define CFG_DIF1_PASSO      125     /* % do passo (maior = lento) */
#define CFG_DIF1_PODER      140     /* % da duracao dos poderes */
#define CFG_DIF1_META       80      /* % da meta de coletas */

#define CFG_DIF2_PASSO      100
#define CFG_DIF2_PODER      100
#define CFG_DIF2_META       100

#define CFG_DIF3_PASSO      78
#define CFG_DIF3_PODER      70
#define CFG_DIF3_META       125

/* ---------------------------------------------------------------------------
   [9] FASE INICIAL
--------------------------------------------------------------------------- */
#define CFG_DEF_FASE_INI    1

/* ---------------------------------------------------------------------------
   [10] TIMINGS
--------------------------------------------------------------------------- */
#define CFG_PODER_FRAMES    600
#define CFG_COMBO_JANELA    120
#define CFG_CONTAGEM_FRAMES 40

/* ---------------------------------------------------------------------------
   [11] VISUAL
--------------------------------------------------------------------------- */
#define CFG_DEF_GRADE       1
#define CFG_DEF_PARTICULAS  1
#define CFG_DEF_INTERPOL    1       /* interpolacao suave entre celulas */
#define CFG_DEF_FINAL_RICO  1

/* ---------------------------------------------------------------------------
   [12] AUDIO — constantes do mixer HDA
--------------------------------------------------------------------------- */
#define CFG_MIX_FRAMES      1920    /* 40 ms por bloco */
#define CFG_MIX_PERIODO_MS  45      /* 89% do consumo */
#define CFG_MIX_MAX_BLOCOS  2
#define CFG_SFX_MAX         15000
#define CFG_EV_SLOTS        5
#define CFG_MUS_FRAMES      192000  /* 4 s — cabe o tema inteiro */
#define CFG_HDA_CHUNK       4096

/* ---------------------------------------------------------------------------
   [13] MENU
--------------------------------------------------------------------------- */
#define CFG_MENU_LARGA_AUTO 1
#define CFG_MENU_FUNDO_COR  0x0C1424
#define CFG_MENU_BORDA_COR  0x40FF80
#define CFG_CFG_BORDA_COR   0x40A0E0

/* ---------------------------------------------------------------------------
   [14] PERSISTENCIA / DEPURACAO
--------------------------------------------------------------------------- */
#define CFG_FILE            "SNAKE.CFG"
#define CFG_HS_FILE         "SNAKE.DAT"
#define CFG_MAGIC           0x534E4346u
#define CFG_DEBUG           0
#define CFG_SEM_AUDIO       0

#endif /* SN_CONFIG_H */
