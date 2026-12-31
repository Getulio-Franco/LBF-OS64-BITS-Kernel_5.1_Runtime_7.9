/* ============================================================================
   CF_CONFIG.H — PAINEL DE CONTROLO (limites de compilacao)
   
   LBF-CRAFT  ·  base LBF-OS v4.0
   
   Unico ficheiro a mexer para mudar o jogo base.
   O menu de runtime escolhe DENTRO destes limites.
   
   NAO depende de mais nada. Incluido no topo do craft.c.
============================================================================ */
#ifndef CF_CONFIG_H
#define CF_CONFIG_H

/* ---------------------------------------------------------------------------
   [1] IDENTIDADE
--------------------------------------------------------------------------- */
#define CFG_VERSAO          "1.0"
#define CFG_NOME_JOGO       "LBF CRAFT"

/* ---------------------------------------------------------------------------
   [2] GEOMETRIA DA JANELA E DO MUNDO
   
   Bloco de 24 px: da 26 colunas x 23 linhas visiveis.
   Mundo de 512 x 128 = 12288 x 3072 pixels, cerca de 19 ecra de largura.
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
#define VIEW_COLS   (GW / TILE)
#define VIEW_ROWS   (GH / TILE)

#define WORLD_COLS  512
#define WORLD_ROWS  128

#define CHUNK_COLS  32
#define NUM_CHUNKS  (WORLD_COLS / CHUNK_COLS)

/* nivel do mar e linha base do terreno */
#define SEA_LEVEL   52
#define SURFACE_BASE 50

/* ---------------------------------------------------------------------------
   [3] LIMITES DE ENTIDADES
--------------------------------------------------------------------------- */
#define CF_NUM_BIOMAS   8
#define CF_MAX_PARTS    240
#define CF_MAX_ITENS    40      /* blocos caidos a espera de recolha */
#define CF_MAX_MOBS     12
#define CF_MAX_NUVENS   14
#define CF_MAX_ESTRELAS 70
#define CF_MAX_CHUVA    110
#define CF_MAX_FLOCOS   90
#define CF_MAX_AVES     6

#define CF_INV_SLOTS    9       /* barra rapida */
#define CF_INV_STACK    99

/* ---------------------------------------------------------------------------
   [4] FISICA DEFAULT
   
   Valores x100 para ajuste fino no menu. Mesma escala do Mario.
--------------------------------------------------------------------------- */
#define CFG_DEF_GRAV        52
#define CFG_GRAV_MIN        35
#define CFG_GRAV_MAX        80

#define CFG_DEF_VEL_ANDAR   280
#define CFG_VEL_ANDAR_MIN   180
#define CFG_VEL_ANDAR_MAX   450

#define CFG_DEF_VEL_CORRER  420
#define CFG_VEL_CORRER_MIN  300
#define CFG_VEL_CORRER_MAX  600

#define CFG_COYOTE          8
#define CFG_JUMP_BUF        10
#define CFG_QUEDA_MAX       13.0f
#define CFG_PULO_CORTE      0.45f
#define CFG_ACEL            0.42f
#define CFG_ATRITO          0.34f

/* forca do pulo: constante sagrada, como no Mario v4.3.
   Com TILE=24 e grav 0.52, -11.2 da ~5 blocos de altura. */
#define PULO_FORTE          (-11.2f)
#define PULO_FRACO          (-10.2f)

/* natacao */
#define CFG_AGUA_GRAV       0.16f
#define CFG_AGUA_QUEDA_MAX  2.2f
#define CFG_AGUA_IMPULSO    (-3.4f)

/* ---------------------------------------------------------------------------
   [5] ESCAVACAO
   
   Cada bloco tem dureza em frames. Segurar o clique acumula progresso.
   A ferramenta multiplica a velocidade.
--------------------------------------------------------------------------- */
#define CF_DUREZA_MIN       4
#define CF_DUREZA_MAX       90
#define CF_ALCANCE          7       /* em blocos */

