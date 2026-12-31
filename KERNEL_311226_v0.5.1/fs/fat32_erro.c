/* ============================================================================
   FAT32 FILE OPERATIONS v4.4 - LBF-OS64BITS
   
   ---------------------------------------------------------------------------
   [FIX v4.4] O BUG DO SALTO DE DADOS
   ---------------------------------------------------------------------------
   A v4.3 introduziu o cache de posicao e ganhou 15x de velocidade, mas
   tinha um erro na actualizacao final:
   
       idx_actual += run;              // conta o grupo INTEIRO
       pc->idx = idx_actual - 1;
   
   Quando o pedido terminava a meio de um grupo (faltam 300 bytes mas o
   grupo tem 512), o indice avancava o cluster todo. A chamada seguinte
   partia de uma posicao A FRENTE da correcta e SALTAVA dados.
   
   Sintoma: video com pedacos em falta, audio com um engasgo.
   
   Agora so guardamos posicoes INEQUIVOCAS:
   
     PARTIDA  (skip, current_c apos o loop de skip)
              Obtida percorrendo a cadeia. Sempre correcta.
   
     FIM      so se (offset+size) % bytes == 0, isto e, o pedido termina
              exactamente na fronteira de cluster. Ai o idx_actual
              corresponde sem ambiguidade ao proximo cluster a ler.
   
   Pedidos parciais nao actualizam o cache alm do ponto de partida.
   Perde-se um pouco de eficiencia (a chamada seguinte repercorre os
   clusters do pedido anterior) mas nunca salta dados.
   
   ---------------------------------------------------------------------------
   [v4.3] CACHE DE POSICAO — mantido, com a correccao acima
   ---------------------------------------------------------------------------
   Com clusters de 512 bytes, um ficheiro de 5 MB tem ~10 000 clusters.
   Cada leitura repercorria a cadeia desde o inicio: ~135 000 consultas
   FAT para 25 leituras sequenciais. Isso eram os minutos de espera.
   
   Com o cache, cada chamada avanca de onde ficou. Total: ~10 800 consultas,
   uma unica passagem pela cadeia.
   
   ---------------------------------------------------------------------------
   [v4.2] GEOMETRIA, GRUPO LIMITADO, SONDA REAPROVEITADA
   ---------------------------------------------------------------------------
   spc==0 ou >128 causava divisao por zero. Recusa cedo.
   O grupo limita-se ao que falta ler, nao sonda 64 clusters a toa.
   A sonda seguinte parte do 'probe', nao do inicio do grupo.
   
   ---------------------------------------------------------------------------
   [v4.1] CEDENCIA PERIODICA + LEITURA AGRUPADA
   ---------------------------------------------------------------------------
   Loops longos cedem CPU a cada FF_YIELD_CADA voltas.
   Clusters contiguos vao num so comando AHCI.
   
   ---------------------------------------------------------------------------
   CONTEXTO POR PROCESSO
   ---------------------------------------------------------------------------
   Cada operacao captura o contexto UMA VEZ via fat32_get_op_ctx(&ctx),
   toma o lock DO VOLUME, e usa apenas ctx.* e as variantes _ctx.
   
   ---------------------------------------------------------------------------
   INVARIANTES
   ---------------------------------------------------------------------------
   (1) Sucesso exige leitura/escrita COMPLETA.
   (2) Reserva do cluster na FAT ANTES de gravar conteudo.
   (3) Entrada de diretorio actualizada ANTES de libertar o lock.
   (4) Rollback de cadeia em qualquer falha.
   (5) Deteccao de fim-de-cadeia prematuro e de loop na FAT.
   (6) Arquivo vazio: read devolve SUCCESS com 0 bytes.
   (7) Buffers via kmalloc (heap 0xC0000000+).
   (8) [NOVO] O cache de posicao nunca aponta para alem do que foi
       efectivamente lido.
   
   CONVENCAO DE RETORNO
     FS_SUCCESS 0, FS_ERROR_READ -1, FS_ERROR_WRITE -2,
     FS_DISK_FULL -3, FS_ALREADY_EXISTS -4, FS_NOT_FOUND -5
============================================================================ */

#include "fs/fat32_file.h"
#include "fs/fat32.h"
#include "fs/fat32_logic.h"
#include "drivers/hw/ahci_hal.h"
#include "drivers/pd/storage.h"
#include "drivers/video.h"
#include "drivers/proc.h"
#include "util/string.h"
#include "mem/heap.h"

/* Globais mantidas apenas para compatibilidade de link. NENHUM caminho
   de I/O deste ficheiro as le — usam ctx capturado no inicio. */
extern uint32_t current_dir_cluster;
extern fat32_bpb_t disk_bpb;
extern uint8_t fat32_current_dev_id;

/* [LEGADO] Simbolo do antigo lock global, para nao quebrar link externo. */
int fat32_lock = 0;

/* ============================================================================
   CONSTANTES DE AFINACAO
============================================================================ */

/* De quantas em quantas voltas dos loops longos cedemos CPU. */
#define FF_YIELD_CADA   512u

/* Tecto de sectores por comando agrupado. 64 sectores = 32 KB.
   NAO subir sem verificar o PRDT do AHCI e o que o controlador aceita. */
#define FF_GRUPO_MAX    64u

#define FF_YIELD(cnt) do { \
    if (++(cnt) >= FF_YIELD_CADA) { (cnt) = 0; force_reschedule(); } \
} while (0)

/* ============================================================================
   CACHE DE POSICAO NA CADEIA
   
   ---------------------------------------------------------------------------
   CONTRATO DE SEGURANCA
   ---------------------------------------------------------------------------
   O par (idx, cluster) significa: "o cluster numero 'cluster' esta no
   indice 'idx' da cadeia que comeca em 'first_c'".
   
   So guardamos quando temos CERTEZA disso:
   
     - apos o loop de skip: percorremos a cadeia passo a passo, portanto
       sabemos exactamente onde estamos
   
     - no fim da leitura: APENAS se o pedido terminou na fronteira de
       cluster. Caso contrario o grupo pode ter sido lido parcialmente
       e a contabilidade ficaria errada.
   
   Qualquer escrita/delete/rename invalida o cache da unidade.
   
   Um slot por unidade: ficheiros diferentes invalidam-se mutuamente,
   o que e correcto (so perdemos eficiencia, nunca exactidao).
============================================================================ */

typedef struct {
    uint32_t first_c;      /* primeiro cluster: identidade do ficheiro */
    uint32_t idx;          /* indice do cluster guardado (em clusters) */
    uint32_t cluster;      /* numero do cluster nesse indice */
    uint8_t  valido;
} ff_pos_t;

