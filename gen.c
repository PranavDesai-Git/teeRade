#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <direct.h>
#include <windows.h>
#define popen_fn _popen
#define pclose_fn _pclose
#define mkdir_fn(p) _mkdir(p)
#define EXE_EXT ".exe"
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#define popen_fn popen
#define pclose_fn pclose
#define mkdir_fn(p) mkdir((p), 0755)
#define EXE_EXT ""
#endif

#define TARGET_NAME "teeRade" EXE_EXT
#define BUILD_DIR "build"
#define OBJ_DIR "build/obj"
#define GCM_DIR "build/gcm"
#define DEPS_DIR "build/deps"
#define DYNDEP_FILE "build/modules.dd"
#define MODMAP_FILE "build/modmap"
#define NINJA_FILE "build.ninja"
#define COMPDB_FILE "compile_commands.json"
#define CLANGD_FILE ".clangd"

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} StrBuf;

typedef struct {
    char **items;
    size_t count;
    size_t cap;
} StrList;

typedef enum {
    LANG_CPP,
    LANG_C
} FileLang;

typedef struct {
    char *src_path;
    char *obj_path;
    FileLang lang;
    bool is_std_unit;
} SourceFile;

typedef struct {
    SourceFile *items;
    size_t count;
    size_t cap;
} SourceList;

typedef struct {
    char *obj_path;
    char *provides;
    char *base_module;
    StrList requires;
} ModuleScan;

static void die(const char *msg) {
    fprintf(stderr, "gen: %s\n", msg);
    exit(1);
}

static void *xmalloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) die("out of memory");
    return p;
}

static void *xrealloc(void *ptr, size_t n) {
    void *p = realloc(ptr, n ? n : 1);
    if (!p) die("out of memory");
    return p;
}

static char *xstrdup(const char *s) {
    size_t len = strlen(s);
    char *out = xmalloc(len + 1);
    memcpy(out, s, len + 1);
    return out;
}

static void sb_append_n(StrBuf *sb, const char *s, size_t n) {
    if (sb->len + n + 1 > sb->cap) {
        size_t new_cap = sb->cap ? sb->cap * 2 : 4096;
        while (new_cap < sb->len + n + 1) new_cap *= 2;
        sb->data = xrealloc(sb->data, new_cap);
        sb->cap = new_cap;
    }
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
}

static void sb_append(StrBuf *sb, const char *s) {
    sb_append_n(sb, s, strlen(s));
}

static void sb_append_char(StrBuf *sb, char c) {
    sb_append_n(sb, &c, 1);
}

#ifdef __GNUC__
__attribute__((format(printf, 2, 3)))
#endif
static void sb_printf(StrBuf *sb, const char *fmt, ...) {
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int need = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (need < 0) {
        va_end(ap2);
        return;
    }
    if (sb->len + (size_t)need + 1 > sb->cap) {
        size_t new_cap = sb->cap ? sb->cap * 2 : 4096;
        while (new_cap < sb->len + (size_t)need + 1) new_cap *= 2;
        sb->data = xrealloc(sb->data, new_cap);
        sb->cap = new_cap;
    }
    vsnprintf(sb->data + sb->len, sb->cap - sb->len, fmt, ap2);
    sb->len += (size_t)need;
    va_end(ap2);
}

static void strlist_push(StrList *list, const char *s) {
    if (list->count == list->cap) {
        list->cap = list->cap ? list->cap * 2 : 16;
        list->items = xrealloc(list->items, list->cap * sizeof(char *));
    }
    list->items[list->count++] = xstrdup(s);
}

static void strlist_push_unique(StrList *list, const char *s) {
    for (size_t i = 0; i < list->count; i++) {
        if (strcmp(list->items[i], s) == 0) return;
    }
    strlist_push(list, s);
}

static void strlist_free(StrList *list) {
    for (size_t i = 0; i < list->count; i++) free(list->items[i]);
    free(list->items);
    list->items = NULL;
    list->count = 0;
    list->cap = 0;
}

static void sourcelist_push(SourceList *list, const char *src, const char *obj, FileLang lang, bool is_std_unit) {
    if (list->count == list->cap) {
        list->cap = list->cap ? list->cap * 2 : 16;
        list->items = xrealloc(list->items, list->cap * sizeof(SourceFile));
    }
    list->items[list->count++] = (SourceFile){
        .src_path = xstrdup(src),
        .obj_path = xstrdup(obj),
        .lang = lang,
        .is_std_unit = is_std_unit,
    };
}

static void normalize_slashes(char *p) {
    for (; *p; p++) {
        if (*p == '\\') *p = '/';
    }
}

static bool has_ext(const char *path, const char *ext) {
    size_t plen = strlen(path);
    size_t elen = strlen(ext);
    if (plen < elen) return false;
    return strcmp(path + plen - elen, ext) == 0;
}

static bool is_cpp_source(const char *path) {
    return has_ext(path, ".cpp") || has_ext(path, ".cppm") ||
           has_ext(path, ".cc") || has_ext(path, ".cxx");
}

static bool is_c_source(const char *path) {
    return has_ext(path, ".c");
}

static bool is_header(const char *path) {
    return has_ext(path, ".h") || has_ext(path, ".hpp") ||
           has_ext(path, ".hh") || has_ext(path, ".hxx");
}

static void mkdir_p(const char *path) {
    char *tmp = xstrdup(path);
    normalize_slashes(tmp);
    size_t len = strlen(tmp);
    if (len == 0) {
        free(tmp);
        return;
    }
    if (tmp[len - 1] == '/') tmp[len - 1] = '\0';
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir_fn(tmp) != 0 && errno != EEXIST) {
                /* ignore if parent drive/root */
            }
            *p = '/';
        }
    }
    if (mkdir_fn(tmp) != 0 && errno != EEXIST) {
        /* ignore if already exists */
    }
    free(tmp);
}

