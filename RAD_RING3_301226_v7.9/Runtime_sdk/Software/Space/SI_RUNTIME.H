/* ============================================================================
   SI_RUNTIME.H — configuracao em tempo de execucao
   
   Incluido NO TOPO do space.c, logo depois do SI_CONFIG.H.
   NAO contem menus nem desenho.
   
   Depende apenas de: SI_CONFIG.H, uint32_t, file_info_t, sys_fat_*
============================================================================ */
#ifndef SI_RUNTIME_H
#define SI_RUNTIME_H

#include "SI_CONFIG.H"

/* ---------------------------------------------------------------------------
   PALETA DE CORES DA NAVE
--------------------------------------------------------------------------- */
typedef struct {
    const char* nome;
    uint32_t    rgb;
} CorNave;

static const CorNave PALETA[CFG_CORES_MAX] = {
    { "VERDE CLASSICO", 0x40FF80 },
    { "CIANO",          0x40D0FF },
    { "AMARELO OURO",   0xFFD040 },
    { "VERMELHO F1",    0xFF4050 },
    { "LARANJA",        0xFF8020 },
    { "ROXO",           0xC060FF },
    { "ROSA",           0xFF60A0 },
    { "BRANCO PEROLA",  0xE8F0FF },
    { "PRATA",          0xA0B0C0 },
    { "VERDE LIMAO",    0x90FF40 },
    { "AZUL MARINHO",   0x3060E0 },
    { "TURQUESA",       0x30E0C0 }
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
    int onda_ini;

    /* aplicacao imediata */
    int cor;
    int vel_nave;       /* x10 */
    int cadencia;       /* frames */
    int agressao;       /* % */

    int vol_tiro;
    int vol_explosao;
    int vol_bomba;
    int vol_powerup;
    int vol_ufo;
    int vol_nave_hit;
    int vol_onda;
    int vol_musica;

    int atmosfera;
    int particulas;
    int estrelas;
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
    Cfg.onda_ini    = cfg_clamp(Cfg.onda_ini,1,SI_N_ONDAS);

    Cfg.cor         = cfg_clamp(Cfg.cor,0,CFG_CORES_MAX-1);
    Cfg.vel_nave    = cfg_clamp(Cfg.vel_nave,CFG_VEL_NAVE_MIN,CFG_VEL_NAVE_MAX);
    Cfg.cadencia    = cfg_clamp(Cfg.cadencia,CFG_CADENCIA_MIN,CFG_CADENCIA_MAX);
    Cfg.agressao    = cfg_clamp(Cfg.agressao,CFG_AGRESSAO_MIN,CFG_AGRESSAO_MAX);

    Cfg.vol_tiro     = cfg_clamp(Cfg.vol_tiro,0,100);
    Cfg.vol_explosao = cfg_clamp(Cfg.vol_explosao,0,100);
    Cfg.vol_bomba    = cfg_clamp(Cfg.vol_bomba,0,100);
    Cfg.vol_powerup  = cfg_clamp(Cfg.vol_powerup,0,100);
    Cfg.vol_ufo      = cfg_clamp(Cfg.vol_ufo,0,100);
    Cfg.vol_nave_hit = cfg_clamp(Cfg.vol_nave_hit,0,100);
    Cfg.vol_onda     = cfg_clamp(Cfg.vol_onda,0,100);
    Cfg.vol_musica   = cfg_clamp(Cfg.vol_musica,0,100);

    Cfg.atmosfera  = Cfg.atmosfera  ? 1 : 0;
    Cfg.particulas = Cfg.particulas ? 1 : 0;
    Cfg.estrelas   = Cfg.estrelas   ? 1 : 0;
}

static void Cfg_Defaults(void){
    Cfg.magic       = CFG_MAGIC;

    Cfg.dificuldade = CFG_DEF_DIFICULDADE;
    Cfg.vidas_ini   = CFG_DEF_VIDAS;
    Cfg.onda_ini    = CFG_DEF_ONDA_INI;

    Cfg.cor         = CFG_DEF_COR;
    Cfg.vel_nave    = CFG_DEF_VEL_NAVE;
    Cfg.cadencia    = CFG_DEF_CADENCIA;
    Cfg.agressao    = CFG_DEF_AGRESSAO;

    Cfg.vol_tiro     = CFG_VOL_TIRO;
    Cfg.vol_explosao = CFG_VOL_EXPLOSAO;
    Cfg.vol_bomba    = CFG_VOL_BOMBA;
    Cfg.vol_powerup  = CFG_VOL_POWERUP;
    Cfg.vol_ufo      = CFG_VOL_UFO;
    Cfg.vol_nave_hit = CFG_VOL_NAVE_HIT;
    Cfg.vol_onda     = CFG_VOL_ONDA;
    Cfg.vol_musica   = CFG_VOL_MUSICA;

    Cfg.atmosfera  = CFG_DEF_ATMOSFERA;
    Cfg.particulas = CFG_DEF_PARTICULAS;
    Cfg.estrelas   = CFG_DEF_ESTRELAS;

    Cfg_Validar();
}

/* ---------------------------------------------------------------------------
   GETTERS usados pelo motor do jogo
--------------------------------------------------------------------------- */
static uint32_t Cfg_CorNave(void){ return PALETA[Cfg.cor].rgb; }
static const char* Cfg_CorNome(void){ return PALETA[Cfg.cor].nome; }

static float Cfg_VelNave(void){ return (float)Cfg.vel_nave / 10.0f; }

static float Cfg_DifBomba(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_BOMBA / 100.0f;
        case 3:  return CFG_DIF3_BOMBA / 100.0f;
        default: return CFG_DIF2_BOMBA / 100.0f;
    }
}
static float Cfg_DifMarcha(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_MARCHA / 100.0f;
        case 3:  return CFG_DIF3_MARCHA / 100.0f;
        default: return CFG_DIF2_MARCHA / 100.0f;
    }
}
static float Cfg_DifBarreira(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_BARREIRA / 100.0f;
        case 3:  return CFG_DIF3_BARREIRA / 100.0f;
        default: return CFG_DIF2_BARREIRA / 100.0f;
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

#endif /* SI_RUNTIME_H */