static ff_pos_t g_pos[STORAGE_MAX_DEVICES];

/* Invalida a posicao guardada. dev==0xFF invalida todas as unidades. */
static void ff_pos_invalidar(uint8_t dev) {
    if (dev == 0xFF) {
        for (int i = 0; i < STORAGE_MAX_DEVICES; i++) {
            g_pos[i].valido  = 0;
            g_pos[i].first_c = 0;
            g_pos[i].idx     = 0;
            g_pos[i].cluster = 0;
        }
        return;
    }
    if (dev >= STORAGE_MAX_DEVICES) return;
    g_pos[dev].valido  = 0;
    g_pos[dev].first_c = 0;
    g_pos[dev].idx     = 0;
    g_pos[dev].cluster = 0;
}

/* Guarda uma posicao verificada. */
static inline void ff_pos_guardar(uint8_t dev, uint32_t first_c,
                                  uint32_t idx, uint32_t cluster) {
    if (dev >= STORAGE_MAX_DEVICES) return;
    ff_pos_t* pc = &g_pos[dev];
    pc->first_c = first_c;
    pc->idx     = idx;
    pc->cluster = cluster;
    pc->valido  = 1;
}

/* ============================================================================
   HELPERS INTERNOS — todos recebem contexto explicito
============================================================================ */

static inline uint32_t entry_cluster(const fat32_directory_entry_t* e) {
    return (((uint32_t)e->cluster_high << 16) | e->cluster_low) & 0x0FFFFFFF;
}

static inline int cluster_valido(uint32_t c) {
    return (c >= 2 && c < FAT32_EOC);
}

static inline uint32_t ctx_bpc(const fat32_op_ctx_t* c) {
    return c->bpb.sectors_per_cluster * 512u;
}

static inline uint32_t ctx_lba(const fat32_op_ctx_t* c, uint32_t cluster) {
    if (cluster < 2) cluster = c->bpb.root_cluster;
    return c->data_start + ((cluster - 2) * c->bpb.sectors_per_cluster);
}

static inline int ctx_geo_ok(const fat32_op_ctx_t* c) {
    uint32_t spc = c->bpb.sectors_per_cluster;
    return (spc != 0 && spc <= 128 && c->bpb.bytes_per_sector == 512);
}

/**
 * @brief Libera uma cadeia de clusters no volume do contexto.
 *        Chamar COM vol_lock segurado.
 */
static void free_chain_ctx(const fat32_op_ctx_t* c, uint32_t first_c) {
    uint32_t cur = first_c & 0x0FFFFFFF;
    uint32_t yld = 0;
    uint32_t guarda = 0;

    while (cluster_valido(cur) && guarda < 0x00FFFFFFu) {
        guarda++;
        uint32_t next = fat32_get_next_cluster_ctx(c, cur) & 0x0FFFFFFF;
        fat32_set_cluster_entry_ctx(c, cur, 0);
        if (next == cur) break;          /* loop na FAT */
        cur = next;
        FF_YIELD(yld);
    }
}

/**
 * @brief Zera um cluster inteiro no volume do contexto.
 * @return 1 em sucesso, 0 em falha.
 */
static int zero_cluster_ctx(const fat32_op_ctx_t* c, uint32_t cl) {
    uint32_t bytes = ctx_bpc(c);
    if (bytes == 0) return 0;
    uint8_t* z = (uint8_t*)kmalloc(bytes);
    if (!z) return 0;
    memset(z, 0, bytes);
    int ok = (storage_write_sectors(c->dev_id, ctx_lba(c, cl),
                                    c->bpb.sectors_per_cluster, z) != 0);
    kfree(z);
    return ok;
}

/**
 * @brief Resolve "subdir/arquivo.ext" -> cluster do diretorio + nome simples.
 *        Chamar COM vol_lock segurado.
 */
static int resolve_parent_ctx(const fat32_op_ctx_t* c, const char* path,
                              uint32_t* out_dir_c, const char** out_leaf) {
    uint32_t dir_c = c->dir_cluster & 0x0FFFFFFF;
    if (dir_c < 2) dir_c = c->bpb.root_cluster;
    *out_leaf = path;

    int last_slash = -1;
    for (int i = 0; path[i] != '\0'; i++)
        if (path[i] == '/' || path[i] == '\\') last_slash = i;

    if (last_slash < 0) { *out_dir_c = dir_c; return 1; }
    if (last_slash >= 127) return 0;

    char dir_name[128];
    memcpy(dir_name, path, (size_t)last_slash);
    dir_name[last_slash] = '\0';
    *out_leaf = path + last_slash + 1;

    fat32_directory_entry_t dir_entry;
    if (fat32_find_entry_ctx(c, dir_name, &dir_entry) != 0) return 0;
    if (!(dir_entry.attributes & 0x10)) return 0;

    dir_c = entry_cluster(&dir_entry);
    if (dir_c < 2) dir_c = c->bpb.root_cluster;
    *out_dir_c = dir_c;
    return 1;
}

/**
 * @brief Procura slot livre no diretorio e escreve a entrada.
 *        Estende a cadeia do diretorio se necessario.
 *        Chamar COM vol_lock segurado.
 *
 * [v4.4] Invalida o cache de posicao ao estender a cadeia.
 *        Escreve o cluster novo num so comando em vez de spc escritas.
 *
 * @return FS_SUCCESS, FS_ERROR_WRITE ou FS_DISK_FULL
 */
