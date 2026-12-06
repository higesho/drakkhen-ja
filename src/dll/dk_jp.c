/*
 * ドラッケン 日本語化パッチ（実行時部分）
 * Steam 版に付いている DOSBox（SVN 2015 年版）に winmm.dll の代理として読み込まれる。ゲームのファイルは書き換えない。
 * ゲームがフォント（quete.fnt）を開いたとき、メモリ上のゲームのコードにコールバックを差し込む。
 * 日本語の字はゲームの画面には美咲 8 ドットで描き、DOSBox が 2 倍に拡大した画面に東雲 12 ドットで描き直す（hires.inc）。
 */
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include "resource.h"

void proxy_init(void);
#ifdef DK_TEST
void testio_init(void);
#endif

#ifndef DK_TEST
#define dbg(...) ((void)0)
#else
static char g_dir[MAX_PATH];
static FILE *g_log;
static int g_logon;
static void dbg(const char *fmt, ...)
{
    va_list ap;
    if (!g_logon) return;
    if (!g_log) {
        char p[MAX_PATH];
        wsprintfA(p, "%s\\log.txt", g_dir);
        g_log = fopen(p, "a");
        if (!g_log) return;
    }
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fflush(g_log);
}
#endif

/* ------------------------------------------------ DOSBox の中身（Steam 版 Drakkhen の DOSBox SVN, 2015-09） */
#define A_CB_HANDLERS 0x608150u
#define A_CB_ILLEGAL 0x405cb0u
#define A_DOS21 0x4625d0u
#define A_REGS 0x62f068u
#define A_SEGVAL 0x62f028u
#define A_SEGPHYS 0x62f048u
#define A_TLB_READ 0x62f2b0u
#define A_TLB_WRITE 0xa2f2b0u
#define CB_MAX 0x80
static int verify_dosbox(void)
{
    static const struct { uint32_t a; uint8_t n; uint8_t b[12]; } sig[] = {
        {0x405ce0u, 7, {0x39, 0x0c, 0x85, 0x50, 0x81, 0x60, 0x00}},
        {0x405d20u, 12, {0xa1, 0x8c, 0xf0, 0x62, 0x00, 0x53, 0x8b, 0x1d, 0x88, 0xf0, 0x62, 0x00}},
        {0x4625d0u, 6, {0x8a, 0x0d, 0x69, 0xf0, 0x62, 0x00}},
        {0x405d44u, 7, {0x0f, 0xb7, 0x3d, 0x2c, 0xf0, 0x62, 0x00}},
    };
    int i;
    if ((uintptr_t)GetModuleHandleA(NULL) != 0x400000) return 0;
    for (i = 0; i < 4; i++)
        if (memcmp((void*)(uintptr_t)sig[i].a, sig[i].b, sig[i].n)) return 0;
    return 1;
}
static uint8_t *g_membase;      /* 実モードのメモリ（0xA0000 未満）の先頭 */
static uint8_t *host_of(uint32_t a, int write)
{
    uint8_t *p = ((uint8_t**)(write ? A_TLB_WRITE : A_TLB_READ))[a >> 12];
    if (p) return p + a;
    if (a < 0xa0000 && g_membase) return g_membase + a;
    return NULL;
}
/* TLB に載らない頁（VGA の画面メモリなど）は DOSBox の PageHandler を通す（vtable: 1 = readb, 4 = writeb、thiscall） */
#define A_TLB_RHANDLER 0xe2f2b0u
#define A_TLB_WHANDLER 0x122f2b0u
typedef uint32_t (__fastcall *ph_readb_t)(void *self, void *edx, uint32_t a);
typedef void (__fastcall *ph_writeb_t)(void *self, void *edx, uint32_t a, uint32_t v);
static uint8_t rb(uint32_t a)
{
    uint8_t *p = host_of(a, 0);
    if (p) return *p;
    if (a >= 0xa0000 && a < 0xc0000) {
        void *h = ((void**)A_TLB_RHANDLER)[a >> 12];
        if (h) return (uint8_t)((ph_readb_t)(*(void***)h)[1])(h, NULL, a);
    }
    return 0xff;
}
static void wb(uint32_t a, uint8_t v)
{
    uint8_t *p = host_of(a, 1);
    if (p) { *p = v; return; }
    if (a >= 0xa0000 && a < 0xc0000) {
        void *h = ((void**)A_TLB_WHANDLER)[a >> 12];
        if (h) ((ph_writeb_t)(*(void***)h)[4])(h, NULL, a, v);
    }
}
static uint16_t rw(uint32_t a) { return (uint16_t)(rb(a) | (rb(a + 1) << 8)); }
static void ww(uint32_t a, uint16_t v) { wb(a, (uint8_t)v); wb(a + 1, (uint8_t)(v >> 8)); }
static int find_membase(void)
{
    int i;
    for (i = 1; i < 0xa0; i++) {
        uint8_t *p = ((uint8_t**)A_TLB_READ)[i];
        if (p) { g_membase = p; return 1; }
    }
    return 0;
}
#define REG32(i) (((uint32_t*)A_REGS)[i])
#define R16(i) (*(uint16_t*)&REG32(i))
#define R_AX R16(0)
#define R_CX R16(1)
#define R_DX R16(2)
#define R_BX R16(3)
#define R_SP R16(4)
#define R_BP R16(5)
#define R_SI R16(6)
#define R_DI R16(7)
#define R_AH (((uint8_t*)&REG32(0))[1])
#define R_EIP (((uint32_t*)A_REGS)[8])
#define SEGV(i) (((uint32_t*)A_SEGVAL)[i])
#define SEGP(i) (((uint32_t*)A_SEGPHYS)[i])
enum { S_ES, S_CS, S_SS, S_DS };
static void push16(uint16_t v) { R_SP = (uint16_t)(R_SP - 2); ww(SEGP(S_SS) + R_SP, v); }
static uint16_t pop16(void) { uint16_t v = rw(SEGP(S_SS) + R_SP); R_SP = (uint16_t)(R_SP + 2); return v; }
static void set_seg(int i, uint16_t v) { SEGV(i) = v; SEGP(i) = (uint32_t)v << 4; }
static void retf(void) { uint16_t ip = pop16(), cs = pop16(); R_EIP = ip; set_seg(S_CS, cs); }
static uint16_t arg(int k) { return rw(SEGP(S_SS) + (uint16_t)(R_SP + 4 + k * 2)); }   /* far 関数の入口での引数 */

