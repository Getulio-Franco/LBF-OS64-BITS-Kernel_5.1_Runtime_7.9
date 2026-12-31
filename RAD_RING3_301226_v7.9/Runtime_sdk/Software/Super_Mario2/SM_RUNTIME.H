/* ============================================================================
   SM_RUNTIME.H — configuracao em tempo de execucao
   
   Incluido NO TOPO do mario.c, logo depois do SM_CONFIG.H.
   NAO contem menus nem desenho.
   
   Depende apenas de: SM_CONFIG.H, uint32_t, file_info_t, sys_fat_*
============================================================================ */
#ifndef SM_RUNTIME_H
#define SM_RUNTIME_H

#include "SM_CONFIG.H"

/* ---------------------------------------------------------------------------
   PALETA DE CORES DO MARIO
   
   Cada entrada define roupa (chapeu/camisa) e macacao.
   O modo FOGO sobrepoe branco+vermelho, como no original.
--------------------------------------------------------------------------- */
typedef struct {
    const char* nome;
    uint32_t    roupa;
    uint32_t    macacao;
} CorMario;

static const CorMario PALETA[CFG_CORES_MAX] = {
    { "VERMELHO CLASSICO", 0xE02020, 0x2050D0 },
    { "VERDE LUIGI",       0x30B040, 0x2050D0 },
    { "AZUL GELO",         0x40A0E0, 0xF0F0F0 },
    { "AMARELO WARIO",     0xF0C020, 0x8040A0 },
    { "LARANJA",           0xF07820, 0x304890 },
    { "ROXO WALUIGI",      0x8040C0, 0x282838 },
    { "ROSA PEACH",        0xF060A0, 0xF0E0F0 },
    { "CIANO",             0x20D0D0, 0x1848A0 },
    { "BRANCO PEROLA",     0xE8E8F0, 0xA03030 },
    { "PRETO SOMBRA",      0x383C48, 0x181C28 },
    { "DOURADO",           0xD4AF37, 0x603818 },
    { "TURQUESA",          0x30D0A0, 0x205060 }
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

    /* aplicacao imediata */
    int cor;
    int grav;           /* x100 */
    int vel_andar;      /* x100 */
    int vel_correr;     /* x100 */
    int pulo;           /* x100 */
    int tempo_mult;     /* % */

    int vol_pulo;
    int vol_moeda;
    int vol_bloco;
    int vol_powerup;
    int vol_inimigo;
    int vol_morte;
    int vol_fase;
    int vol_bip;
    int vol_musica;

    int atmosfera;
    int particulas;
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
    Cfg.fase_ini    = cfg_clamp(Cfg.fase_ini,1,SM_NUM_FASES);

    Cfg.cor         = cfg_clamp(Cfg.cor,0,CFG_CORES_MAX-1);
    Cfg.grav        = cfg_clamp(Cfg.grav,CFG_GRAV_MIN,CFG_GRAV_MAX);
    Cfg.vel_andar   = cfg_clamp(Cfg.vel_andar,CFG_VEL_ANDAR_MIN,CFG_VEL_ANDAR_MAX);
    Cfg.vel_correr  = cfg_clamp(Cfg.vel_correr,CFG_VEL_CORRER_MIN,CFG_VEL_CORRER_MAX);
    Cfg.pulo        = cfg_clamp(Cfg.pulo,CFG_PULO_MIN,CFG_PULO_MAX);
    Cfg.tempo_mult  = cfg_clamp(Cfg.tempo_mult,CFG_TEMPO_MIN,CFG_TEMPO_MAX);

    Cfg.vol_pulo    = cfg_clamp(Cfg.vol_pulo,0,100);
    Cfg.vol_moeda   = cfg_clamp(Cfg.vol_moeda,0,100);
    Cfg.vol_bloco   = cfg_clamp(Cfg.vol_bloco,0,100);
    Cfg.vol_powerup = cfg_clamp(Cfg.vol_powerup,0,100);
    Cfg.vol_inimigo = cfg_clamp(Cfg.vol_inimigo,0,100);
    Cfg.vol_morte   = cfg_clamp(Cfg.vol_morte,0,100);
    Cfg.vol_fase    = cfg_clamp(Cfg.vol_fase,0,100);
    Cfg.vol_bip     = cfg_clamp(Cfg.vol_bip,0,100);
    Cfg.vol_musica  = cfg_clamp(Cfg.vol_musica,0,100);

    Cfg.atmosfera  = Cfg.atmosfera  ? 1 : 0;
    Cfg.particulas = Cfg.particulas ? 1 : 0;
    Cfg.final_rico = Cfg.final_rico ? 1 : 0;
}