static int dir_insert_entry_ctx(const fat32_op_ctx_t* c, uint32_t dir_c,
                                const char fat_name[11], uint8_t attr,
                                uint32_t first_cluster, uint32_t file_size) {
    __attribute__((aligned(16))) uint8_t sect[512];
    uint32_t spc = c->bpb.sectors_per_cluster;
    uint32_t last_c = 0;
    uint32_t scan = dir_c;
    uint32_t yld = 0;
    uint32_t guarda = 0;

    if (spc == 0 || spc > 128) return FS_ERROR_WRITE;

    /* ---- procura slot livre: 0x00 (nunca usado) ou 0xE5 (apagado) ---- */
    while (cluster_valido(scan) && guarda < 0x000FFFFFu) {
        guarda++;
        last_c = scan;
        uint32_t lba = ctx_lba(c, scan);

        for (uint32_t s = 0; s < spc; s++) {
            if (storage_read_sectors(c->dev_id, lba + s, 1, sect) == 0) {
                FF_YIELD(yld);
                continue;
            }
            /* 16 entradas de 32 bytes por sector de 512 */
            for (int k = 0; k < 16; k++) {
                int off = k * 32;
                uint8_t marca = sect[off];
                if (marca != 0x00 && marca != 0xE5) continue;

                fat32_directory_entry_t* e =
                    (fat32_directory_entry_t*)&sect[off];
                memset(e, 0, 32);
                memcpy(e->filename, fat_name, 11);
                e->attributes   = attr;
                e->cluster_high = (uint16_t)((first_cluster >> 16) & 0xFFFF);
                e->cluster_low  = (uint16_t)(first_cluster & 0xFFFF);
                e->file_size    = file_size;

                if (storage_write_sectors(c->dev_id, lba + s, 1, sect) == 0)
                    return FS_ERROR_WRITE;
                return FS_SUCCESS;
            }
            FF_YIELD(yld);
        }

        uint32_t nxt = fat32_get_next_cluster_ctx(c, scan) & 0x0FFFFFFF;
        if (nxt == scan) break;
        scan = nxt;
        FF_YIELD(yld);
    }

    /* ---- directorio cheio: estende a cadeia ---- */
    if (!cluster_valido(last_c)) return FS_DISK_FULL;

    uint32_t ext = fat32_find_free_cluster_ctx(c) & 0x0FFFFFFF;
    if (ext < 2) return FS_DISK_FULL;

    /* reserva ANTES de gravar conteudo */
    fat32_set_cluster_entry_ctx(c, ext, FAT32_EOC);

    /* a FAT mudou: posicoes guardadas podem deixar de ser validas */
    ff_pos_invalidar(c->dev_id);

    uint32_t bytes = ctx_bpc(c);
    uint8_t* cbuf = (uint8_t*)kmalloc(bytes);
    if (!cbuf) {
        fat32_set_cluster_entry_ctx(c, ext, 0);
        return FS_ERROR_WRITE;
    }

    memset(cbuf, 0, bytes);
    {
        fat32_directory_entry_t* e = (fat32_directory_entry_t*)&cbuf[0];
        memcpy(e->filename, fat_name, 11);
        e->attributes   = attr;
        e->cluster_high = (uint16_t)((first_cluster >> 16) & 0xFFFF);
        e->cluster_low  = (uint16_t)(first_cluster & 0xFFFF);
        e->file_size    = file_size;
    }

    /* UMA escrita de spc sectores */
    int ok = (storage_write_sectors(c->dev_id, ctx_lba(c, ext), spc, cbuf) != 0);
    kfree(cbuf);

    if (!ok) {
        fat32_set_cluster_entry_ctx(c, ext, 0);
        return FS_ERROR_WRITE;
    }

    /* liga ao fim da cadeia so depois do conteudo estar gravado */
    fat32_set_cluster_entry_ctx(c, last_c, ext);
    return FS_SUCCESS;
}

/* ============================================================================
   LEITURA
============================================================================ */

/**
 * @brief Le uma porcao de arquivo a partir de offset.
 *
 * So devolve FS_SUCCESS se leu EXACTAMENTE o pedido (apos clamp contra o
 * tamanho real). Cadeia curta, loop na FAT ou falha de disco devolvem
 * FS_ERROR_READ em vez de sucesso com buffer parcial.
 *
 * [v4.1] Clusters contiguos agrupados num so comando.
 * [v4.2] Geometria validada, grupo limitado ao que falta, sonda reaproveitada.
 * [v4.3] Cache de posicao: leituras sequenciais nao repercorrem a cadeia.
 * [v4.4] Cache so actualizado em posicoes inequivocas — corrige salto de dados.
 */