/* ------------------------------------------------ パッチデータ（リソース IDR_PATCH、tools/make_patch.py が作る）
 * 'DKJ1', 節の数, 節 {u8 種類, u32 長さ, 中身}
 *  'G' 字形: u32 件数, {u16 符号, u8 禁則, u8 0, u8 字形[8]}
 *  'H' 12 ドットの字形: u32 件数, {u16 有無, u16 行[12]}（'G' と同じ順）
 *  'T' 訳: u32 件数, {u64 英文の FNV, u16 長さ, 訳（ゲームの符号）}
 *  'C' 前の行つきの訳: u32 件数, {u64 前の行の FNV, u64 英文の FNV, u16 長さ, 訳}
 *  'P' 雛形: u32 件数, {u16 英の長さ, u16 訳の長さ, 英（%s %d）, 訳（\1 \2 \3 = 差し込み）}
 * 日本語の字はゲームの文字列の中で 2 バイト（0x80|g>>7, 0x80|g&0x7f）
 */
static const uint8_t *g_glyph;   /* 12 バイトずつ */
static uint32_t g_nglyph;
static const uint8_t *g_hi;
typedef struct { uint64_t h; uint64_t pv; const uint8_t *j; uint16_t n; } tr_t;
static tr_t *g_tr, *g_ctx;
static uint32_t g_ntr, g_nctx;
typedef struct { const uint8_t *en; uint16_t enn; const uint8_t *j; uint16_t jn; } pat_t;
static pat_t *g_pat;
static uint32_t g_npat;
static int g_enabled;
static const uint8_t *g_xt[3];
static uint32_t g_xtn[3];

