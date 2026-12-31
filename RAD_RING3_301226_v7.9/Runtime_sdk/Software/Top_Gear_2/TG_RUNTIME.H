/* ============================================================================
   TG_RUNTIME.H — configuracao em tempo de execucao
   
   Incluido NO TOPO do topgear.c, logo depois do TG_CONFIG.H.
   NAO contem menus nem desenho.
   
   Depende apenas de: TG_CONFIG.H, uint32_t, file_info_t, sys_fat_*
============================================================================ */
#ifndef TG_RUNTIME_H
#define TG_RUNTIME_H

#include "TG_CONFIG.H"

/* ---------------------------------------------------------------------------
   PALETA DE CORES DO JOGADOR
--------------------------------------------------------------------------- */
typedef struct {
    const char* nome;
    uint32_t    rgb;
} CorCarro;

static const CorCarro PALETA[CFG_CORES_MAX] = {
    { "AZUL CLASSICO", 0x30A0E0 },
    { "VERMELHO F1",   0xE03030 },
    { "AMARELO OURO",  0xF0C020 },
    { "VERDE LIMAO",   0x50D040 },
    { "LARANJA",       0xF07820 },
    { "ROXO",          0xA050E0 },
    { "CIANO",         0x20D0D0 },
    { "ROSA",          0xF060A0 },
    { "BRANCO PEROLA", 0xE8E8F0 },
    { "PRATA",         0xA0A8B4 },
    { "PRETO",         0x30343C },
    { "AZUL MARINHO",  0x2040A0 }
};

/* ---------------------------------------------------------------------------
   TABELA DE RIVAIS
   classe: 0 lento, 1..5 intermedio, 9 principal
--------------------------------------------------------------------------- */
typedef struct {
    const char* nome;
    int         kmh;
    uint32_t    cor;
    int         classe;
} RivalCfg;

static const RivalCfg TABELA_RIVAIS[CFG_RIVAIS_MAX] = {
    { "ROSSI",  CFG_KMH_LENTO_1, 0xE03838, 0 },
    { "KAISER", CFG_KMH_LENTO_2, 0x38C058, 0 },
    { "VETTEL", CFG_KMH_LENTO_3, 0xE8C838, 0 },
    { "HAMILT", CFG_KMH_INT_1,   0xB858E0, 1 },
    { "PROST",  CFG_KMH_INT_2,   0xE88028, 2 },
    { "MANSEL", CFG_KMH_INT_3,   0xF0F0F8, 3 },
    { "PIQUET", CFG_KMH_INT_4,   0x28B8C8, 4 },
    { "LAUDA",  CFG_KMH_INT_5,   0xD84888, 5 },
    { "SENNA",  CFG_KMH_SENNA,   0xFFD020, 9 },
    { "EXTRA",  CFG_KMH_INT_3,   0x80C0FF, 3 }
};

/* ---------------------------------------------------------------------------
   CONFIGURACAO VIVA
   
   ATENCAO: aqui dentro so DECLARACOES de campos. Nunca codigo.
--------------------------------------------------------------------------- */
typedef struct {
    uint32_t magic;

    /* so aplica na proxima corrida */
    int dificuldade;
    int voltas;
    int rivais;

    /* aplicacao imediata */
    int cor;
    int velocidade;
    int visiveis;

    int vol_musica;
    int vol_motor;
    int vol_nitro;
    int vol_ultra;
    int vol_derrape;
    int vol_colisao;

    int cruzeiro;
    int velocimetro;
    int ceus;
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
    Cfg.voltas      = cfg_clamp(Cfg.voltas,CFG_VOLTAS_MIN,CFG_VOLTAS_MAX);
    Cfg.rivais      = cfg_clamp(Cfg.rivais,1,CFG_RIVAIS_MAX);
    Cfg.cor         = cfg_clamp(Cfg.cor,0,CFG_CORES_MAX-1);
    Cfg.velocidade  = cfg_clamp(Cfg.velocidade,1,CFG_VEL_NIVEL_MAX);
    Cfg.visiveis    = cfg_clamp(Cfg.visiveis,1,Cfg.rivais);

    Cfg.vol_musica  = cfg_clamp(Cfg.vol_musica,0,100);
    Cfg.vol_motor   = cfg_clamp(Cfg.vol_motor,0,100);
    Cfg.vol_nitro   = cfg_clamp(Cfg.vol_nitro,0,100);
    Cfg.vol_ultra   = cfg_clamp(Cfg.vol_ultra,0,100);
    Cfg.vol_derrape = cfg_clamp(Cfg.vol_derrape,0,100);
    Cfg.vol_colisao = cfg_clamp(Cfg.vol_colisao,0,100);

    Cfg.cruzeiro    = Cfg.cruzeiro    ? 1 : 0;
    Cfg.velocimetro = Cfg.velocimetro ? 1 : 0;
    Cfg.ceus        = Cfg.ceus        ? 1 : 0;
}

