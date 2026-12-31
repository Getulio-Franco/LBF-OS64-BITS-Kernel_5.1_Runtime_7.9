/* ============================================================================
   LBF SCENE v1.0 — implementacao
============================================================================ */

#include "lbf_scene.h"
#include "lbf_gfx.h"
#include "graphics.h"
#include "string.h"

/* ---------------------------------------------------------------------------
   [1] RNG PRIVADO DO SHAKE
   
   Nao usa o rng_state do jogo. Se usasse, cada tremor de ecra consumia
   numeros da sequencia e o mundo gerado a seguir saia diferente.
--------------------------------------------------------------------------- */
static uint32_t srng = 0x1A2B3C4Du;
static float sfrand(void){
    srng = srng*1103515245u + 12345u;
    return (float)((srng>>16)&0x7FFF)/32767.0f;
}

/* ---------------------------------------------------------------------------
   [2] CAMARA
--------------------------------------------------------------------------- */
static float clampf(float v,float lo,float hi){
    if(v<lo) return lo;
    if(v>hi) return hi;
    return v;
}
static void cam_limites(const ScnCam* c,float* mx,float* my){
    float a=(float)(c->ww-c->vw); if(a<0)a=0;
    float b=(float)(c->wh-c->vh); if(b<0)b=0;
    *mx=a; *my=b;
}

void scn_cam_init(ScnCam* c,int vw,int vh,int ww,int wh,float smooth){
    if(!c) return;
    memset(c,0,sizeof(*c));
    c->vw=vw; c->vh=vh; c->ww=ww; c->wh=wh;
    c->smooth = (smooth<=0.0f)?1.0f:((smooth>1.0f)?1.0f:smooth);
}
void scn_cam_alvo(ScnCam* c,float cx,float cy){
    if(!c) return;
    c->tx = cx - (float)c->vw*0.5f;
    c->ty = cy - (float)c->vh*0.5f;
}
void scn_cam_snap(ScnCam* c,float cx,float cy){
    if(!c) return;
    scn_cam_alvo(c,cx,cy);
    float mx,my; cam_limites(c,&mx,&my);
    c->x=clampf(c->tx,0,mx);
    c->y=clampf(c->ty,0,my);
    c->tx=c->x; c->ty=c->y;
    c->ix=(int)(c->x+0.5f);
    c->iy=(int)(c->y+0.5f);
    c->sx=0; c->sy=0;
}
void scn_cam_shake(ScnCam* c,int frames){
    if(!c) return;
    if(frames>c->shake) c->shake=frames;   /* nao corta um tremor maior */
}
void scn_cam_smooth(ScnCam* c,float k){
    if(!c) return;
    if(k<=0.0f)k=1.0f; if(k>1.0f)k=1.0f;
    c->smooth=k;
}
void scn_cam_tick(ScnCam* c){
    if(!c) return;
    /* shake: amplitude a partir do valor actual, depois decrementa */
    if(c->shake>0){
        float a=(float)c->shake*0.6f;
        c->sx=(int)((sfrand()-0.5f)*a);
        c->sy=(int)((sfrand()-0.5f)*a);
        c->shake--;
    } else { c->sx=0; c->sy=0; }

    float mx,my; cam_limites(c,&mx,&my);
    float tx=clampf(c->tx,0,mx);
    float ty=clampf(c->ty,0,my);
    c->x += (tx-c->x)*c->smooth;
    c->y += (ty-c->y)*c->smooth;
    c->x = clampf(c->x,0,mx);
    c->y = clampf(c->y,0,my);
    c->ix=(int)(c->x+0.5f);
    c->iy=(int)(c->y+0.5f);
}
int scn_cam_x(const ScnCam* c){ return c? c->ix+c->sx : 0; }
int scn_cam_y(const ScnCam* c){ return c? c->iy+c->sy : 0; }
int scn_cam_sx(const ScnCam* c){ return c? c->sx : 0; }
int scn_cam_sy(const ScnCam* c){ return c? c->sy : 0; }

/* ---------------------------------------------------------------------------
   [3] PILHA DE CENAS
--------------------------------------------------------------------------- */
enum { SC_PARADO=0, SC_ESCURECER=1, SC_CLAREAR=2 };
enum { OP_NADA=0, OP_PUSH=1, OP_POP=2, OP_TROCAR=3 };

void scn_init(ScnMgr* m,int vx,int vy,int vw,int vh){
    if(!m) return;
    memset(m,0,sizeof(*m));
    m->topo=-1;
    m->vx=vx; m->vy=vy; m->vw=vw; m->vh=vh;
}

