/* ============================================================================
   BM_RUNTIME.H — configuracao em tempo de execucao
   
   Incluido NO TOPO do bomberman.c, logo depois do BM_CONFIG.H.
   NAO contem menus nem desenho.
   
   Depende apenas de: BM_CONFIG.H, uint32_t, file_info_t, sys_fat_*
============================================================================ */
#ifndef BM_RUNTIME_H
#define BM_RUNTIME_H

#include "BM_CONFIG.H"

/* ---------------------------------------------------------------------------
   PALETA DE CORES DO BOMBERMAN
   
   A cor afecta o capacete e o macacao. O corpo fica branco/classico
   para manter a leitura do sprite em qualquer tema.
--------------------------------------------------------------------------- */
typedef struct {
    const char* nome;
    uint32_t    capacete;
    uint32_t    macacao;
} CorBomber;

static const CorBomber PALETA[CFG_CORES_MAX] = {
    { "AZUL CLASSICO", 0x3888E0, 0x2856B8 },
    { "VERMELHO F1",   0xE04040, 0xA02828 },
    { "VERDE LIMAO",   0x50C040, 0x2C8030 },
    { "AMARELO OURO",  0xE0B020, 0xA07818 },
    { "LARANJA",       0xF07820, 0xB05018 },
    { "ROXO",          0xA050E0, 0x7030A8 },
    { "CIANO",         0x20C0D0, 0x188898 },
    { "ROSA",          0xF060A0, 0xB04070 },
    { "BRANCO PEROLA", 0xD8D8E8, 0x9898B0 },
    { "PRETO",         0x404450, 0x282C38 },
    { "TURQUESA",      0x30D0A0, 0x209870 },
    { "AZUL MARINHO",  0x2848B0, 0x1C3480 }
};

/* ---------------------------------------------------------------------------
   CONFIGURACAO VIVA
   
   ATENCAO: aqui dentro so DECLARACOES de campos. Nunca codigo.
--------------------------------------------------------------------------- */
typedef struct {
    uint32_t magic;

    /* so aplica na proxima partida */
    int dificuldade;
    int vidas_ini;
    int fase_ini;
    int bombas_ini;
    int fogo_ini;

    /* aplicacao imediata */
    int cor;
    int vel_jogador;    /* x10 */
    int assist;         /* x10 */

    int vol_planta;
    int vol_explosao;
    int vol_bloco;
    int vol_inimigo;
    int vol_powerup;
    int vol_morte;
    int vol_porta;
    int vol_fase;
    int vol_musica;

    int ambiente;
    int particulas;
    int perigo_vis;
    int final_rico;
} Config;

static Config Cfg;

/* ---------------------------------------------------------------------------
   HELPERS
--------------------------------------------------------------------------- */
static int cfg_clamp(int v,int lo,int hi){
    if(v<lo) return lo;
    if(v>hi) return hi;
    return v;
}

static void Cfg_Validar(void){
    Cfg.magic       = CFG_MAGIC;

    Cfg.dificuldade = cfg_clamp(Cfg.dificuldade,1,CFG_DIF_MAX);
    Cfg.vidas_ini   = cfg_clamp(Cfg.vidas_ini,CFG_VIDAS_MIN,CFG_VIDAS_MAX);
    Cfg.fase_ini    = cfg_clamp(Cfg.fase_ini,1,BM_N_FASES);
    Cfg.bombas_ini  = cfg_clamp(Cfg.bombas_ini,CFG_BOMBAS_INI_MIN,CFG_BOMBAS_INI_MAX);
    Cfg.fogo_ini    = cfg_clamp(Cfg.fogo_ini,CFG_FOGO_INI_MIN,CFG_FOGO_INI_MAX);

    Cfg.cor         = cfg_clamp(Cfg.cor,0,CFG_CORES_MAX-1);
    Cfg.vel_jogador = cfg_clamp(Cfg.vel_jogador,CFG_VEL_JOG_MIN,CFG_VEL_JOG_MAX);
    Cfg.assist      = cfg_clamp(Cfg.assist,CFG_ASSIST_MIN,CFG_ASSIST_MAX);

    Cfg.vol_planta   = cfg_clamp(Cfg.vol_planta,0,100);
    Cfg.vol_explosao = cfg_clamp(Cfg.vol_explosao,0,100);
    Cfg.vol_bloco    = cfg_clamp(Cfg.vol_bloco,0,100);
    Cfg.vol_inimigo  = cfg_clamp(Cfg.vol_inimigo,0,100);
    Cfg.vol_powerup  = cfg_clamp(Cfg.vol_powerup,0,100);
    Cfg.vol_morte    = cfg_clamp(Cfg.vol_morte,0,100);
    Cfg.vol_porta    = cfg_clamp(Cfg.vol_porta,0,100);
    Cfg.vol_fase     = cfg_clamp(Cfg.vol_fase,0,100);
    Cfg.vol_musica   = cfg_clamp(Cfg.vol_musica,0,100);

    Cfg.ambiente   = Cfg.ambiente   ? 1 : 0;
    Cfg.particulas = Cfg.particulas ? 1 : 0;
    Cfg.perigo_vis = Cfg.perigo_vis ? 1 : 0;
    Cfg.final_rico = Cfg.final_rico ? 1 : 0;
}