static uint64_t fnv64(const uint8_t *p, int n)
{
    uint64_t h = 14695981039346656037ull;
    while (n--) h = (h ^ *p++) * 1099511628211ull;
    return h;
}
static int cmp_tr(const void *a, const void *b)
{
    const tr_t *x = (const tr_t*)a, *y = (const tr_t*)b;
    if (x->pv != y->pv) return x->pv < y->pv ? -1 : 1;
    if (x->h != y->h) return x->h < y->h ? -1 : 1;
    return 0;
}
static int load_blob(HMODULE self)
{
    HRSRC r = FindResourceA(self, MAKEINTRESOURCEA(IDR_PATCH), (LPCSTR)RT_RCDATA);
    const uint8_t *p, *end;
    uint32_t ns, i, k;
    if (!r) return 0;
    p = (const uint8_t*)LockResource(LoadResource(self, r));
    end = p + SizeofResource(self, r);
    if (!p || end - p < 8 || memcmp(p, "DKJ1", 4)) return 0;
    ns = *(const uint32_t*)(p + 4);
    p += 8;
    for (i = 0; i < ns && p + 5 <= end; i++) {
        uint8_t t = p[0];
        uint32_t len = *(const uint32_t*)(p + 1);
        const uint8_t *q = p + 5, *qe = q + len;
        uint32_t n = *(const uint32_t*)q;
        q += 4;
        if (t == 'G') { g_glyph = q; g_nglyph = n; }
        else if (t == 'T' || t == 'C') {
            tr_t *a = (tr_t*)calloc(n ? n : 1, sizeof(tr_t));
            for (k = 0; k < n && q < qe; k++) {
                if (t == 'C') { a[k].pv = *(const uint64_t*)q; q += 8; }
                a[k].h = *(const uint64_t*)q; a[k].n = *(const uint16_t*)(q + 8); a[k].j = q + 10;
                q += 10 + a[k].n;
            }
            qsort(a, n, sizeof(tr_t), cmp_tr);
            if (t == 'T') { g_tr = a; g_ntr = n; } else { g_ctx = a; g_nctx = n; }
        } else if (t == 'P') {
            g_pat = (pat_t*)calloc(n ? n : 1, sizeof(pat_t));
            for (k = 0; k < n && q < qe; k++) {
                g_pat[k].enn = *(const uint16_t*)q; g_pat[k].jn = *(const uint16_t*)(q + 2);
                g_pat[k].en = q + 4; g_pat[k].j = q + 4 + g_pat[k].enn;
                q += 4 + g_pat[k].enn + g_pat[k].jn;
            }
            g_npat = n;
        } else if (t == 'H') {      /* 12 ドットの字形（字形の番号の順） */
            g_hi = q;
        } else if (t == 'X') {      /* 吹き出しのファイル（0/1/2.?XT）の日本語版: {u8 番号, u32 長さ, 中身} */
            for (k = 0; k < n && q + 5 <= qe; k++) {
                uint8_t d = q[0];
                uint32_t l = *(const uint32_t*)(q + 1);
                if (d < 3) { g_xt[d] = q + 5; g_xtn[d] = l; }
                q += 5 + l;
            }
        }
        p = qe;
    }
    return g_glyph && g_tr;
}
#include "hires.inc"

static const tr_t *find_tr(const tr_t *a, uint32_t n, uint64_t pv, uint64_t h)
{
    tr_t key;
    key.pv = pv; key.h = h;
    return (const tr_t*)bsearch(&key, a, n, sizeof(tr_t), cmp_tr);
}