static void make_obj_path(const char *src, char *out, size_t out_sz) {
    char *clean = xstrdup(src);
    normalize_slashes(clean);
    const char *p = clean;
    if (strncmp(p, "./", 2) == 0) p += 2;
    snprintf(out, out_sz, "%s/%s.o", OBJ_DIR, p);
    free(clean);
}

static bool path_exists(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

static char *read_entire_file(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long sz = ftell(f);
    if (sz < 0) {
        fclose(f);
        return NULL;
    }
    rewind(f);
    char *buf = xmalloc((size_t)sz + 1);
    size_t rd = fread(buf, 1, (size_t)sz, f);
    buf[rd] = '\0';
    fclose(f);
    if (out_len) *out_len = rd;
    return buf;
}

static bool write_if_changed(const char *path, const char *buf, size_t len) {
    size_t old_len = 0;
    char *old_buf = read_entire_file(path, &old_len);
    if (old_buf && old_len == len && memcmp(old_buf, buf, len) == 0) {
        free(old_buf);
        return true;
    }
    free(old_buf);
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    fwrite(buf, 1, len, f);
    fclose(f);
    return true;
}

static bool copy_if_changed(const char *src_path, const char *dst_path) {
    size_t slen = 0;
    char *sbuf = read_entire_file(src_path, &slen);
    if (!sbuf) return false;

    size_t dlen = 0;
    char *dbuf = read_entire_file(dst_path, &dlen);
    if (dbuf && dlen == slen && memcmp(sbuf, dbuf, slen) == 0) {
        free(sbuf);
        free(dbuf);
        return true;
    }
    free(dbuf);

    FILE *out = fopen(dst_path, "wb");
    if (!out) {
        free(sbuf);
        return false;
    }
    fwrite(sbuf, 1, slen, out);
    fclose(out);
    free(sbuf);
    return true;
}

/* Portable recursive directory walk for sources and vendor header dirs */
static void walk_dir_tree(const char *dir, SourceList *sources, StrList *inc_dirs, bool collect_inc) {
#ifdef _WIN32
    char pattern[1024];
    snprintf(pattern, sizeof(pattern), "%s/*", dir);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    bool dir_has_headers = false;
    StrList subdirs = {0};
    do {
        const char *name = fd.cFileName;
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0 || name[0] == '.') continue;
        char full[1024];
        snprintf(full, sizeof(full), "%s/%s", dir, name);
        normalize_slashes(full);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            strlist_push(&subdirs, full);
        } else {
            if (is_cpp_source(full)) {
                char obj[1024];
                make_obj_path(full, obj, sizeof(obj));
                sourcelist_push(sources, full, obj, LANG_CPP, false);
            } else if (is_c_source(full)) {
                char obj[1024];
                make_obj_path(full, obj, sizeof(obj));
                sourcelist_push(sources, full, obj, LANG_C, false);
            } else if (collect_inc && is_header(full)) {
                dir_has_headers = true;
            }
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
#else
    DIR *d = opendir(dir);
    if (!d) return;
    bool dir_has_headers = false;
    StrList subdirs = {0};
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        const char *name = ent->d_name;
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0 || name[0] == '.') continue;
        char full[1024];
        snprintf(full, sizeof(full), "%s/%s", dir, name);
        struct stat st;
        if (stat(full, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            strlist_push(&subdirs, full);
        } else if (S_ISREG(st.st_mode)) {
            if (is_cpp_source(full)) {
                char obj[1024];
                make_obj_path(full, obj, sizeof(obj));
                sourcelist_push(sources, full, obj, LANG_CPP, false);
            } else if (is_c_source(full)) {
                char obj[1024];
                make_obj_path(full, obj, sizeof(obj));
                sourcelist_push(sources, full, obj, LANG_C, false);
            } else if (collect_inc && is_header(full)) {
                dir_has_headers = true;
            }
        }
    }
    closedir(d);
#endif

    if (collect_inc) {
        const char *base = strrchr(dir, '/');
        base = base ? base + 1 : dir;
        if (dir_has_headers || strcmp(base, "include") == 0) {
            strlist_push_unique(inc_dirs, dir);
        }
    }
    for (size_t i = 0; i < subdirs.count; i++) {
        walk_dir_tree(subdirs.items[i], sources, inc_dirs, collect_inc);
    }
    strlist_free(&subdirs);
}

static int cmp_sources(const void *a, const void *b) {
    const SourceFile *sa = (const SourceFile *)a;
    const SourceFile *sb = (const SourceFile *)b;
    return strcmp(sa->src_path, sb->src_path);
}

