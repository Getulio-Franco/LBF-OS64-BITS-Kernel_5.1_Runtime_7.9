/* ============================================================================
   SM_CONFIG.H — PAINEL DE CONTROLO (limites de compilacao)
   
   SUPER MARIO LBF  ·  base LBF-OS v4.0
   
   Unico ficheiro a mexer para mudar o jogo base.
   O menu de runtime escolhe DENTRO destes limites.
   
   NAO depende de mais nada. Incluido no topo do mario.c.
============================================================================ */
#ifndef SM_CONFIG_H
#define SM_CONFIG_H

/* ---------------------------------------------------------------------------
   [1] IDENTIDADE
--------------------------------------------------------------------------- */
#define CFG_VERSAO          "4.0"
#define CFG_NOME_JOGO       "SUPER MARIO LBF"

/* ---------------------------------------------------------------------------
   [2] GEOMETRIA DA JANELA E DO MUNDO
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

#define TILE        32
#define ROWS        15
#define WORLD_COLS  212
#define VIEW_COLS   (GW / TILE)

#define GROUND_ROW  13
#define GRAMA_H     6

/* ---------------------------------------------------------------------------
   [3] LIMITES DE ENTIDADES
--------------------------------------------------------------------------- */
#define SM_NUM_FASES    8
#define SM_MAX_INIM     48
#define SM_MAX_ITENS    32
#define SM_MAX_TIROS    8
#define SM_MAX_PARTS    220
#define SM_MAX_MOEDAS   24

#define SM_MAX_NUVENS   14
#define SM_MAX_ESTRELAS 64
#define SM_MAX_FLOCOS   80
#define SM_MAX_PINGOS   100
#define SM_MAX_AVES     6

#define SM_MAX_FOGO_ART 170
#define SM_MAX_CONFETE  90

/* ---------------------------------------------------------------------------
   [4] FISICA DEFAULT
   
   Valores x100 para permitir ajuste fino no menu.
--------------------------------------------------------------------------- */
#define CFG_DEF_GRAV        58      /* 0.58 px/frame^2 */
#define CFG_GRAV_MIN        40
#define CFG_GRAV_MAX        80

#define CFG_DEF_VEL_ANDAR   340     /* 3.40 px/frame */
#define CFG_VEL_ANDAR_MIN   220
#define CFG_VEL_ANDAR_MAX   500

#define CFG_DEF_VEL_CORRER  520     /* 5.20 px/frame */
#define CFG_VEL_CORRER_MIN  380
#define CFG_VEL_CORRER_MAX  700

#define CFG_DEF_PULO        136     /* 13.6 px/frame inicial */
#define CFG_PULO_MIN        110
#define CFG_PULO_MAX        165

#define CFG_COYOTE          8
#define CFG_JUMP_BUF        10
#define CFG_QUEDA_MAX       14.0f
#define CFG_PULO_CORTE      0.45f
#define CFG_ACEL            0.46f
#define CFG_ATRITO          0.32f

/* ---------------------------------------------------------------------------
   [5] VIDAS E TEMPO
--------------------------------------------------------------------------- */
#define CFG_DEF_VIDAS       3
#define CFG_VIDAS_MIN       1
#define CFG_VIDAS_MAX       9

#define CFG_DEF_TEMPO_MULT  100     /* % do tempo base de cada fase */
#define CFG_TEMPO_MIN       50
#define CFG_TEMPO_MAX       200

/* ---------------------------------------------------------------------------
   [6] VOLUMES DEFAULT (0..100)
--------------------------------------------------------------------------- */
#define CFG_VOL_PULO        70
#define CFG_VOL_MOEDA       75
#define CFG_VOL_BLOCO       75
#define CFG_VOL_POWERUP     85
#define CFG_VOL_INIMIGO     80
#define CFG_VOL_MORTE       90
#define CFG_VOL_FASE        85
#define CFG_VOL_BIP         80
#define CFG_VOL_MUSICA      40

/* ---------------------------------------------------------------------------
   [7] COR DO MARIO (paleta esta em SM_RUNTIME.H)
--------------------------------------------------------------------------- */
#define CFG_CORES_MAX       12
#define CFG_DEF_COR         0

/* ---------------------------------------------------------------------------
   [8] DIFICULDADE
   
   1 FACIL    mais tempo, inimigos lentos, gravidade suave
   2 NORMAL   o equilibrio classico
   3 DIFICIL  menos tempo, inimigos rapidos, gravidade firme
--------------------------------------------------------------------------- */
#define CFG_DIF_MAX         3
#define CFG_DEF_DIFICULDADE 2

#define CFG_DIF1_TEMPO      140     /* % do tempo */
#define CFG_DIF1_INIM_VEL   80      /* % da velocidade dos inimigos */
#define CFG_DIF1_GRAV       92      /* % da gravidade (menor = salta mais) */

#define CFG_DIF2_TEMPO      100
#define CFG_DIF2_INIM_VEL   100
#define CFG_DIF2_GRAV       100

#define CFG_DIF3_TEMPO      75
#define CFG_DIF3_INIM_VEL   125
#define CFG_DIF3_GRAV       108

/* ---------------------------------------------------------------------------
   [9] FASE INICIAL
--------------------------------------------------------------------------- */
#define CFG_DEF_FASE_INI    1

/* ---------------------------------------------------------------------------
   [10] TIMINGS
--------------------------------------------------------------------------- */
#define CFG_CONTAGEM_FRAMES 40
#define CFG_INVENC_FRAMES   110
#define CFG_MORTE_FRAMES    90
#define CFG_FIM_FRAMES      150

/* ---------------------------------------------------------------------------
   [11] VISUAL
--------------------------------------------------------------------------- */
#define CFG_DEF_ATMOSFERA   1
#define CFG_DEF_PARTICULAS  1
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
#define CFG_MENU_FUNDO_COR  0x101830
#define CFG_MENU_BORDA_COR  0xE02020
#define CFG_CFG_BORDA_COR   0x40A0E0

/* ---------------------------------------------------------------------------
   [14] PERSISTENCIA / DEPURACAO
--------------------------------------------------------------------------- */
#define CFG_FILE            "MARIO.CFG"
#define CFG_HS_FILE         "MARIO.DAT"
#define CFG_MAGIC           0x534D4346u
#define CFG_DEBUG           0
#define CFG_SEM_AUDIO       0

#endif /* SM_CONFIG_H */