/* 雛形との照合: %s = 1 字以上の何か、%d = 数字の並び。合えば差し込みを out に作る */
typedef struct { const uint8_t *p; int n; } slot_t;
static int match(const uint8_t *pt, int pn, const uint8_t *s, int sn, slot_t *sl, int k)
{
    if (pn == 0) return sn == 0;
    if (pn >= 2 && pt[0] == '%' && (pt[1] == 's' || pt[1] == 'd')) {
        int i;
        for (i = 1; i <= sn; i++) {
            if (pt[1] == 'd' && !(s[i - 1] >= '0' && s[i - 1] <= '9')) break;
            sl[k].p = s; sl[k].n = i;
            if (match(pt + 2, pn - 2, s + i, sn - i, sl, k + 1)) return 1;
        }
        return 0;
    }
    if (sn == 0 || *pt != *s) return 0;
    return match(pt + 1, pn - 1, s + 1, sn - 1, sl, k);
}
/* 英文 s を訳す（out はゲームの符号、0 終わり）。prev = メッセージ欄の前の行（なければ NULL） */
static int translate(const uint8_t *s, int n, const uint8_t *prev, int pn, uint8_t *out, int max)
{
    const tr_t *t = NULL;
    uint32_t i;
    if (n <= 0) return 0;
    if (prev && g_nctx) t = find_tr(g_ctx, g_nctx, fnv64(prev, pn), fnv64(s, n));
    if (!t) t = find_tr(g_tr, g_ntr, 0, fnv64(s, n));
    if (t) {
        if (t->n >= max) return 0;
        memcpy(out, t->j, t->n); out[t->n] = 0;
        return 1;
    }
    for (i = 0; i < g_npat; i++) {
        slot_t sl[4];
        int o = 0, k;
        memset(sl, 0, sizeof sl);
        if (!match(g_pat[i].en, g_pat[i].enn, s, n, sl, 0)) continue;
        for (k = 0; k < g_pat[i].jn && o < max - 1; k++) {
            uint8_t c = g_pat[i].j[k];
            if (c >= 1 && c <= 3) {
                int m;
                for (m = 0; m < sl[c - 1].n && o < max - 1; m++) out[o++] = sl[c - 1].p[m];
            } else out[o++] = c;
        }
        out[o] = 0;
        return 1;
    }
    /* ゲームは「A」＋空白＋「B」をつないで 1 行にする（名前＋断片、You see＋物の説明など）。
     * B に訳があれば「A（訳があれば訳）」＋「B の訳」にする */
    for (i = 1; i + 1 < (uint32_t)n && i <= 24; i++) {
        const tr_t *tb, *ta;
        uint32_t o = 0;
        if (s[i] != ' ') continue;
        tb = find_tr(g_tr, g_ntr, 0, fnv64(s + i + 1, n - (int)i - 1));
        if (!tb) continue;
        ta = find_tr(g_tr, g_ntr, 0, fnv64(s, (int)i));
        if (ta) { if ((uint32_t)ta->n + tb->n >= (uint32_t)max) return 0; memcpy(out, ta->j, ta->n); o = ta->n; }
        else { if (i + tb->n >= (uint32_t)max) return 0; memcpy(out, s, i); o = i; }
        memcpy(out + o, tb->j, tb->n); out[o + tb->n] = 0;
        return 1;
    }
    return 0;
}

/* ------------------------------------------------ ゲームのコードを探す */
typedef struct { const char *name; const uint8_t *pat; int n; uint32_t at; } sig_t;
/* 22d5:001a 文字列を描く（x, y, 描き先 far, 文字列 far）。フォントの表 cs:12/14/16、x cs:18、色 cs:ad */
static const uint8_t PAT_TEXT[] = {0x55, 0x8b, 0xec, 0x1e, 0x06, 0x56, 0x57, 0x8b, 0x46, 0x06, 0x2e, 0xa3, 0x18, 0x00, 0x8b, 0x46, 0x08, 0x2e, 0xa3, 0x85, 0x00};
/* 0eec:033d メッセージ欄に 1 行足す（文字列 far, 色）。+0x7b に 5 行目の位置、+0x86 が mov sp,bp; pop bp; retf */
/* キャラクター作成の同じ関数（変数の位置が 0xa 前: フォント cs:08..0c、x cs:0e、色 cs:a3、入口 cs:10） */
static const uint8_t PAT_TEXT2[] = {0x55, 0x8b, 0xec, 0x1e, 0x06, 0x56, 0x57, 0x8b, 0x46, 0x06, 0x2e, 0xa3, 0x0e, 0x00, 0x8b, 0x46, 0x08, 0x2e, 0xa3, 0x7b, 0x00};
static const uint8_t PAT_ADDLINE[] = {0x55, 0x8b, 0xec, 0x83, 0xec, 0x02, 0xc7, 0x46, 0xfe, 0x00, 0x00, 0xeb, 0x52, 0x8b, 0x5e, 0xfe, 0x43, 0xd1, 0xe3};
static sig_t g_sig[] = {
    {"text", PAT_TEXT, sizeof PAT_TEXT, 0},
    {"addline", PAT_ADDLINE, sizeof PAT_ADDLINE, 0},
    {"text2", PAT_TEXT2, sizeof PAT_TEXT2, 0},
};
#define NSIG (int)(sizeof g_sig / sizeof g_sig[0])
static uint32_t find_pat(const uint8_t *pat, int n, uint32_t from, uint32_t to)
{
    uint32_t a;
    if (!g_membase) return 0;
    for (a = from; a + n < to; a++)
        if (g_membase[a] == pat[0] && !memcmp(g_membase + a, pat, n)) return a;
    return 0;
}

/* ------------------------------------------------ コールバック */
enum { CB_TEXT, CB_ADDLINE, CB_TEXT2, NCBK };
static int g_cb[NCBK];
static void put_cb(uint32_t a, int k) { wb(a, 0xfe); wb(a + 1, 0x38); ww(a + 2, (uint16_t)g_cb[k]); }

