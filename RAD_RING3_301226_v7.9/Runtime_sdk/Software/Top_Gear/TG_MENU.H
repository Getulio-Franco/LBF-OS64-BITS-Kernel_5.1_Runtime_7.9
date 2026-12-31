/* ============================================================================
   TG_MENU.H — menu inicial SOBRE O JOGO + configuracao A DIREITA
   
   ORDEM OBRIGATORIA: incluir na seccao [18] do topgear.c, DEPOIS de
     WIN_W / WIN_H / GX / GY / GW / GH / PX / PY / PW
     s_copy / s_cat / num_cat / Borda / Shade / Draw_Carro
     Render_Cenario / tg_no_menu
   e com Novo_Jogo / Iniciar_Contagem / Tratar_Fechamento_Software
   prototipados na seccao [2].
   
   ===========================================================================
   LAYOUT
   ===========================================================================
   MENU PRINCIPAL   caixa centrada na arena, pista visivel por tras.
                    Igual ao ecra de espera classico — intuitivo.
   
   CONFIGURACAO     painel direito inteiro, por cima dos relatorios.
                    Arena e carro ficam LIVRES, ve-se a cor a mudar.
   
   REGRA: nunca usar linhas alternadas para escurecer. Isso cria o
          "riscado" ao maximizar. So rectangulos solidos.
============================================================================ */
#ifndef TG_MENU_H
#define TG_MENU_H

enum { TELA_MENU=0, TELA_CONFIG, TELA_JOGO };

static int tela_actual = TELA_MENU;

/* ---------------------------------------------------------------------------
   MENU PRINCIPAL
--------------------------------------------------------------------------- */
#define MENU_ITENS 3
static int menu_sel = 0;

static const char* menu_txt[MENU_ITENS] = {
    "INICIAR JOGO",
    "CONFIGURACAO",
    "SAIR"
};

/* ---------------------------------------------------------------------------
   CONFIGURACAO — 15 itens, cabem no painel direito
--------------------------------------------------------------------------- */
#define CFG_ITENS 15
static int cfg_sel = 0;

typedef struct {
    const char* nome;
    int tipo;   /* 0 ciclico, 1 numero, 2 percentagem, 3 cor */
    int adia;   /* 1 = so na proxima corrida */
} CfgItem;

static const CfgItem cfg_itens[CFG_ITENS] = {
    { "COR DO CARRO",       3, 0 },
    { "DIFICULDADE",        0, 1 },
    { "VOLTAS",             1, 1 },
    { "RIVAIS",             1, 1 },
    { "VELOCIDADE",         0, 0 },
    { "RIVAIS VISIVEIS",    1, 0 },
    { "VOLUME MUSICA",      2, 0 },
    { "VOLUME MOTOR",       2, 0 },
    { "VOLUME NITRO",       2, 0 },
    { "VOLUME ULTRAPASS.",  2, 0 },
    { "VOLUME DERRAPE",     2, 0 },
    { "VOLUME COLISAO",     2, 0 },
    { "CRUZEIRO AUTO",      0, 0 },
    { "VELOCIMETRO",        0, 0 },
    { "CEUS ANIMADOS",      0, 0 }
};

static int* Cfg_Campo(int i){
    switch(i){
        case 0:  return &Cfg.cor;
        case 1:  return &Cfg.dificuldade;
        case 2:  return &Cfg.voltas;
        case 3:  return &Cfg.rivais;
        case 4:  return &Cfg.velocidade;
        case 5:  return &Cfg.visiveis;
        case 6:  return &Cfg.vol_musica;
        case 7:  return &Cfg.vol_motor;
        case 8:  return &Cfg.vol_nitro;
        case 9:  return &Cfg.vol_ultra;
        case 10: return &Cfg.vol_derrape;
        case 11: return &Cfg.vol_colisao;
        case 12: return &Cfg.cruzeiro;
        case 13: return &Cfg.velocimetro;
        default: return &Cfg.ceus;
    }
}