/* Discover GCC std.cc / std.compat.cc via cached libstdc++.modules.json lookup */
static void discover_std_modules(SourceList *sources, bool need_std, bool need_std_compat) {
    if (!need_std && !need_std_compat) return;
    if (need_std_compat) need_std = true;

    const char *cache_path = BUILD_DIR "/.std_modules_json";
    char json_path[1024] = {0};
    char *cached = read_entire_file(cache_path, NULL);
    if (cached) {
        snprintf(json_path, sizeof(json_path), "%s", cached);
        free(cached);
        size_t clen = strlen(json_path);
        while (clen > 0 && (json_path[clen - 1] == '\n' || json_path[clen - 1] == '\r')) {
            json_path[--clen] = '\0';
        }
        if (!path_exists(json_path)) json_path[0] = '\0';
    }

    if (json_path[0] == '\0') {
        FILE *fp = popen_fn("g++ -std=c++26 -print-file-name=libstdc++.modules.json", "r");
        if (!fp) return;
        if (!fgets(json_path, sizeof(json_path), fp)) {
            pclose_fn(fp);
            return;
        }
        pclose_fn(fp);

        size_t len = strlen(json_path);
        while (len > 0 && (json_path[len - 1] == '\n' || json_path[len - 1] == '\r')) {
            json_path[--len] = '\0';
        }
        normalize_slashes(json_path);
        if (strcmp(json_path, "libstdc++.modules.json") == 0 || !path_exists(json_path)) {
            return;
        }
        write_if_changed(cache_path, json_path, strlen(json_path));
    }

    char json_dir[1024];
    snprintf(json_dir, sizeof(json_dir), "%s", json_path);
    char *slash = strrchr(json_dir, '/');
    if (slash) *slash = '\0';
    else strcpy(json_dir, ".");

    char *content = read_entire_file(json_path, NULL);
    if (!content) return;

    const char *p = content;
    while ((p = strstr(p, "\"source-path\"")) != NULL) {
        p += strlen("\"source-path\"");
        const char *colon = strchr(p, ':');
        if (!colon) break;
        const char *q1 = strchr(colon, '"');
        if (!q1) break;
        const char *q2 = strchr(q1 + 1, '"');
        if (!q2) break;

        char rel[512];
        size_t rlen = (size_t)(q2 - (q1 + 1));
        if (rlen >= sizeof(rel)) rlen = sizeof(rel) - 1;
        memcpy(rel, q1 + 1, rlen);
        rel[rlen] = '\0';
        normalize_slashes(rel);

        char full_src[1536];
        snprintf(full_src, sizeof(full_src), "%s/%s", json_dir, rel);

        const char *base = strrchr(rel, '/');
        base = base ? base + 1 : rel;

        bool want = (strcmp(base, "std.cc") == 0 && need_std) ||
                    (strcmp(base, "std.compat.cc") == 0 && need_std_compat);
        if (want) {
            char local_dst[1024];
            snprintf(local_dst, sizeof(local_dst), "%s/%s", BUILD_DIR, base);

            if (copy_if_changed(full_src, local_dst)) {
                char obj[1080];
                make_obj_path(local_dst, obj, sizeof(obj));
                sourcelist_push(sources, local_dst, obj, LANG_CPP, true);
            }
        }
        p = q2 + 1;
    }
    free(content);
}

/* ============================================================================
 * C++20/26 Module Lexer (comments, strings, raw strings, directives, purview)
 * ============================================================================ */

typedef enum {
    TOK_EOF = 0,
    TOK_IDENT,
    TOK_SEMI,
    TOK_COLON,
    TOK_DOT,
    TOK_LBRACE,
    TOK_RBRACE,
    TOK_OTHER
} TokKind;

typedef struct {
    const char *src;
    size_t pos;
    size_t len;
} Lexer;

static bool is_ident_start(unsigned char c) {
    return isalpha(c) || c == '_';
}

static bool is_ident_cont(unsigned char c) {
    return isalnum(c) || c == '_';
}

static void skip_line_comment(Lexer *lx) {
    lx->pos += 2;
    while (lx->pos < lx->len) {
        if (lx->src[lx->pos] == '\\' && lx->pos + 1 < lx->len) {
            if (lx->src[lx->pos + 1] == '\r' && lx->pos + 2 < lx->len && lx->src[lx->pos + 2] == '\n') {
                lx->pos += 3;
                continue;
            }
            if (lx->src[lx->pos + 1] == '\n') {
                lx->pos += 2;
                continue;
            }
        }
        if (lx->src[lx->pos] == '\n') {
            lx->pos++;
            break;
        }
        lx->pos++;
    }
}

static void skip_block_comment(Lexer *lx) {
    lx->pos += 2;
    while (lx->pos + 1 < lx->len) {
        if (lx->src[lx->pos] == '*' && lx->src[lx->pos + 1] == '/') {
            lx->pos += 2;
            return;
        }
        lx->pos++;
    }
    lx->pos = lx->len;
}

static void skip_quoted(Lexer *lx, char quote) {
    lx->pos++;
    while (lx->pos < lx->len) {
        char c = lx->src[lx->pos++];
        if (c == '\\' && lx->pos < lx->len) {
            lx->pos++;
        } else if (c == quote) {
            return;
        }
    }
}

static bool try_skip_raw_string(Lexer *lx) {
    size_t p = lx->pos;
    if (p + 1 >= lx->len || lx->src[p] != 'R' || lx->src[p + 1] != '"') return false;
    p += 2;
    size_t delim_start = p;
    while (p < lx->len && lx->src[p] != '(' && lx->src[p] != '\n' && lx->src[p] != ' ') {
        p++;
    }
    if (p >= lx->len || lx->src[p] != '(') return false;
    size_t delim_len = p - delim_start;
    p++; /* past '(' */
    while (p < lx->len) {
        if (lx->src[p] == ')' && p + 1 + delim_len < lx->len &&
            memcmp(lx->src + p + 1, lx->src + delim_start, delim_len) == 0 &&
            lx->src[p + 1 + delim_len] == '"') {
            lx->pos = p + 2 + delim_len;
            return true;
        }
        p++;
    }
    lx->pos = lx->len;
    return true;
}

static void skip_pp_directive(Lexer *lx) {
    lx->pos++; /* skip '#' */
    while (lx->pos < lx->len) {
        if (lx->src[lx->pos] == '/' && lx->pos + 1 < lx->len) {
            if (lx->src[lx->pos + 1] == '/') {
                skip_line_comment(lx);
                return;
            }
            if (lx->src[lx->pos + 1] == '*') {
                skip_block_comment(lx);
                continue;
            }
        }
        if (lx->src[lx->pos] == '\\' && lx->pos + 1 < lx->len) {
            if (lx->src[lx->pos + 1] == '\r' && lx->pos + 2 < lx->len && lx->src[lx->pos + 2] == '\n') {
                lx->pos += 3;
                continue;
            }
            if (lx->src[lx->pos + 1] == '\n') {
                lx->pos += 2;
                continue;
            }
        }
        if (lx->src[lx->pos] == '\n') {
            lx->pos++;
            return;
        }
        lx->pos++;
    }
}

