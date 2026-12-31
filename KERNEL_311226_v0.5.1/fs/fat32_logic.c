/**
 * ============================================================================
 * FAT32 LOGIC - v4.1 (CONTEXTO EXPLICITO)
 * ============================================================================
 *
 * ---------------------------------------------------------------------------
 * [FIX v4.1] UNICA MUDANCA: OS LOOPS LONGOS CEDEM CPU
 * ---------------------------------------------------------------------------
 * Tres funcoes percorriam milhares de sectores sem nunca chamar
 * force_reschedule(). O processo monopolizava o CPU e o Explorer ficava
 * congelado durante a operacao.
 *
 *   find_free_cluster_ctx      ate 2 x fat_size sectores (14667 num USB grande)
 *   find_in_dir_ctx            clusters do directorio x spc sectores
 *   find_entry_resolvido_ctx   um find_in_dir por componente do caminho
 *
 * Agora cada uma tem contador 'yld' e cede a cada FL_YIELD_CADA voltas.
 *
 * FL_YIELD_CADA = 64. Cada volta faz pelo menos um comando de disco,
 * portanto 64 voltas sao dezenas de ms — ceder ai da fluidez sem
 * penalizar a vazao.
 *
 * Tambem: strcmp substituido por helper local, para nao depender da
 * presenca dele no util/string.h.
 *
 * TUDO O RESTO ESTA IDENTICO A v4.0.
 *
 * ---------------------------------------------------------------------------
 * CONTEXTO EXPLICITO (mantido da v4.0)
 * ---------------------------------------------------------------------------
 * A implementacao real esta nas variantes _ctx, que recebem o snapshot
 * fat32_op_ctx_t e usam apenas ctx->*. As funcoes antigas sao wrappers
 * que capturam o contexto e delegam.
 *
 * ---------------------------------------------------------------------------
 * CORRECCOES MANTIDAS da v4.0
 * ---------------------------------------------------------------------------
 * [FIX 1] find_entry resolve componente a componente, nao o caminho inteiro
 *         convertido para 8.3 como lixo.
 * [FIX 2] find_free_cluster tem cursor por volume com wrap-around, em vez
 *         de varrer desde o sector 0 a cada chamada.
 * [FIX 3] set_cluster_entry preserva os 4 bits superiores da entrada FAT.
 * [FIX 4] memcpy em vez de cast desalinhado nas leituras de entrada.
 *
 * ---------------------------------------------------------------------------
 * INVARIANTES
 * ---------------------------------------------------------------------------
 * find_free_cluster nunca devolve 0, 1 nem o cluster da raiz.
 * get_next / set_entry validam limites antes de tocar o disco.
 * find_entry tem guarda de auto-loop (next == cluster).
 * Buffers de sector na PILHA (512 B) — visiveis em qualquer CR3.
 * ============================================================================
 */

#include "fs/fat32.h"
#include "fs/fat32_logic.h"
#include "drivers/hw/ahci_hal.h"
#include "drivers/proc.h"          /* [FIX v4.1] force_reschedule() */
#include "util/string.h"

extern int storage_read_sectors(uint8_t dev_id, uint32_t lba, uint32_t count, void* buffer);
extern int storage_write_sectors(uint8_t dev_id, uint32_t lba, uint32_t count, const void* buffer);

/* ============================================================================
   [0] CEDENCIA PERIODICA NOS LOOPS LONGOS
   
   [FIX v4.1] De quantas em quantas voltas chamamos force_reschedule().
   Cada volta faz I/O, portanto 64 voltas sao dezenas de ms.
   
   Valores menores = sistema mais fluido, mais overhead.
   Valores maiores = mais vazao, sistema pode engasgar.
============================================================================ */
#define FL_YIELD_CADA   64u

#define FL_YIELD(cnt) do { \
    if (++(cnt) >= FL_YIELD_CADA) { (cnt) = 0; force_reschedule(); } \
} while (0)

/* comparacao local, sem depender de strcmp do sistema */
static int fl_str_eq(const char* a, const char* b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
}

/* ============================================================================
   [1] HELPERS DE CONTEXTO
============================================================================ */