static void Cfg_ValorTxt(int i,char* out,size_t n){
    out[0]='\0';
    switch(i){
        case 0:  s_copy(out,n,Cfg_CorNome()); break;
        case 1:  s_copy(out,n,Cfg_DifNome()); break;
        case 4:  s_copy(out,n,Cfg_VelNome()); break;
        case 12: s_copy(out,n,Cfg.cruzeiro    ? "SIM":"NAO"); break;
        case 13: s_copy(out,n,Cfg.velocimetro ? "ANALOG":"DIGITAL"); break;
        case 14: s_copy(out,n,Cfg.ceus        ? "SIM":"NAO"); break;
        case 2: case 3: case 5:
            num_cat(out,n,*Cfg_Campo(i)); break;
        default:
            num_cat(out,n,*Cfg_Campo(i)); s_cat(out,n,"%"); break;
    }
}

static void Cfg_Mudar(int i,int dir){
    int* p    = Cfg_Campo(i);
    int  tipo = cfg_itens[i].tipo;

    if(tipo==2){
        *p += dir*5;
    }
    else if(tipo==1){
        *p += dir;
    }
    else if(tipo==3){
        *p += dir;
        if(*p >= CFG_CORES_MAX) *p = 0;
        if(*p < 0)              *p = CFG_CORES_MAX-1;
    }
    else {
        int lo=0, maxi=1;
        if(i==1){ lo=1; maxi=CFG_DIF_MAX; }
        else if(i==4){ lo=1; maxi=CFG_VEL_NIVEL_MAX; }
        *p += dir;
        if(*p > maxi) *p = lo;
        if(*p < lo)   *p = maxi;
    }
    Cfg_Validar();
}

/* sincroniza o estado lido pelo Render_Game */
static void Menu_Sync(void){
    tg_no_menu = (tela_actual != TELA_JOGO) ? 1 : 0;
}

/* ---------------------------------------------------------------------------
   CAIXA SOLIDA COM MOLDURA DUPLA
--------------------------------------------------------------------------- */
static void Menu_Caixa(int bx,int by,int bw,int bh,uint32_t borda){
    graphics_fill_rect(bx,by,bw,bh,CFG_MENU_FUNDO_COR);
    Borda(bx,by,bw,bh,borda);
    Borda(bx+2,by+2,bw-4,bh-4,Shade(borda,-70));
    Borda(bx-2,by-2,bw+4,bh+4,0x203040);
}