static TokKind next_token(Lexer *lx, char *text, size_t text_sz) {
    text[0] = '\0';
    while (lx->pos < lx->len) {
        unsigned char c = (unsigned char)lx->src[lx->pos];
        if (isspace(c)) {
            lx->pos++;
            continue;
        }
        if (c == '/' && lx->pos + 1 < lx->len) {
            if (lx->src[lx->pos + 1] == '/') {
                skip_line_comment(lx);
                continue;
            }
            if (lx->src[lx->pos + 1] == '*') {
                skip_block_comment(lx);
                continue;
            }
        }
        if (c == '#') {
            skip_pp_directive(lx);
            continue;
        }
        if (c == 'R' && try_skip_raw_string(lx)) {
            snprintf(text, text_sz, "\"\"");
            return TOK_OTHER;
        }
        if (c == '"' || c == '\'') {
            skip_quoted(lx, (char)c);
            snprintf(text, text_sz, "\"\"");
            return TOK_OTHER;
        }
        /* Handle u8"...", L"...", u"...", U"..." and u8R"..." prefixes */
        if ((c == 'u' || c == 'U' || c == 'L') && lx->pos + 1 < lx->len) {
            if (lx->src[lx->pos + 1] == '"' || lx->src[lx->pos + 1] == '\'') {
                lx->pos++;
                skip_quoted(lx, lx->src[lx->pos]);
                return TOK_OTHER;
            }
            if (lx->src[lx->pos + 1] == 'R' && lx->pos + 2 < lx->len && lx->src[lx->pos + 2] == '"') {
                lx->pos++;
                try_skip_raw_string(lx);
                return TOK_OTHER;
            }
            if (c == 'u' && lx->src[lx->pos + 1] == '8' && lx->pos + 2 < lx->len) {
                if (lx->src[lx->pos + 2] == '"') {
                    lx->pos += 2;
                    skip_quoted(lx, '"');
                    return TOK_OTHER;
                }
                if (lx->src[lx->pos + 2] == 'R' && lx->pos + 3 < lx->len && lx->src[lx->pos + 3] == '"') {
                    lx->pos += 2;
                    try_skip_raw_string(lx);
                    return TOK_OTHER;
                }
            }
        }

        if (is_ident_start(c)) {
            size_t start = lx->pos++;
            while (lx->pos < lx->len && is_ident_cont((unsigned char)lx->src[lx->pos])) {
                lx->pos++;
            }
            size_t n = lx->pos - start;
            if (n >= text_sz) n = text_sz - 1;
            memcpy(text, lx->src + start, n);
            text[n] = '\0';
            return TOK_IDENT;
        }

        lx->pos++;
        text[0] = (char)c;
        text[1] = '\0';
        switch (c) {
            case ';': return TOK_SEMI;
            case ':': return TOK_COLON;
            case '.': return TOK_DOT;
            case '{': return TOK_LBRACE;
            case '}': return TOK_RBRACE;
            default:  return TOK_OTHER;
        }
    }
    return TOK_EOF;
}

/* Read dotted module name (e.g. foo.bar) starting with already-read first ident */
static void read_dotted_name(Lexer *lx, char *out, size_t out_sz, const char *first, TokKind *peek_tok, char *peek_txt, size_t peek_sz) {
    snprintf(out, out_sz, "%s", first);
    for (;;) {
        *peek_tok = next_token(lx, peek_txt, peek_sz);
        if (*peek_tok != TOK_DOT) break;
        *peek_tok = next_token(lx, peek_txt, peek_sz);
        if (*peek_tok != TOK_IDENT) break;
        size_t cur = strlen(out);
        snprintf(out + cur, out_sz - cur, ".%s", peek_txt);
    }
}

static void skip_to_semi(Lexer *lx, int *brace_depth, TokKind cur_tok) {
    char buf[256];
    TokKind t = cur_tok;
    while (t != TOK_EOF && t != TOK_SEMI) {
        if (t == TOK_LBRACE) (*brace_depth)++;
        else if (t == TOK_RBRACE && *brace_depth > 0) (*brace_depth)--;
        t = next_token(lx, buf, sizeof(buf));
    }
}

