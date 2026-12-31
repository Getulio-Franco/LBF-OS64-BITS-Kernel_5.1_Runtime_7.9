/* ============================================================================
   SI_CONFIG.H — PAINEL DE CONTROLO (limites de compilacao)
   
   SPACE INVADERS LBF  ·  base LBF-OS v4.0
   
   Unico ficheiro a mexer para mudar o jogo base.
   O menu de runtime escolhe DENTRO destes limites.
   
   NAO depende de mais nada. Incluido no topo do space.c.
============================================================================ */
#ifndef SI_CONFIG_H
#define SI_CONFIG_H

/* ---------------------------------------------------------------------------
   [1] IDENTIDADE
--------------------------------------------------------------------------- */
#define CFG_VERSAO          "4.0"
#define CFG_NOME_JOGO       "SPACE INVADERS LBF"

/* ---------------------------------------------------------------------------
   [2] GEOMETRIA DA JANELA E DA ARENA
   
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

/* ---------------------------------------------------------------------------
   [3] LIMITES DE ENTIDADES (tamanho dos arrays)
--------------------------------------------------------------------------- */
#define SI_AROWS        7
#define SI_ACOLS        11
#define SI_MAX_TIROS    6
#define SI_MAX_BOMBAS   14
#define SI_MAX_DROPS    8
#define SI_MAX_PARTS    140
#define SI_MAX_ESTRELAS 70
#define SI_N_BARREIRAS  4
#define SI_N_ONDAS      8

/* ---------------------------------------------------------------------------
   [4] VELOCIDADES E CADENCIAS DEFAULT
   
   Ajustaveis em runtime dentro dos limites abaixo.
--------------------------------------------------------------------------- */
#define CFG_DEF_VEL_NAVE      85    /* x10: 85 = 8.5 px/frame */
#define CFG_VEL_NAVE_MIN      50
#define CFG_VEL_NAVE_MAX      140

#define CFG_DEF_CADENCIA      11    /* frames entre tiros */
#define CFG_CADENCIA_MIN      5
#define CFG_CADENCIA_MAX      20

#define CFG_DEF_AGRESSAO      100   /* % de chance de bomba alienigena */
#define CFG_AGRESSAO_MIN      40
#define CFG_AGRESSAO_MAX      200

/* ---------------------------------------------------------------------------
   [5] VIDAS
--------------------------------------------------------------------------- */
#define CFG_DEF_VIDAS       3
#define CFG_VIDAS_MIN       1
#define CFG_VIDAS_MAX       9

/* ---------------------------------------------------------------------------
   [6] VOLUMES DEFAULT (0..100)
--------------------------------------------------------------------------- */
#define CFG_VOL_TIRO        70
#define CFG_VOL_EXPLOSAO    85
#define CFG_VOL_BOMBA       60
#define CFG_VOL_POWERUP     80
#define CFG_VOL_UFO         70
#define CFG_VOL_NAVE_HIT    90
#define CFG_VOL_ONDA        85
#define CFG_VOL_BIP         80
#define CFG_VOL_MUSICA      35

/* ---------------------------------------------------------------------------
   [7] COR DA NAVE (paleta esta em SI_RUNTIME.H)
--------------------------------------------------------------------------- */
#define CFG_CORES_MAX       12
#define CFG_DEF_COR         0

/* ---------------------------------------------------------------------------
   [8] DIFICULDADE
   
   1 FACIL    menos bombas, mais vidas, barreiras resistentes
   2 NORMAL   o equilibrio classico
   3 DIFICIL  mais bombas, marcha rapida, barreiras frageis
--------------------------------------------------------------------------- */
#define CFG_DIF_MAX         3
#define CFG_DEF_DIFICULDADE 2

#define CFG_DIF1_BOMBA      70      /* % da chance de bomba */
#define CFG_DIF1_MARCHA     120     /* % do intervalo de marcha (maior=lento) */
#define CFG_DIF1_BARREIRA   150     /* % do HP das barreiras */

#define CFG_DIF2_BOMBA      100
#define CFG_DIF2_MARCHA     100
#define CFG_DIF2_BARREIRA   100

#define CFG_DIF3_BOMBA      140
#define CFG_DIF3_MARCHA     80
#define CFG_DIF3_BARREIRA   70

/* ---------------------------------------------------------------------------
   [9] ONDAS
--------------------------------------------------------------------------- */
#define CFG_DEF_ONDA_INI    1       /* onda onde comeca uma partida nova */

/* ---------------------------------------------------------------------------
   [10] VISUAL
--------------------------------------------------------------------------- */
#define CFG_CONTAGEM_FRAMES 40
#define CFG_DEF_ATMOSFERA   1       /* 1 = fundos animados por sector */
#define CFG_DEF_PARTICULAS  1
#define CFG_DEF_ESTRELAS    1

/* ---------------------------------------------------------------------------
   [11] AUDIO — constantes do mixer HDA (nao mexer sem motivo forte)
--------------------------------------------------------------------------- */
#define CFG_MIX_FRAMES      1920    /* 40 ms por bloco */
#define CFG_MIX_PERIODO_MS  45      /* 89% do consumo, latencia baixa */
#define CFG_MIX_MAX_BLOCOS  2
#define CFG_SFX_MAX         15000
#define CFG_EV_SLOTS        5
#define CFG_MUS_FRAMES      96000
#define CFG_HDA_CHUNK       4096

/* ---------------------------------------------------------------------------
   [12] MENU
--------------------------------------------------------------------------- */
#define CFG_MENU_LARGA_AUTO 1
#define CFG_MENU_FUNDO_COR  0x0C1424
#define CFG_MENU_BORDA_COR  0x40FF80
#define CFG_CFG_BORDA_COR   0x40A0E0

/* ---------------------------------------------------------------------------
   [13] PERSISTENCIA / DEPURACAO
--------------------------------------------------------------------------- */
#define CFG_FILE            "INVADERS.CFG"
#define CFG_HS_FILE         "INVADERS.DAT"
#define CFG_MAGIC           0x53494346u
#define CFG_DEBUG           0
#define CFG_SEM_AUDIO       0

#endif /* SI_CONFIG_H */