static inline uint32_t ctx_fat_size(const fat32_op_ctx_t* c) {
    return (c->bpb.fat_size_16 != 0) ? c->bpb.fat_size_16 : c->bpb.fat_size_32;
}

static inline uint32_t ctx_root(const fat32_op_ctx_t* c) {
    return (c->bpb.root_cluster >= 2) ? c->bpb.root_cluster : 2;
}

uint32_t fat32_max_cluster_ctx(const fat32_op_ctx_t* c) {
    if (!c) return 0;
    /* 512 bytes por sector / 4 bytes por entrada = 128 entradas */
    return ctx_fat_size(c) * 128u;
}

uint32_t fat32_cluster_to_lba_ctx(const fat32_op_ctx_t* c, uint32_t cluster) {
    if (!c) return 0;
    if (cluster < 2) cluster = ctx_root(c);
    return c->data_start + ((cluster - 2) * c->bpb.sectors_per_cluster);
}

/* ============================================================================
   [2] CURSOR DE CLUSTERS LIVRES
   
   Antes cada find_free_cluster comecava no sector 0 da FAT. Para
   escrever um ficheiro de N clusters eram N varrimentos completos.
   
   O cursor guarda o proximo sector a examinar. Quando chega ao fim,
   volta ao inicio uma unica vez (wrap) para reutilizar clusters libertados.
============================================================================ */

static uint32_t g_free_cursor[FAT32_MAX_DEV] = {0, 0, 0};

void fat32_reset_free_cursor(uint8_t dev_id) {
    if (dev_id < FAT32_MAX_DEV) g_free_cursor[dev_id] = 0;
}

/* ============================================================================
   [3] TABELA FAT
   
   Operacoes de uma entrada: curtas, nao precisam de cedencia.
   Inalteradas em relacao a v4.0.
============================================================================ */

uint32_t fat32_get_next_cluster_ctx(const fat32_op_ctx_t* c, uint32_t cluster) {
    if (!c) return FAT32_EOF;

    uint32_t limite = fat32_max_cluster_ctx(c);
    if (cluster < 2 || cluster >= limite) return FAT32_EOF;

    __attribute__((aligned(16))) uint8_t buf[512];

    uint32_t fat_offset = cluster * 4u;
    uint32_t fat_sector = c->fat_start + (fat_offset / 512u);
    uint32_t ent_offset = fat_offset % 512u;

    if (storage_read_sectors(c->dev_id, fat_sector, 1, buf) == 0)
        return FAT32_EOF;

    /* memcpy em vez de cast desalinhado */
    uint32_t val;
    memcpy(&val, &buf[ent_offset], 4);
    return val & FAT32_CLUSTER_MASK;
}

void fat32_set_cluster_entry_ctx(const fat32_op_ctx_t* c, uint32_t cluster, uint32_t value) {
    if (!c) return;

    uint32_t limite = fat32_max_cluster_ctx(c);
    if (cluster < 2 || cluster >= limite) return;

    __attribute__((aligned(16))) uint8_t buf[512];

    uint32_t fat_sector = c->fat_start + (cluster / 128u);
    uint32_t fat_index  = cluster % 128u;

    if (storage_read_sectors(c->dev_id, fat_sector, 1, buf) == 0) return;

    uint32_t old;
    memcpy(&old, &buf[fat_index * 4u], 4);

    /* preserva os 4 bits superiores, conforme a especificacao FAT */
    uint32_t novo = (old & 0xF0000000u) | (value & FAT32_CLUSTER_MASK);
    memcpy(&buf[fat_index * 4u], &novo, 4);

    storage_write_sectors(c->dev_id, fat_sector, 1, buf);
}

/**
 * @brief Procura um cluster livre na FAT.
 *
 * [FIX v4.1] O varrimento cede CPU a cada FL_YIELD_CADA sectores.
 * Num pendrive grande sao 14667 sectores por passagem — sem ceder,
 * o sistema congelava durante a procura.
 */