static void scan_cpp_file(const char *src_path, const char *obj_path, ModuleScan *out) {
    memset(out, 0, sizeof(*out));
    out->obj_path = xstrdup(obj_path);

    size_t len = 0;
    char *content = read_entire_file(src_path, &len);
    if (!content) return;

    Lexer lx = {.src = content, .pos = 0, .len = len};
    char tok[256];
    TokKind kind;
    int brace_depth = 0;
    bool at_stmt_start = true;

    while ((kind = next_token(&lx, tok, sizeof(tok))) != TOK_EOF) {
        if (kind == TOK_LBRACE) {
            brace_depth++;
            at_stmt_start = false;
            continue;
        }
        if (kind == TOK_RBRACE) {
            if (brace_depth > 0) brace_depth--;
            at_stmt_start = (brace_depth == 0);
            continue;
        }
        if (kind == TOK_SEMI) {
            at_stmt_start = (brace_depth == 0);
            continue;
        }
        if (brace_depth != 0 || !at_stmt_start || kind != TOK_IDENT) {
            at_stmt_start = false;
            continue;
        }

        bool saw_export = false;
        if (strcmp(tok, "export") == 0) {
            saw_export = true;
            kind = next_token(&lx, tok, sizeof(tok));
            if (kind == TOK_LBRACE) {
                brace_depth++;
                at_stmt_start = false;
                continue;
            }
            if (kind != TOK_IDENT) {
                at_stmt_start = false;
                continue;
            }
        }

        if (strcmp(tok, "module") == 0) {
            TokKind k2 = next_token(&lx, tok, sizeof(tok));
            if (!saw_export && k2 == TOK_SEMI) {
                /* Global module fragment: module; */
                at_stmt_start = true;
                continue;
            }
            if (!saw_export && k2 == TOK_COLON) {
                TokKind k3 = next_token(&lx, tok, sizeof(tok));
                if (k3 == TOK_IDENT && strcmp(tok, "private") == 0) {
                    /* Private module fragment ends imports/declarations */
                    break;
                }
                skip_to_semi(&lx, &brace_depth, k3);
                at_stmt_start = (brace_depth == 0);
                continue;
            }
            if (k2 == TOK_IDENT) {
                char mod_base[256];
                TokKind peek_tok;
                char peek_txt[256];
                read_dotted_name(&lx, mod_base, sizeof(mod_base), tok, &peek_tok, peek_txt, sizeof(peek_txt));

                if (peek_tok == TOK_COLON) {
                    TokKind part_tok = next_token(&lx, tok, sizeof(tok));
                    if (part_tok == TOK_IDENT) {
                        char part_name[256];
                        read_dotted_name(&lx, part_name, sizeof(part_name), tok, &peek_tok, peek_txt, sizeof(peek_txt));
                        char full_name[520];
                        snprintf(full_name, sizeof(full_name), "%s:%s", mod_base, part_name);
                        free(out->base_module);
                        out->base_module = xstrdup(mod_base);
                        free(out->provides);
                        out->provides = xstrdup(full_name);
                    }
                    skip_to_semi(&lx, &brace_depth, peek_tok);
                } else {
                    free(out->base_module);
                    out->base_module = xstrdup(mod_base);
                    if (saw_export) {
                        free(out->provides);
                        out->provides = xstrdup(mod_base);
                    } else {
                        /* Module implementation unit implicitly imports its interface */
                        strlist_push_unique(&out->requires, mod_base);
                    }
                    skip_to_semi(&lx, &brace_depth, peek_tok);
                }
                at_stmt_start = (brace_depth == 0);
                continue;
            }
            skip_to_semi(&lx, &brace_depth, k2);
            at_stmt_start = (brace_depth == 0);
            continue;
        }

        if (strcmp(tok, "import") == 0) {
            TokKind k2 = next_token(&lx, tok, sizeof(tok));
            if (k2 == TOK_COLON) {
                TokKind part_tok = next_token(&lx, tok, sizeof(tok));
                if (part_tok == TOK_IDENT && out->base_module) {
                    TokKind peek_tok;
                    char peek_txt[256];
                    char part_name[256];
                    read_dotted_name(&lx, part_name, sizeof(part_name), tok, &peek_tok, peek_txt, sizeof(peek_txt));
                    char full_name[520];
                    snprintf(full_name, sizeof(full_name), "%s:%s", out->base_module, part_name);
                    strlist_push_unique(&out->requires, full_name);
                    skip_to_semi(&lx, &brace_depth, peek_tok);
                } else {
                    skip_to_semi(&lx, &brace_depth, part_tok);
                }
            } else if (k2 == TOK_IDENT) {
                char mod_name[256];
                TokKind peek_tok;
                char peek_txt[256];
                read_dotted_name(&lx, mod_name, sizeof(mod_name), tok, &peek_tok, peek_txt, sizeof(peek_txt));
                if (peek_tok == TOK_COLON) {
                    TokKind part_tok = next_token(&lx, tok, sizeof(tok));
                    if (part_tok == TOK_IDENT) {
                        char part_name[256];
                        read_dotted_name(&lx, part_name, sizeof(part_name), tok, &peek_tok, peek_txt, sizeof(peek_txt));
                        char full_name[520];
                        snprintf(full_name, sizeof(full_name), "%s:%s", mod_name, part_name);
                        strlist_push_unique(&out->requires, full_name);
                    }
                } else {
                    strlist_push_unique(&out->requires, mod_name);
                }
                skip_to_semi(&lx, &brace_depth, peek_tok);
            } else {
                skip_to_semi(&lx, &brace_depth, k2);
            }
            at_stmt_start = (brace_depth == 0);
            continue;
        }

        at_stmt_start = false;
    }

    free(content);
}

static void gcm_filename(const char *mod_name, char *out, size_t out_sz) {
    char safe[500];
    size_t j = 0;
    for (size_t i = 0; mod_name[i] && j + 1 < sizeof(safe); i++) {
        char c = mod_name[i];
        safe[j++] = (c == ':') ? '-' : c;
    }
    safe[j] = '\0';
    snprintf(out, out_sz, "%s.gcm", safe);
}

static void gcm_fullpath(const char *mod_name, char *out, size_t out_sz) {
    char fname[520];
    gcm_filename(mod_name, fname, sizeof(fname));
    snprintf(out, out_sz, "%s/%s", GCM_DIR, fname);
}

