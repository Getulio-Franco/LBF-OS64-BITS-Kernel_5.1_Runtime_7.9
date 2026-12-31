/* ============================================================================
   LBF AUDIO v1.0 — implementacao
============================================================================ */

#include "lbf_audio.h"
#include "liblib.h"
#include "string.h"

/* ---------------------------------------------------------------------------
   [1] ESTADO
--------------------------------------------------------------------------- */
static int16_t g_mix[AUD_MIX_FRAMES*2];
static int16_t g_pend[AUD_MIX_FRAMES*2];
static uint32_t g_pend_n = 0;            /* frames por flushar */

typedef struct { const int16_t* d; uint32_t frames; } SfxBank;
static SfxBank g_sfx[AUD_MAX_SFX];
static int     g_n_sfx = 0;

typedef struct { int id; uint32_t pos; int prio; int vol; } Voz;   /* vol 0..256 */
static Voz g_voz[AUD_MAX_VOZES];

static const int16_t* mus_d = 0;
static uint32_t mus_frames = 0, mus_pos = 0;
static int mus_vol = 205;        /* 80% em 8.8 */
static int mus_on  = 0;

static int g_sid = -1;
static int g_mudo = 0;
static int g_master = 256;       /* 100% em 8.8 */
static int g_cool = 0;           /* cooldown de vozes prio 0 */
typedef struct { AudVozFn fn; void* ctx; int on; } VozCont;
static VozCont g_vc[AUD_MAX_VOZCONT];
static int32_t g_accL[AUD_MIX_FRAMES], g_accR[AUD_MIX_FRAMES];

#define AUD_MAX_BLOCOS 6         /* refill maximo por tick = 120 ms */

/* ---------------------------------------------------------------------------
   [2] SINTESE
--------------------------------------------------------------------------- */
static uint32_t a_rng = 0x9E3779B9u;
static float a_frand(void){
    a_rng = a_rng*1103515245u + 12345u;
    return (float)((a_rng>>16)&0x7FFF)/32767.0f;
}
float aud_sin(float x){
    while(x >  3.14159265f) x -= 6.28318530f;
    while(x < -3.14159265f) x += 6.28318530f;
    float x2=x*x, x3=x*x2, x5=x3*x2, x7=x5*x2;
    return x - x3/6.0f + x5/120.0f - x7/5040.0f;
}
/* tom com sweep linear f0->f1 e envelope de decaimento */
void aud_gen_tom(int16_t* b,uint32_t n,float f0,float f1,int amp){
    if(!b||!n) return;
    float acc=0.0f;
    for(uint32_t i=0;i<n;i++){
        float t=(float)i/(float)n;
        float f=f0+(f1-f0)*t;
        float env=1.0f-t;
        acc+=(6.28318530f*f)/48000.0f;
        if(acc>6.28318530f) acc-=6.28318530f;
        float v=aud_sin(acc)*(float)amp*env*env;
        if(v> 32000.0f)v= 32000.0f;
        if(v<-32000.0f)v=-32000.0f;
        b[i]=(int16_t)v;
    }
}
/* ruido filtrado passa-baixo de um polo, com decaimento */
void aud_gen_ruido(int16_t* b,uint32_t n,int amp,int lp_pct){
    if(!b||!n) return;
    if(lp_pct<1)lp_pct=1; if(lp_pct>100)lp_pct=100;
    float k=(float)lp_pct/100.0f, lp=0.0f;
    for(uint32_t i=0;i<n;i++){
        float t=(float)i/(float)n;
        float env=1.0f-t;
        lp = lp*(1.0f-k) + (a_frand()-0.5f)*k;
        float v=lp*(float)amp*3.0f*env*env;
        if(v> 32000.0f)v= 32000.0f;
        if(v<-32000.0f)v=-32000.0f;
        b[i]=(int16_t)v;
    }
}

/* ---------------------------------------------------------------------------
   [3] STREAM HDA
--------------------------------------------------------------------------- */
static uint32_t enviar(const int16_t* b,uint32_t frames){
    uint32_t bytes=frames*4;
    if(g_sid<0){
        int s=sys_audio_open();
        if(s<0){ g_sid=-1; return 0; }
        g_sid=s;
    }
    uint32_t off=0;
    while(off<bytes){
        uint32_t resto=bytes-off;
        uint32_t ch=(resto<4096u)?resto:4096u;
        ch&=~3u;
        if(ch==0) break;
        int w=sys_audio_write(g_sid,(uint8_t*)b+off,ch);
        if(w<=0) break;
        off+=(uint32_t)w;
        if(w<(int)ch) break;      /* ring cheio */
    }
    return off/4;
}
int aud_stream_aberto(void){ return g_sid>=0; }

