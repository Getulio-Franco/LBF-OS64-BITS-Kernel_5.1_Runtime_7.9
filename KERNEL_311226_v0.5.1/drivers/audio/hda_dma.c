/**
 * ============================================================================
 * HDA_DMA.C — STREAM DMA DO INTEL HDA
 * LBF-OS64  |  v4.2
 * ============================================================================
 *
 * CORRECCOES v4.2
 * ---------------------------------------------------------------------------
 * [1] Estrutura fora dos buffers, com pagina de guarda a preceder.
 *     Era 0x6009000 (colada ao fim do PCM B), agora 0x600A000.
 *
 * [2] Self-test reescrito:
 *       - padroes com as DUAS metades nao-zero (0x1A01, 0x2B02, 0x3C03)
 *         Um padrao como 0x1000 tem metade baixa zero; se cair num campo
 *         de 32 bits apaga-o. Foi o que produziu magic=0 no log.
 *       - nunca escreve na ultima posicao da pagina (usa n-2)
 *       - verifica a pagina de guarda no fim
 *       - limpa os buffers ANTES de escrever os campos escalares
 *
 * [3] Vigia sempre activo, com throttle de 64 deteccoes, e vigia tambem
 *     o magic. Imprime o endereco real do campo, calculado da struct.
 *
 * [4] dma_preparar_regiao() reserva HDA_REGION_BYTES (44 KB) e limpa
 *     tudo, incluindo a guarda. O MEMTEST do kernel deve usar o mesmo
 *     valor — ver nota no fim da resposta.
 * ============================================================================
 */

#include "hda_dma.h"
#include "hda_pci.h"
#include "mem/pmm.h"
#include "util/string.h"
#include "drivers/video.h"
#include "drivers/audio/hda_codec.h"

/* ============================================================================
   [1] REGISTRADORES DE STREAM
============================================================================ */

#define SD_CTL      0x00
#define SD_STS      0x03
#define SD_LPIB     0x04
#define SD_CBL      0x08
#define SD_LVI      0x0C
#define SD_FMT      0x12
#define SD_BDLPL    0x18
#define SD_BDLPU    0x1C

#define SD_CTL_SRST (1U << 0)
#define SD_CTL_RUN  (1U << 1)
#define SD_CTL_IOCE (1U << 2)
#define SD_CTL_FEIE (1U << 3)
#define SD_CTL_DEIE (1U << 4)

#define SD_CTL_STREAM_TAG_MASK   0x00F00000u
#define SD_CTL_STREAM_TAG_SHIFT  20

#define SD_STS_BCIS  (1U << 2)
#define SD_STS_FIFOE (1U << 3)
#define SD_STS_DESE  (1U << 4)

#define HDA_FMT_48KHZ_16BIT_STEREO 0x0011
#define HDA_RESET_TIMEOUT 100000u
#define HDA_RUN_TIMEOUT   100000u

/* ============================================================================
   [2] INSTANCIA UNICA
   
   Aponta para HDA_CTRL_PHYS (0x600A000), FORA dos buffers PCM e depois
   da pagina de guarda. O identity map cobre os primeiros 4 GB, por isso
   este endereco fisico e tambem virtual.
============================================================================ */

hda_dma_stream_t* g_hda_stream = (hda_dma_stream_t*)(uintptr_t)HDA_CTRL_PHYS;

/* ============================================================================
   [3] DIAGNOSTICO LOCAL
============================================================================ */

#if HDA_DMA_DBG
static void dma_str(const char* s){ vga_print_string((char*)s,0,39); }
static void dma_num(uint32_t v){
    char b[16]; int i=0;
    if(v==0){b[i++]='0';}
    else{ char t[16]; int j=0;
          while(v>0&&j<15){t[j++]=(char)('0'+(v%10u)); v/=10u;}
          while(j>0)b[i++]=t[--j]; }
    b[i]='\0'; vga_print_string(b,0,39);
}
static void dma_hex(uint64_t v){
    static const char hx[]="0123456789ABCDEF";
    char b[20]; b[0]='0'; b[1]='x';
    for(int k=0;k<16;k++) b[2+k]=hx[(v>>((15-k)*4))&0xF];
    b[18]='\0'; vga_print_string(b,0,39);
}
#else
#define dma_str(x) ((void)0)
#define dma_num(x) ((void)0)
#define dma_hex(x) ((void)0)
#endif