/* Write Ninja dyndep file and GCC module-mapper from C++ source pairs */
static int run_dyndep_mode(int argc, char **argv) {
    if (argc < 4) die("--dyndep requires <dd_out> <modmap_out> [src obj ...]");
    const char *dd_out = argv[2];
    const char *modmap_out = argv[3];

    mkdir_p(BUILD_DIR);
    mkdir_p(GCM_DIR);

    int pair_count = (argc - 4) / 2;
    ModuleScan *scans = xmalloc((size_t)(pair_count ? pair_count : 1) * sizeof(ModuleScan));
    StrList all_mods = {0};

    for (int i = 0; i < pair_count; i++) {
        const char *src = argv[4 + i * 2];
        const char *obj = argv[4 + i * 2 + 1];
        scan_cpp_file(src, obj, &scans[i]);
        if (scans[i].provides) {
            strlist_push_unique(&all_mods, scans[i].provides);
        }
        for (size_t r = 0; r < scans[i].requires.count; r++) {
            strlist_push_unique(&all_mods, scans[i].requires.items[r]);
        }
    }

    size_t map_cap = 4096;
    size_t map_len = 0;
    char *map_buf = xmalloc(map_cap);
    map_len += (size_t)snprintf(map_buf, map_cap, "$root %s\n", GCM_DIR);
    for (size_t i = 0; i < all_mods.count; i++) {
        char fname[512];
        gcm_filename(all_mods.items[i], fname, sizeof(fname));
        size_t need = strlen(all_mods.items[i]) + strlen(fname) + 4;
        if (map_len + need >= map_cap) {
            map_cap = (map_cap + need) * 2;
            map_buf = xrealloc(map_buf, map_cap);
        }
        map_len += (size_t)snprintf(map_buf + map_len, map_cap - map_len, "%s %s\n",
                                    all_mods.items[i], fname);
    }
    if (!write_if_changed(modmap_out, map_buf, map_len)) {
        free(map_buf);
        die("failed to write modmap");
    }
    free(map_buf);

    FILE *df = fopen(dd_out, "wb");
    if (!df) die("failed to write dyndep file");
    fprintf(df, "ninja_dyndep_version = 1\n");
    for (int i = 0; i < pair_count; i++) {
        fprintf(df, "build %s", scans[i].obj_path);
        if (scans[i].provides) {
            char gpath[600];
            gcm_fullpath(scans[i].provides, gpath, sizeof(gpath));
            fprintf(df, " | %s", gpath);
        }
        fprintf(df, ": dyndep");
        if (scans[i].requires.count > 0) {
            fprintf(df, " |");
            for (size_t r = 0; r < scans[i].requires.count; r++) {
                char gpath[600];
                gcm_fullpath(scans[i].requires.items[r], gpath, sizeof(gpath));
                fprintf(df, " %s", gpath);
            }
        }
        fprintf(df, "\n");
        if (scans[i].provides) {
            fprintf(df, "  restat = 1\n");
        }
    }
    fclose(df);

    for (int i = 0; i < pair_count; i++) {
        free(scans[i].obj_path);
        free(scans[i].provides);
        free(scans[i].base_module);
        strlist_free(&scans[i].requires);
    }
    free(scans);
    strlist_free(&all_mods);
    return 0;
}

/* ============================================================================
 * CLI flag classification & build file emitters
 * ============================================================================ */

static bool is_linker_flag(const char *arg) {
    return strncmp(arg, "-l", 2) == 0 ||
           strncmp(arg, "-L", 2) == 0 ||
           strncmp(arg, "-Wl,", 4) == 0 ||
           strcmp(arg, "-shared") == 0 ||
           strcmp(arg, "-static") == 0 ||
           strcmp(arg, "-static-libgcc") == 0 ||
           strcmp(arg, "-static-libstdc++") == 0 ||
           strcmp(arg, "-rdynamic") == 0;
}

static bool is_shared_compile_link_flag(const char *arg) {
    return strncmp(arg, "-fsanitize=", 11) == 0 ||
           strcmp(arg, "-pthread") == 0 ||
           strcmp(arg, "-pg") == 0;
}

static bool is_c_safe_flag(const char *arg) {
    return strncmp(arg, "-O", 2) == 0 ||
           strncmp(arg, "-g", 2) == 0 ||
           strncmp(arg, "-D", 2) == 0 ||
           strncmp(arg, "-U", 2) == 0 ||
           strncmp(arg, "-I", 2) == 0 ||
           is_shared_compile_link_flag(arg);
}

static void join_flags(const StrList *flags, char *out, size_t out_sz) {
    out[0] = '\0';
    size_t pos = 0;
    for (size_t i = 0; i < flags->count; i++) {
        int n = snprintf(out + pos, out_sz - pos, "%s%s", i ? " " : "", flags->items[i]);
        if (n < 0 || (size_t)n >= out_sz - pos) break;
        pos += (size_t)n;
    }
}

static void sb_append_json_escaped(StrBuf *sb, const char *s) {
    sb_append_char(sb, '"');
    for (; *s; s++) {
        if (*s == '\\' || *s == '"') sb_append_char(sb, '\\');
        sb_append_char(sb, *s);
    }
    sb_append_char(sb, '"');
}

static bool exe_in_path(const char *name) {
    const char *path_env = getenv("PATH");
    if (!path_env) return false;
#ifdef _WIN32
    const char sep = ';';
#else
    const char sep = ':';
#endif
    const char *p = path_env;
    while (*p) {
        const char *end = strchr(p, sep);
        size_t dlen = end ? (size_t)(end - p) : strlen(p);
        if (dlen > 0 && dlen < 900) {
            char full[1024];
            snprintf(full, sizeof(full), "%.*s/%s%s", (int)dlen, p, name, EXE_EXT);
#ifdef _WIN32
            if (path_exists(full)) return true;
#else
            if (access(full, X_OK) == 0) return true;
#endif
        }
        if (!end) break;
        p = end + 1;
    }
    return false;
}

static void emit_clangd_file(void) {
    const char *content =
        "CompileFlags:\n"
        "  Remove:\n"
        "    - -fmodules\n"
        "    - -fmodule-mapper=*\n";
    if (!write_if_changed(CLANGD_FILE, content, strlen(content))) {
        die("failed to write .clangd");
    }
}

