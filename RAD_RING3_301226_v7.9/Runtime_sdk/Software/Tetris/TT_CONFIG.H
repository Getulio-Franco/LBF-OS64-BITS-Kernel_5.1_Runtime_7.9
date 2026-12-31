/* ============================================================================
   TT_CONFIG.H — PAINEL DE CONTROLO (limites de compilacao)
   
   TETRIS LBF  ·  base LBF-OS v3.0
   
   Unico ficheiro a mexer para mudar o jogo base.
   O menu de runtime escolhe DENTRO destes limites.
   
   NAO depende de mais nada. Incluido no topo do tetris.c.
============================================================================ */
#ifndef TT_CONFIG_H
#define TT_CONFIG_H

/* ---------------------------------------------------------------------------
   [1] IDENTIDADE
--------------------------------------------------------------------------- */
#define CFG_VERSAO          "3.0"
#define CFG_NOME_JOGO       "TETRIS LBF"

/* ---------------------------------------------------------------------------
   [2] GEOMETRIA DA JANELA E DA ARENA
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

#define TILE        26
#define COLS        10
#define ROWS        20
#define AW          (COLS * TILE)
#define AH          (ROWS * TILE)
#define AX          (GX + (GW - AW)/2)
#define AY          (GY + (GH - AH)/2)

#define HOLD_X      (GX + 24)
#define HOLD_Y      (GY + 60)
#define NEXT_X      (AX + AW + 30)
#define NEXT_Y      (GY + 60)

/* ---------------------------------------------------------------------------
   [3] LIMITES
--------------------------------------------------------------------------- */
#define TT_N_FILA       4
#define TT_MAX_PARTS    160
#define TT_LOCK_RESETS  15

/* ---------------------------------------------------------------------------
   [4] TEMPOS DEFAULT (milissegundos reais)
--------------------------------------------------------------------------- */
#define CFG_DEF_DAS_MS      170
#define CFG_DAS_MIN         80
#define CFG_DAS_MAX         300

#define CFG_DEF_ARR_MS      40
#define CFG_ARR_MIN         10
#define CFG_ARR_MAX         90

#define CFG_DEF_LOCK_MS     500
#define CFG_LOCK_MIN        200
#define CFG_LOCK_MAX        900

#define CFG_DEF_QUEDA_MS    800     /* nivel 1 */
#define CFG_QUEDA_MIN       300
#define CFG_QUEDA_MAX       1200

#define CFG_PASSO_NIVEL     70      /* ms descontados por nivel */
#define CFG_QUEDA_PISO      70      /* limite inferior absoluto */

/* ---------------------------------------------------------------------------
   [5] NIVEL INICIAL
--------------------------------------------------------------------------- */
#define CFG_DEF_NIVEL_INI   1
#define CFG_NIVEL_MIN       1
#define CFG_NIVEL_MAX       15

/* ---------------------------------------------------------------------------
   [6] VOLUMES DEFAULT (0..100)
--------------------------------------------------------------------------- */
#define CFG_VOL_MOVE        55
#define CFG_VOL_ROT         60
#define CFG_VOL_LOCK        75
#define CFG_VOL_HARD        80
#define CFG_VOL_LINHA       85
#define CFG_VOL_TETRIS      90
#define CFG_VOL_TSPIN       85
#define CFG_VOL_LEVEL       85
#define CFG_VOL_HOLD        65
#define CFG_VOL_GAMEOVER    90
#define CFG_VOL_MUSICA      40

/* ---------------------------------------------------------------------------
   [7] PALETA DE PECAS (definida em TT_RUNTIME.H)
--------------------------------------------------------------------------- */
#define CFG_PALETRAS_MAX    6
#define CFG_DEF_PALETRA     0

/* ---------------------------------------------------------------------------
   [8] DIFICULDADE
   
   1 FACIL    queda lenta, DAS longo, lock generoso
   2 NORMAL   o equilibrio classico
   3 DIFICIL  queda rapida, DAS curto, lock apertado
--------------------------------------------------------------------------- */
#define CFG_DIF_MAX         3
#define CFG_DEF_DIFICULDADE 2

#define CFG_DIF1_QUEDA      130     /* % do tempo de queda (maior=lento) */
#define CFG_DIF1_LOCK       130     /* % do lock delay */
#define CFG_DIF1_DAS        120     /* % do DAS (maior=mais tolerante) */

#define CFG_DIF2_QUEDA      100
#define CFG_DIF2_LOCK       100
#define CFG_DIF2_DAS        100

#define CFG_DIF3_QUEDA      72
#define CFG_DIF3_LOCK       75
#define CFG_DIF3_DAS        80

/* ---------------------------------------------------------------------------
   [9] VISUAL
--------------------------------------------------------------------------- */
#define CFG_DEF_GHOST       1
#define CFG_DEF_PARTICULAS  1
#define CFG_DEF_GRADE       1
#define CFG_DEF_ESTATS      1
#define CFG_DEF_FINAL_RICO  1

/* ---------------------------------------------------------------------------
   [10] AUDIO — constantes do mixer HDA
--------------------------------------------------------------------------- */
#define CFG_MIX_FRAMES      1920    /* 40 ms por bloco */
#define CFG_MIX_PERIODO_MS  45      /* 89% do consumo */
#define CFG_MIX_MAX_BLOCOS  2
#define CFG_SFX_MAX         15000
#define CFG_EV_SLOTS        5
#define CFG_MUS_FRAMES      192000  /* 4 s — cabe o Korobeiniki inteiro */
#define CFG_HDA_CHUNK       4096

/* ---------------------------------------------------------------------------
   [11] MENU
--------------------------------------------------------------------------- */
#define CFG_MENU_LARGA_AUTO 1
#define CFG_MENU_FUNDO_COR  0x0C1424
#define CFG_MENU_BORDA_COR  0x30D0E0
#define CFG_CFG_BORDA_COR   0x40A0E0

/* ---------------------------------------------------------------------------
   [12] PERSISTENCIA / DEPURACAO
--------------------------------------------------------------------------- */
#define CFG_FILE            "TETRIS.CFG"
#define CFG_HS_FILE         "TETRIS.DAT"
#define CFG_MAGIC           0x54544346u
#define CFG_DEBUG           0
#define CFG_SEM_AUDIO       0

#endif /* TT_CONFIG_H */