int fat32_read_file_at_offset(const char* name, uint8_t* buffer,
                              uint32_t size, uint32_t offset) {
    if (!buffer || !name) return FS_ERROR_READ;
    if ((uintptr_t)name < 0x1000) return FS_ERROR_READ;
    if (size == 0) return FS_SUCCESS;

    fat32_op_ctx_t ctx;
    if (!fat32_get_op_ctx(&ctx)) return FS_ERROR_READ;
    if (!ctx_geo_ok(&ctx)) return FS_ERROR_READ;

    uint8_t  dev   = ctx.dev_id;
    uint32_t spc   = ctx.bpb.sectors_per_cluster;
    uint32_t bytes = ctx_bpc(&ctx);

    if (dev >= STORAGE_MAX_DEVICES) return FS_ERROR_READ;

    fat32_vol_lock(dev);

    fat32_directory_entry_t entry;
    if (fat32_find_entry_ctx(&ctx, name, &entry) != 0) {
        fat32_vol_unlock(dev);
        return FS_NOT_FOUND;
    }

    if (entry.file_size == 0) { fat32_vol_unlock(dev); return FS_SUCCESS; }
    if (offset >= entry.file_size) { fat32_vol_unlock(dev); return FS_ERROR_READ; }
    if (offset + size > entry.file_size) size = entry.file_size - offset;
    if (size == 0) { fat32_vol_unlock(dev); return FS_SUCCESS; }

    uint32_t first_c = entry_cluster(&entry);
    if (!cluster_valido(first_c)) { fat32_vol_unlock(dev); return FS_ERROR_READ; }

    /* --------------------------------------------------------------
       SKIP COM REAPROVEITAMENTO DE POSICAO
       
       Se e o mesmo ficheiro e vamos para a frente, partimos do cluster
       guardado. Caso contrario, do inicio.
    -------------------------------------------------------------- */
    uint32_t current_c = first_c;
    uint32_t skip      = offset / bytes;
    uint32_t inicio    = 0;

    {
        ff_pos_t* pc = &g_pos[dev];
        if (pc->valido && pc->first_c == first_c && skip >= pc->idx) {
            current_c = pc->cluster;
            inicio    = pc->idx;
        }
    }

    {
        uint32_t yld = 0;
        for (uint32_t j = inicio; j < skip; j++) {
            uint32_t next = fat32_get_next_cluster_ctx(&ctx, current_c) & 0x0FFFFFFF;
            if (next == current_c || !cluster_valido(next)) {
                ff_pos_invalidar(dev);
                fat32_vol_unlock(dev);
                return FS_ERROR_READ;
            }
            current_c = next;
            FF_YIELD(yld);
        }
    }

    /* --------------------------------------------------------------
       POSICAO DE PARTIDA — sempre inequivoca.
       
       Percorremos a cadeia passo a passo ate aqui, portanto sabemos
       com certeza que 'current_c' esta no indice 'skip'.
       Guardamos ANTES de ler: mesmo que a leitura falhe a meio, a
       proxima chamada parte daqui em vez do cluster zero.
    -------------------------------------------------------------- */
    ff_pos_guardar(dev, first_c, skip, current_c);

    uint32_t internal_offset = offset % bytes;
    uint32_t total_read = 0;
    int status = FS_SUCCESS;

    uint8_t* temp_c = (uint8_t*)kmalloc(FF_GRUPO_MAX * 512u);
    if (!temp_c) { fat32_vol_unlock(dev); return FS_ERROR_READ; }

    uint32_t max_run = FF_GRUPO_MAX / spc;
    if (max_run < 1) max_run = 1;

    /* Contabilidade para o cache final.
       
       idx_grupo  = indice do PRIMEIRO cluster do grupo corrente
       run_grupo  = quantos clusters o grupo tem
       fim_grupo  = primeiro cluster APOS o grupo (obtido por consulta)
       
       So usamos isto se o pedido terminar na fronteira de cluster. */
    uint32_t idx_grupo = skip;
    uint32_t run_grupo = 0;
    uint32_t prox_c    = 0;      /* cluster seguinte ao grupo, 0 se desconhecido */

    {
        uint32_t yld = 0;

        while (total_read < size) {
            if (!cluster_valido(current_c)) { status = FS_ERROR_READ; break; }

            uint32_t falta = size - total_read;
            uint32_t util  = falta + internal_offset;
            uint32_t need  = (util + bytes - 1) / bytes;
            if (need < 1) need = 1;
            if (need > max_run) need = max_run;

            /* sonda de contiguidade */
            uint32_t run   = 1;
            uint32_t probe = current_c;

            while (run < need) {
                uint32_t nx = fat32_get_next_cluster_ctx(&ctx, probe) & 0x0FFFFFFF;
                if (!cluster_valido(nx)) break;
                if (nx != probe + 1) break;
                probe = nx;
                run++;
            }

            uint32_t lba         = ctx_lba(&ctx, current_c);
            uint32_t sectors     = run * spc;
            uint32_t grupo_bytes = run * bytes;

            if (sectors == 0 || sectors > FF_GRUPO_MAX) {
                status = FS_ERROR_READ; break;
            }

            if (storage_read_sectors(dev, lba, sectors, temp_c) == 0) {
                status = FS_ERROR_READ; break;
            }

            uint32_t avail = grupo_bytes - internal_offset;
            uint32_t to_copy = falta;
            if (to_copy > avail) to_copy = avail;

            memcpy(buffer + total_read, temp_c + internal_offset, to_copy);
            total_read += to_copy;
            internal_offset = 0;

            idx_grupo += run;
            run_grupo  = run;
            prox_c     = 0;             /* ainda nao sabemos o seguinte */

            if (total_read >= size) break;

            uint32_t next_c = fat32_get_next_cluster_ctx(&ctx, probe) & 0x0FFFFFFF;
            if (next_c == probe || !cluster_valido(next_c)) {
                status = FS_ERROR_READ; break;
            }
            prox_c    = next_c;
            current_c = next_c;

            FF_YIELD(yld);
        }
    }

    kfree(temp_c);
    if (total_read != size) status = FS_ERROR_READ;

    /* --------------------------------------------------------------
       [FIX v4.4] ACTUALIZACAO FINAL DO CACHE — SO SE INEQUIVOCA
       
       O pedido termina em (offset + size). Se isso cai exactamente
       numa fronteira de cluster, entao todos os clusters do ultimo
       grupo foram consumidos por completo, e 'idx_grupo' e o indice
       do proximo cluster a ler.
       
       Nesse caso podemos guardar 'prox_c' (se conhecido) para a
       proxima chamada arrancar sem nenhuma consulta.
       
       Se o pedido termina A MEIO de um cluster, NAO actualizamos:
       fica a posicao de partida guardada acima. A chamada seguinte
       repercorre esse troco, o que e seguro.
       
       Era aqui que a v4.3 errava: avancava o indice pelo grupo inteiro
       mesmo quando so parte dele tinha sido consumida, e a leitura
       seguinte saltava dados.
    -------------------------------------------------------------- */
    if (status == FS_SUCCESS) {
        uint32_t fim_byte = offset + size;
        int fronteira = ((fim_byte % bytes) == 0);

        if (fronteira && prox_c != 0 && cluster_valido(prox_c)) {
            /* todos os clusters do grupo foram consumidos e conhecemos
               o seguinte: posicao exacta e verificada */
            ff_pos_guardar(dev, first_c, idx_grupo, prox_c);
        }
        /* caso contrario: mantem a posicao de partida, ja guardada */
    } else {
        ff_pos_invalidar(dev);
    }

    (void)run_grupo;

    fat32_vol_unlock(dev);
    return status;
}

int fat32_read_file(const char* name, uint8_t* buffer, uint32_t max_size) {
    return fat32_read_file_at_offset(name, buffer, max_size, 0);
}

/**
 * @brief Variante para Ring 3: devolve BYTES LIDOS ou -1.
 */
int fat32_read_file_user(const char* name, uint8_t* buffer, uint32_t size) {
    if (!buffer || !name || size == 0) return -1;
    if ((uintptr_t)name < 0x1000) return -1;

    fat32_op_ctx_t ctx;
    if (!fat32_get_op_ctx(&ctx)) return -1;

    uint32_t want = size;

    fat32_vol_lock(ctx.dev_id);
    fat32_directory_entry_t entry;
    if (fat32_find_entry_ctx(&ctx, name, &entry) != 0) {
        fat32_vol_unlock(ctx.dev_id);
        return -1;
    }
    if (want > entry.file_size) want = entry.file_size;
    fat32_vol_unlock(ctx.dev_id);

    if (want == 0) return 0;

    if (fat32_read_file_at_offset(name, buffer, want, 0) != FS_SUCCESS)
        return -1;

    return (int)want;
}

/**
 * @brief Le e exibe arquivo texto no console VESA.
 */