uint32_t fat32_find_free_cluster_ctx(const fat32_op_ctx_t* c) {
    if (!c) return 0;
    if (c->dev_id >= FAT32_MAX_DEV) return 0;

    uint32_t fat_size = ctx_fat_size(c);
    uint32_t root_c   = ctx_root(c);
    if (fat_size == 0) return 0;

    __attribute__((aligned(16))) uint8_t buf[512];

    uint8_t  dev   = c->dev_id;
    uint32_t start = g_free_cursor[dev];
    if (start >= fat_size) start = 0;

    uint32_t yld = 0;

    /* duas passagens no maximo: do cursor ao fim, depois do inicio ao cursor */
    for (uint32_t pass = 0; pass < 2; pass++) {
        uint32_t ini = (pass == 0) ? start : 0;
        uint32_t fim = (pass == 0) ? fat_size : start;

        for (uint32_t s = ini; s < fim; s++) {
            if (storage_read_sectors(dev, c->fat_start + s, 1, buf) == 0) {
                FL_YIELD(yld);
                continue;
            }

            for (int i = 0; i < 128; i++) {
                uint32_t cluster = (s * 128u) + i;
                if (cluster < 2)       continue;   /* 0 e 1: reservados */
                if (cluster == root_c) continue;   /* raiz: jamais alocar */

                uint32_t val;
                memcpy(&val, &buf[i * 4u], 4);
                if ((val & FAT32_CLUSTER_MASK) == FAT32_FREE_CLUSTER) {
                    /* avanca o cursor para a posicao seguinte */
                    uint32_t prox = cluster + 1u;
                    g_free_cursor[dev] = (prox / 128u);
                    if (g_free_cursor[dev] >= fat_size) g_free_cursor[dev] = 0;
                    return cluster;
                }
            }

            FL_YIELD(yld);
        }
        /* se o cursor ja era 0, a segunda passagem seria redundante */
        if (start == 0) break;
    }

    g_free_cursor[dev] = 0;
    return 0;   /* volume cheio */
}

/* ============================================================================
   [4] SANEAMENTO DA FAT
   
   Um sector apenas. Inalterado.
============================================================================ */

int fat32_sanitize_fat_ctx(const fat32_op_ctx_t* c) {
    if (!c) return 0;

    __attribute__((aligned(16))) uint8_t buf[512];
    if (storage_read_sectors(c->dev_id, c->fat_start, 1, buf) == 0) return 0;

    uint32_t t[128];
    memcpy(t, buf, 512);

    uint32_t root_c = ctx_root(c);
    int mudou = 0;

    if ((t[0] & FAT32_CLUSTER_MASK) == 0) { t[0] = 0x0FFFFFF8u; mudou = 1; }
    if ((t[1] & FAT32_CLUSTER_MASK) == 0) { t[1] = 0x0FFFFFFFu; mudou = 1; }

    /* o cluster da raiz nunca pode constar como livre */
    if (root_c < 128 && (t[root_c] & FAT32_CLUSTER_MASK) == 0) {
        t[root_c] = 0x0FFFFFF8u;
        mudou = 1;
    }

    if (mudou) {
        memcpy(buf, t, 512);
        if (storage_write_sectors(c->dev_id, c->fat_start, 1, buf) == 0) return 0;
    }
    return mudou;
}

/* ============================================================================
   [5] NOMES 8.3 — sem estado, sem I/O. Inalterados.
============================================================================ */

void fat32_to_83_filename(const char* input, char* output) {
    for (int k = 0; k < 11; k++) output[k] = ' ';
    if (!input) return;

    /* "." e ".." sao literais */
    if (input[0] == '.') {
        output[0] = '.';
        if (input[1] == '.') output[1] = '.';
        return;
    }

    int i = 0, j = 0;
    while (input[i] != '.' && input[i] != '\0' && j < 8) {
        char ch = input[i++];
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        output[j++] = ch;
    }
    if (input[i] == '.') {
        i++; j = 8;
        while (input[i] != '\0' && j < 11) {
            char ch = input[i++];
            if (ch >= 'a' && ch <= 'z') ch -= 32;
            output[j++] = ch;
        }
    }
}

void fat32_format_name_for_display(char* dest, unsigned char* src) {
    int p = 0;
    for (int i = 0; i < 8; i++)
        if (src[i] != ' ') dest[p++] = (char)src[i];

    if (src[8] != ' ') {
        dest[p++] = '.';
        for (int i = 8; i < 11; i++)
            if (src[i] != ' ') dest[p++] = (char)src[i];
    }
    dest[p] = '\0';
}