static void emit_compile_commands(const SourceList *sources, const StrList *inc_dirs,
                                  const StrList *cxx_extra, const StrList *c_extra,
                                  const char *cwd) {
    StrBuf sb = {0};
    sb_append(&sb, "[\n");
    for (size_t i = 0; i < sources->count; i++) {
        const SourceFile *sf = &sources->items[i];
        sb_append(&sb, "  {\n    \"directory\": ");
        sb_append_json_escaped(&sb, cwd);
        sb_append(&sb, ",\n    \"file\": ");
        sb_append_json_escaped(&sb, sf->src_path);
        sb_append(&sb, ",\n    \"arguments\": [");

        StrList args = {0};
        if (sf->lang == LANG_CPP) {
            strlist_push(&args, "g++");
            strlist_push(&args, "-std=c++26");
            strlist_push(&args, "-fmodules");
            strlist_push(&args, "-fmodule-mapper=" MODMAP_FILE);
            for (size_t k = 0; k < inc_dirs->count; k++) {
                char buf[1050];
                snprintf(buf, sizeof(buf), "-I%s", inc_dirs->items[k]);
                strlist_push(&args, buf);
            }
            for (size_t k = 0; k < cxx_extra->count; k++) {
                strlist_push(&args, cxx_extra->items[k]);
            }
        } else {
            strlist_push(&args, "gcc");
            strlist_push(&args, "-std=c17");
            for (size_t k = 0; k < inc_dirs->count; k++) {
                char buf[1050];
                snprintf(buf, sizeof(buf), "-I%s", inc_dirs->items[k]);
                strlist_push(&args, buf);
            }
            for (size_t k = 0; k < c_extra->count; k++) {
                strlist_push(&args, c_extra->items[k]);
            }
        }
        strlist_push(&args, "-c");
        strlist_push(&args, sf->src_path);
        strlist_push(&args, "-o");
        strlist_push(&args, sf->obj_path);

        for (size_t k = 0; k < args.count; k++) {
            if (k) sb_append(&sb, ", ");
            sb_append_json_escaped(&sb, args.items[k]);
        }
        strlist_free(&args);

        sb_printf(&sb, "]\n  }%s\n", (i + 1 < sources->count) ? "," : "");
    }
    sb_append(&sb, "]\n");
    if (!write_if_changed(COMPDB_FILE, sb.data, sb.len)) {
        free(sb.data);
        die("failed to write compile_commands.json");
    }
    free(sb.data);
}

static void emit_build_ninja(const char *self_exe, const SourceList *sources,
                             const StrList *inc_dirs, const StrList *cxx_extra,
                             const StrList *c_extra, const StrList *ld_extra) {
    char inc_str[4096] = {0};
    size_t pos = 0;
    for (size_t i = 0; i < inc_dirs->count; i++) {
        int n = snprintf(inc_str + pos, sizeof(inc_str) - pos, "%s-I%s", i ? " " : "", inc_dirs->items[i]);
        if (n < 0 || (size_t)n >= sizeof(inc_str) - pos) break;
        pos += (size_t)n;
    }

    char cxx_str[4096];
    char c_str[4096];
    char ld_str[4096];
    join_flags(cxx_extra, cxx_str, sizeof(cxx_str));
    join_flags(c_extra, c_str, sizeof(c_str));
    join_flags(ld_extra, ld_str, sizeof(ld_str));

    StrBuf sb = {0};
    sb_append(&sb, "# Generated by gen.c\nninja_required_version = 1.10\n\n");
    sb_printf(&sb, "gen = %s\n", self_exe);
    sb_printf(&sb, "inc = %s\n", inc_str);
    sb_printf(&sb, "cxxflags = -std=c++26 -pipe -fmodules -fmodule-mapper=%s $inc %s\n", MODMAP_FILE, cxx_str);
    sb_printf(&sb, "cflags = -std=c17 -pipe $inc %s\n", c_str);
    sb_printf(&sb, "ldflags = %s\n\n", ld_str);

    sb_printf(&sb,
              "rule scan\n"
              "  command = $gen --dyndep %s %s $scan_pairs\n"
              "  restat = 1\n"
              "  description = SCAN C++ modules\n\n",
              DYNDEP_FILE, MODMAP_FILE);

    sb_append(&sb,
              "rule cxx\n"
              "  depfile = $out.d\n"
              "  deps = gcc\n"
              "  command = g++ $cxxflags -MD -Mno-modules -MF $out.d -c $in -o $out\n"
              "  description = CXX $in\n\n");

    sb_append(&sb,
              "rule cc\n"
              "  depfile = $out.d\n"
              "  deps = gcc\n"
              "  command = gcc $cflags -MD -MF $out.d -c $in -o $out\n"
              "  description = CC $in\n\n");

    sb_append(&sb,
              "rule link\n"
              "  command = g++ $in $ldflags -o $out\n"
              "  description = LINK $out\n\n");

    /* Scan edge covering all C++ sources */
    bool has_cpp = false;
    for (size_t i = 0; i < sources->count; i++) {
        if (sources->items[i].lang == LANG_CPP) {
            has_cpp = true;
            break;
        }
    }
    if (has_cpp) {
        sb_printf(&sb, "build %s %s: scan", DYNDEP_FILE, MODMAP_FILE);
        for (size_t i = 0; i < sources->count; i++) {
            if (sources->items[i].lang == LANG_CPP) {
                sb_printf(&sb, " %s", sources->items[i].src_path);
            }
        }
        sb_append(&sb, "\n  scan_pairs =");
        for (size_t i = 0; i < sources->count; i++) {
            if (sources->items[i].lang == LANG_CPP) {
                sb_printf(&sb, " %s %s", sources->items[i].src_path, sources->items[i].obj_path);
            }
        }
        sb_append(&sb, "\n\n");
    }

    /* Compile edges */
    for (size_t i = 0; i < sources->count; i++) {
        const SourceFile *sf = &sources->items[i];
        char obj_dir[1024];
        snprintf(obj_dir, sizeof(obj_dir), "%s", sf->obj_path);
        char *slash = strrchr(obj_dir, '/');
        if (slash) {
            *slash = '\0';
            mkdir_p(obj_dir);
        }

        if (sf->lang == LANG_CPP) {
            sb_printf(&sb, "build %s: cxx %s || %s %s\n", sf->obj_path, sf->src_path, DYNDEP_FILE, MODMAP_FILE);
            sb_printf(&sb, "  dyndep = %s\n", DYNDEP_FILE);
        } else {
            sb_printf(&sb, "build %s: cc %s\n", sf->obj_path, sf->src_path);
        }
    }

    /* Link edge */
    sb_printf(&sb, "\nbuild %s: link", TARGET_NAME);
    for (size_t i = 0; i < sources->count; i++) {
        sb_printf(&sb, " %s", sources->items[i].obj_path);
    }
    sb_printf(&sb, "\n\ndefault %s\n", TARGET_NAME);

    if (!write_if_changed(NINJA_FILE, sb.data, sb.len)) {
        free(sb.data);
        die("failed to write build.ninja");
    }
    free(sb.data);
}