int aud_init(void){
    g_sid=-1; g_mudo=0; g_master=256; g_cool=0;
    g_n_sfx=0; g_pend_n=0;
    mus_d=0; mus_frames=0; mus_pos=0; mus_on=0;
    for(int i=0;i<AUD_MAX_SFX;i++){ g_sfx[i].d=0; g_sfx[i].frames=0; }
        for(int i=0;i<AUD_MAX_VOZES;i++){ g_voz[i].id=-1; g_voz[i].pos=0; g_voz[i].prio=0; g_voz[i].vol=205; }
    for(int i=0;i<AUD_MAX_VOZCONT;i++){ g_vc[i].fn=0; g_vc[i].ctx=0; g_vc[i].on=0; }
    return 0;
}
void aud_shutdown(void){
    if(g_sid>=0){ sys_audio_close(g_sid); g_sid=-1; }
    g_pend_n=0; mus_on=0;
    for(int i=0;i<AUD_MAX_VOZES;i++) g_voz[i].id=-1;
}
void aud_stop_all(void){
    for(int i=0;i<AUD_MAX_VOZES;i++){ g_voz[i].id=-1; g_voz[i].pos=0; }
    g_pend_n=0;
    if(g_sid>=0) sys_audio_stop();
}
void aud_set_mudo(int m){
    g_mudo=m?1:0;
    if(g_mudo) aud_stop_all();
}
int aud_mudo(void){ return g_mudo; }
void aud_volume_master(int pct){
    if(pct<0)pct=0; if(pct>100)pct=100;
    g_master=(pct*256)/100;
}

/* ---------------------------------------------------------------------------
   [4] SFX E VOZES
--------------------------------------------------------------------------- */
int aud_sfx_reg(const int16_t* mono,uint32_t frames){
    if(!mono||!frames||g_n_sfx>=AUD_MAX_SFX) return -1;
    g_sfx[g_n_sfx].d=mono;
    g_sfx[g_n_sfx].frames=frames;
    return g_n_sfx++;
}
int aud_vozes_ativas(void){
    int n=0;
    for(int i=0;i<AUD_MAX_VOZES;i++) if(g_voz[i].id>=0) n++;
    return n;
}
void aud_sfx_play(int id,int prio,int vol_pct){
    if(g_mudo||id<0||id>=g_n_sfx) return;
    if(prio==0 && g_cool>0) return;
    if(vol_pct<0)vol_pct=0; if(vol_pct>100)vol_pct=100;
    int vol=(vol_pct*256)/100;

    int livre=-1;
    for(int i=0;i<AUD_MAX_VOZES;i++) if(g_voz[i].id<0){ livre=i; break; }
    if(livre<0){
        int pior=0;
        for(int i=1;i<AUD_MAX_VOZES;i++) if(g_voz[i].prio<g_voz[pior].prio) pior=i;
        if(prio<=g_voz[pior].prio) return;
        livre=pior;
    }
    g_voz[livre].id=id;
    g_voz[livre].pos=0;
    g_voz[livre].prio=prio;
    g_voz[livre].vol=vol;
    if(prio==0) g_cool=2;
}

/* ---------------------------------------------------------------------------
   [5] MUSICA
--------------------------------------------------------------------------- */
void aud_mus_set(const int16_t* stereo,uint32_t frames){
    mus_d=stereo; mus_frames=frames; mus_pos=0;
}
void aud_mus_start(void){
    if(!mus_d||!mus_frames) return;
    mus_on=1;
    /* pre-fill: o audio comeca cheio, nao meio segundo depois */
    for(int k=0;k<4;k++) aud_tick();
}
void aud_mus_stop(void){ mus_on=0; }
void aud_mus_volume(int pct){
    if(pct<0)pct=0; if(pct>100)pct=100;
    mus_vol=(pct*256)/100;
}
int aud_mus_a_tocar(void){ return mus_on && mus_d!=0; }