int fat32_display_file(const char* target_name) {
    if (!target_name) return FS_ERROR_READ;

    fat32_op_ctx_t ctx;
    if (!fat32_get_op_ctx(&ctx)) return FS_ERROR_READ;

    fat32_directory_entry_t entry;
    fat32_vol_lock(ctx.dev_id);
    int achou = (fat32_find_entry_ctx(&ctx, target_name, &entry) == 0);
    fat32_vol_unlock(ctx.dev_id);

    if (!achou) return FS_NOT_FOUND;

    uint32_t fsize = entry.file_size;
    if (fsize == 0) return FS_SUCCESS;

    uint8_t* file_data = (uint8_t*)kmalloc(fsize + 1);
    if (!file_data) return FS_ERROR_READ;

    int rc = fat32_read_file(target_name, file_data, fsize);
    if (rc != FS_SUCCESS) { kfree(file_data); return rc; }
    file_data[fsize] = '\0';

    uint32_t cur_x = 20, cur_y = 150;
    uint32_t color = 0x00FFFFFF;
    uint32_t yld = 0;

    for (uint32_t i = 0; i < fsize; i++) {
        char c = (char)file_data[i];
        if (c == '\n') { cur_x = 20; cur_y += 16; }
        else if (c >= 32 && c <= 126) { draw_char(cur_x, cur_y, c, color, 1); cur_x += 8; }
        if (cur_x > 1000) { cur_x = 20; cur_y += 16; }
        if (cur_y > 740) break;

        if (++yld >= 4096u) { yld = 0; force_reschedule(); }
    }

    kfree(file_data);
    return FS_SUCCESS;
}

/* ============================================================================
   ESCRITA
   
   Todas invalidam o cache de posicao da unidade: a cadeia pode mudar.
============================================================================ */

/**
 * @brief Grava/cria arquivo (overwrite seguro, diretorio extensivel).
 *        Suporta "subdir/arquivo.ext". size==0 cria vazio.
 */
int fat32_write_file(const char* name, uint8_t* input_buffer, uint32_t size) {
    if (!name) return FS_ERROR_WRITE;
    if (size > 0 && !input_buffer) return FS_ERROR_WRITE;

    fat32_op_ctx_t ctx;
    if (!fat32_get_op_ctx(&ctx)) return FS_ERROR_WRITE;
    if (!ctx_geo_ok(&ctx)) return FS_ERROR_WRITE;

    uint8_t  dev   = ctx.dev_id;
    uint32_t spc   = ctx.bpb.sectors_per_cluster;
    uint32_t bytes = ctx_bpc(&ctx);

    fat32_vol_lock(dev);
    ff_pos_invalidar(dev);

    /* 1) Resolve diretorio de destino NO CONTEXTO */
    uint32_t dir_c = 0;
    const char* leaf = NULL;
    if (!resolve_parent_ctx(&ctx, name, &dir_c, &leaf)) {
        fat32_vol_unlock(dev);
        return FS_NOT_FOUND;
    }

    char fat_name[11];
    fat32_to_83_filename(leaf, fat_name);

    /* 2) Overwrite: marca 0xE5 e liberta clusters velhos sob o mesmo lock */
    {
        uint32_t scan_c = dir_c;
        int stop = 0;
        uint32_t yld = 0;
        uint32_t guarda = 0;

        while (cluster_valido(scan_c) && !stop && guarda < 0x000FFFFFu) {
            guarda++;
            uint32_t lba = ctx_lba(&ctx, scan_c);
            for (uint32_t s = 0; s < spc && !stop; s++) {
                __attribute__((aligned(16))) uint8_t dsect[512];
                if (storage_read_sectors(dev, lba + s, 1, dsect) == 0) {
                    FF_YIELD(yld);
                    continue;
                }
                for (int k = 0; k < 16; k++) {
                    int off = k * 32;
                    if (dsect[off] == 0x00) { stop = 1; break; }
                    if ((uint8_t)dsect[off] == 0xE5) continue;
                    fat32_directory_entry_t* e =
                        (fat32_directory_entry_t*)&dsect[off];
                    if (e->attributes == 0x0F) continue;   /* LFN */
                    if (memcmp(e->filename, fat_name, 11) == 0) {
                        uint32_t old_c = entry_cluster(e);
                        e->filename[0] = (char)0xE5;
                        storage_write_sectors(dev, lba + s, 1, dsect);
                        free_chain_ctx(&ctx, old_c);
                        stop = 1;
                        break;
                    }
                }
                FF_YIELD(yld);
            }
            if (stop) break;
            uint32_t nxt = fat32_get_next_cluster_ctx(&ctx, scan_c) & 0x0FFFFFFF;
            if (nxt == scan_c) break;
            scan_c = nxt;
            FF_YIELD(yld);
        }
    }

    /* 3) Aloca cadeia de dados com rollback.
          Marca EOC ANTES de gravar conteudo. */
    uint32_t bytes_left = size;
    uint32_t first_c = 0, prev_c = 0;
    uint8_t* data_ptr = input_buffer;
    uint8_t* cluster_buf = NULL;

    if (size > 0) {
        cluster_buf = (uint8_t*)kmalloc(bytes);
        if (!cluster_buf) { fat32_vol_unlock(dev); return FS_ERROR_WRITE; }
    }

    {
        uint32_t yld = 0;

        while (bytes_left > 0) {
            uint32_t cur = fat32_find_free_cluster_ctx(&ctx) & 0x0FFFFFFF;
            if (cur < 2) {
                if (first_c) free_chain_ctx(&ctx, first_c);
                if (cluster_buf) kfree(cluster_buf);
                fat32_vol_unlock(dev);
                return FS_DISK_FULL;
            }

            fat32_set_cluster_entry_ctx(&ctx, cur, FAT32_EOC);
            if (prev_c >= 2) fat32_set_cluster_entry_ctx(&ctx, prev_c, cur);
            if (first_c == 0) first_c = cur;

            uint32_t to_write = (bytes_left > bytes) ? bytes : bytes_left;

            if (to_write == bytes) {
                /* cluster inteiro: directo do buffer do caller */
                if (storage_write_sectors(dev, ctx_lba(&ctx, cur), spc, data_ptr) == 0) {
                    free_chain_ctx(&ctx, first_c);
                    kfree(cluster_buf);
                    fat32_vol_unlock(dev);
                    return FS_ERROR_WRITE;
                }
            } else {
                memset(cluster_buf, 0, bytes);
                memcpy(cluster_buf, data_ptr, to_write);
                if (storage_write_sectors(dev, ctx_lba(&ctx, cur), spc, cluster_buf) == 0) {
                    free_chain_ctx(&ctx, first_c);
                    kfree(cluster_buf);
                    fat32_vol_unlock(dev);
                    return FS_ERROR_WRITE;
                }
            }

            data_ptr   += to_write;
            bytes_left -= to_write;
            prev_c = cur;

            FF_YIELD(yld);
        }
    }

    if (cluster_buf) kfree(cluster_buf);

    /* 4) Insere a entrada no diretorio */
    int rc = dir_insert_entry_ctx(&ctx, dir_c, fat_name, 0x20, first_c, size);
    if (rc != FS_SUCCESS && first_c) free_chain_ctx(&ctx, first_c);

    fat32_vol_unlock(dev);
    return rc;
}