/* ============================================================================
   [4] VIGIA — SEMPRE ACTIVO, COM THROTTLE
   
   [FIX 3] Na v4.1 o vigia so funcionava com HDA_DMA_DBG=1 e imprimia
   em TODAS as deteccoes -> milhares de linhas por segundo.
   
   Agora:
     - activo mesmo com o debug desligado (e a unica pista que temos)
     - imprime as primeiras 8 deteccoes e depois 1 em cada 256
     - vigia tambem o magic, que e o primeiro campo a ser apagado
     - endereco do campo calculado da struct, nunca hardcoded
============================================================================ */

#if HDA_VIGIA

static uint32_t g_vigia_tamanho   = 0;
static uint32_t g_vigia_magic     = 0;
static uint32_t g_vigia_hits      = 0;
static int      g_vigia_activo    = 0;

static void vigia_str(const char* s){ vga_print_string((char*)s,0,39); }

static void vigia_num(uint32_t v){
    char b[16]; int i=0;
    if(v==0){ b[i++]='0'; }
    else{ char t[16]; int j=0;
          while(v>0&&j<15){ t[j++]=(char)('0'+(v%10u)); v/=10u; }
          while(j>0) b[i++]=t[--j]; }
    b[i]='\0'; vga_print_string(b,0,39);
}

static void vigia_hex(uint64_t v){
    static const char hx[]="0123456789ABCDEF";
    char b[20]; b[0]='0'; b[1]='x';
    for(int k=0;k<16;k++) b[2+k]=hx[(v>>((15-k)*4))&0xF];
    b[18]='\0'; vga_print_string(b,0,39);
}

/* devolve 1 se deve imprimir desta vez */
static int vigia_deve_imprimir(void){
    g_vigia_hits++;
    if(g_vigia_hits <= 8u) return 1;
    return ((g_vigia_hits & 255u) == 0u);
}

static void dma_vigia(const hda_dma_stream_t* s){
    if(!g_vigia_activo || !s) return;

    int mudou_size  = (s->pcm_buffer_size != g_vigia_tamanho);
    int mudou_magic = (s->magic != g_vigia_magic);

    if(!mudou_size && !mudou_magic) return;

    if(vigia_deve_imprimir()){
        vigia_str("[VIGIA] ");
        if(mudou_magic){
            vigia_str("magic ");
            vigia_hex(g_vigia_magic);
            vigia_str(" -> ");
            vigia_hex(s->magic);
            vigia_str("\n");
        }
        if(mudou_size){
            vigia_str("buf_size ");
            vigia_num(g_vigia_tamanho);
            vigia_str(" -> ");
            vigia_num(s->pcm_buffer_size);
            vigia_str("\n");
        }
        vigia_str("  campo=");
        vigia_hex((uint64_t)(uintptr_t)&s->pcm_buffer_size);
        vigia_str(" struct=");
        vigia_hex((uint64_t)(uintptr_t)s);
        vigia_str(" hits=");
        vigia_num(g_vigia_hits);
        vigia_str("\n");
    }

    g_vigia_tamanho = s->pcm_buffer_size;
    g_vigia_magic   = s->magic;
}

#else
#define dma_vigia(s) ((void)0)
#endif

/* ============================================================================
   [5] MMIO
============================================================================ */

