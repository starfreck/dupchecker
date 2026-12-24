#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>

#ifdef _WIN32
  #define WIN32_LEAN_AND_MEAN
  #include <windows.h>
  #define fseek64 _fseeki64
  #define ftell64 _ftelli64
  #define PATH_SEP '\\'
#else
  #include <dirent.h>
  #include <sys/stat.h>
  #define fseek64 fseeko
  #define ftell64 ftello
  #define PATH_SEP '/'
#endif

static char *xstrdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = (char *)malloc(n);
    if (!p) { fprintf(stderr, "out of memory\n"); exit(2); }
    memcpy(p, s, n);
    return p;
}

static int is_dir_path(const char *path) {
#ifdef _WIN32
    DWORD attr = GetFileAttributesA(path);
    return (attr != INVALID_FILE_ATTRIBUTES) && (attr & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    if (stat(path, &st) != 0) return 0;
    return S_ISDIR(st.st_mode);
#endif
}

/* -------- CRC32 (IEEE 802.3, matches ZIP header CRC32) -------- */
static uint32_t crc_table[256];
static int crc_ready = 0;

static void init_crc32(void) {
    if (crc_ready) return;
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int j = 0; j < 8; j++) {
            c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        }
        crc_table[i] = c;
    }
    crc_ready = 1;
}

static int file_crc32_and_size(const char *path, uint32_t *out_crc, uint64_t *out_size) {
    init_crc32();
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    uint8_t buf[65536];
    uint32_t crc = 0xFFFFFFFFu;
    uint64_t total = 0;
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
        for (size_t i = 0; i < n; i++) {
            crc = crc_table[(crc ^ buf[i]) & 0xFFu] ^ (crc >> 8);
        }
        total += (uint64_t)n;
    }
    int err = ferror(fp);
    fclose(fp);
    if (err) return -1;
    *out_crc = crc ^ 0xFFFFFFFFu;
    *out_size = total;
    return 0;
}

/* -------- Little-endian readers -------- */
static uint16_t read_u16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t read_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t read_u64(const uint8_t *p) {
    return (uint64_t)read_u32(p) | ((uint64_t)read_u32(p + 4) << 32);
}

/* -------- Hash table keyed by (size, crc32) -------- */
typedef struct Entry {
    uint64_t size;
    uint32_t crc;
    char *name;
    struct Entry *next;
} Entry;

typedef struct {
    Entry **buckets;
    size_t cap;
    size_t count;
} Map;

static uint64_t mix_key(uint64_t size, uint32_t crc) {
    uint64_t h = size ^ ((uint64_t)crc * 0x9E3779B97F4A7C15ULL);
    h ^= h >> 30;
    h *= 0xBF58476D1CE4E5B9ULL;
    h ^= h >> 27;
    h *= 0x94D049BB133111EBULL;
    return h ^ (h >> 31);
}

static void map_init(Map *m, size_t cap) {
    m->cap = cap;
    m->count = 0;
    m->buckets = (Entry **)calloc(cap, sizeof(Entry *));
    if (!m->buckets) { fprintf(stderr, "out of memory\n"); exit(2); }
}

static void map_put(Map *m, uint64_t size, uint32_t crc, const char *name) {
    size_t idx = (size_t)(mix_key(size, crc) % m->cap);
    Entry *e = (Entry *)malloc(sizeof(Entry));
    if (!e) { fprintf(stderr, "out of memory\n"); exit(2); }
    e->size = size;
    e->crc = crc;
    e->name = xstrdup(name);
    e->next = m->buckets[idx];
    m->buckets[idx] = e;
    m->count++;
}

static Entry *map_find(const Map *m, uint64_t size, uint32_t crc) {
    size_t idx = (size_t)(mix_key(size, crc) % m->cap);
    for (Entry *e = m->buckets[idx]; e; e = e->next) {
        if (e->size == size && e->crc == crc) return e;
    }
    return NULL;
}

