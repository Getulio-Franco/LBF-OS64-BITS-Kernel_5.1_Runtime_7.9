/* ============================================================================
   VP_RUNTIME.H — CONFIGURACAO VIVA E PALETA
   LBF-OS64  |  v1.0
   
   Estrutura Cfg guardada em VIDPLAY.CFG. Mesmo modelo do WP_RUNTIME.H.
============================================================================ */

#ifndef VP_RUNTIME_H
#define VP_RUNTIME_H

#include "VP_CONFIG.H"
#include "../system/string.h"
#include "../system/liblib.h"

typedef struct {
    int volume;         /* 0..100 */
    int repeat;         /* 0=nao 1=faixa 2=lista */
    int autoplay;       /* tocar ao seleccionar */
    int mostrar_info;   /* overlay de info no video */
    int escalar;        /* 1=ajustar a janela, 0=tamanho real */
    int tema;           /* indice da paleta */
} vp_cfg_t;

static vp_cfg_t Cfg = { 80, 0, 1, 1, 1, 0 };

/* paletas: acento + cor de destaque */
static const uint32_t VP_TEMAS[][2] = {
    { 0x2080C0, 0x40E0A0 },   /* azul / verde */
    { 0xC06020, 0xFFC040 },   /* laranja / ambar */
    { 0x6040A0, 0xA080E0 },   /* violeta */
    { 0x208060, 0x60E0C0 },   /* teal */
};
#define VP_N_TEMAS 4

static inline uint32_t Cfg_Acento(void){
    int t=Cfg.tema; if(t<0||t>=VP_N_TEMAS)t=0;
    return VP_TEMAS[t][0];
}
static inline uint32_t Cfg_Destaque(void){
    int t=Cfg.tema; if(t<0||t>=VP_N_TEMAS)t=0;
    return VP_TEMAS[t][1];
}

static const char* Cfg_RepeatNome(void){
    switch(Cfg.repeat){
        case 1: return "faixa";
        case 2: return "lista";
        default: return "nao";
    }
}

/* ---------------------------------------------------------------------------
   PERSISTENCIA
   
   Formato texto simples, uma linha por campo. Facil de editar a mao
   e de inspeccionar quando algo nao funciona.
--------------------------------------------------------------------------- */
#define VP_CFG_NOME "VIDPLAY.CFG"

static void Cfg_Salvar(void){
    char buf[256];
    buf[0]='\0';

    char n[16];
    strcat(buf,"volume=");   IntToStr(Cfg.volume,n);       strcat(buf,n); strcat(buf,"\n");
    strcat(buf,"repeat=");   IntToStr(Cfg.repeat,n);       strcat(buf,n); strcat(buf,"\n");
    strcat(buf,"autoplay="); IntToStr(Cfg.autoplay,n);     strcat(buf,n); strcat(buf,"\n");
    strcat(buf,"info=");     IntToStr(Cfg.mostrar_info,n); strcat(buf,n); strcat(buf,"\n");
    strcat(buf,"escalar=");  IntToStr(Cfg.escalar,n);      strcat(buf,n); strcat(buf,"\n");
    strcat(buf,"tema=");     IntToStr(Cfg.tema,n);         strcat(buf,n); strcat(buf,"\n");

    sys_fat_write(VP_CFG_NOME,(uint8_t*)buf,strlen(buf));
}

/* procura "chave=" no inicio de uma linha e devolve o valor, ou def. */
static int cfg_ler_int(const char* txt,const char* chave,int def){
    if(!txt||!chave) return def;
    size_t lc=strlen(chave);
    const char* p=txt;
    while(*p){
        if(strncmp(p,chave,lc)==0 && p[lc]=='='){
            const char* v=p+lc+1;
            int r=0,neg=0;
            if(*v=='-'){neg=1;v++;}
            while(*v>='0'&&*v<='9'){ r=r*10+(*v-'0'); v++; }
            return neg?-r:r;
        }
        while(*p&&*p!='\n')p++;
        if(*p=='\n')p++;
    }
    return def;
}

static void Cfg_Carregar(void){
    file_info_t fi;
    if(sys_fat_stat(VP_CFG_NOME,&fi)!=0) return;
    if(fi.size==0||fi.size>200) return;

    char buf[256];
    memset(buf,0,sizeof(buf));
    if(sys_fat_read(VP_CFG_NOME,(uint8_t*)buf,fi.size)<=0) return;
    buf[fi.size]='\0';

    Cfg.volume       = cfg_ler_int(buf,"volume",80);
    Cfg.repeat       = cfg_ler_int(buf,"repeat",0);
    Cfg.autoplay     = cfg_ler_int(buf,"autoplay",1);
    Cfg.mostrar_info = cfg_ler_int(buf,"info",1);
    Cfg.escalar      = cfg_ler_int(buf,"escalar",1);
    Cfg.tema         = cfg_ler_int(buf,"tema",0);

    if(Cfg.volume<0)Cfg.volume=0;
    if(Cfg.volume>100)Cfg.volume=100;
    if(Cfg.repeat<0||Cfg.repeat>2)Cfg.repeat=0;
    if(Cfg.tema<0||Cfg.tema>=VP_N_TEMAS)Cfg.tema=0;
}

#endif /* VP_RUNTIME_H */