static inline int mmio_ok(const hda_dma_stream_t* s){
    return (s && s->hw && s->hw->mmio_virt != 0);
}
static inline void sw8(hda_dma_stream_t* s,uint32_t r,uint8_t v){
    if(!mmio_ok(s))return;
    *(volatile uint8_t*)(s->hw->mmio_virt+s->stream_offset+r)=v;
}
static inline void sw16(hda_dma_stream_t* s,uint32_t r,uint16_t v){
    if(!mmio_ok(s))return;
    *(volatile uint16_t*)(s->hw->mmio_virt+s->stream_offset+r)=v;
}
static inline void sw32(hda_dma_stream_t* s,uint32_t r,uint32_t v){
    if(!mmio_ok(s))return;
    *(volatile uint32_t*)(s->hw->mmio_virt+s->stream_offset+r)=v;
}
static inline uint8_t sr8(hda_dma_stream_t* s,uint32_t r){
    if(!mmio_ok(s))return 0;
    return *(volatile uint8_t*)(s->hw->mmio_virt+s->stream_offset+r);
}
static inline uint16_t sr16(hda_dma_stream_t* s,uint32_t r){
    if(!mmio_ok(s))return 0;
    return *(volatile uint16_t*)(s->hw->mmio_virt+s->stream_offset+r);
}
static inline uint32_t sr32(hda_dma_stream_t* s,uint32_t r){
    if(!mmio_ok(s))return 0;
    return *(volatile uint32_t*)(s->hw->mmio_virt+s->stream_offset+r);
}

void hda_dma_sync_cache(void){
    __asm__ volatile("mfence" ::: "memory");
    __asm__ volatile("wbinvd" ::: "memory");
}

/* ============================================================================
   [6] VALIDACAO E DUMP
============================================================================ */

int hda_dma_sane(const hda_dma_stream_t* s){
    if(!s) return 0;
    if(s->magic != HDA_DMA_MAGIC) return 0;
    if(s->pcm_buffer_size != HDA_TOTAL_BUFFER) return 0;
    if(!s->hw || s->hw->mmio_virt==0) return 0;
    if(!s->pcm_virtual_buffers[0]) return 0;
    if(!s->pcm_virtual_buffers[HDA_BUFFER_PAGES/2]) return 0;
    return 1;
}

void hda_dma_dump(const hda_dma_stream_t* s,const char* momento){
#if HDA_DMA_DBG
    dma_str("[DMA_DUMP] ---- "); dma_str(momento?momento:""); dma_str(" ----\n");
    if(!s){ dma_str("  stream=NULL\n"); return; }

    dma_str("  struct="); dma_hex((uint64_t)(uintptr_t)s);
    dma_str(" esperado="); dma_hex(HDA_CTRL_PHYS);
    dma_str(((uint64_t)(uintptr_t)s==HDA_CTRL_PHYS)?"  OK\n":"  >>> DIFERE\n");

    dma_str("  magic="); dma_hex((uint64_t)s->magic);
    dma_str(s->magic==HDA_DMA_MAGIC?"  OK\n":"  >>> CORROMPIDO\n");

    dma_str("  buf_size="); dma_num(s->pcm_buffer_size);
    dma_str(s->pcm_buffer_size==HDA_TOTAL_BUFFER?"  OK\n":"  >>> ERRADO\n");

    dma_str("  offset="); dma_hex((uint64_t)s->stream_offset);
    dma_str(" tag="); dma_num(s->stream_tag);
    dma_str(" running="); dma_num(s->is_running?1u:0u); dma_str("\n");

    dma_str("  irq="); dma_num(s->irq_count);
    dma_str(" polls="); dma_num(s->poll_calls);
    dma_str(" fifo_err="); dma_num(s->fifo_errors);
    dma_str(" desc_err="); dma_num(s->desc_errors); dma_str("\n");

    dma_str("  cur="); dma_num(s->current_buffer_index);
    dma_str(" compl="); dma_num(s->completed_index);
    dma_str(" refill="); dma_num(s->refill_pending?1u:0u); dma_str("\n");

    dma_str("  bdl="); dma_hex(s->bdl_phys_addr);
    dma_str(" A="); dma_hex((uint64_t)(uintptr_t)s->pcm_a);
    dma_str(" B="); dma_hex((uint64_t)(uintptr_t)s->pcm_b); dma_str("\n");

    if(s->bdl_table){
        for(int i=0;i<HDA_BDL_ENTRIES;i++){
            dma_str("  bdl["); dma_num((uint32_t)i);
            dma_str("] addr="); dma_hex(s->bdl_table[i].phys_addr);
            dma_str(" len="); dma_num(s->bdl_table[i].length);
            dma_str("\n");
        }
    }

    if(mmio_ok(s)){
        hda_dma_stream_t* m=(hda_dma_stream_t*)s;
        dma_str("  CTL="); dma_hex((uint64_t)sr32(m,SD_CTL));
        dma_str(" STS="); dma_hex((uint64_t)sr8(m,SD_STS));
        dma_str(" LPIB="); dma_num(sr32(m,SD_LPIB));
        dma_str(" CBL="); dma_num(sr32(m,SD_CBL));
        dma_str(" LVI="); dma_num(sr16(m,SD_LVI)); dma_str("\n");
    }
#else
    (void)s;(void)momento;
#endif
}