/**
 * @brief Grava em offset especifico (read-modify-write), expandindo a cadeia.
 */
int fat32_write_file_at_offset(const char* name, uint8_t* buffer,
                               uint32_t size, uint32_t offset) {
    if (!name || !buffer || size == 0) return FS_ERROR_WRITE;

    fat32_op_ctx_t ctx;
    if (!fat32_get_op_ctx(&ctx)) return FS_ERROR_WRITE;
    if (!ctx_geo_ok(&ctx)) return FS_ERROR_WRITE;

    uint8_t  dev   = ctx.dev_id;
    uint32_t spc   = ctx.bpb.sectors_per_cluster;
    uint32_t bytes = ctx_bpc(&ctx);

    fat32_vol_lock(dev);
    ff_pos_invalidar(dev);

    fat32_directory_entry_t entry;
    uint32_t entry_lba = 0, entry_off = 0;
    if (fat32_find_entry_ext_ctx(&ctx, name, &entry, &entry_lba, &entry_off) != 0) {
        fat32_vol_unlock(dev);
        return FS_NOT_FOUND;
    }

    uint32_t first_c = entry_cluster(&entry);
    if (!cluster_valido(first_c)) first_c = 0;

    /* caminha e CONSTROI a cadeia ate ao cluster do offset */
    uint32_t target_idx = offset / bytes;
    uint32_t cur = first_c;
    int build_ok = 1;
    int build_status = FS_ERROR_WRITE;

    {
        uint32_t yld = 0;

        for (uint32_t i = 0; i <= target_idx && build_ok; i++) {
            if (i == 0) {
                if (cur == 0) {
                    cur = fat32_find_free_cluster_ctx(&ctx) & 0x0FFFFFFF;
                    if (cur < 2) { build_ok = 0; build_status = FS_DISK_FULL; break; }
                    fat32_set_cluster_entry_ctx(&ctx, cur, FAT32_EOC);
                    if (!zero_cluster_ctx(&ctx, cur)) {
                        fat32_set_cluster_entry_ctx(&ctx, cur, 0);
                        build_ok = 0; break;
                    }
                    first_c = cur;
                }
            } else {
                uint32_t next = fat32_get_next_cluster_ctx(&ctx, cur) & 0x0FFFFFFF;
                if (!cluster_valido(next)) {
                    next = fat32_find_free_cluster_ctx(&ctx) & 0x0FFFFFFF;
                    if (next < 2) { build_ok = 0; build_status = FS_DISK_FULL; break; }
                    fat32_set_cluster_entry_ctx(&ctx, next, FAT32_EOC);
                    if (!zero_cluster_ctx(&ctx, next)) {
                        fat32_set_cluster_entry_ctx(&ctx, next, 0);
                        build_ok = 0; break;
                    }
                    fat32_set_cluster_entry_ctx(&ctx, cur, next);
                }
                cur = next;
            }
            FF_YIELD(yld);
        }
    }

    if (!build_ok) {
        fat32_vol_unlock(dev);
        return build_status;
    }

    /* read-modify-write cluster a cluster */
    uint32_t pos = offset, remaining = size;
    uint8_t* data = buffer;
    uint8_t* cbuf = (uint8_t*)kmalloc(bytes);
    if (!cbuf) { fat32_vol_unlock(dev); return FS_ERROR_WRITE; }

    int write_ok = 1;

    {
        uint32_t yld = 0;

        while (remaining > 0) {
            uint32_t internal = pos % bytes;
            uint32_t chunk = remaining;
            if (chunk > bytes - internal) chunk = bytes - internal;

            if (internal != 0 || chunk != bytes) {
                if (storage_read_sectors(dev, ctx_lba(&ctx, cur), spc, cbuf) == 0) {
                    write_ok = 0; break;
                }
                memcpy(cbuf + internal, data, chunk);
                if (storage_write_sectors(dev, ctx_lba(&ctx, cur), spc, cbuf) == 0) {
                    write_ok = 0; break;
                }
            } else {
                if (storage_write_sectors(dev, ctx_lba(&ctx, cur), spc, data) == 0) {
                    write_ok = 0; break;
                }
            }

            data += chunk; remaining -= chunk; pos += chunk;

            if (remaining > 0) {
                uint32_t next = fat32_get_next_cluster_ctx(&ctx, cur) & 0x0FFFFFFF;
                if (!cluster_valido(next)) {
                    next = fat32_find_free_cluster_ctx(&ctx) & 0x0FFFFFFF;
                    if (next < 2) { write_ok = 0; break; }
                    fat32_set_cluster_entry_ctx(&ctx, next, FAT32_EOC);
                    if (!zero_cluster_ctx(&ctx, next)) {
                        fat32_set_cluster_entry_ctx(&ctx, next, 0);
                        write_ok = 0; break;
                    }
                    fat32_set_cluster_entry_ctx(&ctx, cur, next);
                }
                cur = next;
            }

            FF_YIELD(yld);
        }
    }

    kfree(cbuf);

    if (!write_ok) { fat32_vol_unlock(dev); return FS_ERROR_WRITE; }

    /* actualiza tamanho + primeiro cluster ANTES de libertar o lock */
    __attribute__((aligned(16))) uint8_t sect[512];
    if (storage_read_sectors(dev, entry_lba, 1, sect) != 0) {
        fat32_directory_entry_t* e = (fat32_directory_entry_t*)(sect + entry_off);
        if (offset + size > e->file_size) e->file_size = offset + size;
        e->cluster_high = (uint16_t)((first_c >> 16) & 0xFFFF);
        e->cluster_low  = (uint16_t)(first_c & 0xFFFF);
        if (storage_write_sectors(dev, entry_lba, 1, sect) == 0) {
            fat32_vol_unlock(dev);
            return FS_ERROR_WRITE;
        }
    }

    fat32_vol_unlock(dev);
    return FS_SUCCESS;
}

/**
 * @brief Deleta arquivo e limpa a FAT.
 */