#ifdef DK_TEST
static void log_bytes(const char *tag, const uint8_t *s, int n)
{
    char b[300];
    int i, o = 0;
    for (i = 0; i < n && o < 290; i++) {
        if (s[i] >= 0x20 && s[i] < 0x7f) b[o++] = (char)s[i];
        else o += wsprintfA(b + o, "\\x%02x", s[i]);
    }
    b[o] = 0;
    dbg("%s \"%s\"\n", tag, b);
}
#endif

static int read_str(uint32_t p, uint8_t *s, int max)
{
    int n = 0;
    uint8_t c;
    while (n < max - 1 && (c = rb(p + n)) != 0) s[n++] = c;
    s[n] = 0;
    return n;
}

/* 文字列を描く（日本語 = 美咲 8x8、半角 = ゲームのフォント）。戻り値 = 終わりの x */
static int draw_str(uint32_t fn, uint16_t dseg, int x, int y, const uint8_t *s, int n)
{
    uint32_t tab = ((uint32_t)rw(fn + 0x16) << 4) + rw(fn + 0x14);
    uint32_t bm = ((uint32_t)rw(fn + 0x16) << 4) + rw(fn + 0x12);
    uint8_t color = rb(fn + 0xad);
    uint32_t ss = SEGP(S_SS), dst = (uint32_t)dseg << 4;
    int i = 0, r, k;
    while (i < n) {
        uint8_t c = s[i];
        if (c >= 0x80 && i + 1 < n) {
            uint32_t g = ((uint32_t)(c & 0x7f) << 7) | (s[i + 1] & 0x7f);
            if (g < g_nglyph) {
                const uint8_t *bits = g_glyph + g * 12 + 4;
                uint32_t off = (uint32_t)rw(ss + (uint32_t)(y * 2)) + x;
                rec_add((int)(off % SW), (int)(off / SW), g);
                for (r = 0; r < 8; r++) {
                    uint32_t row = dst + rw(ss + (uint32_t)((y + r) * 2)) + x;
                    for (k = 0; k < 8; k++) if (bits[r] & (0x80 >> k)) wb(row + k, color);
                }
            }
            x += 8;
            i += 2;
            continue;
        }
        {
            uint16_t w = (uint16_t)((rb(tab + c * 2) << 8) | rb(tab + c * 2 + 1));
            int wd = w >> 12, off = w & 0xfff;
            if (wd == 0) { x += 3; i++; continue; }
            for (r = 0; r < 8; r++) {
                uint32_t row = dst + rw(ss + (uint32_t)((y + r) * 2)) + x;
                for (k = 0; k < wd; k++) {
                    int b = off + k;
                    if (rb(bm + r * 0x30 + (b >> 3)) & (0x80 >> (b & 7))) wb(row + k, color);
                }
            }
            x += wd + 1;
            i++;
        }
    }
    return x;
}

static int has_jp(const uint8_t *s, int n) { int i; for (i = 0; i < n; i++) if (s[i] >= 0x80) return 1; return 0; }

/* 文字列を描く関数の入口（push bp; mov bp,sp; push ds の代わり） */
static uint32_t cb_text_impl(uint32_t fn)
{
    uint16_t x = arg(0), y = arg(1), dseg = arg(3);
    uint32_t sp = ((uint32_t)arg(5) << 4) + arg(4);
    uint8_t s[256], j[256];
    const uint8_t *d = s;
    int n = read_str(sp, s, sizeof s), dn = n;
    if (!has_jp(s, n)) {
        if (n && translate(s, n, NULL, 0, j, sizeof j)) { d = j; dn = (int)strlen((char*)j); }
        else {
#ifdef DK_TEST
            if (n) { char t[48]; wsprintfA(t, "miss@%04x:%04x", arg(-1), arg(-2)); log_bytes(t, s, n); }
#endif
            push16(R_BP); R_BP = R_SP; push16((uint16_t)SEGV(S_DS));
            return 0;
        }
    }
    {
        int ex = draw_str(fn, dseg, x, y, d, dn);
        ww(fn + 0x18, (uint16_t)ex);
    }
    retf();
    return 0;
}

static uint32_t __cdecl cb_text(void) { return cb_text_impl(SEGP(S_CS)); }            /* 22d5:0000（フォントの表は cs:12..16） */
static uint32_t __cdecl cb_text2(void) { return cb_text_impl(SEGP(S_CS) - 0x0a); }