/* ============================================================================
   [7] RESERVA E LIMPEZA
   
   Reserva HDA_REGION_BYTES (44 KB) e limpa TUDO, incluindo a pagina de
   guarda. Se o MEMTEST do kernel reservar menos, a struct fica fora da
   reserva e outro modulo pode reclama-la.
============================================================================ */

static void dma_preparar_regiao(void){
    dma_str("[DMA_MEM] reservar base="); dma_hex(HDA_DMA_BASE_PHYS);
    dma_str(" bytes="); dma_num(HDA_REGION_BYTES); dma_str("\n");

    for(uint64_t a=HDA_DMA_BASE_PHYS;
        a<HDA_DMA_BASE_PHYS+HDA_REGION_BYTES; a+=PAGE_SIZE){
        pmm_mark_block((void*)(uintptr_t)a);
    }

    volatile uint8_t* p=(volatile uint8_t*)(uintptr_t)HDA_DMA_BASE_PHYS;
    for(uint32_t k=0;k<HDA_REGION_BYTES;k++) p[k]=0;
    __asm__ volatile("mfence" ::: "memory");

    dma_str("[DMA_MEM] regiao reservada e limpa (inclui guarda)\n");
}

/* ============================================================================
   [8] SELF-TEST
   
   [FIX 2] Tres mudancas criticas:
   
   a) Padroes com as DUAS metades de 16 bits nao-zero.
      A v4.1 usava 0x1000, 0x2000, 0x3000 — todos com metade baixa ZERO.
      Se um desses valores fosse escrito num campo de 32 bits, apagava-o.
      Foi exactamente o que produziu magic=0x00000000 no log.
   
   b) Nunca escreve na ultima posicao da pagina. Usa indices 1, n/2, n-2.
      Assim uma escrita desalinhada de 32 bits nao atravessa o limite.
   
   c) Limpa os buffers ANTES de escrever os campos escalares, e verifica
      a pagina de guarda no fim. Se a guarda estiver suja, alguem esta
      a escrever fora dos buffers — e o self-test diz-nos.
============================================================================ */

