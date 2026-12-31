/* ============================================================================
   AK_RUNTIME.H — configuracao em tempo de execucao
   
   Incluido NO TOPO do arkanoid.c, logo depois do AK_CONFIG.H.
   NAO contem menus nem desenho.
   
   Depende apenas de: AK_CONFIG.H, uint32_t, file_info_t, sys_fat_*
============================================================================ */
#ifndef AK_RUNTIME_H
#define AK_RUNTIME_H

#include "AK_CONFIG.H"

/* ---------------------------------------------------------------------------
   PALETA DE CORES DA RAQUETE
--------------------------------------------------------------------------- */
typedef struct {
    const char* nome;
    uint32_t    rgb;
} CorPaddle;

static const CorPaddle PALETA[CFG_CORES_MAX] = {
    { "AZUL CLASSICO", 0x4080D0 },
    { "VERMELHO F1",   0xE04040 },
    { "AMARELO OURO",  0xF0C020 },
    { "VERDE LIMAO",   0x50D040 },
    { "LARANJA",       0xF07820 },
    { "ROXO",          0xA050E0 },
    { "CIANO",         0x20D0D0 },
    { "ROSA",          0xF060A0 },
    { "BRANCO PEROLA", 0xE8E8F0 },
    { "PRATA",         0xA0A8B4 },
    { "TURQUESA",      0x30E0C0 },
    { "AZUL MARINHO",  0x2040A0 }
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
    int vel_paddle;     /* x10 */
    int vel_bola;       /* x10 */
    int paddle_w;

    int vol_paddle;
    int vol_bloco;
    int vol_metal;
    int vol_powerup;
    int vol_laser;
    int vol_perde;
    int vol_fase;
    int vol_fogo;
    int vol_musica;

    int ambiente;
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
    Cfg.fase_ini    = cfg_clamp(Cfg.fase_ini,1,AK_N_FASES);

    Cfg.cor         = cfg_clamp(Cfg.cor,0,CFG_CORES_MAX-1);
    Cfg.vel_paddle  = cfg_clamp(Cfg.vel_paddle,CFG_VEL_PADDLE_MIN,CFG_VEL_PADDLE_MAX);
    Cfg.vel_bola    = cfg_clamp(Cfg.vel_bola,CFG_VEL_BOLA_MIN,CFG_VEL_BOLA_MAX);
    Cfg.paddle_w    = cfg_clamp(Cfg.paddle_w,CFG_PADDLE_W_MIN,CFG_PADDLE_W_MAX);

    Cfg.vol_paddle  = cfg_clamp(Cfg.vol_paddle,0,100);
    Cfg.vol_bloco   = cfg_clamp(Cfg.vol_bloco,0,100);
    Cfg.vol_metal   = cfg_clamp(Cfg.vol_metal,0,100);
    Cfg.vol_powerup = cfg_clamp(Cfg.vol_powerup,0,100);
    Cfg.vol_laser   = cfg_clamp(Cfg.vol_laser,0,100);
    Cfg.vol_perde   = cfg_clamp(Cfg.vol_perde,0,100);
    Cfg.vol_fase    = cfg_clamp(Cfg.vol_fase,0,100);
    Cfg.vol_fogo    = cfg_clamp(Cfg.vol_fogo,0,100);
    Cfg.vol_musica  = cfg_clamp(Cfg.vol_musica,0,100);

    Cfg.ambiente   = Cfg.ambiente   ? 1 : 0;
    Cfg.particulas = Cfg.particulas ? 1 : 0;
    Cfg.final_rico = Cfg.final_rico ? 1 : 0;
}

static void Cfg_Defaults(void){
    Cfg.magic       = CFG_MAGIC;

    Cfg.dificuldade = CFG_DEF_DIFICULDADE;
    Cfg.vidas_ini   = CFG_DEF_VIDAS;
    Cfg.fase_ini    = CFG_DEF_FASE_INI;

    Cfg.cor         = CFG_DEF_COR;
    Cfg.vel_paddle  = CFG_DEF_VEL_PADDLE;
    Cfg.vel_bola    = CFG_DEF_VEL_BOLA;
    Cfg.paddle_w    = CFG_DEF_PADDLE_W;

    Cfg.vol_paddle  = CFG_VOL_PADDLE;
    Cfg.vol_bloco   = CFG_VOL_BLOCO;
    Cfg.vol_metal   = CFG_VOL_METAL;
    Cfg.vol_powerup = CFG_VOL_POWERUP;
    Cfg.vol_laser   = CFG_VOL_LASER;
    Cfg.vol_perde   = CFG_VOL_PERDE;
    Cfg.vol_fase    = CFG_VOL_FASE;
    Cfg.vol_fogo    = CFG_VOL_FOGO;
    Cfg.vol_musica  = CFG_VOL_MUSICA;

    Cfg.ambiente   = CFG_DEF_AMBIENTE;
    Cfg.particulas = CFG_DEF_PARTICULAS;
    Cfg.final_rico = CFG_DEF_FINAL_RICO;

    Cfg_Validar();
}

/* ---------------------------------------------------------------------------
   GETTERS usados pelo motor do jogo
--------------------------------------------------------------------------- */
static uint32_t Cfg_CorPaddle(void){ return PALETA[Cfg.cor].rgb; }
static const char* Cfg_CorNome(void){ return PALETA[Cfg.cor].nome; }

static float Cfg_VelPaddle(void){ return (float)Cfg.vel_paddle / 10.0f; }
static float Cfg_VelBolaBase(void){ return (float)Cfg.vel_bola / 10.0f; }

static float Cfg_DifBola(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_BOLA / 100.0f;
        case 3:  return CFG_DIF3_BOLA / 100.0f;
        default: return CFG_DIF2_BOLA / 100.0f;
    }
}
static float Cfg_DifPaddle(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_PADDLE / 100.0f;
        case 3:  return CFG_DIF3_PADDLE / 100.0f;
        default: return CFG_DIF2_PADDLE / 100.0f;
    }
}
static float Cfg_DifDrop(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_DROP / 100.0f;
        case 3:  return CFG_DIF3_DROP / 100.0f;
        default: return CFG_DIF2_DROP / 100.0f;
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

#endif /* AK_RUNTIME_H */
