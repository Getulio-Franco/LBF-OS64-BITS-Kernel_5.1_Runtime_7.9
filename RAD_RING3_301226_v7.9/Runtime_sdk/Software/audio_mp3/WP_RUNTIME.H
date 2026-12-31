/* ============================================================================
   WP_RUNTIME.H — configuracao em tempo de execucao
   
   Incluido NO TOPO do wavplayer.c, logo depois do WP_CONFIG.H.
   NAO contem menus nem desenho.
============================================================================ */
#ifndef WP_RUNTIME_H
#define WP_RUNTIME_H

#include "WP_CONFIG.H"

/* ---------------------------------------------------------------------------
   PALETA DE ACENTO — cor dos elementos activos
--------------------------------------------------------------------------- */
typedef struct {
    const char* nome;
    uint32_t    acento;
    uint32_t    onda;
} CorTema;

static const CorTema PALETA[8] = {
    { "CIANO",     0x40C0E0, 0x60E0FF },
    { "VERDE",     0x40E080, 0x70FFA0 },
    { "AMBAR",     0xFFB030, 0xFFD070 },
    { "ROSA",      0xFF60A0, 0xFF90C0 },
    { "ROXO",      0xB070FF, 0xD0A0FF },
    { "VERMELHO",  0xFF5050, 0xFF8080 },
    { "LIMA",      0xC0FF40, 0xE0FF80 },
    { "BRANCO",    0xD0D8E8, 0xF0F8FF }
};
#define WP_CORES_MAX 8

/* ---------------------------------------------------------------------------
   CONFIGURACAO VIVA
--------------------------------------------------------------------------- */
typedef struct {
    uint32_t magic;

    int cor;
    int volume;

    int waveform;
    int vu;
    int spectro;

    int repeat;      /* 0 off, 1 faixa, 2 lista */
    int shuffle;
    int autoplay;
} Config;

static Config Cfg;

static int cfg_clamp(int v,int lo,int hi){
    if(v<lo) return lo;
    if(v>hi) return hi;
    return v;
}

static void Cfg_Validar(void){
    Cfg.magic    = CFG_MAGIC;
    Cfg.cor      = cfg_clamp(Cfg.cor,0,WP_CORES_MAX-1);
    Cfg.volume   = cfg_clamp(Cfg.volume,CFG_VOL_MIN,CFG_VOL_MAX);
    Cfg.repeat   = cfg_clamp(Cfg.repeat,0,2);
    Cfg.waveform = Cfg.waveform ? 1 : 0;
    Cfg.vu       = Cfg.vu       ? 1 : 0;
    Cfg.spectro  = Cfg.spectro  ? 1 : 0;
    Cfg.shuffle  = Cfg.shuffle  ? 1 : 0;
    Cfg.autoplay = Cfg.autoplay ? 1 : 0;
}

static void Cfg_Defaults(void){
    Cfg.magic    = CFG_MAGIC;
    Cfg.cor      = 0;
    Cfg.volume   = CFG_DEF_VOLUME;
    Cfg.waveform = CFG_DEF_WAVEFORM;
    Cfg.vu       = CFG_DEF_VU;
    Cfg.spectro  = CFG_DEF_SPECTRO;
    Cfg.repeat   = CFG_DEF_REPEAT;
    Cfg.shuffle  = CFG_DEF_SHUFFLE;
    Cfg.autoplay = CFG_DEF_AUTOPLAY;
    Cfg_Validar();
}

static uint32_t Cfg_Acento(void){ return PALETA[Cfg.cor].acento; }
static uint32_t Cfg_Onda(void){ return PALETA[Cfg.cor].onda; }
static const char* Cfg_CorNome(void){ return PALETA[Cfg.cor].nome; }

static const char* Cfg_RepeatNome(void){
    switch(Cfg.repeat){
        case 1:  return "FAIXA";
        case 2:  return "LISTA";
        default: return "OFF";
    }
}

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

#endif /* WP_RUNTIME_H */