static void map_free(Map *m) {
    for (size_t i = 0; i < m->cap; i++) {
        Entry *e = m->buckets[i];
        while (e) {
            Entry *next = e->next;
            free(e->name);
            free(e);
            e = next;
        }
    }
    free(m->buckets);
}

/* -------- JSON string escaping -------- */
static void print_json_str(const char *s) {
    putchar('"');
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"') fputs("\\\"", stdout);
        else if (c == '\\') fputs("\\\\", stdout);
        else if (c == '\b') fputs("\\b", stdout);
        else if (c == '\f') fputs("\\f", stdout);
        else if (c == '\n') fputs("\\n", stdout);
        else if (c == '\r') fputs("\\r", stdout);
        else if (c == '\t') fputs("\\t", stdout);
        else if (c < 0x20) printf("\\u%04x", c);
        else putchar(c);
    }
    putchar('"');
}

/* -------- Emit context -------- */
typedef struct {
    const Map *ref_map;
    int json;
    int ref_is_zip;
    int src_is_zip;
    uint64_t src_files;
    uint64_t duplicates;
    uint64_t dup_bytes;
    int first_json;
} ScanCtx;

static void record_item(const char *path, uint64_t size, uint32_t crc, ScanCtx *ctx) {
    ctx->src_files++;
    Entry *hit = map_find(ctx->ref_map, size, crc);
    if (!hit) return;

    ctx->duplicates++;
    ctx->dup_bytes += size;

    if (ctx->json) {
        if (!ctx->first_json) putchar(',');
        ctx->first_json = 0;
        fputs("{\"a_path\":", stdout);
        print_json_str(hit->name);
        fputs(",\"b_path\":", stdout);
        print_json_str(path);
        printf(",\"size\":%llu,\"crc32\":\"%08x\"}", (unsigned long long)size, crc);
    } else {
        const char *pa = ctx->ref_is_zip ? "zip:" : "";
        const char *pb = ctx->src_is_zip ? "zip:" : "";
        printf("DUP [%08x] %llu B | %s%s  ==  %s%s\n",
               crc, (unsigned long long)size, pa, hit->name, pb, path);
    }
}

/* -------- ZIP / ZIP64 central directory reader -------- */
typedef void (*ZipEntryFn)(const char *name, uint64_t size, uint32_t crc, void *user);

