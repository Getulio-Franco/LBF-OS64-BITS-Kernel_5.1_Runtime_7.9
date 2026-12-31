/* ============================================================================
   RR_CONFIG.H — PAINEL DE CONTROLO (limites de compilacao)
   
   LBF-OS RIVER RAID v2.0
   
   [v2] Mais inimigos em simultaneo, mais tiros, rio mais estreito
        nas fases finais, velocidade de cruzeiro mais alta.
============================================================================ */

#ifndef RR_CONFIG_H
#define RR_CONFIG_H

/* ---------------------------------------------------------------------------
   [1] IDENTIDADE
--------------------------------------------------------------------------- */
#define CFG_VERSAO          "2.0"
#define CFG_NOME_JOGO       "LBF RIVER RAID"

/* ---------------------------------------------------------------------------
   [2] GEOMETRIA DA JANELA E DO RIO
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

#define TILE        24
#define RIO_COLS    26
#define RIO_ROWS    420
#define VIEW_ROWS   (GH / TILE)
#define RIO_OX      (GX + (GW - RIO_COLS*TILE)/2)

#define AVIAO_Y     (GH - 110)

/* ---------------------------------------------------------------------------
   [3] LIMITES DE ENTIDADES
   
   [v2] MAX_INIM subiu de 40 para 64 e MAX_TIROS_E de 14 para 26.
        Com a reciclagem activa, estes limites sao o numero em
        simultaneo, nao o total da fase.
--------------------------------------------------------------------------- */
#define RR_NUM_FASES     8
#define RR_MAX_INIM      64
#define RR_MAX_TIROS     14
#define RR_MAX_TIROS_E   26
#define RR_MAX_BONUS     20
#define RR_MAX_POSTOS    14
#define RR_MAX_PONTES    6
#define RR_MAX_PARTS     240
#define RR_MAX_NUVENS    12
#define RR_MAX_ESTRELAS  60
#define RR_MAX_FLOCOS    90
#define RR_MAX_PINGOS    110
#define RR_MAX_AVES      6
#define RR_MAX_FOGO_ART  150
#define RR_MAX_CONFETE   80
#define RR_MAX_ONDAS     26
#define RR_MAX_ROCHAS    40      /* obstaculos flutuantes no rio */

/* ---------------------------------------------------------------------------
   [4] VELOCIDADE DO SCROLL
   
   [v2] Cruzeiro subiu de 2.20 para 3.10 px/frame. O minimo e o
        maximo acompanharam para a escala continuar a fazer sentido.
--------------------------------------------------------------------------- */
#define CFG_DEF_VEL_CRUZ    310     /* 3.10 px/frame — cruzeiro */
#define CFG_VEL_MIN         180     /* 1.80 — lento, poupa combustivel */
#define CFG_VEL_MAX         560     /* 5.60 — rapido, gasta muito */
#define CFG_VEL_ACEL        18      /* variacao por frame */

#define CFG_DEF_VEL_LAT     420     /* 4.20 px/frame lateral */
#define CFG_VEL_LAT_MIN     260
#define CFG_VEL_LAT_MAX     640
#define CFG_LAT_ACEL        0.74f
#define CFG_LAT_ATRITO      0.50f

/* ---------------------------------------------------------------------------
   [5] COMBUSTIVEL — desce ate 50% e PARA, a piscar
--------------------------------------------------------------------------- */
#define COMB_MAX            100
#define COMB_PISO           50
#define COMB_AVISO          60
#define COMB_TICK_BASE      30      /* mais alto compensa o scroll rapido */
#define COMB_POSTO_GAIN     3

/* ---------------------------------------------------------------------------
   [6] VIDA — barra de 100, bonus repoe
--------------------------------------------------------------------------- */
#define VIDA_MAX            100
#define DANO_MARGEM         12
#define DANO_INIMIGO        20
#define DANO_TIRO           14
#define DANO_PONTE          28
#define DANO_ROCHA          16
#define CFG_DEF_TENTATIVAS  3
#define CFG_TENT_MIN        1
#define CFG_TENT_MAX        9
#define INVENC_FRAMES       80
#define MORTE_FRAMES        100
#define FIM_FRAMES          150
#define COUNT_FRAMES        40

