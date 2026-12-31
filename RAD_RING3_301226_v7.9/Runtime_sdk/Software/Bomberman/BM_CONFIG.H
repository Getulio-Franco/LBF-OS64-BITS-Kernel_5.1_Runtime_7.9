/* ============================================================================
   BM_CONFIG.H — PAINEL DE CONTROLO (limites de compilacao)
   
   BOMBERMAN LBF  ·  base LBF-OS v4.0
   
   Unico ficheiro a mexer para mudar o jogo base.
   O menu de runtime escolhe DENTRO destes limites.
   
   NAO depende de mais nada. Incluido no topo do bomberman.c.
============================================================================ */
#ifndef BM_CONFIG_H
#define BM_CONFIG_H

/* ---------------------------------------------------------------------------
   [1] IDENTIDADE
--------------------------------------------------------------------------- */
#define CFG_VERSAO          "4.0"
#define CFG_NOME_JOGO       "BOMBERMAN LBF"

/* ---------------------------------------------------------------------------
   [2] GEOMETRIA DA JANELA E DO LABIRINTO
   
   Estao AQUI porque os headers de runtime/menu precisam deles.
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

#define TILE        40
#define COLS        15
#define ROWS        13
#define MW          (COLS * TILE)
#define MH          (ROWS * TILE)
#define MX          (GX + (GW - MW)/2)
#define MY          (GY + (GH - MH)/2)

/* ---------------------------------------------------------------------------
   [3] LIMITES DE ENTIDADES (tamanho dos arrays)
--------------------------------------------------------------------------- */
#define BM_MAX_BOMBAS   12
#define BM_MAX_INIM     8
#define BM_MAX_POWER    16
#define BM_MAX_PARTS    180
#define BM_MAX_AMB      70
#define BM_N_FASES      8

#define BM_MEM_CELULAS  6
#define BM_BFS_MAX      (ROWS*COLS)

/* ---------------------------------------------------------------------------
   [4] VELOCIDADES DEFAULT
   
   Ajustaveis em runtime dentro dos limites abaixo.
--------------------------------------------------------------------------- */
#define CFG_DEF_VEL_JOGADOR   52    /* x10: 52 = 5.2 px/frame */
#define CFG_VEL_JOG_MIN       35
#define CFG_VEL_JOG_MAX       80

#define CFG_DEF_ASSIST        42    /* x10: assistencia de alinhamento */
#define CFG_ASSIST_MIN        20
#define CFG_ASSIST_MAX        60

/* ---------------------------------------------------------------------------
   [5] ARSENAL INICIAL
--------------------------------------------------------------------------- */
#define CFG_DEF_BOMBAS_INI    1
#define CFG_BOMBAS_INI_MIN    1
#define CFG_BOMBAS_INI_MAX    4

#define CFG_DEF_FOGO_INI      2
#define CFG_FOGO_INI_MIN      1
#define CFG_FOGO_INI_MAX      5

/* ---------------------------------------------------------------------------
   [6] VIDAS
--------------------------------------------------------------------------- */
#define CFG_DEF_VIDAS       3
#define CFG_VIDAS_MIN       1
#define CFG_VIDAS_MAX       9

/* ---------------------------------------------------------------------------
   [7] VOLUMES DEFAULT (0..100)
--------------------------------------------------------------------------- */
#define CFG_VOL_PLANTA      70
#define CFG_VOL_EXPLOSAO    90
#define CFG_VOL_BLOCO       75
#define CFG_VOL_INIMIGO     80
#define CFG_VOL_POWERUP     80
#define CFG_VOL_MORTE       90
#define CFG_VOL_PORTA       85
#define CFG_VOL_FASE        85
#define CFG_VOL_MUSICA      35

/* ---------------------------------------------------------------------------
   [8] COR DO BOMBERMAN (paleta esta em BM_RUNTIME.H)
--------------------------------------------------------------------------- */
#define CFG_CORES_MAX       12
#define CFG_DEF_COR         0

/* ---------------------------------------------------------------------------
   [9] DIFICULDADE
   
   1 FACIL    inimigos lentos, menos densidade, mais drops
   2 NORMAL   o equilibrio classico
   3 DIFICIL  inimigos rapidos, mapa denso, menos drops
--------------------------------------------------------------------------- */
#define CFG_DIF_MAX         3
#define CFG_DEF_DIFICULDADE 2

#define CFG_DIF1_INIM_VEL   85      /* % da velocidade dos inimigos */
#define CFG_DIF1_DENSIDADE  85      /* % da densidade de blocos */
#define CFG_DIF1_DROP       130     /* % da chance de power-up */
#define CFG_DIF1_QTD_INIM   80      /* % da quantidade de inimigos */

#define CFG_DIF2_INIM_VEL   100
#define CFG_DIF2_DENSIDADE  100
#define CFG_DIF2_DROP       100
#define CFG_DIF2_QTD_INIM   100

#define CFG_DIF3_INIM_VEL   118
#define CFG_DIF3_DENSIDADE  112
#define CFG_DIF3_DROP       75
#define CFG_DIF3_QTD_INIM   125

/* ---------------------------------------------------------------------------
   [10] FASE INICIAL
--------------------------------------------------------------------------- */
#define CFG_DEF_FASE_INI    1

/* ---------------------------------------------------------------------------
   [11] TIMINGS
--------------------------------------------------------------------------- */
#define CFG_PAVIO_FRAMES    110     /* frames ate a bomba explodir */
#define CFG_FOGO_FRAMES     26      /* duracao do fogo numa celula */
#define CFG_INVENC_FRAMES   120     /* invencibilidade ao nascer */
#define CFG_COMBO_JANELA    40      /* frames para manter o combo */

/* ---------------------------------------------------------------------------
   [12] VISUAL
--------------------------------------------------------------------------- */
#define CFG_DEF_AMBIENTE    1       /* 1 = particulas ambientais por tema */
#define CFG_DEF_PARTICULAS  1
#define CFG_DEF_PERIGO_VIS  1       /* 1 = marca celulas em risco */
#define CFG_DEF_FINAL_RICO  1       /* 1 = final estilo Top Gear na fase 8 */

/* ---------------------------------------------------------------------------
   [13] AUDIO — constantes do mixer HDA (nao mexer sem motivo forte)
--------------------------------------------------------------------------- */
#define CFG_MIX_FRAMES      1920    /* 40 ms por bloco */
#define CFG_MIX_PERIODO_MS  45      /* 89% do consumo, latencia baixa */
#define CFG_MIX_MAX_BLOCOS  2
#define CFG_SFX_MAX         15000
#define CFG_EV_SLOTS        5
#define CFG_MUS_FRAMES      96000
#define CFG_HDA_CHUNK       4096

/* ---------------------------------------------------------------------------
   [14] MENU
--------------------------------------------------------------------------- */
#define CFG_MENU_LARGA_AUTO 1
#define CFG_MENU_FUNDO_COR  0x0C1424
#define CFG_MENU_BORDA_COR  0xFF9030
#define CFG_CFG_BORDA_COR   0x40A0E0

/* ---------------------------------------------------------------------------
   [15] PERSISTENCIA / DEPURACAO
--------------------------------------------------------------------------- */
#define CFG_FILE            "BOMBER.CFG"
#define CFG_HS_FILE         "BOMBER.DAT"
#define CFG_MAGIC           0x424D4346u
#define CFG_DEBUG           0
#define CFG_SEM_AUDIO       0

#endif /* BM_CONFIG_H */