static void Cfg_Defaults(void){
    Cfg.magic       = CFG_MAGIC;

    Cfg.dificuldade = CFG_DEF_DIFICULDADE;
    Cfg.voltas      = CFG_DEF_VOLTAS;
    Cfg.rivais      = CFG_RIVAIS_ATIVOS;
    Cfg.cor         = CFG_DEF_COR;
    Cfg.velocidade  = CFG_DEF_VELOCIDADE;
    Cfg.visiveis    = CFG_RIVAIS_VISIVEIS;

    Cfg.vol_musica  = CFG_VOL_MUSICA;
    Cfg.vol_motor   = CFG_VOL_MOTOR;
    Cfg.vol_nitro   = CFG_VOL_NITRO;
    Cfg.vol_ultra   = CFG_VOL_ULTRA;
    Cfg.vol_derrape = CFG_VOL_DERRAPE;
    Cfg.vol_colisao = CFG_VOL_COLISAO;

    Cfg.cruzeiro    = CFG_DEF_CRUZEIRO;
    Cfg.velocimetro = CFG_DEF_VELOCIMETRO;
    Cfg.ceus        = CFG_DEF_CEUS;

    Cfg_Validar();
}

/* ---------------------------------------------------------------------------
   GETTERS usados pelo motor do jogo
--------------------------------------------------------------------------- */
static uint32_t Cfg_CorJogador(void){ return PALETA[Cfg.cor].rgb; }
static const char* Cfg_CorNome(void){ return PALETA[Cfg.cor].nome; }

static float Cfg_VelMult(void){
    switch(Cfg.velocidade){
        case 2:  return CFG_VEL_MULT_2 / 100.0f;
        case 3:  return CFG_VEL_MULT_3 / 100.0f;
        default: return CFG_VEL_MULT_1 / 100.0f;
    }
}

static float Cfg_PassoZ(void){ return PASSO_Z_BASE * Cfg_VelMult(); }

static float Cfg_DifRival(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_RIVAL / 100.0f;
        case 3:  return CFG_DIF3_RIVAL / 100.0f;
        default: return CFG_DIF2_RIVAL / 100.0f;
    }
}
static float Cfg_DifNitro(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_NITRO / 100.0f;
        case 3:  return CFG_DIF3_NITRO / 100.0f;
        default: return CFG_DIF2_NITRO / 100.0f;
    }
}
static float Cfg_DifGrama(void){
    switch(Cfg.dificuldade){
        case 1:  return CFG_DIF1_GRAMA / 100.0f;
        case 3:  return CFG_DIF3_GRAMA / 100.0f;
        default: return CFG_DIF2_GRAMA / 100.0f;
    }
}
static const char* Cfg_DifNome(void){
    switch(Cfg.dificuldade){
        case 1:  return "FACIL";
        case 3:  return "DIFICIL";
        default: return "NORMAL";
    }
}
static const char* Cfg_VelNome(void){
    switch(Cfg.velocidade){
        case 2:  return "RAPIDO";
        case 3:  return "MUITO RAPIDO";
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

#endif /* TG_RUNTIME_H */
