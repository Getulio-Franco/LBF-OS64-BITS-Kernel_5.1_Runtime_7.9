/* ============================================================================
   TT_RUNTIME.H — configuracao em tempo de execucao
   
   Incluido NO TOPO do tetris.c, logo depois do TT_CONFIG.H.
   NAO contem menus nem desenho.
   
   Depende apenas de: TT_CONFIG.H, uint32_t, file_info_t, sys_fat_*
============================================================================ */
#ifndef TT_RUNTIME_H
#define TT_RUNTIME_H

#include "TT_CONFIG.H"

/* ---------------------------------------------------------------------------
   PALETAS DE PECAS
   
   Seis esquemas de cor. A ordem e sempre I,O,T,S,Z,J,L.
   A paleta classica e a do guideline oficial.
--------------------------------------------------------------------------- */
typedef struct {
    const char* nome;
    uint32_t    cor[7];
} Paletra;

static const Paletra PALETRAS[CFG_PALETRAS_MAX] = {
    { "CLASSICA",
      { 0x30D0E0,0xE0D040,0xB060E0,0x50D060,0xE05050,0x5080E0,0xE09040 } },
    { "NEON",
      { 0x00F0FF,0xFFF000,0xF000FF,0x00FF60,0xFF2060,0x2060FF,0xFF8000 } },
    { "PASTEL",
      { 0x90D8E8,0xE8E0A0,0xC8A8E0,0xA8E0B0,0xE8A8A8,0xA8B8E0,0xE8C0A0 } },
    { "MONOCROMO",
      { 0xE0E0E0,0xC8C8C8,0xB0B0B0,0x989898,0x808080,0x686868,0x505050 } },
    { "ARCO-IRIS",
      { 0xFF4040,0xFF9020,0xFFE020,0x40E040,0x20C0E0,0x4060F0,0xA040E0 } },
    { "TERMINAL",
      { 0x40FF80,0x30E070,0x28C060,0x20A050,0x188040,0x106030,0x084020 } }
};

/* ---------------------------------------------------------------------------
   CONFIGURACAO VIVA
   
   ATENCAO: aqui dentro so DECLARACOES de campos. Nunca codigo.
--------------------------------------------------------------------------- */
typedef struct {
    uint32_t magic;

    /* so aplica na proxima partida */
    int dificuldade;
    int nivel_ini;

    /* aplicacao imediata */
    int paletra;
    int das_ms;
    int arr_ms;
    int lock_ms;
    int queda_ini;

    int vol_move;
    int vol_rot;
    int vol_lock;
    int vol_hard;
    int vol_linha;
    int vol_tetris;
    int vol_tspin;
    int vol_level;
    int vol_hold;
    int vol_gameover;
    int vol_musica;

    int ghost;
    int particulas;
    int grade;
    int stats;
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
    Cfg.nivel_ini   = cfg_clamp(Cfg.nivel_ini,CFG_NIVEL_MIN,CFG_NIVEL_MAX);

    Cfg.paletra     = cfg_clamp(Cfg.paletra,0,CFG_PALETRAS_MAX-1);
    Cfg.das_ms      = cfg_clamp(Cfg.das_ms,CFG_DAS_MIN,CFG_DAS_MAX);
    Cfg.arr_ms      = cfg_clamp(Cfg.arr_ms,CFG_ARR_MIN,CFG_ARR_MAX);
    Cfg.lock_ms     = cfg_clamp(Cfg.lock_ms,CFG_LOCK_MIN,CFG_LOCK_MAX);
    Cfg.queda_ini   = cfg_clamp(Cfg.queda_ini,CFG_QUEDA_MIN,CFG_QUEDA_MAX);

    Cfg.vol_move     = cfg_clamp(Cfg.vol_move,0,100);
    Cfg.vol_rot      = cfg_clamp(Cfg.vol_rot,0,100);
    Cfg.vol_lock     = cfg_clamp(Cfg.vol_lock,0,100);
    Cfg.vol_hard     = cfg_clamp(Cfg.vol_hard,0,100);
    Cfg.vol_linha    = cfg_clamp(Cfg.vol_linha,0,100);
    Cfg.vol_tetris   = cfg_clamp(Cfg.vol_tetris,0,100);
    Cfg.vol_tspin    = cfg_clamp(Cfg.vol_tspin,0,100);
    Cfg.vol_level    = cfg_clamp(Cfg.vol_level,0,100);
    Cfg.vol_hold     = cfg_clamp(Cfg.vol_hold,0,100);
    Cfg.vol_gameover = cfg_clamp(Cfg.vol_gameover,0,100);
    Cfg.vol_musica   = cfg_clamp(Cfg.vol_musica,0,100);

    Cfg.ghost      = Cfg.ghost      ? 1 : 0;
    Cfg.particulas = Cfg.particulas ? 1 : 0;
    Cfg.grade      = Cfg.grade      ? 1 : 0;
    Cfg.stats      = Cfg.stats      ? 1 : 0;
    Cfg.final_rico = Cfg.final_rico ? 1 : 0;
}