/* ---------------------------------------------------------------------------
   [6] MIXER
--------------------------------------------------------------------------- */
int aud_voz_reg(AudVozFn fn,void* ctx){
    if(!fn) return -1;
    for(int i=0;i<AUD_MAX_VOZCONT;i++)
        if(!g_vc[i].fn){ g_vc[i].fn=fn; g_vc[i].ctx=ctx; g_vc[i].on=1; return i; }
    return -1;
}
void aud_voz_on(int slot,int on){
    if(slot<0||slot>=AUD_MAX_VOZCONT) return;
    g_vc[slot].on=on?1:0;
}
int aud_voz_ativa(int slot){
    return (slot>=0&&slot<AUD_MAX_VOZCONT&&g_vc[slot].fn&&g_vc[slot].on)?1:0;
}
static int algo_a_tocar(void){
    if(mus_on && mus_d) return 1;
    for(int i=0;i<AUD_MAX_VOZES;i++) if(g_voz[i].id>=0) return 1;
    for(int i=0;i<AUD_MAX_VOZCONT;i++) if(g_vc[i].fn&&g_vc[i].on) return 1;
    return 0;
}
static void mixar_bloco(void){
    /* 1. vozes continuas acumulam primeiro (motor, vento, derrape) */
    for(uint32_t i=0;i<AUD_MIX_FRAMES;i++){ g_accL[i]=0; g_accR[i]=0; }
    for(int s=0;s<AUD_MAX_VOZCONT;s++)
        if(g_vc[s].fn && g_vc[s].on)
            g_vc[s].fn(g_accL,g_accR,AUD_MIX_FRAMES,g_vc[s].ctx);

    /* 2. musica + banco de SFX + master, por amostra */
    for(uint32_t i=0;i<AUD_MIX_FRAMES;i++){
        int32_t L=g_accL[i], R=g_accR[i];
        if(mus_on && mus_d){
            uint32_t idx=mus_pos+i;
            if(idx<mus_frames){
                L+=((int32_t)mus_d[idx*2]  *mus_vol)>>8;
                R+=((int32_t)mus_d[idx*2+1]*mus_vol)>>8;
            }
        }
        for(int s=0;s<AUD_MAX_VOZES;s++){
            const Voz* vz=&g_voz[s];
            if(vz->id<0) continue;
            uint32_t idx=vz->pos+i;
            if(idx<g_sfx[vz->id].frames){
                int32_t a=((int32_t)g_sfx[vz->id].d[idx]*vz->vol)>>8;
                L+=a; R+=a;
            }
        }
        L=(L*g_master)>>8;
        R=(R*g_master)>>8;
        if(L> 32000)L= 32000; if(L<-32000)L=-32000;
        if(R> 32000)R= 32000; if(R<-32000)R=-32000;
        g_mix[i*2]  =(int16_t)L;
        g_mix[i*2+1]=(int16_t)R;
    }
    if(mus_on && mus_d){
        mus_pos+=AUD_MIX_FRAMES;
        while(mus_pos>=mus_frames) mus_pos-=mus_frames;   /* loop */
    }
    for(int s=0;s<AUD_MAX_VOZES;s++){
        Voz* vz=&g_voz[s];
        if(vz->id<0) continue;
        vz->pos+=AUD_MIX_FRAMES;
        if(vz->pos>=g_sfx[vz->id].frames){ vz->id=-1; vz->pos=0; }
    }
}
static void pend_guardar(uint32_t aceites){
    uint32_t tail=AUD_MIX_FRAMES-aceites;
    if(tail==0){ g_pend_n=0; return; }
    for(uint32_t i=0;i<tail*2;i++) g_pend[i]=g_mix[aceites*2+i];
    g_pend_n=tail;
}
static void pend_deslocar(uint32_t aceites){
    uint32_t rest=g_pend_n-aceites;
    for(uint32_t i=0;i<rest*2;i++) g_pend[i]=g_pend[aceites*2+i];
    g_pend_n=rest;
}

void aud_tick(void){
    if(g_cool>0) g_cool--;
    if(g_mudo) return;

    /* 1. flush do que ficou pendente */
    if(g_pend_n){
        uint32_t a=enviar(g_pend,g_pend_n);
        if(a==0) return;                 /* ring cheio: espera */
        if(a<g_pend_n){ pend_deslocar(a); return; }
        g_pend_n=0;
    }

    /* 2. refill ao ritmo do consumo */
    int blocos=0;
    while(blocos<AUD_MAX_BLOCOS && algo_a_tocar()){
        mixar_bloco();
        uint32_t a=enviar(g_mix,AUD_MIX_FRAMES);
        if(a==AUD_MIX_FRAMES){ blocos++; continue; }
        pend_guardar(a);                 /* parcial ou zero: guarda e para */
        break;
    }
}