/* ============================================================================
   [6] BUSCA EM DIRECTORIO ESPECIFICO
   
   Percorre a cadeia de clusters do directorio, sector a sector, e compara
   os 11 bytes do nome. Guarda de auto-loop na FAT.
   
   [FIX v4.1] Cede CPU a cada FL_YIELD_CADA sectores lidos. Com spc=64
   um unico cluster de directorio ja sao 64 leituras.
============================================================================ */

int fat32_find_in_dir_ctx(const fat32_op_ctx_t* c, uint32_t dir_cluster,
                          const char fat_name[11],
                          fat32_directory_entry_t* out_entry,
                          uint32_t* out_lba, uint32_t* out_offset) {
    if (!c || !fat_name || !out_entry) return -1;

    __attribute__((aligned(16))) uint8_t buf[512];

    uint32_t spc = c->bpb.sectors_per_cluster;
    if (spc == 0 || spc > 128) return -1;

    uint32_t cluster = dir_cluster;
    if (cluster < 2) cluster = ctx_root(c);

    uint32_t limite = fat32_max_cluster_ctx(c);
    uint32_t yld = 0;
    uint32_t guarda = 0;

    while (cluster >= 2 && cluster < FAT32_EOC && cluster < limite) {
        if (++guarda > 0x000FFFFFu) break;   /* seguranca contra cadeia longa */

        uint32_t lba = fat32_cluster_to_lba_ctx(c, cluster);

        for (uint32_t s = 0; s < spc; s++) {
            if (storage_read_sectors(c->dev_id, lba + s, 1, buf) == 0) {
                FL_YIELD(yld);
                continue;
            }

            fat32_directory_entry_t* e = (fat32_directory_entry_t*)buf;
            for (int i = 0; i < 16; i++) {
                /* 0x00 = fim do directorio: nada mais adiante */
                if (e[i].filename[0] == 0x00) return -1;
                /* 0xE5 = entrada apagada */
                if ((uint8_t)e[i].filename[0] == 0xE5) continue;
                /* 0x0F = LFN: ignorar, so suportamos 8.3 */
                if (e[i].attributes == 0x0F) continue;

                if (memcmp(e[i].filename, fat_name, 11) == 0) {
                    memcpy(out_entry, &e[i], sizeof(fat32_directory_entry_t));
                    if (out_lba)    *out_lba    = lba + s;
                    if (out_offset) *out_offset = (uint32_t)(i * 32);
                    return 0;
                }
            }

            FL_YIELD(yld);
        }

        uint32_t next = fat32_get_next_cluster_ctx(c, cluster);
        if (next == cluster) break;          /* auto-loop na FAT */
        cluster = next;

        FL_YIELD(yld);
    }
    return -1;
}

/* ============================================================================
   [7] BUSCA COM RESOLUCAO DE CAMINHO
   
   Separa em componentes e desce a arvore a partir do dir do contexto.
   Aceita: "ARQ.TXT"  "pasta/arq.txt"  "/pasta/arq.txt"  "a/b/c.txt"
   As barras iniciais sao ignoradas — o caminho e sempre relativo ao
   dir_cluster do contexto, nao a raiz absoluta do volume.
   
   [FIX v4.1] Cede entre componentes (cada um faz um find_in_dir completo)
   e usa fl_str_eq em vez de strcmp.
============================================================================ */

