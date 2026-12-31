/* ============================================================================
   WP_MENU.H — menu inicial + configuracao A DIREITA
   
   ORDEM: incluir na seccao [12] do wavplayer.c, DEPOIS de
     Borda / Shade / Render_Cenario / Render_Painel
     wp_no_menu, tela_actual definidos cedo
============================================================================ */
#ifndef WP_MENU_H
#define WP_MENU_H

enum { TELA_MENU=0, TELA_CONFIG, TELA_PLAYER };

static int tela_actual = TELA_MENU;

#define MENU_ITENS 3
static int menu_sel = 0;

static const char* menu_txt[MENU_ITENS] = {
    "ABRIR LEITOR",
    "CONFIGURACAO",
    "SAIR"
};

/* ---------------------------------------------------------------------------
   CONFIGURACAO — 9 itens
--------------------------------------------------------------------------- */
#define CFG_ITENS 9
static int cfg_sel = 0;

typedef struct {
    const char* nome;
    int tipo;   /* 0 ciclico, 2 percentagem, 3 cor */
} CfgItem;

static const CfgItem cfg_itens[CFG_ITENS] = {
    { "COR DO TEMA",      3 },
    { "VOLUME",           2 },
    { "FORMA DE ONDA",    0 },
    { "VU METER",         0 },
    { "ESPECTRO",         0 },
    { "REPETIR",          0 },
    { "ALEATORIO",        0 },
    { "TOCAR AO ABRIR",   0 },
    { "RESTAURAR PADRAO", 0 }
};

static int* Cfg_Campo(int i){
    switch(i){
        case 0: return &Cfg.cor;
        case 1: return &Cfg.volume;
        case 2: return &Cfg.waveform;
        case 3: return &Cfg.vu;
        case 4: return &Cfg.spectro;
        case 5: return &Cfg.repeat;
        case 6: return &Cfg.shuffle;
        case 7: return &Cfg.autoplay;
        default:return &Cfg.cor;
    }
}

static void Cfg_ValorTxt(int i,char* out,size_t n){
    out[0]='\0';
    switch(i){
        case 0: s_copy(out,n,Cfg_CorNome()); break;
        case 1: num_cat(out,n,Cfg.volume); s_cat(out,n,"%"); break;
        case 2: s_copy(out,n,Cfg.waveform?"SIM":"NAO"); break;
        case 3: s_copy(out,n,Cfg.vu?"SIM":"NAO"); break;
        case 4: s_copy(out,n,Cfg.spectro?"SIM":"NAO"); break;
        case 5: s_copy(out,n,Cfg_RepeatNome()); break;
        case 6: s_copy(out,n,Cfg.shuffle?"SIM":"NAO"); break;
        case 7: s_copy(out,n,Cfg.autoplay?"SIM":"NAO"); break;
        case 8: s_copy(out,n,"< CONFIRMAR >"); break;
    }
}

static void Cfg_Mudar(int i,int dir){
    if(i==8){
        int cor=Cfg.cor;
        Cfg_Defaults();
        Cfg.cor=cor;
        sys_audio_set_volume((uint8_t)Cfg.volume,false);
        return;
    }
    int* p=Cfg_Campo(i);
    int tipo=cfg_itens[i].tipo;

    if(tipo==2){ *p += dir*5; }
    else if(tipo==3){
        *p += dir;
        if(*p>=WP_CORES_MAX) *p=0;
        if(*p<0) *p=WP_CORES_MAX-1;
    }
    else {
        int lo=0,maxi=1;
        if(i==5){ maxi=2; }
        *p += dir;
        if(*p>maxi)*p=lo;
        if(*p<lo)*p=maxi;
    }
    Cfg_Validar();
    if(i==1) sys_audio_set_volume((uint8_t)Cfg.volume,false);
}

static void Menu_Sync(void){
    wp_no_menu = (tela_actual != TELA_PLAYER) ? 1 : 0;
}

static void Menu_Caixa(int bx,int by,int bw,int bh,uint32_t borda){
    graphics_fill_rect(bx,by,bw,bh,CFG_MENU_FUNDO_COR);
    Borda(bx,by,bw,bh,borda);
    Borda(bx+2,by+2,bw-4,bh-4,Shade(borda,-70));
    Borda(bx-2,by-2,bw+4,bh+4,0x203040);
}

/* ---------------------------------------------------------------------------
   MENU PRINCIPAL
--------------------------------------------------------------------------- */
static void Render_Menu(void){
    Menu_Sync();
    Render_Cenario();

    int cx=GX+GW/2, cy=GY+GH/2;
    int bw=380,bh=240;
    int bx=cx-bw/2, by=cy-bh/2;

    Menu_Caixa(bx,by,bw,bh,CFG_MENU_BORDA_COR);

    {
        const char* a="WAV";
        const char* b="PLAYER";
        int ta=(int)strlen(a)*8*3;
        int tb=(int)strlen(b)*8*2;
        sys_draw_string(cx-ta/2,by+14,a,Cfg_Acento(),3);
        sys_draw_string(cx-tb/2,by+44,b,0x8FA8C0,2);
    }
    {
        char v[32]; v[0]='\0';
        s_copy(v,sizeof(v),"LBF versao "); s_cat(v,sizeof(v),CFG_VERSAO);
        int tw=(int)strlen(v)*8;
        sys_draw_string(cx-tw/2,by+66,v,0x607090,1);
    }
    Borda(bx+24,by+82,bw-48,1,0x304050);

    for(int i=0;i<MENU_ITENS;i++){
        int y=by+94+i*32;
        bool sel=(i==menu_sel);
        int tw=(int)strlen(menu_txt[i])*8*2;
        int ix=cx-tw/2;
        if(sel){
            graphics_fill_rect(bx+30,y-6,bw-60,26,0x182838);
            Borda(bx+30,y-6,bw-60,26,Cfg_Acento());
            sys_draw_string(bx+40,y,">",Cfg_Onda(),2);
        }
        sys_draw_string(ix,y,menu_txt[i],sel?0xFFFFFF:0x8090A0,2);
    }

    Borda(bx+24,by+bh-46,bw-48,1,0x304050);
    {
        char r[80]; r[0]='\0';
        s_copy(r,sizeof(r),"PCM 8/16/24/32 bit  |  mono/estereo");
        int tw=(int)strlen(r)*8;
        sys_draw_string(cx-tw/2,by+bh-34,r,0x506878,1);
    }
    {
        const char* h="setas escolher   ESPACO confirmar";
        int tw=(int)strlen(h)*8;
        sys_draw_string(cx-tw/2,by+bh-18,h,0x607080,1);
    }
}