static int visit_zip_entries(const char *zip_path, ZipEntryFn fn, void *user) {
    FILE *fp = fopen(zip_path, "rb");
    if (!fp) {
        fprintf(stderr, "cannot open zip: %s (%s)\n", zip_path, strerror(errno));
        return -1;
    }

    if (fseek64(fp, 0, SEEK_END) != 0) { fclose(fp); return -1; }
    int64_t file_size = ftell64(fp);
    if (file_size < 22) { fprintf(stderr, "zip too small: %s\n", zip_path); fclose(fp); return -1; }

    int64_t search_len = file_size < 65557 ? file_size : 65557;
    uint8_t *tail = (uint8_t *)malloc((size_t)search_len);
    if (!tail) { fclose(fp); return -1; }
    fseek64(fp, file_size - search_len, SEEK_SET);
    if (fread(tail, 1, (size_t)search_len, fp) != (size_t)search_len) {
        free(tail); fclose(fp); return -1;
    }

    int64_t eocd_off = -1;
    for (int64_t i = search_len - 22; i >= 0; i--) {
        if (tail[i] == 0x50 && tail[i + 1] == 0x4b && tail[i + 2] == 0x05 && tail[i + 3] == 0x06) {
            eocd_off = file_size - search_len + i;
            break;
        }
    }
    if (eocd_off < 0) {
        fprintf(stderr, "EOCD signature not found in zip: %s\n", zip_path);
        free(tail); fclose(fp); return -1;
    }

    const uint8_t *eocd = tail + (eocd_off - (file_size - search_len));
    uint64_t cd_size = read_u32(eocd + 12);
    uint64_t cd_off = read_u32(eocd + 16);
    uint64_t total_entries = read_u16(eocd + 10);
    free(tail);

    if ((cd_size == 0xFFFFFFFFu || cd_off == 0xFFFFFFFFu || total_entries == 0xFFFFu) && eocd_off >= 20) {
        uint8_t loc[20];
        fseek64(fp, eocd_off - 20, SEEK_SET);
        if (fread(loc, 1, 20, fp) == 20 && read_u32(loc) == 0x07064b50u) {
            uint64_t z64_off = read_u64(loc + 8);
            uint8_t z64[56];
            fseek64(fp, (int64_t)z64_off, SEEK_SET);
            if (fread(z64, 1, 56, fp) == 56 && read_u32(z64) == 0x06064b50u) {
                total_entries = read_u64(z64 + 32);
                cd_size = read_u64(z64 + 40);
                cd_off = read_u64(z64 + 48);
            }
        }
    }

    if (fseek64(fp, (int64_t)cd_off, SEEK_SET) != 0) {
        fprintf(stderr, "cannot seek to central directory: %s\n", zip_path);
        fclose(fp); return -1;
    }

    uint64_t bytes_read = 0;
    uint8_t hdr[46];
    for (uint64_t i = 0; i < total_entries && bytes_read < cd_size; i++) {
        if (fread(hdr, 1, 46, fp) != 46) break;
        if (read_u32(hdr) != 0x02014b50u) break;

        uint32_t crc = read_u32(hdr + 16);
        uint64_t comp_size = read_u32(hdr + 20);
        uint64_t uncomp_size = read_u32(hdr + 24);
        uint16_t name_len = read_u16(hdr + 28);
        uint16_t extra_len = read_u16(hdr + 30);
        uint16_t comment_len = read_u16(hdr + 32);

        char *name = (char *)malloc(name_len + 1);
        if (!name) break;
        if (name_len > 0 && fread(name, 1, name_len, fp) != name_len) { free(name); break; }
        name[name_len] = '\0';

        if (extra_len > 0) {
            uint8_t *extra = (uint8_t *)malloc(extra_len);
            if (extra && fread(extra, 1, extra_len, fp) == extra_len) {
                size_t p = 0;
                while (p + 4 <= extra_len) {
                    uint16_t id = read_u16(extra + p);
                    uint16_t sz = read_u16(extra + p + 2);
                    p += 4;
                    if (id == 0x0001 && p + sz <= extra_len) {
                        size_t q = p;
                        if (uncomp_size == 0xFFFFFFFFu && q + 8 <= p + sz) {
                            uncomp_size = read_u64(extra + q);
                            q += 8;
                        }
                        if (comp_size == 0xFFFFFFFFu && q + 8 <= p + sz) {
                            comp_size = read_u64(extra + q);
                        }
                    }
                    p += sz;
                }
            }
            free(extra);
        }

        if (comment_len > 0) fseek64(fp, comment_len, SEEK_CUR);
        bytes_read += 46 + name_len + extra_len + comment_len;

        if (name_len == 0 || name[name_len - 1] == '/') {
            free(name);
            continue;
        }
        fn(name, uncomp_size, crc, user);
        free(name);
    }

    fclose(fp);
    return 0;
}

static void zip_to_map(const char *name, uint64_t size, uint32_t crc, void *user) {
    map_put((Map *)user, size, crc, name);
}

static void zip_to_scan(const char *name, uint64_t size, uint32_t crc, void *user) {
    record_item(name, size, crc, (ScanCtx *)user);
}

/* -------- Recursive folder scanner -------- */
typedef void (*FileFn)(const char *path, void *user);