static int find_entry_resolvido_ctx(const fat32_op_ctx_t* c, const char* name,
                                    fat32_directory_entry_t* out_entry,
                                    uint32_t* out_lba, uint32_t* out_offset) {
    if (!c || !name || !out_entry) return -1;

    uint32_t dir = c->dir_cluster;
    if (dir < 2) dir = ctx_root(c);

    const char* p = name;
    while (*p == '/' || *p == '\\') p++;

    /* caminho vazio: refere o proprio directorio */
    if (*p == '\0') return -1;

    uint32_t guarda = 0;

    while (*p) {
        if (++guarda > 64) return -1;   /* profundidade maxima */

        /* extrai um componente */
        char comp[64];
        int n = 0;
        while (*p && *p != '/' && *p != '\\' && n < 63) comp[n++] = *p++;
        comp[n] = '\0';
        while (*p == '/' || *p == '\\') p++;

        if (comp[0] == '\0') continue;

        /* "." fica no mesmo directorio */
        if (fl_str_eq(comp, ".")) {
            if (*p == '\0') return -1;   /* "." sozinho nao e entrada valida */
            continue;
        }

        char fat_name[11];
        fat32_to_83_filename(comp, fat_name);

        fat32_directory_entry_t achado;
        uint32_t lba = 0, off = 0;
        if (fat32_find_in_dir_ctx(c, dir, fat_name, &achado, &lba, &off) != 0)
            return -1;

        if (*p == '\0') {
            /* ultimo componente: e este que queremos */
            memcpy(out_entry, &achado, sizeof(fat32_directory_entry_t));
            if (out_lba)    *out_lba    = lba;
            if (out_offset) *out_offset = off;
            return 0;
        }

        /* componente intermedio: tem de ser directorio */
        if (!(achado.attributes & 0x10)) return -1;

        uint32_t sub = (((uint32_t)achado.cluster_high << 16) |
                        achado.cluster_low) & FAT32_CLUSTER_MASK;

        /* ".." na entrada de subdiretorio: cluster 0 significa raiz */
        if (sub < 2) sub = ctx_root(c);
        dir = sub;

        /* [FIX v4.1] cede entre componentes: cada um fez um varrimento */
        force_reschedule();
    }

    return -1;
}

int fat32_find_entry_ctx(const fat32_op_ctx_t* c, const char* name,
                         fat32_directory_entry_t* out_entry) {
    return find_entry_resolvido_ctx(c, name, out_entry, NULL, NULL);
}

int fat32_find_entry_ext_ctx(const fat32_op_ctx_t* c, const char* name,
                             fat32_directory_entry_t* out_entry,
                             uint32_t* out_lba, uint32_t* out_offset) {
    return find_entry_resolvido_ctx(c, name, out_entry, out_lba, out_offset);
}

/* ============================================================================
   [8] WRAPPERS DE COMPATIBILIDADE
   
   Capturam o contexto e delegam. Codigo antigo continua a funcionar sem
   alteracao. Codigo novo deve usar as variantes _ctx para nao capturar o
   contexto repetidamente na mesma operacao.
   
   NOTA: estes wrappers NAO tomam vol_lock. Quem chama e responsavel,
   como sempre foi nesta camada.
============================================================================ */

uint32_t fat32_cluster_to_lba(uint32_t cluster) {
    fat32_op_ctx_t c;
    if (!fat32_get_op_ctx(&c)) return 0;
    return fat32_cluster_to_lba_ctx(&c, cluster);
}

uint32_t fat32_get_next_cluster(uint32_t cluster) {
    fat32_op_ctx_t c;
    if (!fat32_get_op_ctx(&c)) return FAT32_EOF;
    return fat32_get_next_cluster_ctx(&c, cluster);
}

void fat32_set_cluster_entry(uint32_t cluster, uint32_t value) {
    fat32_op_ctx_t c;
    if (!fat32_get_op_ctx(&c)) return;
    fat32_set_cluster_entry_ctx(&c, cluster, value);
}

uint32_t fat32_find_free_cluster(void) {
    fat32_op_ctx_t c;
    if (!fat32_get_op_ctx(&c)) return 0;
    return fat32_find_free_cluster_ctx(&c);
}

int fat32_sanitize_fat(void) {
    fat32_op_ctx_t c;
    if (!fat32_get_op_ctx(&c)) return 0;
    return fat32_sanitize_fat_ctx(&c);
}

int fat32_find_entry(const char* name, fat32_directory_entry_t* out_entry) {
    fat32_op_ctx_t c;
    if (!fat32_get_op_ctx(&c)) return -1;
    return fat32_find_entry_ctx(&c, name, out_entry);
}

int fat32_find_entry_ext(const char* name, fat32_directory_entry_t* out_entry,
                         uint32_t* out_lba, uint32_t* out_offset) {
    fat32_op_ctx_t c;
    if (!fat32_get_op_ctx(&c)) return -1;
    return fat32_find_entry_ext_ctx(&c, name, out_entry, out_lba, out_offset);
}
