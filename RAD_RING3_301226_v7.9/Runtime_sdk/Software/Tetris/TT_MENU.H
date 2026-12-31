/* ============================================================================
   TT_MENU.H — menu inicial SOBRE O JOGO + configuracao A DIREITA
   
   ORDEM OBRIGATORIA: incluir na seccao [14] do tetris.c, DEPOIS de
     Borda / Shade / Draw_Mini_Cor / Render_Cenario / Render_Painel
     tt_no_menu (definido na seccao de estado)
   e com Novo_Jogo / Tratar_Fechamento_Software prototipados cedo.
   
   REGRA: nunca desenhar linhas alternadas para escurecer. Isso cria
   riscado ao maximizar. So rectangulos solidos.
============================================================================ */
#ifndef TT_MENU_H
#define TT_MENU_H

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
   CONFIGURACAO — 18 itens numa so tela
--------------------------------------------------------------------------- */
#define CFG_ITENS 18
static int cfg_sel = 0;

typedef struct {
    const char* nome;
    int tipo;   /* 0 ciclico, 1 numero, 2 percentagem, 3 paletra, 4 accao */
    int adia;   /* 1 = so na proxima partida */
} CfgItem;

static const CfgItem cfg_itens[CFG_ITENS] = {
    { "CORES DAS PECAS",  3, 0 },
    { "DIFICULDADE",      0, 1 },
    { "NIVEL INICIAL",    1, 1 },
    { "QUEDA INICIAL",    1, 0 },
    { "DAS (arranque)",   1, 0 },
    { "ARR (repeticao)",  1, 0 },
    { "LOCK DELAY",       1, 0 },
    { "VOLUME MOVER",     2, 0 },
    { "VOLUME GIRAR",     2, 0 },
    { "VOLUME TRAVAR",    2, 0 },
    { "VOLUME LINHA",     2, 0 },
    { "VOLUME TETRIS",    2, 0 },
    { "VOLUME T-SPIN",    2, 0 },
    { "VOLUME MUSICA",    2, 0 },
    { "PECA FANTASMA",    0, 0 },
    { "GRADE",            0, 0 },
    { "ESTATISTICAS",     0, 0 },
    { "RESTAURAR PADRAO", 4, 0 }
};

static int* Cfg_Campo(int i){
    switch(i){
        case 0:  return &Cfg.paletra;
        case 1:  return &Cfg.dificuldade;
        case 2:  return &Cfg.nivel_ini;
        case 3:  return &Cfg.queda_ini;
        case 4:  return &Cfg.das_ms;
        case 5:  return &Cfg.arr_ms;
        case 6:  return &Cfg.lock_ms;
        case 7:  return &Cfg.vol_move;
        case 8:  return &Cfg.vol_rot;
        case 9:  return &Cfg.vol_lock;
        case 10: return &Cfg.vol_linha;
        case 11: return &Cfg.vol_tetris;
        case 12: return &Cfg.vol_tspin;
        case 13: return &Cfg.vol_musica;
        case 14: return &Cfg.ghost;
        case 15: return &Cfg.grade;
        case 16: return &Cfg.stats;
        default: return &Cfg.paletra;   /* accao, nao campo */
    }
}

static void Cfg_ValorTxt(int i,char* out,size_t n){
    out[0]='\0';
    switch(i){
        case 0:  s_copy(out,n,Cfg_PaletraNome()); break;
        case 1:  s_copy(out,n,Cfg_DifNome()); break;
        case 14: s_copy(out,n,Cfg.ghost ? "SIM":"NAO"); break;
        case 15: s_copy(out,n,Cfg.grade ? "SIM":"NAO"); break;
        case 16: s_copy(out,n,Cfg.stats ? "SIM":"NAO"); break;
        case 17: s_copy(out,n,"< CONFIRMAR >"); break;
        case 3: case 4: case 5: case 6:
            num_cat(out,n,*Cfg_Campo(i));
            s_cat(out,n," ms");
            break;
        case 2:
            num_cat(out,n,*Cfg_Campo(i)); break;
        default:
            num_cat(out,n,*Cfg_Campo(i)); s_cat(out,n,"%"); break;
    }
}