#if HDA_DBG_SELFTEST
static uint32_t dma_selftest(hda_dma_stream_t* s){
    uint32_t falhas=0;
    dma_str("[DMA_TEST] a verificar regiao\n");

    /* --- 1. buffers PCM: padroes seguros, posicoes interiores --- */
    for(int p=0;p<HDA_BUFFER_PAGES;p++){
        uint32_t n=HDA_PAGE_SIZE/sizeof(int16_t);
        volatile int16_t* b=s->pcm_virtual_buffers[p];

        int16_t p0=(int16_t)(0x1A01+p);
        int16_t p1=(int16_t)(0x2B02+p);
        int16_t p2=(int16_t)(0x3C03+p);

        b[1]   = p0;
        b[n/2] = p2;
        b[n-2] = p1;
        __asm__ volatile("mfence" ::: "memory");

        if(b[1]!=p0 || b[n/2]!=p2 || b[n-2]!=p1){
            dma_str("  FALHA pcm pag "); dma_num((uint32_t)p);
            dma_str(" addr="); dma_hex((uint64_t)(uintptr_t)b); dma_str("\n");
            falhas++;
        }
    }
    if(!falhas) dma_str("  buffers PCM: OK\n");

    /* --- 2. BDL --- */
    if(s->bdl_table[0].length!=HDA_HALF_BYTES ||
       s->bdl_table[1].length!=HDA_HALF_BYTES){
        dma_str("  FALHA BDL\n"); falhas++;
    } else dma_str("  BDL: OK\n");

    /* --- 3. LIMPAR os buffers ANTES dos campos escalares --- */
    for(int p=0;p<HDA_BUFFER_PAGES;p++){
        uint32_t n=HDA_PAGE_SIZE/sizeof(int16_t);
        volatile int16_t* b=s->pcm_virtual_buffers[p];
        for(uint32_t k=0;k<n;k++) b[k]=0;
    }
    __asm__ volatile("mfence" ::: "memory");

    /* --- 4. pagina da estrutura: teste nas duas pontas --- */
    {
        volatile uint32_t* ini=(volatile uint32_t*)(uintptr_t)(HDA_CTRL_PHYS+0x0F00u);
        volatile uint32_t* fim=(volatile uint32_t*)(uintptr_t)(HDA_CTRL_PHYS+0x0FF0u);
        ini[0]=0xA5A5A5A5u; ini[1]=0x5A5A5A5Au;
        fim[0]=0x3C3C3C3Cu; fim[1]=0xC3C3C3C3u;
        __asm__ volatile("mfence" ::: "memory");
        if(ini[0]!=0xA5A5A5A5u || ini[1]!=0x5A5A5A5Au ||
           fim[0]!=0x3C3C3C3Cu || fim[1]!=0xC3C3C3C3u){
            dma_str("  FALHA pagina estrutura\n"); falhas++;
        } else {
            ini[0]=0; ini[1]=0; fim[0]=0; fim[1]=0;
            dma_str("  pagina estrutura: OK\n");
        }
    }

    /* --- 5. campos escalares, escritos DEPOIS da limpeza --- */
    s->pcm_buffer_size=HDA_TOTAL_BUFFER;
    s->irq_count=0;
    s->is_running=false;
    s->magic=HDA_DMA_MAGIC;
    __asm__ volatile("mfence" ::: "memory");

    if(s->pcm_buffer_size!=HDA_TOTAL_BUFFER){
        dma_str("  FALHA buf_size leu "); dma_num(s->pcm_buffer_size);
        dma_str("\n"); falhas++;
    }
    if(s->magic!=HDA_DMA_MAGIC){
        dma_str("  FALHA magic leu "); dma_hex((uint64_t)s->magic);
        dma_str("\n"); falhas++;
    }
    if(!falhas) dma_str("  campos escalares: OK\n");

    /* --- 6. PAGINA DE GUARDA: tem de estar intacta a zero --- */
    {
        volatile uint32_t* g=(volatile uint32_t*)(uintptr_t)HDA_GUARD_PHYS;
        uint32_t sujas=0;
        for(uint32_t k=0;k<HDA_PAGE_SIZE/sizeof(uint32_t);k++){
            if(g[k]!=0) sujas++;
        }
        if(sujas){
            dma_str("  >>> GUARDA SUJA: "); dma_num(sujas);
            dma_str(" palavras alteradas em ");
            dma_hex(HDA_GUARD_PHYS); dma_str("\n");
            dma_str("  >>> alguem escreve FORA dos buffers!\n");
            falhas++;
        } else {
            dma_str("  pagina de guarda: intacta OK\n");
        }
    }

    if(falhas){ dma_str("[DMA_TEST] >>> "); dma_num(falhas); dma_str(" FALHAS\n"); }
    else dma_str("[DMA_TEST] regiao verificada, tudo OK\n");
    return falhas;
}
#endif

/* ============================================================================
   [9] RESET
============================================================================ */

static bool hda_dma_reset_stream(hda_dma_stream_t* s){
    uint32_t t, ctl;

    if(!mmio_ok(s)){
        dma_str("[DMA_RESET] sem MMIO (hw=NULL?)\n");
        return false;
    }

    ctl=sr32(s,SD_CTL)&~SD_CTL_RUN;
    sw32(s,SD_CTL,ctl);
    t=HDA_RUN_TIMEOUT;
    while((sr32(s,SD_CTL)&SD_CTL_RUN)&&--t);
    if(!t){ dma_str("[DMA_RESET] RUN nao caiu\n"); return false; }

    sw32(s,SD_CTL,SD_CTL_SRST);
    t=HDA_RESET_TIMEOUT;
    while(!(sr32(s,SD_CTL)&SD_CTL_SRST)&&--t);
    if(!t){ dma_str("[DMA_RESET] SRST nao subiu\n"); return false; }

    sw32(s,SD_CTL,0);
    t=HDA_RESET_TIMEOUT;
    while((sr32(s,SD_CTL)&SD_CTL_SRST)&&--t);
    if(!t){ dma_str("[DMA_RESET] SRST nao caiu\n"); return false; }

    ctl=sr32(s,SD_CTL);
    if(ctl&(SD_CTL_RUN|SD_CTL_SRST)){
        dma_str("[DMA_RESET] CTL ainda activo\n"); return false;
    }
    dma_str("[DMA_RESET] em repouso CTL="); dma_hex((uint64_t)ctl); dma_str("\n");
    return true;
}