/* ---------------------------------------------------------------------------
   [6] VIDAS E TEMPO
--------------------------------------------------------------------------- */
#define CFG_DEF_VIDAS       3
#define CFG_VIDAS_MIN       1
#define CFG_VIDAS_MAX       9

#define CFG_VIDA_MAX        20      /* meio-coracoes, estilo Minecraft */
#define CFG_FOME_MAX        20

#define CFG_INVENC_FRAMES   90
#define CFG_MORTE_FRAMES    80

/* ciclo dia/noite em frames (60 fps): 8 minutos reais */
#define CFG_DIA_FRAMES      28800

/* ---------------------------------------------------------------------------
   [7] VOLUMES DEFAULT (0..100)
--------------------------------------------------------------------------- */
#define CFG_VOL_PASSO       55
#define CFG_VOL_PULO        60
#define CFG_VOL_PARTIR      75
#define CFG_VOL_COLOCAR     70
#define CFG_VOL_RECOLHER    70
#define CFG_VOL_DANO        85
#define CFG_VOL_MOB         70
#define CFG_VOL_AGUA        50
#define CFG_VOL_MUSICA      35

/* ---------------------------------------------------------------------------
   [8] COR DO PERSONAGEM
--------------------------------------------------------------------------- */
#define CFG_CORES_MAX       12
#define CFG_DEF_COR         0

/* ---------------------------------------------------------------------------
   [9] DIFICULDADE
   
   1 CRIATIVO   sem dano, blocos infinitos, escavacao instantanea
   2 NORMAL     o equilibrio
   3 SOBREVIV   mobs mais rapidos, fome activa, queda doi
--------------------------------------------------------------------------- */
#define CFG_DIF_MAX         3
#define CFG_DEF_DIFICULDADE 2

#define CFG_DIF1_MOB_VEL    60
#define CFG_DIF1_DANO       0
#define CFG_DIF1_ESCAV      400     /* % da velocidade de escavacao */

#define CFG_DIF2_MOB_VEL    100
#define CFG_DIF2_DANO       100
#define CFG_DIF2_ESCAV      100

#define CFG_DIF3_MOB_VEL    135
#define CFG_DIF3_DANO       150
#define CFG_DIF3_ESCAV      75

/* ---------------------------------------------------------------------------
   [10] VISUAL
--------------------------------------------------------------------------- */
#define CFG_DEF_LUZ         1       /* iluminacao por profundidade */
#define CFG_DEF_ATMOSFERA   1
#define CFG_DEF_PARTICULAS  1
#define CFG_DEF_CICLO_DIA   1
#define CFG_DEF_GRADE       0       /* grelha de blocos visivel */

/* ---------------------------------------------------------------------------
   [11] AUDIO — constantes do mixer HDA
--------------------------------------------------------------------------- */
#define CFG_MIX_FRAMES      1920
#define CFG_MIX_PERIODO_MS  45
#define CFG_MIX_MAX_BLOCOS  2
#define CFG_SFX_MAX         15000
#define CFG_EV_SLOTS        6
#define CFG_MUS_FRAMES      192000
#define CFG_HDA_CHUNK       4096

/* ---------------------------------------------------------------------------
   [12] MENU
--------------------------------------------------------------------------- */
#define CFG_MENU_FUNDO_COR  0x101828
#define CFG_MENU_BORDA_COR  0x4CAF50
#define CFG_CFG_BORDA_COR   0x40A0E0

/* ---------------------------------------------------------------------------
   [13] PERSISTENCIA
--------------------------------------------------------------------------- */
#define CFG_FILE            "CRAFT.CFG"
#define CFG_HS_FILE         "CRAFT.DAT"
#define CFG_WORLD_FILE      "CRAFT.WLD"
#define CFG_MAGIC           0x43464346u
#define CFG_WORLD_MAGIC     0x43574C44u
#define CFG_DEBUG           0
#define CFG_SEM_AUDIO       0

#endif /* CF_CONFIG_H */