static void Cfg_Mudar(int i,int dir){
    if(i == 17){
        int pal_guardada = Cfg.paletra;
        Cfg_Defaults();
        Cfg.paletra = pal_guardada;
        return;
    }

    int* p    = Cfg_Campo(i);
    int  tipo = cfg_itens[i].tipo;

    if(tipo==2){
        *p += dir*5;
    }
    else if(tipo==1){
        /* tempos variam de 10 em 10 ms, nivel de 1 em 1 */
        if(i==2) *p += dir;
        else     *p += dir*10;
    }
    else if(tipo==3){
        *p += dir;
        if(*p >= CFG_PALETRAS_MAX) *p = 0;
        if(*p < 0)                 *p = CFG_PALETRAS_MAX-1;
    }
    else {
        int lo=0, maxi=1;
        if(i==1){ lo=1; maxi=CFG_DIF_MAX; }
        *p += dir;
        if(*p > maxi) *p = lo;
        if(*p < lo)   *p = maxi;
    }
    Cfg_Validar();
}

static void Menu_Sync(void){
    tt_no_menu = (tela_actual != TELA_JOGO) ? 1 : 0;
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
   RENDER — MENU PRINCIPAL (caixa centrada sobre a arena)
--------------------------------------------------------------------------- */
static void Render_Menu(void){
    Menu_Sync();

    /* cenario completo por tras, com as pecas ja na paletra escolhida */
    Render_Cenario();

    int cx = AX + AW/2;
    int cy = AY + AH/2;

    int bw = 340, bh = 268;
    int bx = cx - bw/2, by = cy - bh/2;

    Menu_Caixa(bx,by,bw,bh,CFG_MENU_BORDA_COR);

    {
        const char* t = "TETRIS";
        int tw=(int)strlen(t)*8*3;
        sys_draw_string(cx-tw/2, by+14, t, 0x30D0E0, 3);
    }
    {
        char v[32]; v[0]='\0';
        s_copy(v,sizeof(v),"LBF versao "); s_cat(v,sizeof(v),CFG_VERSAO);
        int tw=(int)strlen(v)*8;
        sys_draw_string(cx-tw/2, by+46, v, 0x607090, 1);
    }
    Borda(bx+24,by+62,bw-48,1,0x304050);

    for(int i=0;i<MENU_ITENS;i++){
        int y = by+76 + i*34;
        bool sel=(i==menu_sel);
        int tw=(int)strlen(menu_txt[i])*8*2;
        int ix=cx-tw/2;

        if(sel){
            graphics_fill_rect(bx+26,y-7,bw-52,28,0x183038);
            Borda(bx+26,y-7,bw-52,28,0x30D0E0);
            sys_draw_string(bx+34,y,">",0x60E0FF,2);
        }
        sys_draw_string(ix,y,menu_txt[i],sel?0xFFFFFF:0x8090A0,2);
    }

    Borda(bx+24,by+bh-76,bw-48,1,0x304050);

    /* amostra das 7 cores — muda ao vivo conforme a paletra */
    {
        int ly = by+bh-64;
        sys_draw_string(bx+26,ly,"PALETRA:",0x8090A0,1);
        sys_draw_string(bx+100,ly,Cfg_PaletraNome(),0xC0D0E0,1);
        for(int k=0;k<7;k++){
            int qx=bx+26+k*22;
            graphics_fill_rect(qx,ly+14,18,12,Cfg_CorPeca(k));
            Borda(qx-1,ly+13,20,14,0x405060);
        }
    }

    {
        char r[96]; r[0]='\0';
        s_copy(r,sizeof(r),Cfg_DifNome());
        s_cat(r,sizeof(r)," | nivel ");
        num_cat(r,sizeof(r),Cfg.nivel_ini);
        int tw=(int)strlen(r)*8;
        sys_draw_string(cx-tw/2, by+bh-28, r, 0x506878, 1);
    }
    {
        const char* h = "setas escolher   ESPACO confirmar";
        int tw=(int)strlen(h)*8;
        sys_draw_string(cx-tw/2, by+bh-14, h, 0x607080, 1);
    }
}

/* ---------------------------------------------------------------------------
   RENDER — CONFIGURACAO (painel direito inteiro)
--------------------------------------------------------------------------- */
static void Render_Config(void){
    Menu_Sync();

    /* arena intacta, com as pecas a mudar de cor ao vivo */
    Render_Cenario();

    int bx = PX, by = PY, bw = PW, bh = GH;

    graphics_fill_rect(bx,by,bw,bh,CFG_MENU_FUNDO_COR);
    Borda(bx,by,bw,bh,CFG_CFG_BORDA_COR);
    Borda(bx+2,by+2,bw-4,bh-4,Shade(CFG_CFG_BORDA_COR,-70));

    int cx = bx + bw/2;

    {
        const char* t="CONFIGURACAO";
        int tw=(int)strlen(t)*8*2;
        int tx=cx-tw/2;
        if(tx<bx+6) tx=bx+6;
        sys_draw_string(tx, by+8, t, 0x30D0E0, 2);
    }
    Borda(bx+16,by+32,bw-32,1,0x304050);

    int y0 = by+42;
    int lh = 27;

    for(int i=0;i<CFG_ITENS;i++){
        int y = y0 + i*lh;
        if(y+22 > by+bh-38) break;

        bool sel=(i==cfg_sel);
        int lx = bx+10, lw = bw-20;

        if(sel){
            graphics_fill_rect(lx,y-4,lw,24,0x182838);
            Borda(lx,y-4,lw,24,0x40A0E0);
        }

        sys_draw_string(lx+6,y,cfg_itens[i].nome,
                        sel?0xFFFFFF:0x90A0B0,1);
        if(cfg_itens[i].adia)
            sys_draw_string(lx+lw-14,y,"*",0xC08030,1);

        char vb[40];
        Cfg_ValorTxt(i,vb,sizeof(vb));
        int tw=(int)strlen(vb)*8;
        int vx=lx+lw-tw-8;
        if(vx < lx+22) vx = lx+22;

        /* amostra compacta das 7 cores na linha da paletra */
        if(i==0){
            for(int k=0;k<7;k++)
                graphics_fill_rect(vx-84+k*11,y+11,9,9,Cfg_CorPeca(k));
        }

        if(sel){
            sys_draw_string(lx+6,y+10,"<",0x40D0FF,1);
            sys_draw_string(lx+lw-14,y+10,">",0x40D0FF,1);
        }
        sys_draw_string(vx,y+10,vb,sel?0x60E0FF:0x708090,1);
    }

    {
        int ry=by+bh-32;
        Borda(bx+16,ry-8,bw-32,1,0x304050);
        sys_draw_string(bx+12,ry,   "* na proxima partida",0xC08030,1);
        sys_draw_string(bx+12,ry+12,"esq/dir mudar  ESC sair",0x607080,1);
    }

    if(cfg_sel==0){
        sys_draw_string(GX+14,GY+12,
                        "Esq/dir muda as cores.",0xE8F0FF,1);
        sys_draw_string(GX+14,GY+26,
                        "Olha para a arena.",0xA0B8D0,1);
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
                tela_actual = TELA_JOGO;
                Menu_Sync();
                Novo_Jogo();
                esperando = false;
                if(CFG_MENU_LARGA_AUTO){
                    Tocar(S_INICIO,1);
                    Msg("VAI!");
                }
            }
            else if(menu_sel==1){
                tela_actual = TELA_CONFIG;
                cfg_sel = 0;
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

        if(ok && cfg_sel==17){
            Cfg_Mudar(17,0);
            Cfg_Salvar();
            return;
        }

        if(esc || ok){
            Cfg_Salvar();
            tela_actual = TELA_MENU;
            Menu_Sync();
        }
    }
}

#endif /* TT_MENU_H */