/* ---------------------------------------------------------------------------
   [7] TIROS
   
   [v2] Mais tiros activos e cooldown menor. O teleguiado persegue
        o inimigo mais proximo durante TELEG_VIDA frames.
--------------------------------------------------------------------------- */
#define TIRO_VEL            10.0f
#define TIRO_COOL           8
#define TIRO_MAX_ACTIVOS    6
#define TIRO_E_VEL          4.2f
#define TIRO_E_COOL_MIN     45      /* era 90 */
#define TIRO_E_COOL_VAR     55      /* era 90 */
#define TIRO_E_ALCANCE      11      /* em tiles, era 7 */

#define TELEG_VEL           7.4f
#define TELEG_VIDA          150
#define TELEG_CURVA         0.30f   /* forca da correccao de rumo */
#define TELEG_MAX_ACTIVOS   3

/* ---------------------------------------------------------------------------
   [8] PONTUACAO
--------------------------------------------------------------------------- */
#define PTS_NAVIO           30
#define PTS_HELICOPTERO     60
#define PTS_AVIAO           100
#define PTS_JIPE            40
#define PTS_TORRE           80
#define PTS_POSTO           50
#define PTS_PONTE           500
#define PTS_ROCHA           25
#define PTS_BONUS           150
#define PTS_FASE            1000
#define PTS_COMB_EXTRA      2

/* ---------------------------------------------------------------------------
   [9] VOLUMES DEFAULT (0..100)
--------------------------------------------------------------------------- */
#define CFG_VOL_TIRO        65
#define CFG_VOL_TELEG       75
#define CFG_VOL_EXPLOSAO    80
#define CFG_VOL_BONUS       85
#define CFG_VOL_COMB        70
#define CFG_VOL_DANO        85
#define CFG_VOL_MORTE       90
#define CFG_VOL_FASE        85
#define CFG_VOL_BIP         75
#define CFG_VOL_MOTOR       30
#define CFG_VOL_MUSICA      38

/* ---------------------------------------------------------------------------
   [10] COR DO AVIAO
--------------------------------------------------------------------------- */
#define CFG_CORES_MAX       10
#define CFG_DEF_COR         0

/* ---------------------------------------------------------------------------
   [11] DIFICULDADE
--------------------------------------------------------------------------- */
#define CFG_DIF_MAX         3
#define CFG_DEF_DIFICULDADE 2
#define CFG_DIF1_INIM       75
#define CFG_DIF1_DANO       70
#define CFG_DIF1_COMB       130
#define CFG_DIF1_TIRO_COOL  140     /* % do cooldown: mais = menos tiros */
#define CFG_DIF2_INIM       100
#define CFG_DIF2_DANO       100
#define CFG_DIF2_COMB       100
#define CFG_DIF2_TIRO_COOL  100
#define CFG_DIF3_INIM       130
#define CFG_DIF3_DANO       135
#define CFG_DIF3_COMB       75
#define CFG_DIF3_TIRO_COOL  70

/* ---------------------------------------------------------------------------
   [12] TIMINGS E VISUAL
--------------------------------------------------------------------------- */
#define CFG_DEF_ATMOSFERA   1
#define CFG_DEF_PARTICULAS  1
#define CFG_DEF_FINAL_RICO  1
#define CFG_DEF_FASE_INI    1

/* ---------------------------------------------------------------------------
   [13] AUDIO — mixer HDA
--------------------------------------------------------------------------- */
#define CFG_MIX_FRAMES      1920
#define CFG_MIX_PERIODO_MS  45
#define CFG_MIX_MAX_BLOCOS  2
#define CFG_SFX_MAX         16000
#define CFG_EV_SLOTS        7
#define CFG_MUS_FRAMES      192000
#define CFG_HDA_CHUNK       4096

/* ---------------------------------------------------------------------------
   [14] MENU E PERSISTENCIA
--------------------------------------------------------------------------- */
#define CFG_MENU_FUNDO_COR  0x0C1420
#define CFG_MENU_BORDA_COR  0x30A0E0
#define CFG_HS_FILE         "RIVER.DAT"
#define CFG_MAGIC           0x52524346u
#define CFG_SEM_AUDIO       0
#define CFG_DEBUG           0

#endif /* RR_CONFIG_H */