static void get_cwd_norm(char *out, size_t out_sz) {
#ifdef _WIN32
    if (!_getcwd(out, (int)out_sz)) strcpy(out, ".");
#else
    if (!getcwd(out, out_sz)) strcpy(out, ".");
#endif
    normalize_slashes(out);
}

int main(int argc, char **argv) {
    if (argc >= 2 && strcmp(argv[1], "--dyndep") == 0) {
        return run_dyndep_mode(argc, argv);
    }

    bool do_run = false;
    bool do_clear = false;
    StrList cxx_extra = {0};
    StrList c_extra = {0};
    StrList ld_extra = {0};

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "run") == 0) {
            do_run = true;
            continue;
        }
        if (strcmp(arg, "clear") == 0 || strcmp(arg, "--clear") == 0) {
            do_clear = true;
            continue;
        }
        if (is_linker_flag(arg)) {
            strlist_push(&ld_extra, arg);
        } else {
            strlist_push(&cxx_extra, arg);
            if (is_c_safe_flag(arg)) {
                strlist_push(&c_extra, arg);
            }
            if (is_shared_compile_link_flag(arg)) {
                strlist_push(&ld_extra, arg);
            }
        }
    }

    mkdir_p(BUILD_DIR);
    mkdir_p(OBJ_DIR);
    mkdir_p(GCM_DIR);
    mkdir_p(DEPS_DIR);

    SourceList sources = {0};
    StrList inc_dirs = {0};
    strlist_push_unique(&inc_dirs, "src");
#ifdef _WIN32
    DWORD attrs = GetFileAttributesA("vendor");
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        strlist_push_unique(&inc_dirs, "vendor");
    }
#else
    struct stat st;
    if (stat("vendor", &st) == 0 && S_ISDIR(st.st_mode)) {
        strlist_push_unique(&inc_dirs, "vendor");
    }
#endif

    walk_dir_tree("src", &sources, &inc_dirs, false);
    walk_dir_tree("vendor", &sources, &inc_dirs, true);

    bool need_std = false;
    bool need_std_compat = false;
    for (size_t i = 0; i < sources.count; i++) {
        if (sources.items[i].lang != LANG_CPP) continue;
        ModuleScan sc;
        scan_cpp_file(sources.items[i].src_path, sources.items[i].obj_path, &sc);
        for (size_t r = 0; r < sc.requires.count; r++) {
            if (strcmp(sc.requires.items[r], "std") == 0) need_std = true;
            else if (strcmp(sc.requires.items[r], "std.compat") == 0) need_std_compat = true;
        }
        free(sc.obj_path);
        free(sc.provides);
        free(sc.base_module);
        strlist_free(&sc.requires);
    }
    discover_std_modules(&sources, need_std, need_std_compat);

    bool has_ld_override = false;
    for (size_t i = 0; i < ld_extra.count; i++) {
        if (strncmp(ld_extra.items[i], "-fuse-ld=", 9) == 0) {
            has_ld_override = true;
            break;
        }
    }
    if (!has_ld_override) {
        if (exe_in_path("ld.mold")) strlist_push(&ld_extra, "-fuse-ld=mold");
        else if (exe_in_path("ld.lld")) strlist_push(&ld_extra, "-fuse-ld=lld");
    }

    if (sources.count == 0) {
        die("no source files found in src/ or vendor/");
    }

    qsort(sources.items, sources.count, sizeof(SourceFile), cmp_sources);

    char self_exe[1024];
    snprintf(self_exe, sizeof(self_exe), "%s", argv[0]);
    normalize_slashes(self_exe);

    char cwd[1024];
    get_cwd_norm(cwd, sizeof(cwd));

    emit_clangd_file();
    emit_compile_commands(&sources, &inc_dirs, &cxx_extra, &c_extra, cwd);
    emit_build_ninja(self_exe, &sources, &inc_dirs, &cxx_extra, &c_extra, &ld_extra);

    if (!do_clear) {
        printf("gen: generated %s, %s, %s (%zu source files)\n",
               NINJA_FILE, COMPDB_FILE, CLANGD_FILE, sources.count);
    }

    for (size_t i = 0; i < sources.count; i++) {
        free(sources.items[i].src_path);
        free(sources.items[i].obj_path);
    }
    free(sources.items);
    strlist_free(&inc_dirs);
    strlist_free(&cxx_extra);
    strlist_free(&c_extra);
    strlist_free(&ld_extra);

    if (do_run) {
        fflush(stdout);
        int rc = system(do_clear ? "ninja --quiet" : "ninja");
        if (rc != 0) {
            fprintf(stderr, "gen: ninja failed (exit %d)\n", rc);
            return 1;
        }
#ifdef _WIN32
        rc = system(TARGET_NAME);
#else
        rc = system("./" TARGET_NAME);
#endif
        if (rc != 0) {
            return 1;
        }
    }
    return 0;
}
