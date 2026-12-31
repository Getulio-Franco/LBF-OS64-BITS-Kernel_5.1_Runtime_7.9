/* ============================================================================
   SN_RUNTIME.H — configuracao em tempo de execucao
   
   Incluido NO TOPO do snake.c, logo depois do SN_CONFIG.H.
   NAO contem menus nem desenho.
   
   Depende apenas de: SN_CONFIG.H, uint32_t, file_info_t, sys_fat_*
============================================================================ */
#ifndef SN_RUNTIME_H
#define SN_RUNTIME_H

#include "SN_CONFIG.H"

/* ---------------------------------------------------------------------------
   PALETA DE CORES DA COBRA
   
   cabeca = cor viva, corpo = tom base que escurece para a cauda
--------------------------------------------------------------------------- */
typedef struct {
    const char* nome;
    uint32_t    cabeca;
    uint32_t    corpo;
} CorCobra;

static const CorCobra PALETA[CFG_CORES_MAX] = {
    { "VERDE CLASSICO", 0x40FF60, 0x30CC50 },
    { "CIANO NEON",     0x40F0FF, 0x28B8D0 },
    { "AMARELO OURO",   0xFFE040, 0xD0A820 },
    { "LARANJA",        0xFF9030, 0xD06818 },
    { "ROSA",           0xFF60B0, 0xD04088 },
    { "ROXO",           0xC070FF, 0x9048D0 },
    { "VERMELHO",       0xFF5050, 0xD03030 },
    { "AZUL",           0x5090FF, 0x3060D0 },
    { "BRANCO PEROLA",  0xF0F0FF, 0xB8B8D0 },
    { "LIMA",           0xC0FF40, 0x90D020 },
    { "TURQUESA",       0x30E0B0, 0x20A880 },
    { "PRATA",          0xC0C8D8, 0x8890A0 }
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
    int passo_ini;      /* x10 */
    int meta_base;

    int vol_come;
    int vol_dourada;
    int vol_poder;
    int vol_escudo;
    int vol_morte;
    int vol_fase;
    int vol_combo;
    int vol_musica;

    int grade;
    int particulas;
    int interpol;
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
    Cfg.fase_ini    = cfg_clamp(Cfg.fase_ini,1,SN_N_FASES);

    Cfg.cor         = cfg_clamp(Cfg.cor,0,CFG_CORES_MAX-1);
    Cfg.passo_ini   = cfg_clamp(Cfg.passo_ini,CFG_PASSO_MIN,CFG_PASSO_MAX);
    Cfg.meta_base   = cfg_clamp(Cfg.meta_base,5,30);

    Cfg.vol_come    = cfg_clamp(Cfg.vol_come,0,100);
    Cfg.vol_dourada = cfg_clamp(Cfg.vol_dourada,0,100);
    Cfg.vol_poder   = cfg_clamp(Cfg.vol_poder,0,100);
    Cfg.vol_escudo  = cfg_clamp(Cfg.vol_escudo,0,100);
    Cfg.vol_morte   = cfg_clamp(Cfg.vol_morte,0,100);
    Cfg.vol_fase    = cfg_clamp(Cfg.vol_fase,0,100);
    Cfg.vol_combo   = cfg_clamp(Cfg.vol_combo,0,100);
    Cfg.vol_musica  = cfg_clamp(Cfg.vol_musica,0,100);

    Cfg.grade      = Cfg.grade      ? 1 : 0;
    Cfg.particulas = Cfg.particulas ? 1 : 0;
    Cfg.interpol   = Cfg.interpol   ? 1 : 0;
    Cfg.final_rico = Cfg.final_rico ? 1 : 0;
}

static void Cfg_Defaults(void){
    Cfg.magic       = CFG_MAGIC;

    Cfg.dificuldade = CFG_DEF_DIFICULDADE;
    Cfg.vidas_ini   = CFG_DEF_VIDAS;
    Cfg.fase_ini    = CFG_DEF_FASE_INI;

    Cfg.cor         = CFG_DEF_COR;
    Cfg.passo_ini   = CFG_DEF_PASSO_INI;
    Cfg.meta_base   = CFG_DEF_META_BASE;

    Cfg.vol_come    = CFG_VOL_COME;
    Cfg.vol_dourada = CFG_VOL_DOURADA;
    Cfg.vol_poder   = CFG_VOL_PODER;
    Cfg.vol_escudo  = CFG_VOL_ESCUDO;
    Cfg.vol_morte   = CFG_VOL_MORTE;
    Cfg.vol_fase    = CFG_VOL_FASE;
    Cfg.vol_combo   = CFG_VOL_COMBO;
    Cfg.vol_musica  = CFG_VOL_MUSICA;

    Cfg.grade      = CFG_DEF_GRADE;
    Cfg.particulas = CFG_DEF_PARTICULAS;
    Cfg.interpol   = CFG_DEF_INTERPOL;
    Cfg.final_rico = CFG_DEF_FINAL_RICO;

    Cfg_Validar();
}

/* ---------------------------------------------------------------------------
   GETTERS usados pelo motor do jogo
--------------------------------------------------------------------------- */
static uint32_t Cfg_CorCabeca(void){ return PALETA[Cfg.cor].cabeca; }
static uint32_t Cfg_CorCorpo(void){ return PALETA[Cfg.cor].corpo; }
static const char* Cfg_CorNome(void){ return PALETA[Cfg.cor].nome; }

static float Cfg_DifPasso(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_PASSO / 100.0f;
        case 3:  return CFG_DIF3_PASSO / 100.0f;
        default: return CFG_DIF2_PASSO / 100.0f;
    }
}
static float Cfg_DifPoder(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_PODER / 100.0f;
        case 3:  return CFG_DIF3_PODER / 100.0f;
        default: return CFG_DIF2_PODER / 100.0f;
    }
}
static float Cfg_DifMeta(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_META / 100.0f;
        case 3:  return CFG_DIF3_META / 100.0f;
        default: return CFG_DIF2_META / 100.0f;
    }
}
static const char* Cfg_DifNome(void){
    switch(Cfg.dificuldade){
        case 1:  return "FACIL";
        case 3:  return "DIFICIL";
        default: return "NORMAL";
    }
}

/* valores efectivos, ja com dificuldade aplicada
   
   [FIX v3.1] O passo e em FRAMES DIRECTOS, nao x10.
   A versao anterior dividia por 10 aqui mas o CFG_PASSO_PISO
   era usado sem dividir no Update_Game — resultado: minimo de
   30 frames por celula, a cobra arrastava-se.
   
   Agora: passo_ini vai de 20 (rapidissimo) a 90 (lento).
   Cada fase desconta CFG_PASSO_POR_FASE/10 frames.
   O piso e CFG_PASSO_PISO frames (2 = 30 celulas/segundo). */
static float Cfg_PassoFase(int f){
    float base=(float)Cfg.passo_ini/10.0f;
    float p=base-(float)(f-1)*((float)CFG_PASSO_POR_FASE/100.0f);
    p*=Cfg_DifPasso();
    float piso=(float)CFG_PASSO_PISO;
    if(p<piso) p=piso;
    if(p>12.0f) p=12.0f;
    return p;
}

static int Cfg_MetaFase(int f){
    int m=Cfg.meta_base+(f-1)*CFG_META_POR_FASE;
    m=(int)((float)m*Cfg_DifMeta());
    return cfg_clamp(m,4,60);
}
static int Cfg_PoderFrames(void){
    int v=(int)((float)CFG_PODER_FRAMES*Cfg_DifPoder());
    return cfg_clamp(v,180,1200);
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

#endif /* SN_RUNTIME_H */