/* ---------------------------------------------------------------------------
   CONFIGURACAO — painel direito
--------------------------------------------------------------------------- */
static void Render_Config(void){
    Menu_Sync();
    Render_Cenario();

    int bx=PX,by=PY,bw=PW,bh=GH;
    graphics_fill_rect(bx,by,bw,bh,CFG_MENU_FUNDO_COR);
    Borda(bx,by,bw,bh,CFG_CFG_BORDA_COR);
    Borda(bx+2,by+2,bw-4,bh-4,Shade(CFG_CFG_BORDA_COR,-70));

    int cx=bx+bw/2;
    {
        const char* t="CONFIGURACAO";
        int tw=(int)strlen(t)*8*2;
        int tx=cx-tw/2;
        if(tx<bx+6)tx=bx+6;
        sys_draw_string(tx,by+12,t,Cfg_Acento(),2);
    }
    Borda(bx+16,by+40,bw-32,1,0x304050);

    int y0=by+54, lh=34;
    for(int i=0;i<CFG_ITENS;i++){
        int y=y0+i*lh;
        if(y+26>by+bh-46) break;
        bool sel=(i==cfg_sel);
        int lx=bx+10, lw=bw-20;

        if(sel){
            graphics_fill_rect(lx,y-5,lw,28,0x182838);
            Borda(lx,y-5,lw,28,0x40A0E0);
        }
        sys_draw_string(lx+6,y,cfg_itens[i].nome,sel?0xFFFFFF:0x90A0B0,1);

        char vb[40];
        Cfg_ValorTxt(i,vb,sizeof(vb));
        int tw=(int)strlen(vb)*8;
        int vx=lx+lw-tw-8;
        if(vx<lx+22)vx=lx+22;

        if(i==0){
            graphics_fill_rect(vx-26,y+11,20,10,Cfg_Acento());
            Borda(vx-27,y+10,22,12,0x506878);
        }
        if(sel){
            sys_draw_string(lx+6,y+12,"<",0x40D0FF,1);
            sys_draw_string(lx+lw-14,y+12,">",0x40D0FF,1);
        }
        sys_draw_string(vx,y+12,vb,sel?0x60E0FF:0x708090,1);
    }

    {
        int ry=by+bh-38;
        Borda(bx+16,ry-8,bw-32,1,0x304050);
        sys_draw_string(bx+12,ry,   "Saida fixa: 48 kHz stereo 16-bit",0x506878,1);
        sys_draw_string(bx+12,ry+14,"esq/dir mudar   ESC sair",0x607080,1);
    }
}

/* ---------------------------------------------------------------------------
   INPUT DOS MENUS
--------------------------------------------------------------------------- */
static void Menu_Input(uint64_t kb,uint64_t kb_ant){
    bool up   = kb_press(kb,kb_ant,KB_UP);
    bool down = kb_press(kb,kb_ant,KB_DOWN);
    bool left = kb_press(kb,kb_ant,KB_LEFT);
    bool right= kb_press(kb,kb_ant,KB_RIGHT);
    bool ok   = kb_press(kb,kb_ant,KB_SPACE);
    bool esc  = kb_press(kb,kb_ant,KB_ESC);

    if(tela_actual==TELA_MENU){
        if(up && menu_sel>0) menu_sel--;
        if(down && menu_sel<MENU_ITENS-1) menu_sel++;
        if(ok){
            if(menu_sel==0){
                tela_actual=TELA_PLAYER;
                Menu_Sync();
                WP_Recarregar_Lista();
            }
            else if(menu_sel==1){
                tela_actual=TELA_CONFIG;
                cfg_sel=0;
                Menu_Sync();
            }
            else {
                Cfg_Salvar();
                WP_Fechar();
            }
        }
    }
    else if(tela_actual==TELA_CONFIG){
        if(up && cfg_sel>0) cfg_sel--;
        if(down && cfg_sel<CFG_ITENS-1) cfg_sel++;
        if(left)  Cfg_Mudar(cfg_sel,-1);
        if(right) Cfg_Mudar(cfg_sel,+1);
        if(ok && cfg_sel==8){ Cfg_Mudar(8,0); Cfg_Salvar(); return; }
        if(esc||ok){
            Cfg_Salvar();
            tela_actual=TELA_MENU;
            Menu_Sync();
        }
    }
}

#endif /* WP_MENU_H */