/* ============================================================================
   [10] INIT
============================================================================ */

bool hda_dma_init(hda_dma_stream_t* s,hda_hardware_context_t* hw,hda_codec_t* codec){
    if(!s||!hw||!codec||!codec->is_initialized){
        dma_str("[DMA_INIT] parametros invalidos\n"); return false;
    }
    if(hw->mmio_virt==0){ dma_str("[DMA_INIT] mmio_virt=0\n"); return false; }

    dma_str("[DMA_INIT] struct="); dma_hex((uint64_t)(uintptr_t)s);
    dma_str(" esperado="); dma_hex(HDA_CTRL_PHYS);
    dma_str(((uint64_t)(uintptr_t)s==HDA_CTRL_PHYS)?"  OK\n":"  >>> DIFERE\n");

    /* Confirma que a struct esta MESMO fora dos buffers.
       Se este teste falhar, o mapa foi mal configurado. */
    {
        uintptr_t sp=(uintptr_t)s;
        uintptr_t b_ini=(uintptr_t)HDA_PCM_A_PHYS;
        uintptr_t b_fim=(uintptr_t)HDA_PCM_B_PHYS+HDA_HALF_BYTES;
        if(sp>=b_ini && sp<b_fim){
            dma_str("[DMA_INIT] ERRO FATAL: struct DENTRO dos buffers PCM!\n");
            dma_str("  struct="); dma_hex((uint64_t)sp);
            dma_str(" buffers="); dma_hex((uint64_t)b_ini);
            dma_str(".."); dma_hex((uint64_t)b_fim); dma_str("\n");
            return false;
        }
    }

    dma_preparar_regiao();

    s->hw=hw; s->codec=codec; s->stream_tag=1;

    {
        uint32_t iss=hw->num_input_streams, bss=hw->num_bidir_streams;
        s->stream_offset=0x80u+((iss+bss)*0x20u);
        dma_str("[DMA_INIT] ISS="); dma_num(iss);
        dma_str(" BSS="); dma_num(bss);
        dma_str(" OSS="); dma_num(hw->num_output_streams);
        dma_str(" -> offset="); dma_hex((uint64_t)s->stream_offset); dma_str("\n");
        if(hw->num_output_streams==0){
            dma_str("[DMA_INIT] GCAP diz 0 outputs\n"); return false;
        }
    }

    s->bdl_table     =(hda_bdl_entry_t*)(uintptr_t)HDA_BDL_PHYS;
    s->pcm_a         =(int16_t*)(uintptr_t)HDA_PCM_A_PHYS;
    s->pcm_b         =(int16_t*)(uintptr_t)HDA_PCM_B_PHYS;
    s->bdl_phys_addr =HDA_BDL_PHYS;

    for(int i=0;i<HDA_BUFFER_PAGES;i++){
        uintptr_t base=(i<HDA_BUFFER_PAGES/2)?HDA_PCM_A_PHYS:HDA_PCM_B_PHYS;
        uint32_t off=(uint32_t)((i%(HDA_BUFFER_PAGES/2))*HDA_PAGE_SIZE);
        s->pcm_virtual_buffers[i]=(int16_t*)(base+off);
    }

    s->pcm_buffer_size=HDA_TOTAL_BUFFER;
    s->is_running=false; s->last_error_status=0;
    s->current_buffer_index=0; s->completed_index=0;
    s->refill_pending=false; s->irq_count=0;
    s->poll_calls=0; s->fifo_errors=0; s->desc_errors=0;
    s->selftest_falhas=0; s->magic=HDA_DMA_MAGIC;

    s->bdl_table[0].phys_addr=HDA_PCM_A_PHYS;
    s->bdl_table[0].length   =HDA_HALF_BYTES;
    s->bdl_table[0].flags    =HDA_BDL_FLAG_IOC;
    s->bdl_table[1].phys_addr=HDA_PCM_B_PHYS;
    s->bdl_table[1].length   =HDA_HALF_BYTES;
    s->bdl_table[1].flags    =HDA_BDL_FLAG_IOC;

    dma_str("[DMA_INIT] bdl="); dma_hex(s->bdl_phys_addr);
    dma_str(" A="); dma_hex(HDA_PCM_A_PHYS);
    dma_str(" B="); dma_hex(HDA_PCM_B_PHYS);
    dma_str(" guarda="); dma_hex(HDA_GUARD_PHYS);
    dma_str(" len="); dma_num(HDA_HALF_BYTES); dma_str("\n");

#if HDA_DBG_SELFTEST
    s->selftest_falhas=dma_selftest(s);
    if(s->selftest_falhas){
        dma_str("[DMA_INIT] ABORTADO: regiao nao e RAM utilizavel\n");
        hda_dma_dump(s,"self-test falhou");
        return false;
    }
    /* o self-test reescreveu alguns campos: garante os valores finais */
    s->pcm_buffer_size=HDA_TOTAL_BUFFER;
    s->magic=HDA_DMA_MAGIC;
    s->irq_count=0;
    s->is_running=false;
    __asm__ volatile("mfence" ::: "memory");
#endif

    if(!hda_dma_reset_stream(s)){
        dma_str("[DMA_INIT] reset falhou\n");
        hda_dma_dump(s,"reset falhou");
        return false;
    }

    sw32(s,SD_CBL,s->pcm_buffer_size);
    sw16(s,SD_LVI,HDA_BDL_ENTRIES-1);
    sw16(s,SD_FMT,HDA_FMT_48KHZ_16BIT_STEREO);
    sw32(s,SD_BDLPL,(uint32_t)(s->bdl_phys_addr&0xFFFFFFFFULL));
    sw32(s,SD_BDLPU,(uint32_t)(s->bdl_phys_addr>>32));

    {
        uint32_t cbl=sr32(s,SD_CBL), lo=sr32(s,SD_BDLPL);
        dma_str("[DMA_INIT] CBL escrito="); dma_num(s->pcm_buffer_size);
        dma_str(" lido="); dma_num(cbl);
        dma_str(cbl==s->pcm_buffer_size?"  OK\n":"  >>> DIFERE\n");
        dma_str("[DMA_INIT] BDLPL escrito=");
        dma_hex(s->bdl_phys_addr&0xFFFFFFFFULL);
        dma_str(" lido="); dma_hex((uint64_t)lo); dma_str("\n");
    }

    {
        uint32_t ctl=sr32(s,SD_CTL);
        ctl &= ~SD_CTL_STREAM_TAG_MASK;
        ctl |= ((uint32_t)s->stream_tag<<SD_CTL_STREAM_TAG_SHIFT)&SD_CTL_STREAM_TAG_MASK;
        ctl |= SD_CTL_IOCE|SD_CTL_FEIE|SD_CTL_DEIE;
        ctl &= ~(SD_CTL_RUN|SD_CTL_SRST);
        sw32(s,SD_CTL,ctl);
        uint32_t rb=sr32(s,SD_CTL);
        dma_str("[DMA_INIT] CTL="); dma_hex((uint64_t)rb);
        dma_str(" tag_hw="); dma_num((rb>>SD_CTL_STREAM_TAG_SHIFT)&0xFu);
        dma_str("\n");
    }

    if(!hda_setup_dac_stream(codec,s->stream_tag,HDA_FMT_48KHZ_16BIT_STEREO)){
        dma_str("[DMA_INIT] setup_dac_stream recusou\n"); return false;
    }
    dma_str("[DMA_INIT] DAC ligado ao tag "); dma_num(s->stream_tag); dma_str("\n");

    sw8(s,SD_STS,SD_STS_BCIS|SD_STS_FIFOE|SD_STS_DESE);
    hda_dma_sync_cache();

#if HDA_VIGIA
    g_vigia_tamanho = s->pcm_buffer_size;
    g_vigia_magic   = s->magic;
    g_vigia_hits    = 0;
    g_vigia_activo  = 1;
#endif

    hda_dma_dump(s,"fim do init");
    return true;
}