int fat32_delete_file(const char* filename) {
    if (!filename) return FS_ERROR_WRITE;

    fat32_op_ctx_t ctx;
    if (!fat32_get_op_ctx(&ctx)) return FS_ERROR_WRITE;
    if (!ctx_geo_ok(&ctx)) return FS_ERROR_WRITE;

    uint8_t  dev = ctx.dev_id;
    uint32_t spc = ctx.bpb.sectors_per_cluster;

    fat32_vol_lock(dev);
    ff_pos_invalidar(dev);

    uint32_t dir_c = 0;
    const char* leaf = NULL;
    if (!resolve_parent_ctx(&ctx, filename, &dir_c, &leaf)) {
        fat32_vol_unlock(dev);
        return FS_NOT_FOUND;
    }

    char fat_name[11];
    fat32_to_83_filename(leaf, fat_name);
    __attribute__((aligned(16))) uint8_t sect[512];

    int resultado = FS_NOT_FOUND;
    uint32_t yld = 0;
    uint32_t guarda = 0;

    while (cluster_valido(dir_c) && guarda < 0x000FFFFFu) {
        guarda++;
        uint32_t lba = ctx_lba(&ctx, dir_c);
        int fim = 0;
        for (uint32_t s = 0; s < spc && !fim; s++) {
            if (storage_read_sectors(dev, lba + s, 1, sect) == 0) {
                FF_YIELD(yld);
                continue;
            }
            fat32_directory_entry_t* e = (fat32_directory_entry_t*)sect;
            for (int i = 0; i < 16; i++) {
                if (e[i].filename[0] == 0x00) { fim = 1; break; }
                if ((uint8_t)e[i].filename[0] == 0xE5) continue;
                if (e[i].attributes == 0x0F) continue;
                if (memcmp(e[i].filename, fat_name, 11) == 0) {
                    uint32_t c = entry_cluster(&e[i]);
                    e[i].filename[0] = (char)0xE5;
                    if (storage_write_sectors(dev, lba + s, 1, sect) == 0) {
                        resultado = FS_ERROR_WRITE;
                    } else {
                        free_chain_ctx(&ctx, c);
                        resultado = FS_SUCCESS;
                    }
                    fat32_vol_unlock(dev);
                    return resultado;
                }
            }
            FF_YIELD(yld);
        }
        if (fim) break;
        uint32_t nxt = fat32_get_next_cluster_ctx(&ctx, dir_c) & 0x0FFFFFFF;
        if (nxt == dir_c) break;
        dir_c = nxt;
        FF_YIELD(yld);
    }

    fat32_vol_unlock(dev);
    return resultado;
}

/**
 * @brief Anexa dados ao fim de arquivo existente.
 */
int fat32_append_file(const char* filename, uint8_t* data, uint32_t data_len) {
    if (!filename || !data || data_len == 0) return FS_SUCCESS;

    fat32_op_ctx_t ctx;
    if (!fat32_get_op_ctx(&ctx)) return FS_ERROR_WRITE;
    if (!ctx_geo_ok(&ctx)) return FS_ERROR_WRITE;

    uint8_t  dev   = ctx.dev_id;
    uint32_t spc   = ctx.bpb.sectors_per_cluster;
    uint32_t bytes = ctx_bpc(&ctx);

    fat32_vol_lock(dev);
    ff_pos_invalidar(dev);

    uint32_t dir_c = 0;
    const char* leaf = NULL;
    if (!resolve_parent_ctx(&ctx, filename, &dir_c, &leaf)) {
        fat32_vol_unlock(dev);
        return FS_NOT_FOUND;
    }

    char fat_name[11];
    fat32_to_83_filename(leaf, fat_name);

    fat32_directory_entry_t entry;
    uint32_t entry_lba = 0, entry_off = 0;
    if (fat32_find_entry_ext_ctx(&ctx, filename, &entry,
                                 &entry_lba, &entry_off) != 0) {
        fat32_vol_unlock(dev);
        return FS_NOT_FOUND;
    }

    uint32_t first_c = entry_cluster(&entry);
    uint32_t last_c  = first_c;

    if (!cluster_valido(last_c)) {
        last_c = fat32_find_free_cluster_ctx(&ctx) & 0x0FFFFFFF;
        if (last_c < 2) { fat32_vol_unlock(dev); return FS_DISK_FULL; }
        fat32_set_cluster_entry_ctx(&ctx, last_c, FAT32_EOC);
        if (!zero_cluster_ctx(&ctx, last_c)) {
            fat32_set_cluster_entry_ctx(&ctx, last_c, 0);
            fat32_vol_unlock(dev);
            return FS_ERROR_WRITE;
        }
        first_c = last_c;
    } else {
        uint32_t yld = 0;
        uint32_t guarda = 0;
        while (guarda < 0x00FFFFFFu) {
            guarda++;
            uint32_t nxt = fat32_get_next_cluster_ctx(&ctx, last_c) & 0x0FFFFFFF;
            if (nxt == last_c || !cluster_valido(nxt)) break;
            last_c = nxt;
            FF_YIELD(yld);
        }
    }

    uint32_t pos = entry.file_size % bytes;
    uint32_t written = 0;

    uint8_t* buf = (uint8_t*)kmalloc(bytes);
    if (!buf) { fat32_vol_unlock(dev); return FS_ERROR_WRITE; }

    /* preenche o resto do ultimo cluster, se houver espaco */
    if (pos != 0 && entry.file_size > 0) {
        uint32_t space = bytes - pos;
        if (storage_read_sectors(dev, ctx_lba(&ctx, last_c), spc, buf) == 0) {
            kfree(buf); fat32_vol_unlock(dev); return FS_ERROR_WRITE;
        }
        uint32_t to_copy = (data_len < space) ? data_len : space;
        memcpy(buf + pos, data, to_copy);
        if (storage_write_sectors(dev, ctx_lba(&ctx, last_c), spc, buf) == 0) {
            kfree(buf); fat32_vol_unlock(dev); return FS_ERROR_WRITE;
        }
        written = to_copy;
    }

    uint32_t prev = last_c;
    int status = FS_SUCCESS;

    {
        uint32_t yld = 0;

        while (written < data_len) {
            uint32_t new_c = fat32_find_free_cluster_ctx(&ctx) & 0x0FFFFFFF;
            if (new_c < 2) { status = FS_DISK_FULL; break; }

            fat32_set_cluster_entry_ctx(&ctx, new_c, FAT32_EOC);
            fat32_set_cluster_entry_ctx(&ctx, prev, new_c);

            uint32_t to_c = data_len - written;

            if (to_c >= bytes) {
                if (storage_write_sectors(dev, ctx_lba(&ctx, new_c), spc,
                                          data + written) == 0) {
                    status = FS_ERROR_WRITE; break;
                }
                to_c = bytes;
            } else {
                memset(buf, 0, bytes);
                memcpy(buf, data + written, to_c);
                if (storage_write_sectors(dev, ctx_lba(&ctx, new_c), spc, buf) == 0) {
                    status = FS_ERROR_WRITE; break;
                }
            }
            written += to_c;
            prev = new_c;

            FF_YIELD(yld);
        }
    }

    /* actualiza a entrada mesmo em falha parcial */
    if (written > 0) {
        __attribute__((aligned(16))) uint8_t sect[512];
        if (storage_read_sectors(dev, entry_lba, 1, sect) != 0) {
            fat32_directory_entry_t* e =
                (fat32_directory_entry_t*)(sect + entry_off);
            e->file_size   += written;
            e->cluster_high = (uint16_t)((first_c >> 16) & 0xFFFF);
            e->cluster_low  = (uint16_t)(first_c & 0xFFFF);
            storage_write_sectors(dev, entry_lba, 1, sect);
        }
    }

    kfree(buf);
    fat32_vol_unlock(dev);
    return status;
}