static void walk_dir(const char *dir, FileFn fn, void *user) {
#ifdef _WIN32
    size_t len = strlen(dir);
    char *pat = (char *)malloc(len + 4);
    if (!pat) return;
    sprintf(pat, "%s\\*", dir);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    free(pat);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        size_t plen = len + strlen(fd.cFileName) + 2;
        char *child = (char *)malloc(plen);
        if (!child) continue;
        sprintf(child, "%s%c%s", dir, PATH_SEP, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) walk_dir(child, fn, user);
        else fn(child, user);
        free(child);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
#else
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        size_t plen = strlen(dir) + strlen(ent->d_name) + 2;
        char *child = (char *)malloc(plen);
        if (!child) continue;
        sprintf(child, "%s%c%s", dir, PATH_SEP, ent->d_name);
        struct stat st;
        if (stat(child, &st) == 0) {
            if (S_ISDIR(st.st_mode)) walk_dir(child, fn, user);
            else if (S_ISREG(st.st_mode)) fn(child, user);
        }
        free(child);
    }
    closedir(d);
#endif
}

static void file_to_map(const char *path, void *user) {
    uint32_t crc = 0;
    uint64_t size = 0;
    if (file_crc32_and_size(path, &crc, &size) != 0) {
        fprintf(stderr, "skip unreadable: %s\n", path);
        return;
    }
    map_put((Map *)user, size, crc, path);
}

static void file_to_scan(const char *path, void *user) {
    uint32_t crc = 0;
    uint64_t size = 0;
    if (file_crc32_and_size(path, &crc, &size) != 0) {
        fprintf(stderr, "skip unreadable: %s\n", path);
        return;
    }
    record_item(path, size, crc, (ScanCtx *)user);
}

int main(int argc, char **argv) {
    const char *path_a = NULL;
    const char *path_b = NULL;
    int json = 0;

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--a") == 0 || strcmp(argv[i], "--zip") == 0) && i + 1 < argc) path_a = argv[++i];
        else if ((strcmp(argv[i], "--b") == 0 || strcmp(argv[i], "--dir") == 0) && i + 1 < argc) path_b = argv[++i];
        else if (strcmp(argv[i], "--json") == 0) json = 1;
    }

    if (!path_a || !path_b) {
        fprintf(stderr, "Usage: %s --a <zip-or-folder> --b <zip-or-folder> [--json]\n", argv[0]);
        return 1;
    }

    int a_is_zip = !is_dir_path(path_a);
    int b_is_zip = !is_dir_path(path_b);

    Map map_a;
    map_init(&map_a, 131072);
    if (a_is_zip) {
        if (visit_zip_entries(path_a, zip_to_map, &map_a) != 0) {
            map_free(&map_a);
            return 1;
        }
    } else {
        walk_dir(path_a, file_to_map, &map_a);
    }

    ScanCtx ctx = { &map_a, json, a_is_zip, b_is_zip, 0, 0, 0, 1 };
    if (json) fputs("{\"duplicates\":[", stdout);

    if (b_is_zip) {
        if (visit_zip_entries(path_b, zip_to_scan, &ctx) != 0) {
            map_free(&map_a);
            return 1;
        }
    } else {
        walk_dir(path_b, file_to_scan, &ctx);
    }

    if (json) {
        printf("],\"a_type\":\"%s\",\"b_type\":\"%s\",\"a_files\":%zu,\"b_files\":%llu,\"duplicate_count\":%llu,\"duplicate_bytes\":%llu}\n",
               a_is_zip ? "zip" : "folder",
               b_is_zip ? "zip" : "folder",
               map_a.count,
               (unsigned long long)ctx.src_files,
               (unsigned long long)ctx.duplicates,
               (unsigned long long)ctx.dup_bytes);
    } else {
        printf("\nSummary: A(%s)=%zu files, B(%s)=%llu files, duplicates=%llu (%llu bytes)\n",
               a_is_zip ? "zip" : "folder",
               map_a.count,
               b_is_zip ? "zip" : "folder",
               (unsigned long long)ctx.src_files,
               (unsigned long long)ctx.duplicates,
               (unsigned long long)ctx.dup_bytes);
    }

    map_free(&map_a);
    return 0;
}