static void Cfg_Defaults(void){
    Cfg.magic       = CFG_MAGIC;

    Cfg.dificuldade = CFG_DEF_DIFICULDADE;
    Cfg.nivel_ini   = CFG_DEF_NIVEL_INI;

    Cfg.paletra     = CFG_DEF_PALETRA;
    Cfg.das_ms      = CFG_DEF_DAS_MS;
    Cfg.arr_ms      = CFG_DEF_ARR_MS;
    Cfg.lock_ms     = CFG_DEF_LOCK_MS;
    Cfg.queda_ini   = CFG_DEF_QUEDA_MS;

    Cfg.vol_move     = CFG_VOL_MOVE;
    Cfg.vol_rot      = CFG_VOL_ROT;
    Cfg.vol_lock     = CFG_VOL_LOCK;
    Cfg.vol_hard     = CFG_VOL_HARD;
    Cfg.vol_linha    = CFG_VOL_LINHA;
    Cfg.vol_tetris   = CFG_VOL_TETRIS;
    Cfg.vol_tspin    = CFG_VOL_TSPIN;
    Cfg.vol_level    = CFG_VOL_LEVEL;
    Cfg.vol_hold     = CFG_VOL_HOLD;
    Cfg.vol_gameover = CFG_VOL_GAMEOVER;
    Cfg.vol_musica   = CFG_VOL_MUSICA;

    Cfg.ghost      = CFG_DEF_GHOST;
    Cfg.particulas = CFG_DEF_PARTICULAS;
    Cfg.grade      = CFG_DEF_GRADE;
    Cfg.stats      = CFG_DEF_ESTATS;
    Cfg.final_rico = CFG_DEF_FINAL_RICO;

    Cfg_Validar();
}

/* ---------------------------------------------------------------------------
   GETTERS usados pelo motor do jogo
--------------------------------------------------------------------------- */
static uint32_t Cfg_CorPeca(int tipo){
    if(tipo<0||tipo>6) return 0xFFFFFF;
    return PALETRAS[Cfg.paletra].cor[tipo];
}
static const char* Cfg_PaletraNome(void){ return PALETRAS[Cfg.paletra].nome; }

static float Cfg_DifQueda(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_QUEDA / 100.0f;
        case 3:  return CFG_DIF3_QUEDA / 100.0f;
        default: return CFG_DIF2_QUEDA / 100.0f;
    }
}
static float Cfg_DifLock(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_LOCK / 100.0f;
        case 3:  return CFG_DIF3_LOCK / 100.0f;
        default: return CFG_DIF2_LOCK / 100.0f;
    }
}
static float Cfg_DifDas(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_DAS / 100.0f;
        case 3:  return CFG_DIF3_DAS / 100.0f;
        default: return CFG_DIF2_DAS / 100.0f;
    }
}
static const char* Cfg_DifNome(void){
    switch(Cfg.dificuldade){
        case 1:  return "FACIL";
        case 3:  return "DIFICIL";
        default: return "NORMAL";
    }
}

/* tempos efectivos, ja com a dificuldade aplicada */
static int Cfg_DasMs(void){
    int v=(int)((float)Cfg.das_ms*Cfg_DifDas());
    return cfg_clamp(v,40,400);
}
static int Cfg_ArrMs(void){
    return cfg_clamp(Cfg.arr_ms,8,120);
}
static int Cfg_LockMs(void){
    int v=(int)((float)Cfg.lock_ms*Cfg_DifLock());
    return cfg_clamp(v,120,1200);
}
static int Cfg_QuedaNivel(int nv){
    int base=Cfg.queda_ini-(nv-1)*CFG_PASSO_NIVEL;
    base=(int)((float)base*Cfg_DifQueda());
    return cfg_clamp(base,CFG_QUEDA_PISO,2000);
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

#endif /* TT_RUNTIME_H */