static void Cfg_Defaults(void){
    Cfg.magic       = CFG_MAGIC;

    Cfg.dificuldade = CFG_DEF_DIFICULDADE;
    Cfg.vidas_ini   = CFG_DEF_VIDAS;
    Cfg.fase_ini    = CFG_DEF_FASE_INI;

    Cfg.cor         = CFG_DEF_COR;
    Cfg.grav        = CFG_DEF_GRAV;
    Cfg.vel_andar   = CFG_DEF_VEL_ANDAR;
    Cfg.vel_correr  = CFG_DEF_VEL_CORRER;
    Cfg.pulo        = CFG_DEF_PULO;
    Cfg.tempo_mult  = CFG_DEF_TEMPO_MULT;

    Cfg.vol_pulo    = CFG_VOL_PULO;
    Cfg.vol_moeda   = CFG_VOL_MOEDA;
    Cfg.vol_bloco   = CFG_VOL_BLOCO;
    Cfg.vol_powerup = CFG_VOL_POWERUP;
    Cfg.vol_inimigo = CFG_VOL_INIMIGO;
    Cfg.vol_morte   = CFG_VOL_MORTE;
    Cfg.vol_fase    = CFG_VOL_FASE;
    Cfg.vol_bip     = CFG_VOL_BIP;
    Cfg.vol_musica  = CFG_VOL_MUSICA;

    Cfg.atmosfera  = CFG_DEF_ATMOSFERA;
    Cfg.particulas = CFG_DEF_PARTICULAS;
    Cfg.final_rico = CFG_DEF_FINAL_RICO;

    Cfg_Validar();
}

/* ---------------------------------------------------------------------------
   GETTERS usados pelo motor do jogo
--------------------------------------------------------------------------- */
static uint32_t Cfg_CorRoupa(void){ return PALETA[Cfg.cor].roupa; }
static uint32_t Cfg_CorMacacao(void){ return PALETA[Cfg.cor].macacao; }
static const char* Cfg_CorNome(void){ return PALETA[Cfg.cor].nome; }

static float Cfg_DifTempo(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_TEMPO / 100.0f;
        case 3:  return CFG_DIF3_TEMPO / 100.0f;
        default: return CFG_DIF2_TEMPO / 100.0f;
    }
}
static float Cfg_DifInimVel(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_INIM_VEL / 100.0f;
        case 3:  return CFG_DIF3_INIM_VEL / 100.0f;
        default: return CFG_DIF2_INIM_VEL / 100.0f;
    }
}
static float Cfg_DifGrav(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_GRAV / 100.0f;
        case 3:  return CFG_DIF3_GRAV / 100.0f;
        default: return CFG_DIF2_GRAV / 100.0f;
    }
}
static const char* Cfg_DifNome(void){
    switch(Cfg.dificuldade){
        case 1:  return "FACIL";
        case 3:  return "DIFICIL";
        default: return "NORMAL";
    }
}

/* valores efectivos, ja com dificuldade aplicada */
static float Cfg_Grav(void){
    return ((float)Cfg.grav/100.0f)*Cfg_DifGrav();
}
static float Cfg_VelAndar(void){ return (float)Cfg.vel_andar/100.0f; }
static float Cfg_VelCorrer(void){ return (float)Cfg.vel_correr/100.0f; }
static float Cfg_Pulo(void){ return (float)Cfg.pulo/100.0f; }

static int Cfg_TempoFase(int base){
    int v=(int)((float)base*(float)Cfg.tempo_mult/100.0f*Cfg_DifTempo());
    return cfg_clamp(v,60,999);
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

#endif /* SM_RUNTIME_H */
