/* ============================================================================
   WP_CONFIG.H — PAINEL DE CONTROLO (limites de compilacao)
   
   AUDIO PLAYER LBF  ·  base LBF-OS v3.0
   
   ---------------------------------------------------------------------------
   UM SO FICHEIRO DE CONFIGURACAO
   ---------------------------------------------------------------------------
   Este ficheiro serve o wavplayer.c (legado) e o audplay.c (unificado).
   
   Tentar criar um AP_CONFIG.H separado duplicava a geometria e produzia
   dezenas de avisos de redefinicao, porque o WP_RUNTIME.H inclui este.
   A solucao: uma unica fonte de verdade, com alias AP_* no fim.
   
   ---------------------------------------------------------------------------
   HISTORICO DAS DECISOES
   ---------------------------------------------------------------------------
   v1.2  PRE-CARGA EM RAM. O streaming por offset era o gargalo: uma
         faixa de 9 MB dava 285 chamadas a sys_fat_read_at, cada uma a
         repercorrer a cadeia FAT desde o inicio. ~5 min para 53 s de audio.
   
   v3.0  BLOCOS DE 256 KB. Aprendido com o AVI: o custo de sys_fat_read_at
         e por CHAMADA (percorre a cadeia FAT), nao por byte. Blocos
         grandes reduzem as syscalls em uma ordem de grandeza.
         
         No kernel, em paralelo: cache de posicao na cadeia FAT. Cada
         leitura sequencial avanca de onde ficou em vez de recomecar.
         De 8 minutos para 5 segundos.
============================================================================ */
#ifndef WP_CONFIG_H
#define WP_CONFIG_H

/* ---------------------------------------------------------------------------
   [1] IDENTIDADE
--------------------------------------------------------------------------- */
#define CFG_VERSAO          "3.0"
#define CFG_NOME_APP        "AUDIO PLAYER LBF"

/* ---------------------------------------------------------------------------
   [2] GEOMETRIA DA JANELA
   
   Aprovada em uso. Nao mexer sem verificar que LIST_Y + linhas*LIST_LH
   nao invade WAVE_Y, e que TRANS_Y + TRANS_H cabe em GY+GH.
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

/* areas internas da arena */
#define LIST_X      (GX + 12)
#define LIST_Y      (GY + 40)
#define LIST_W      (GW - 24)
#define LIST_LINHAS 14
#define LIST_LH     22

#define WAVE_X      (GX + 12)
#define WAVE_Y      (GY + 360)
#define WAVE_W      (GW - 24)
#define WAVE_H      120

#define TRANS_X     (GX + 12)
#define TRANS_Y     (GY + 496)
#define TRANS_W     (GW - 24)
#define TRANS_H     44

/* ---------------------------------------------------------------------------
   [3] LIMITES E BUFFERS
--------------------------------------------------------------------------- */
#define WP_MAX_FICHEIROS    128
#define WP_NOME_MAX         64
#define WP_CAMINHO_MAX      200

/* tecto da pre-carga. Acima disto usa streaming por blocos.
   16 MB cobre ~90 s de WAV 44.1k stereo 16-bit, ou ~6 min de MP3 128 kbps. */
#define WP_PRECARGA_MAX     (16u*1024u*1024u)

/* bloco de leitura no modo streaming (fallback).
   64 KB: metade das chamadas de 32 KB. */
#define WP_BLOCO_BYTES      65536

/* buffer de saida. Um bloco de audio e 1920 frames (40 ms @48kHz).
   2048 da folga sem gastar heap a mais. */
#define WP_OUT_FRAMES       2048
#define WP_OUT_BYTES        (WP_OUT_FRAMES*4)

/* pontos da forma de onda guardados. O desenho usa WP_WAVE_REAL
   definido no .c (154); este e so o tecto do array. */
#define WP_WAVE_PONTOS      616

/* ---------------------------------------------------------------------------
   [4] AUDIO — formato de saida FIXO exigido pelo HDA
   
   Nao ha negociacao. Qualquer ficheiro tem de ser convertido para isto.
--------------------------------------------------------------------------- */
#define WP_SAIDA_HZ         48000
#define WP_SAIDA_CANAIS     2
#define WP_SAIDA_BITS       16

/* ---------------------------------------------------------------------------
   [5] VOLUME DEFAULT
--------------------------------------------------------------------------- */
#define CFG_DEF_VOLUME      80
#define CFG_VOL_MIN         0
#define CFG_VOL_MAX         100

/* ---------------------------------------------------------------------------
   [6] VISUAL
--------------------------------------------------------------------------- */
#define CFG_DEF_WAVEFORM    1
#define CFG_DEF_VU          1
#define CFG_DEF_SPECTRO     1

/* ---------------------------------------------------------------------------
   [7] COMPORTAMENTO
--------------------------------------------------------------------------- */
#define CFG_DEF_REPEAT      0       /* 0=off 1=faixa 2=lista */
#define CFG_DEF_SHUFFLE     0
#define CFG_DEF_AUTOPLAY    0       /* tocar ao seleccionar */

/* ---------------------------------------------------------------------------
   [8] MENU
--------------------------------------------------------------------------- */
#define CFG_MENU_FUNDO_COR  0x0C1424
#define CFG_MENU_BORDA_COR  0x40C0E0
#define CFG_CFG_BORDA_COR   0x40A0E0

/* ---------------------------------------------------------------------------
   [9] PERSISTENCIA / DEPURACAO
   
   CFG_FILE mantem o nome antigo para nao perder as configuracoes
   ja gravadas pelo wavplayer. O formato e compativel.
--------------------------------------------------------------------------- */
#define CFG_FILE            "WAVPLAY.CFG"
#define CFG_MAGIC           0x57504346u
#define CFG_DEBUG           0

/* ============================================================================
   [10] ALIAS AP_* — usados pelo audplay.c
   
   ---------------------------------------------------------------------------
   Porque alias e nao um config novo
   ---------------------------------------------------------------------------
   O audplay.c usa nomenclatura AP_* (Audio Player) para distinguir do
   legado. Mas a geometria e os limites sao os mesmos, e duplica-los
   num AP_CONFIG.H causava conflitos de redefinicao.
   
   Aqui ficam os alias. Uma definicao, dois nomes.
============================================================================ */

#define AP_MAX_FICHEIROS    WP_MAX_FICHEIROS
#define AP_NOME_MAX         WP_NOME_MAX
#define AP_CAMINHO_MAX      WP_CAMINHO_MAX
#define AP_PRECARGA_MAX     WP_PRECARGA_MAX
#define AP_BLOCO_BYTES      WP_BLOCO_BYTES
#define AP_OUT_FRAMES       WP_OUT_FRAMES
#define AP_OUT_BYTES        WP_OUT_BYTES
#define AP_WAVE_PONTOS      WP_WAVE_PONTOS
#define AP_SAIDA_HZ         WP_SAIDA_HZ
#define AP_SAIDA_CANAIS     WP_SAIDA_CANAIS
#define AP_SAIDA_BITS       WP_SAIDA_BITS

#endif /* WP_CONFIG_H */