/* ============================================================================
   [11] START / STOP
============================================================================ */

void hda_dma_start(hda_dma_stream_t* s){
    if(!mmio_ok(s)){ dma_str("[DMA_START] sem MMIO\n"); return; }
    dma_str("[DMA_START] a ligar RUN\n");
    hda_dma_sync_cache();

    uint32_t ctl=sr32(s,SD_CTL)&~SD_CTL_SRST;
    sw32(s,SD_CTL,ctl);
    uint32_t t=HDA_RESET_TIMEOUT;
    while((sr32(s,SD_CTL)&SD_CTL_SRST)&&--t);
    if(!t){ dma_str("[DMA_START] SRST nao caiu\n"); s->is_running=false; return; }

    ctl=sr32(s,SD_CTL)|SD_CTL_RUN;
    sw32(s,SD_CTL,ctl);
    t=HDA_RUN_TIMEOUT;
    while(!(sr32(s,SD_CTL)&SD_CTL_RUN)&&--t);
    s->is_running=(t>0);

    dma_str("[DMA_START] CTL="); dma_hex((uint64_t)sr32(s,SD_CTL));
    dma_str(" running="); dma_num(s->is_running?1u:0u); dma_str("\n");
    dma_str(s->is_running?"  OK\n":"  >>> RUN NAO PEGOU\n");

    {
        uint32_t a=sr32(s,SD_LPIB);
        for(volatile int k=0;k<20000;k++) __asm__ volatile("pause");
        uint32_t b=sr32(s,SD_LPIB);
        dma_str("[DMA_START] LPIB "); dma_num(a); dma_str(" -> "); dma_num(b);
        dma_str(a!=b?"  DMA ATIVO\n":"  DMA PARADO\n");
    }
}