static void aplicar(ScnMgr* m){
    switch(m->pend_op){
        case OP_PUSH:
            if(m->pendente && m->topo < SCN_MAX-1){
                m->pilha[++m->topo]=m->pendente;
                if(m->pendente->entrar) m->pendente->entrar(m->pendente);
            }
            break;
        case OP_POP:
            if(m->topo>=0){
                Scena* s=m->pilha[m->topo];
                if(s->sair) s->sair(s);
                m->pilha[m->topo--]=0;
            }
            break;
        case OP_TROCAR:
            if(m->topo>=0){
                Scena* s=m->pilha[m->topo];
                if(s->sair) s->sair(s);
                m->pilha[m->topo]=0;
                m->topo--;
            }
            if(m->pendente && m->topo < SCN_MAX-1){
                m->pilha[++m->topo]=m->pendente;
                if(m->pendente->entrar) m->pendente->entrar(m->pendente);
            }
            break;
        default: break;
    }
    m->pend_op=OP_NADA;
    m->pendente=0;
}

static void pedir(ScnMgr* m,Scena* s,int op,int fade){
    if(!m) return;
    if(fade<=0){
        m->pendente=s; m->pend_op=op;
        aplicar(m);
        m->estado=SC_PARADO; m->fade=0; m->fade_max=0;
        return;
    }
    /* se ja havia uma transicao a meio, resolve-a primeiro */
    if(m->pend_op!=OP_NADA) aplicar(m);
    m->pendente=s;
    m->pend_op=op;
    m->fade_max=fade;
    m->fade=fade;
    m->estado=SC_ESCURECER;
}

void scn_push(ScnMgr* m,Scena* s,int fade){ pedir(m,s,OP_PUSH,fade); }
void scn_pop(ScnMgr* m,int fade){ pedir(m,0,OP_POP,fade); }
void scn_trocar(ScnMgr* m,Scena* s,int fade){ pedir(m,s,OP_TROCAR,fade); }

void scn_limpar(ScnMgr* m){
    if(!m) return;
    while(m->topo>=0){
        Scena* s=m->pilha[m->topo];
        if(s->sair) s->sair(s);
        m->pilha[m->topo--]=0;
    }
    m->estado=SC_PARADO; m->fade=0; m->fade_max=0;
    m->pend_op=OP_NADA; m->pendente=0;
}

void scn_tick(ScnMgr* m){
    if(!m) return;

    if(m->estado==SC_ESCURECER){
        if(m->fade>0) m->fade--;
        if(m->fade<=0){
            aplicar(m);
            m->estado=SC_CLAREAR;
            m->fade=m->fade_max;
        }
    } else if(m->estado==SC_CLAREAR){
        if(m->fade>0) m->fade--;
        if(m->fade<=0){ m->estado=SC_PARADO; m->fade_max=0; }
    }

    if(m->topo<0) return;

    /* fundo: TODAS as cenas, da base ao topo. E o audio/clima que nao param. */
    for(int i=0;i<=m->topo;i++)
        if(m->pilha[i]->fundo) m->pilha[i]->fundo(m->pilha[i]);

    /* update: so o topo */
    Scena* t=m->pilha[m->topo];
    if(t->update) t->update(t);
}

void scn_draw(ScnMgr* m){
    if(!m || m->topo<0) return;

    int base=m->topo;
    while(base>0){
        if(m->pilha[base]->flags & SCN_COBRE_BAIXO) break;
        base--;
    }
    for(int i=base;i<=m->topo;i++)
        if(m->pilha[i]->draw) m->pilha[i]->draw(m->pilha[i]);

    if(m->estado!=SC_PARADO && m->fade_max>0){
        int pct;
        if(m->estado==SC_ESCURECER)
            pct=((m->fade_max-m->fade)*100)/m->fade_max;
        else
            pct=(m->fade*100)/m->fade_max;
        if(pct>0) scn_veu(m->vx,m->vy,m->vw,m->vh,0x000000,pct);
    }
}

Scena* scn_topo(const ScnMgr* m){
    if(!m || m->topo<0) return 0;
    return m->pilha[m->topo];
}
int scn_no_topo(const ScnMgr* m,const Scena* s){
    return (m && m->topo>=0 && m->pilha[m->topo]==s)?1:0;
}
int scn_profundidade(const ScnMgr* m){ return m? m->topo+1 : 0; }
int scn_em_transicao(const ScnMgr* m){ return (m && m->estado!=SC_PARADO)?1:0; }

/* ---------------------------------------------------------------------------
   [4] OVERLAYS
--------------------------------------------------------------------------- */
void scn_veu(int x,int y,int w,int h,uint32_t cor,int pct){
    gfx_blend_rect(x,y,w,h,cor,pct);
}
void scn_caixa(int cx,int cy,int w,int h,uint32_t fundo,uint32_t borda){
    int x=cx-w/2, y=cy-h/2;
    gfx_rect(x,y,w,h,fundo);
    gfx_frame(x,y,w,h,borda);
}
void scn_texto_c(int cx,int y,const char* s,uint32_t cor,int escala){
    if(!s) return;
    int w=sys_draw_string_width((char*)s,escala);
    sys_draw_string(cx-w/2,y,(char*)s,cor,escala);
}