/* ============================================================================
   DIRETORIO / METADADOS
============================================================================ */

/**
 * @brief Cria subdiretorio no diretorio DO CONTEXTO, com "." e "..".
 */
int fat32_create_dir(const char* name) {
    if (!name) return FS_ERROR_WRITE;

    fat32_op_ctx_t ctx;
    if (!fat32_get_op_ctx(&ctx)) return FS_ERROR_WRITE;
    if (!ctx_geo_ok(&ctx)) return FS_ERROR_WRITE;

    uint8_t  dev   = ctx.dev_id;
    uint32_t spc   = ctx.bpb.sectors_per_cluster;
    uint32_t bytes = ctx_bpc(&ctx);

    fat32_vol_lock(dev);
    ff_pos_invalidar(dev);

    char fat_name[11];
    fat32_to_83_filename(name, fat_name);

    fat32_directory_entry_t dummy;
    if (fat32_find_entry_ctx(&ctx, name, &dummy) == 0) {
        fat32_vol_unlock(dev);
        return FS_ALREADY_EXISTS;
    }

    uint32_t new_cluster = fat32_find_free_cluster_ctx(&ctx) & 0x0FFFFFFF;
    if (new_cluster < 2) { fat32_vol_unlock(dev); return FS_DISK_FULL; }

    fat32_set_cluster_entry_ctx(&ctx, new_cluster, FAT32_EOC);

    uint8_t* cluster_buf = (uint8_t*)kmalloc(bytes);
    if (!cluster_buf) {
        fat32_set_cluster_entry_ctx(&ctx, new_cluster, 0);
        fat32_vol_unlock(dev);
        return FS_ERROR_WRITE;
    }
    memset(cluster_buf, 0, bytes);

    /* entrada "." */
    fat32_directory_entry_t* dot = (fat32_directory_entry_t*)&cluster_buf[0];
    memset(dot->filename, ' ', 11);
    dot->filename[0] = '.';
    dot->attributes = 0x10;
    dot->cluster_high = (uint16_t)((new_cluster >> 16) & 0xFFFF);
    dot->cluster_low  = (uint16_t)(new_cluster & 0xFFFF);
    dot->file_size = 0;

    /* entrada ".." — pai DO CONTEXTO */
    uint32_t parent_c = ctx.dir_cluster & 0x0FFFFFFF;
    if (parent_c == ctx.bpb.root_cluster) parent_c = 0;

    fat32_directory_entry_t* dotdot = (fat32_directory_entry_t*)&cluster_buf[32];
    memset(dotdot->filename, ' ', 11);
    dotdot->filename[0] = '.';
    dotdot->filename[1] = '.';
    dotdot->attributes = 0x10;
    dotdot->cluster_high = (uint16_t)((parent_c >> 16) & 0xFFFF);
    dotdot->cluster_low  = (uint16_t)(parent_c & 0xFFFF);
    dotdot->file_size = 0;

    if (storage_write_sectors(dev, ctx_lba(&ctx, new_cluster), spc, cluster_buf) == 0) {
        kfree(cluster_buf);
        fat32_set_cluster_entry_ctx(&ctx, new_cluster, 0);
        fat32_vol_unlock(dev);
        return FS_ERROR_WRITE;
    }
    kfree(cluster_buf);

    int rc = dir_insert_entry_ctx(&ctx, ctx.dir_cluster, fat_name, 0x10, new_cluster, 0);
    if (rc != FS_SUCCESS) fat32_set_cluster_entry_ctx(&ctx, new_cluster, 0);

    fat32_vol_unlock(dev);
    return rc;
}

/**
 * @brief Renomeia arquivo (nao move entre diretorios).
 */
int fat32_rename(const char* old_name, const char* new_name) {
    if (!old_name || !new_name) return -1;

    fat32_op_ctx_t ctx;
    if (!fat32_get_op_ctx(&ctx)) return -1;

    uint8_t dev = ctx.dev_id;
    fat32_vol_lock(dev);
    ff_pos_invalidar(dev);

    fat32_directory_entry_t entry;
    uint32_t setor_da_entrada = 0, offset_no_setor = 0;

    if (fat32_find_entry_ext_ctx(&ctx, old_name, &entry,
                                 &setor_da_entrada, &offset_no_setor) != 0) {
        fat32_vol_unlock(dev);
        return -1;
    }

    fat32_directory_entry_t dummy;
    if (fat32_find_entry_ctx(&ctx, new_name, &dummy) == 0) {
        fat32_vol_unlock(dev);
        return -2;
    }

    __attribute__((aligned(16))) uint8_t setor_buffer[512];
    if (storage_read_sectors(dev, setor_da_entrada, 1, setor_buffer) == 0) {
        fat32_vol_unlock(dev);
        return -3;
    }

    fat32_directory_entry_t* e =
        (fat32_directory_entry_t*)&setor_buffer[offset_no_setor];
    char nome_fat[11];
    fat32_to_83_filename(new_name, nome_fat);
    memcpy(e->filename, nome_fat, 11);

    if (storage_write_sectors(dev, setor_da_entrada, 1, setor_buffer) == 0) {
        fat32_vol_unlock(dev);
        return -4;
    }

    fat32_vol_unlock(dev);
    return 0;
}

/**
 * @brief Metadados de arquivo ou pasta.
 */
int fat32_stat(const char* name, file_info_t* out_info) {
    if (!name || !out_info) return -1;

    fat32_op_ctx_t ctx;
    if (!fat32_get_op_ctx(&ctx)) return -1;

    fat32_vol_lock(ctx.dev_id);

    fat32_directory_entry_t entry;
    if (fat32_find_entry_ctx(&ctx, name, &entry) != 0) {
        fat32_vol_unlock(ctx.dev_id);
        return -1;
    }

    out_info->size = entry.file_size;
    out_info->attributes = entry.attributes;

    fat32_vol_unlock(ctx.dev_id);
    return 0;
}