void hda_dma_stop(hda_dma_stream_t* s){
    if(!mmio_ok(s))return;
    sw32(s,SD_CTL,sr32(s,SD_CTL)&~SD_CTL_RUN);
    s->is_running=false;
    dma_str("[DMA_STOP] RUN=0\n");
}

/* ============================================================================
   [12] IRQ / POLL
============================================================================ */

void hda_dma_handle_irq(hda_dma_stream_t* s){
    if(!mmio_ok(s))return;
    uint8_t st=sr8(s,SD_STS);
    if(st==0)return;

    s->last_error_status=st&(SD_STS_FIFOE|SD_STS_DESE);
    if(st&SD_STS_FIFOE) s->fifo_errors++;
    if(st&SD_STS_DESE)  s->desc_errors++;

    if(st&SD_STS_BCIS){
        s->completed_index=s->current_buffer_index;
        s->current_buffer_index=
            (uint8_t)((s->current_buffer_index+1u)%HDA_BDL_ENTRIES);
        s->refill_pending=true;
        s->irq_count++;
#if HDA_DBG_IRQ_TRACE
        dma_str("[DMA_IRQ] BCIS #"); dma_num(s->irq_count);
        dma_str(" compl="); dma_num(s->completed_index); dma_str("\n");
#endif
    }
#if HDA_DMA_DBG
    if(st&(SD_STS_FIFOE|SD_STS_DESE)){
        dma_str("[DMA_IRQ] ERRO STS="); dma_hex((uint64_t)st);
        dma_str(" LPIB="); dma_num(sr32(s,SD_LPIB)); dma_str("\n");
    }
#endif
    sw8(s,SD_STS,st&(SD_STS_BCIS|SD_STS_FIFOE|SD_STS_DESE));
}

void hda_dma_poll(hda_dma_stream_t* s){
    if(!s)return;
    dma_vigia(s);
    if(!s->is_running)return;
    s->poll_calls++;
    hda_dma_handle_irq(s);
}
