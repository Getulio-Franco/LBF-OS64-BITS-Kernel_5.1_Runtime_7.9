/* ============================================================================
   TG_CONFIG.H — PAINEL DE CONTROLO (limites de compilacao)
   
   BASE OFICIAL DOS JOGOS LBF-OS  ·  v5.4
   
   Unico ficheiro a mexer para mudar o jogo base.
   O menu de runtime escolhe DENTRO destes limites.
   
   NAO depende de mais nada. Pode ser incluido no topo de qualquer unidade.
============================================================================ */
#ifndef TG_CONFIG_H
#define TG_CONFIG_H

/* ---------------------------------------------------------------------------
   [1] IDENTIDADE
--------------------------------------------------------------------------- */
#define CFG_VERSAO          "5.4"
#define CFG_NOME_JOGO       "TOP GEAR LBF"

/* ---------------------------------------------------------------------------
   [2] CONVERSAO E PASSO BASE
   
   Estao AQUI porque o TG_RUNTIME.H precisa deles.
   NAO redefinir no topgear.c.
--------------------------------------------------------------------------- */
#define KMH_POR_UNID        13.0f
#define PASSO_Z_BASE        0.0672f

/* ---------------------------------------------------------------------------
   [3] VELOCIDADES (km/h reais, os que aparecem no ecra)
--------------------------------------------------------------------------- */
#define CFG_KMH_JOGADOR     505
#define CFG_KMH_NITRO       585

#define CFG_KMH_LENTO_1     446
#define CFG_KMH_LENTO_2     446
#define CFG_KMH_LENTO_3     446

#define CFG_KMH_INT_1       456     /* HAMILT */
#define CFG_KMH_INT_2       466     /* PROST  */
#define CFG_KMH_INT_3       476     /* MANSEL */
#define CFG_KMH_INT_4       486     /* PIQUET */
#define CFG_KMH_INT_5       496     /* LAUDA  */

#define CFG_KMH_SENNA       510

/* ---------------------------------------------------------------------------
   [4] VOLUMES DEFAULT (0..100)
--------------------------------------------------------------------------- */
#define CFG_VOL_MUSICA      50
#define CFG_VOL_MOTOR       75
#define CFG_VOL_NITRO       80
#define CFG_VOL_ULTRA       80
#define CFG_VOL_DERRAPE     80
#define CFG_VOL_COLISAO     85
#define CFG_VOL_VOLTA       75
#define CFG_VOL_BIP         80
#define CFG_VOL_FOGO        70
#define CFG_VOL_FIM         85

/* ---------------------------------------------------------------------------
   [5] CONCORRENTES
--------------------------------------------------------------------------- */
#define CFG_RIVAIS_MAX      10      /* limite dos arrays */
#define CFG_RIVAIS_ATIVOS   9
#define CFG_RIVAIS_VISIVEIS 9

#define CFG_GRID_SEG_INI    6       /* NAO MEXER: grelha compacta da v3.4 */
#define CFG_GRID_SEG_PASSO  4

/* ---------------------------------------------------------------------------
   [6] DIFICULDADE
--------------------------------------------------------------------------- */
#define CFG_DIF_MAX         3
#define CFG_DEF_DIFICULDADE 2

#define CFG_DIF1_RIVAL      94
#define CFG_DIF1_NITRO      130
#define CFG_DIF1_GRAMA      70

#define CFG_DIF2_RIVAL      100
#define CFG_DIF2_NITRO      100
#define CFG_DIF2_GRAMA      100

#define CFG_DIF3_RIVAL      105
#define CFG_DIF3_NITRO      75
#define CFG_DIF3_GRAMA      140

/* ---------------------------------------------------------------------------
   [7] VELOCIDADE DA PARTIDA (aparencia, nao muda os km/h)
--------------------------------------------------------------------------- */
#define CFG_VEL_NIVEL_MAX   3
#define CFG_DEF_VELOCIDADE  1
#define CFG_VEL_MULT_1      100
#define CFG_VEL_MULT_2      112
#define CFG_VEL_MULT_3      125

/* ---------------------------------------------------------------------------
   [8] VOLTAS
--------------------------------------------------------------------------- */
#define CFG_VOLTAS_MIN      3
#define CFG_VOLTAS_MAX      6
#define CFG_DEF_VOLTAS      3

/* ---------------------------------------------------------------------------
   [9] COR DO CARRO (paleta esta em TG_RUNTIME.H)
--------------------------------------------------------------------------- */
#define CFG_CORES_MAX       12
#define CFG_DEF_COR         0

/* ---------------------------------------------------------------------------
   [10] NITRO / DIRIGIBILIDADE
--------------------------------------------------------------------------- */
#define CFG_NITRO_GASTO     75
#define CFG_NITRO_RECARGA   20
#define CFG_NITRO_PIT       110

#define CFG_VOLANTE_PROP    35
#define CFG_VOLANTE_MIN     6
#define CFG_VOLANTE_MAX     45
#define CFG_VOLANTE_SOLTA   140
#define CFG_PASSO_VOLANTE   26
#define CFG_DEF_CRUZEIRO    1

/* ---------------------------------------------------------------------------
   [11] PISTA
--------------------------------------------------------------------------- */
#define CFG_ACOSTAMENTO     118
#define CFG_FAIXA_DIV       28
#define CFG_FAIXA_ON        2
#define CFG_FAIXA_OFF       2
#define CFG_CURVA_FORCA     30
#define CFG_CURVA_PASSO     8

/* ---------------------------------------------------------------------------
   [12] VISUAL
--------------------------------------------------------------------------- */
#define CFG_CONTAGEM_FRAMES 42
#define CFG_CLASSIF_LINHAS  6
#define CFG_DEF_VELOCIMETRO 1
#define CFG_VELOCIM_RAIO    48
#define CFG_PARTICULAS      120
#define CFG_FOGO_MAX        170
#define CFG_CONFETE_MAX     90
#define CFG_DEF_CEUS        1

/* ---------------------------------------------------------------------------
   [13] AUDIO — constantes do mixer (nao mexer sem motivo forte)
--------------------------------------------------------------------------- */
#define CFG_MIX_FRAMES      1920
#define CFG_MIX_PERIODO_MS  45
#define CFG_MIX_MAX_BLOCOS  2
#define CFG_SFX_MAX         15000
#define CFG_EV_SLOTS        4
#define CFG_MUS_FRAMES      96000
#define CFG_HDA_CHUNK       4096

/* ---------------------------------------------------------------------------
   [14] MENU INICIAL SOBRE O JOGO
   
   O menu principal aparece como caixa centrada na arena, com a pista
   visivel por tras — igual ao ecra de espera classico.
   
   O ecra de CONFIGURACAO vai para o painel direito, deixando a arena
   e o carro completamente livres.
   
   REGRA: nunca desenhar linhas alternadas para escurecer. Isso cria
   o "riscado" ao maximizar. Usamos rectangulos solidos.
--------------------------------------------------------------------------- */
#define CFG_MENU_LARGA_AUTO 1       /* 1 = INICIAR arranca logo com 3-2-1 */
#define CFG_MENU_FUNDO_COR  0x0C1424
#define CFG_MENU_BORDA_COR  0xFF9030
#define CFG_CFG_BORDA_COR   0x40A0E0

/* ---------------------------------------------------------------------------
   [15] PERSISTENCIA / DEPURACAO
--------------------------------------------------------------------------- */
#define CFG_FILE            "TOPGEAR.CFG"
#define CFG_MAGIC           0x47434658u
#define CFG_DEBUG           0
#define CFG_SEM_AUDIO       0

#endif /* TG_CONFIG_H */