static void Cfg_Defaults(void){
    Cfg.magic       = CFG_MAGIC;

    Cfg.dificuldade = CFG_DEF_DIFICULDADE;
    Cfg.vidas_ini   = CFG_DEF_VIDAS;
    Cfg.fase_ini    = CFG_DEF_FASE_INI;
    Cfg.bombas_ini  = CFG_DEF_BOMBAS_INI;
    Cfg.fogo_ini    = CFG_DEF_FOGO_INI;

    Cfg.cor         = CFG_DEF_COR;
    Cfg.vel_jogador = CFG_DEF_VEL_JOGADOR;
    Cfg.assist      = CFG_DEF_ASSIST;

    Cfg.vol_planta   = CFG_VOL_PLANTA;
    Cfg.vol_explosao = CFG_VOL_EXPLOSAO;
    Cfg.vol_bloco    = CFG_VOL_BLOCO;
    Cfg.vol_inimigo  = CFG_VOL_INIMIGO;
    Cfg.vol_powerup  = CFG_VOL_POWERUP;
    Cfg.vol_morte    = CFG_VOL_MORTE;
    Cfg.vol_porta    = CFG_VOL_PORTA;
    Cfg.vol_fase     = CFG_VOL_FASE;
    Cfg.vol_musica   = CFG_VOL_MUSICA;

    Cfg.ambiente   = CFG_DEF_AMBIENTE;
    Cfg.particulas = CFG_DEF_PARTICULAS;
    Cfg.perigo_vis = CFG_DEF_PERIGO_VIS;
    Cfg.final_rico = CFG_DEF_FINAL_RICO;

    Cfg_Validar();
}

/* ---------------------------------------------------------------------------
   GETTERS usados pelo motor do jogo
--------------------------------------------------------------------------- */
static uint32_t Cfg_CorCapacete(void){ return PALETA[Cfg.cor].capacete; }
static uint32_t Cfg_CorMacacao(void){ return PALETA[Cfg.cor].macacao; }
static const char* Cfg_CorNome(void){ return PALETA[Cfg.cor].nome; }

static float Cfg_VelJogador(void){ return (float)Cfg.vel_jogador / 10.0f; }
static float Cfg_Assist(void){ return (float)Cfg.assist / 10.0f; }

static float Cfg_DifInimVel(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_INIM_VEL / 100.0f;
        case 3:  return CFG_DIF3_INIM_VEL / 100.0f;
        default: return CFG_DIF2_INIM_VEL / 100.0f;
    }
}
static float Cfg_DifDensidade(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_DENSIDADE / 100.0f;
        case 3:  return CFG_DIF3_DENSIDADE / 100.0f;
        default: return CFG_DIF2_DENSIDADE / 100.0f;
    }
}
static float Cfg_DifDrop(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_DROP / 100.0f;
        case 3:  return CFG_DIF3_DROP / 100.0f;
        default: return CFG_DIF2_DROP / 100.0f;
    }
}
static float Cfg_DifQtdInim(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_QTD_INIM / 100.0f;
        case 3:  return CFG_DIF3_QTD_INIM / 100.0f;
        default: return CFG_DIF2_QTD_INIM / 100.0f;
    }
}
static const char* Cfg_DifNome(void){
    switch(Cfg.dificuldade){
        case 1:  return "FACIL";
        case 3:  return "DIFICIL";
        default: return "NORMAL";
    }
}

/* ---------------------------------------------------------------------------
   PERSISTENCIA
--------------------------------------------------------------------------- */
static void Cfg_Salvar(void){
    Cfg.magic = CFG_MAGIC;
    sys_fat_write(CFG_FILE,(void*)&Cfg,(uint32_t)sizeof(Config));
}

static void Cfg_Carregar(void){
    file_info_t fi;

    Cfg_Defaults();

    if(sys_fat_stat(CFG_FILE,&fi)!=0) return;
    if(fi.size != sizeof(Config))     return;

    Config tmp;
    int n = sys_fat_read(CFG_FILE,(char*)&tmp,(uint32_t)sizeof(Config));
    if(n != (int)sizeof(Config)) return;
    if(tmp.magic != CFG_MAGIC)   return;

    Cfg = tmp;
    Cfg_Validar();
}

#endif /* BM_RUNTIME_H */
