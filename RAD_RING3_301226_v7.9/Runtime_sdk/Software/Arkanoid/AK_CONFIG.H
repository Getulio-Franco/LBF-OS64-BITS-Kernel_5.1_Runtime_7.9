/* ============================================================================
   AK_CONFIG.H — PAINEL DE CONTROLO (limites de compilacao)
   
   ARKANOID LBF  ·  base LBF-OS v4.0
   
   Unico ficheiro a mexer para mudar o jogo base.
   O menu de runtime escolhe DENTRO destes limites.
   
   NAO depende de mais nada. Incluido no topo do arkanoid.c.
============================================================================ */
#ifndef AK_CONFIG_H
#define AK_CONFIG_H

/* ---------------------------------------------------------------------------
   [1] IDENTIDADE
--------------------------------------------------------------------------- */
#define CFG_VERSAO          "4.0"
#define CFG_NOME_JOGO       "ARKANOID LBF"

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
#define AK_ROWS         16
#define AK_COLS         13
#define AK_MAX_BALLS    8
#define AK_MAX_DROPS    12
#define AK_MAX_SHOTS    8
#define AK_MAX_PARTS    120
#define AK_MAX_AMB      64
#define AK_N_FASES      8

/* ---------------------------------------------------------------------------
   [4] VELOCIDADES DEFAULT
   
   Ajustaveis em runtime dentro dos limites abaixo.
--------------------------------------------------------------------------- */
#define CFG_DEF_VEL_PADDLE   110   /* x10: 110 = 11.0 px/frame */
#define CFG_VEL_PADDLE_MIN   60
#define CFG_VEL_PADDLE_MAX   180

#define CFG_DEF_VEL_BOLA     84    /* x10: 84 = 8.4 px/frame base */
#define CFG_VEL_BOLA_MIN     60
#define CFG_VEL_BOLA_MAX     120

#define CFG_DEF_PADDLE_W     90
#define CFG_PADDLE_W_MIN     60
#define CFG_PADDLE_W_MAX     140

/* ---------------------------------------------------------------------------
   [5] VIDAS
--------------------------------------------------------------------------- */
#define CFG_DEF_VIDAS       3
#define CFG_VIDAS_MIN       1
#define CFG_VIDAS_MAX       9

/* ---------------------------------------------------------------------------
   [6] VOLUMES DEFAULT (0..100)
--------------------------------------------------------------------------- */
#define CFG_VOL_PADDLE      70
#define CFG_VOL_BLOCO       80
#define CFG_VOL_METAL       65
#define CFG_VOL_POWERUP     80
#define CFG_VOL_LASER       70
#define CFG_VOL_PERDE       90
#define CFG_VOL_FASE        85
#define CFG_VOL_FOGO        70
#define CFG_VOL_MUSICA      35

/* ---------------------------------------------------------------------------
   [7] COR DA RAQUETE (paleta esta em AK_RUNTIME.H)
--------------------------------------------------------------------------- */
#define CFG_CORES_MAX       12
#define CFG_DEF_COR         0

/* ---------------------------------------------------------------------------
   [8] DIFICULDADE
   
   1 FACIL    bola lenta, raquete larga, mais drops bons
   2 NORMAL   o equilibrio classico
   3 DIFICIL  bola rapida, raquete estreita, menos drops
--------------------------------------------------------------------------- */
#define CFG_DIF_MAX         3
#define CFG_DEF_DIFICULDADE 2

#define CFG_DIF1_BOLA       85      /* % da velocidade da bola */
#define CFG_DIF1_PADDLE     120     /* % da largura da raquete */
#define CFG_DIF1_DROP       130     /* % da chance de drop */

#define CFG_DIF2_BOLA       100
#define CFG_DIF2_PADDLE     100
#define CFG_DIF2_DROP       100

#define CFG_DIF3_BOLA       118
#define CFG_DIF3_PADDLE     82
#define CFG_DIF3_DROP       75

/* ---------------------------------------------------------------------------
   [9] FASE INICIAL
--------------------------------------------------------------------------- */
#define CFG_DEF_FASE_INI    1

/* ---------------------------------------------------------------------------
   [10] TIMINGS
--------------------------------------------------------------------------- */
#define CFG_THRU_FRAMES     600
#define CFG_LOOP_FRAMES     150     /* anti-loop: ~2.5 s */
#define CFG_CONTAGEM_FRAMES 40

/* ---------------------------------------------------------------------------
   [11] VISUAL
--------------------------------------------------------------------------- */
#define CFG_DEF_AMBIENTE    1       /* 1 = fundos animados por tema */
#define CFG_DEF_PARTICULAS  1
#define CFG_DEF_FINAL_RICO  1       /* 1 = final estilo Top Gear na fase 8 */

/* ---------------------------------------------------------------------------
   [12] AUDIO — constantes do mixer HDA (nao mexer sem motivo forte)
--------------------------------------------------------------------------- */
#define CFG_MIX_FRAMES      1920    /* 40 ms por bloco */
#define CFG_MIX_PERIODO_MS  45      /* 89% do consumo, latencia baixa */
#define CFG_MIX_MAX_BLOCOS  2
#define CFG_SFX_MAX         15000
#define CFG_EV_SLOTS        5
#define CFG_MUS_FRAMES      96000
#define CFG_HDA_CHUNK       4096

/* ---------------------------------------------------------------------------
   [13] MENU
--------------------------------------------------------------------------- */
#define CFG_MENU_LARGA_AUTO 1
#define CFG_MENU_FUNDO_COR  0x0C1424
#define CFG_MENU_BORDA_COR  0xFFD700
#define CFG_CFG_BORDA_COR   0x40A0E0

/* ---------------------------------------------------------------------------
   [14] PERSISTENCIA / DEPURACAO
--------------------------------------------------------------------------- */
#define CFG_FILE            "ARKANOID.CFG"
#define CFG_HS_FILE         "ARKANOID.DAT"
#define CFG_MAGIC           0x414B4346u
#define CFG_DEBUG           0
#define CFG_SEM_AUDIO       0

#endif /* AK_CONFIG_H */