/* メッセージ欄に 1 行足す関数の出口（mov sp,bp; pop bp; retf の代わり）: 5 行目の英文を訳に置き換える */
static uint8_t g_prev[64];
static int g_prevn = -1;
static uint32_t __cdecl cb_addline(void)
{
    uint32_t at = SEGP(S_CS) + (uint16_t)(R_EIP - 4 - 0x86);   /* 0eec:033d */
    uint32_t line = SEGP(S_DS) + rw(at + 0x7b);
    uint8_t s[64], j[64];
    int n = read_str(line, s, 41);
    if (n && !has_jp(s, n)) {
        if (translate(s, n, g_prevn >= 0 ? g_prev : NULL, g_prevn, j, 40)) {
            int k;
            for (k = 0; j[k]; k++) wb(line + k, j[k]);
            wb(line + k, 0);
        }
#ifdef DK_TEST
        else log_bytes("miss@line", s, n);
#endif
    }
    memcpy(g_prev, s, n + 1); g_prevn = n;
    R_SP = R_BP; R_BP = pop16();
    retf();
    return 0;
}

static int install_callbacks(void)
{
    uint32_t *tab = (uint32_t*)A_CB_HANDLERS;
    static void *fn[NCBK] = {(void*)cb_text, (void*)cb_addline, (void*)cb_text2};
    int i, k = 0;
    if (g_cb[0]) return 1;
    for (i = CB_MAX - 1; i > 0x20 && k < NCBK; i--)
        if (tab[i] == A_CB_ILLEGAL) { tab[i] = (uint32_t)(uintptr_t)fn[k]; g_cb[k++] = i; }
    if (k < NCBK) { dbg("no free callback slots\n"); return 0; }
    return 1;
}

/* ファイルを開くたびに呼ぶ: 読み込まれたばかりのプログラム（作成 / ゲーム本体）の関数を探して差し替える。
 * 差し替え済みの場所は元の並びが消えているので見つからない（前の位置をそのまま使う） */
static void patch_game(void)
{
    int i;
    if (!g_enabled) return;
    if (!g_membase && !find_membase()) return;
    for (i = 0; i < NSIG; i++) {
        uint32_t a = find_pat(g_sig[i].pat, g_sig[i].n, 0x500, 0xa0000);
        if (!a) continue;
        if (!install_callbacks()) return;
        if (i == 0) { g_sig[0].at = a; put_cb(a, CB_TEXT); }
        else if (i == 2) { g_sig[2].at = a; put_cb(a, CB_TEXT2); }
        else if (rb(a + 0x86) == 0x8b && rb(a + 0x89) == 0xcb) { g_sig[1].at = a; put_cb(a + 0x86, CB_ADDLINE); g_prevn = -1; }
        dbg("sig %s at %05x\n", g_sig[i].name, a);
    }
}