/* ---------------------------------------------------------------------------
   RENDER — MENU PRINCIPAL
   
   Caixa centrada na arena. A pista fica visivel por tras, com o carro
   ja na cor escolhida. Sem escurecimento, sem linhas.
--------------------------------------------------------------------------- */
static void Render_Menu(void){
    Menu_Sync();

    /* cenario completo por tras (ceu, montanhas, pista, rivais) */
    Render_Cenario();

    /* desenha tambem o jogador, para se ver a cor */
    {
        int cx=GX+GW/2+(int)(p_x*70.0f);
        int cy=ROAD_BOTTOM-6;
        Draw_Carro(cx,cy,PLAYER_W,PLAYER_H,Cfg_CorJogador(),true,false);
    }

    /* velocimetro e moldura da arena, para o fundo ficar completo */
    if(Cfg.velocimetro)
        Draw_Velocimetro_Analogico(GX+GW-62,GY+GH-62,CFG_VELOCIM_RAIO);
    else
        Draw_Velocimetro_Digital();

    Borda(GX-2,GY-2,GW+4,GH+4,0x506890);
    Borda(GX-1,GY-1,GW+2,GH+2,0x283848);

    /* painel direito normal, com os relatorios */
    Render_Painel();

    /* ---- caixa do menu, centrada na arena ---- */
    int cx = GX + GW/2;
    int cy = GY + GH/2;

    int bw = 380, bh = 250;
    int bx = cx - bw/2, by = cy - bh/2;

    Menu_Caixa(bx,by,bw,bh,CFG_MENU_BORDA_COR);

    /* titulo */
    {
        const char* t = CFG_NOME_JOGO;
        int tw=(int)strlen(t)*8*2;
        sys_draw_string(cx-tw/2, by+16, t, 0xFF9030, 2);
    }
    {
        char v[32]; v[0]='\0';
        s_copy(v,sizeof(v),"versao "); s_cat(v,sizeof(v),CFG_VERSAO);
        int tw=(int)strlen(v)*8;
        sys_draw_string(cx-tw/2, by+40, v, 0x607090, 1);
    }
    Borda(bx+24,by+56,bw-48,1,0x304050);

    /* itens */
    for(int i=0;i<MENU_ITENS;i++){
        int y = by+72 + i*36;
        bool sel=(i==menu_sel);
        int tw=(int)strlen(menu_txt[i])*8*2;
        int ix=cx-tw/2;

        if(sel){
            graphics_fill_rect(bx+30,y-7,bw-60,30,0x182838);
            Borda(bx+30,y-7,bw-60,30,0x40A0E0);
            sys_draw_string(bx+40,y,">",0x40D0FF,2);
        }
        sys_draw_string(ix,y,menu_txt[i],sel?0xFFFFFF:0x8090A0,2);
    }

    Borda(bx+24,by+bh-64,bw-48,1,0x304050);

    /* cor escolhida */
    {
        int ly = by+bh-52;
        sys_draw_string(bx+34,ly,"O MEU CARRO:",0x8090A0,1);
        graphics_fill_rect(bx+142,ly-2,24,12,Cfg_CorJogador());
        Borda(bx+141,ly-3,26,14,0x506878);
        sys_draw_string(bx+176,ly,Cfg_CorNome(),0xC0D0E0,1);
    }

    /* resumo */
    {
        char r[96]; r[0]='\0';
        s_copy(r,sizeof(r),Cfg_DifNome());
        s_cat(r,sizeof(r)," | ");
        num_cat(r,sizeof(r),Cfg.voltas);
        s_cat(r,sizeof(r)," voltas | ");
        s_cat(r,sizeof(r),Cfg_VelNome());
        int tw=(int)strlen(r)*8;
        sys_draw_string(cx-tw/2, by+bh-34, r, 0x506878, 1);
    }

    {
        const char* h = "setas escolher   ESPACO confirmar";
        int tw=(int)strlen(h)*8;
        sys_draw_string(cx-tw/2, by+bh-18, h, 0x607080, 1);
    }
}

/* ---------------------------------------------------------------------------
   RENDER — CONFIGURACAO NO PAINEL DIREITO
   
   Ocupa o lugar dos relatorios. A arena fica intacta, o carro visivel
   e muda de cor em tempo real conforme a escolha.
--------------------------------------------------------------------------- */
static void Render_Config(void){
    Menu_Sync();

    /* cenario + jogador + velocimetro, arena completa */
    Render_Cenario();
    {
        int cx=GX+GW/2+(int)(p_x*70.0f);
        int cy=ROAD_BOTTOM-6;
        Draw_Carro(cx,cy,PLAYER_W,PLAYER_H,Cfg_CorJogador(),true,false);
    }
    if(Cfg.velocimetro)
        Draw_Velocimetro_Analogico(GX+GW-62,GY+GH-62,CFG_VELOCIM_RAIO);
    else
        Draw_Velocimetro_Digital();

    Borda(GX-2,GY-2,GW+4,GH+4,0x506890);
    Borda(GX-1,GY-1,GW+2,GH+2,0x283848);

    /* ---- painel direito: fundo solido, sem listras ---- */
    int bx = PX, by = PY, bw = PW, bh = GH;

    graphics_fill_rect(bx,by,bw,bh,CFG_MENU_FUNDO_COR);
    Borda(bx,by,bw,bh,CFG_CFG_BORDA_COR);
    Borda(bx+2,by+2,bw-4,bh-4,Shade(CFG_CFG_BORDA_COR,-70));

    int cx = bx + bw/2;

    /* titulo */
    {
        const char* t="CONFIGURACAO";
        int tw=(int)strlen(t)*8*2;
        int tx=cx-tw/2;
        if(tx<bx+6) tx=bx+6;
        sys_draw_string(tx, by+14, t, 0xFF9030, 2);
    }
    Borda(bx+16,by+44,bw-32,1,0x304050);

    /* itens: nome em cima, valor por baixo — cabe em qualquer largura */
    int y0 = by+56;
    int lh = 32;

    for(int i=0;i<CFG_ITENS;i++){
        int y = y0 + i*lh;
        if(y+22 > by+bh-46) break;

        bool sel=(i==cfg_sel);
        int lx = bx+10, lw = bw-20;

        if(sel){
            graphics_fill_rect(lx,y-4,lw,28,0x182838);
            Borda(lx,y-4,lw,28,0x40A0E0);
        }

        /* nome */
        sys_draw_string(lx+6,y,cfg_itens[i].nome,
                        sel?0xFFFFFF:0x90A0B0,1);
        if(cfg_itens[i].adia)
            sys_draw_string(lx+lw-14,y,"*",0xC08030,1);

        /* valor na linha de baixo, alinhado a direita */
        char vb[40];
        Cfg_ValorTxt(i,vb,sizeof(vb));
        int tw=(int)strlen(vb)*8;
        int vx=lx+lw-tw-8;
        if(vx < lx+22) vx = lx+22;

        if(i==0){
            graphics_fill_rect(vx-28,y+11,22,11,Cfg_CorJogador());
            Borda(vx-29,y+10,24,13,0x506878);
        }

        if(sel){
            sys_draw_string(lx+6,y+12,"<",0x40D0FF,1);
            sys_draw_string(lx+lw-14,y+12,">",0x40D0FF,1);
        }
        sys_draw_string(vx,y+12,vb,sel?0x60E0FF:0x708090,1);
    }

    /* rodape */
    {
        int ry=by+bh-40;
        Borda(bx+16,ry-8,bw-32,1,0x304050);
        sys_draw_string(bx+12,ry,   "* na proxima corrida",0xC08030,1);
        sys_draw_string(bx+12,ry+13,"esq/dir mudar  ESC sair",0x607080,1);
    }

    /* dica na arena quando a cor esta seleccionada */
    if(cfg_sel==0){
        sys_draw_string(GX+14,GY+12,
                        "Esq/dir muda a cor do carro.",0xE8F0FF,1);
        sys_draw_string(GX+14,GY+26,
                        "Olha para o carro em baixo.",0xA0B8D0,1);
    }
}

/* ---------------------------------------------------------------------------
   INPUT DOS MENUS
--------------------------------------------------------------------------- */
static void Menu_Input(uint64_t kb,uint64_t kb_ant){
    bool up    = (kb & KB_UP)    && !(kb_ant & KB_UP);
    bool down  = (kb & KB_DOWN)  && !(kb_ant & KB_DOWN);
    bool left  = (kb & KB_LEFT)  && !(kb_ant & KB_LEFT);
    bool right = (kb & KB_RIGHT) && !(kb_ant & KB_RIGHT);
    bool ok    = (kb & KB_SPACE) && !(kb_ant & KB_SPACE);
    bool esc   = (kb & KB_ESC)   && !(kb_ant & KB_ESC);

    if(tela_actual==TELA_MENU){
        if(up   && menu_sel>0)            menu_sel--;
        if(down && menu_sel<MENU_ITENS-1) menu_sel++;

        if(ok){
            if(menu_sel==0){
                tela_actual=TELA_JOGO;
                Menu_Sync();
                Novo_Jogo();
                esperando=false;
                if(CFG_MENU_LARGA_AUTO) Iniciar_Contagem();
            }
            else if(menu_sel==1){
                tela_actual=TELA_CONFIG;
                cfg_sel=0;
                Menu_Sync();
            }
            else {
                Cfg_Salvar();
                Tratar_Fechamento_Software();
            }
        }
    }
    else if(tela_actual==TELA_CONFIG){
        if(up   && cfg_sel>0)           cfg_sel--;
        if(down && cfg_sel<CFG_ITENS-1) cfg_sel++;
        if(left)  Cfg_Mudar(cfg_sel,-1);
        if(right) Cfg_Mudar(cfg_sel,+1);

        if(esc || ok){
            Cfg_Salvar();
            tela_actual=TELA_MENU;
            Menu_Sync();
        }
    }
}

#endif /* TG_MENU_H */