/* ------------------------------------------------ INT 21h の見張り */
typedef uint32_t (__cdecl *cbfn_t)(void);
static cbfn_t g_real21;
static void read_name(uint32_t p, char *b, int max)
{
    int n = 0;
    uint8_t c;
    while (n < max - 1 && (c = rb(p + n)) != 0) b[n++] = (char)c;
    b[n] = 0;
}
/* 吹き出しのファイルは開いた手番を覚え、読み・移動を日本語版から返す（ファイルそのものは変えない） */
typedef struct { int used; uint16_t h; int d; uint32_t pos; } vf_t;
static vf_t g_vf[4];
static vf_t *find_vf(uint16_t h) { int i; for (i = 0; i < 4; i++) if (g_vf[i].used && g_vf[i].h == h) return &g_vf[i]; return NULL; }
static void set_cf(int on)    /* INT 21h の呼び出し元に返る flags（iret の枠）の CF */
{
    uint32_t a = SEGP(S_SS) + (uint16_t)(R_SP + 4);
    uint16_t f = rw(a);
    ww(a, (uint16_t)(on ? (f | 1) : (f & ~1)));
}
static int vf_call(uint8_t ah)
{
    vf_t *v = find_vf(R_BX);
    if (!v) return 0;
    if (ah == 0x3f) {
        uint32_t n = R_CX, i;
        if (v->pos >= g_xtn[v->d]) n = 0;
        else if (n > g_xtn[v->d] - v->pos) n = g_xtn[v->d] - v->pos;
        for (i = 0; i < n; i++) wb(SEGP(S_DS) + (uint16_t)(R_DX + i), g_xt[v->d][v->pos + i]);
        v->pos += n;
        R_AX = (uint16_t)n;
        set_cf(0);
        return 1;
    }
    if (ah == 0x42) {
        int32_t off = (int32_t)(((uint32_t)R_CX << 16) | R_DX), np;
        uint8_t al = (uint8_t)R_AX;
        np = al == 0 ? off : al == 1 ? (int32_t)v->pos + off : (int32_t)g_xtn[v->d] + off;
        if (np < 0) { R_AX = 0x19; set_cf(1); return 1; }
        v->pos = (uint32_t)np;
        R_AX = (uint16_t)np; R_DX = (uint16_t)(np >> 16);
        set_cf(0);
        return 1;
    }
    if (ah == 0x3e) v->used = 0;      /* 閉じるのは本物にも渡す */
    return 0;
}
static uint32_t __cdecl wrap21(void)
{
    uint8_t ah = R_AH;
    if (ah == 0x3d) {
        char name[80], *bn, *q;
        uint32_t r;
        read_name(SEGP(S_DS) + R_DX, name, sizeof name);
        bn = name;
        for (q = name; *q; q++) if (*q == '\\' || *q == ':') bn = q + 1;
        dbg("open %s\n", name);
        patch_game();
        if (g_enabled && bn[0] >= '0' && bn[0] <= '2' && bn[1] == '.' && bn[2] && !_stricmp(bn + 3, "xt") && g_xt[bn[0] - '0']) {
            r = g_real21();
            if (!(rw(SEGP(S_SS) + (uint16_t)(R_SP + 4)) & 1)) {
                int i;
                for (i = 0; i < 4; i++) if (!g_vf[i].used) {
                    g_vf[i].used = 1; g_vf[i].h = R_AX; g_vf[i].d = bn[0] - '0'; g_vf[i].pos = 0;
                    break;
                }
            }
            return r;
        }
    }
    else if ((ah == 0x3f || ah == 0x42 || ah == 0x3e) && vf_call(ah)) return 0;
#ifdef DK_TEST
    else if (ah == 0x3f || ah == 0x42) {
        uint32_t ss = SEGP(S_SS) + R_SP;
        dbg("int21 %02x bx=%x cx=%x dx=%x ds=%x caller=%04x:%04x\n", ah, R_BX, R_CX, R_DX, SEGV(S_DS), rw(ss + 2), rw(ss));
    }
#endif
    return g_real21();
}
static DWORD WINAPI watch_thread(LPVOID p)
{
    uint32_t *tab = (uint32_t*)A_CB_HANDLERS;
    int t, i;
    (void)p;
    for (t = 0; t < 6000; t++) {
        for (i = 1; i < CB_MAX; i++)
            if (tab[i] == A_DOS21) {
                g_real21 = (cbfn_t)(uintptr_t)A_DOS21;
                tab[i] = (uint32_t)(uintptr_t)wrap21;
                dbg("int21 handler hooked (slot %x)\n", i);
                return 0;
            }
        Sleep(5);
    }
    return 0;
}

static void init(HMODULE self)
{
#ifdef DK_TEST
    char la[MAX_PATH], v[8];
    if (!GetEnvironmentVariableA("LOCALAPPDATA", la, MAX_PATH)) return;
    wsprintfA(g_dir, "%s\\DK_JP", la);
    CreateDirectoryA(g_dir, NULL);
    g_logon = GetEnvironmentVariableA("DK_LOG", v, sizeof v) > 0 ? (v[0] == '2' ? 2 : 1) : 0;
    if (GetEnvironmentVariableA("DK_NOJP", v, sizeof v) > 0) return;
#endif
    if (!verify_dosbox()) { dbg("unknown DOSBox build\n"); return; }
    if (!load_blob(self)) { dbg("no patch data\n"); return; }
    g_enabled = 1;
#ifdef DK_TEST
    g_nohi = GetEnvironmentVariableA("DK_NOHI", v, sizeof v) > 0;
#endif
    hires_init();
    CreateThread(NULL, 0, watch_thread, NULL, 0, NULL);
    dbg("Drakkhen JP patch loaded\n");
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID p)
{
    (void)p;
    if (r == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        proxy_init();
        init(h);
#ifdef DK_TEST
        testio_init();
#endif
    }
    return TRUE;
}
