/* ------------------------------------------------------------ 12 ドット表示（dk_jp.c から #include する）
 * DOSBox が 2 倍に拡大した画面（640x400）に、日本語の字を東雲 12 ドットで描き直す。
 *  - ゲームの画面には今までどおり美咲 8 ドットの字を描き（字の並びや幅は変えない）、描いた位置と字を覚えておく
 *  - 1 コマごと（GFX_EndUpdate の直前）に、覚えた位置に同じ形の字がまだあるかを、拡大前の画面
 *    （DOSBox の scalerSourceCache。色の番号）で確かめる。あれば 8 ドットの字の点を周りの地の色で消し、
 *    12 ドットの字を同じ色で描く
 *  - 拡大は毎コマ全部やり直させる（render.scale.clearCache）。前のコマで描いた字が残らないように
 *  - 拡大後の画面は読まない。色は render.pal.lut（番号 → 出力の値）で決める
 * 拡大が normal2x（8 ビット → 32 ビット）で縦 400 ドットのときだけ働く。ほかの設定では 8 ドットの字のまま */
#define SW 320
#define SH 200
#define NREC 4
/* Steam 版 Drakkhen の DOSBox（SVN 2015-09） */
#define A_GSTART 0x53ee10u          /* GFX_StartUpdate(Bit8u *&pixels, Bitu &pitch) */
#define A_GEND 0x53f680u            /* GFX_EndUpdate(const Bit16u *changedLines) */
#define A_INMODE 0x1d8ddf0u         /* render.scale.inMode（0 = 8 ビット） */
#define A_CLRCACHE 0x1d8ddfcu       /* render.scale.clearCache */
#define A_LINEHANDLER 0x1d8de00u    /* render.scale.lineHandler（拡大の関数） */
#define A_CACHEPITCH 0x1d8de1cu     /* render.scale.cachePitch */
#define A_SRCCACHE 0x1da5878u       /* scalerSourceCache */
#define A_LUT 0x1d8e230u            /* render.pal.lut.b32 */
#define A_N2X_L 0x4d0330u           /* Normal2x 8→32 の行の関数（Linear / Random） */
#define A_N2X_R 0x4d01f0u
static int g_hires;
typedef uint32_t (__cdecl *gstart_t)(uint8_t **, uint32_t *);
typedef void (__cdecl *gend_t)(const uint16_t *);
static gstart_t real_gstart;
static gend_t real_gend;
static uint8_t *g_fbuf;
static uint32_t g_fpitch;
static uint16_t g_rec[SW * SH][NREC];        /* 位置ごとに最近描いた字（字形の番号 + 1） */
static uint16_t g_act[SW * SH];
static uint8_t g_isact[SW * SH];
static int g_nact;
static uint8_t g_F[SH][SW];
static const uint32_t *g_lut;
static uint8_t g_claim[SH][SW];
typedef struct { int16_t x, y; uint16_t g; } vis_t;
#define MAXVIS 4000
static vis_t g_vis[MAXVIS];
static int g_nvis;
static uint8_t g_rowc[MAXVIS][8];
#ifdef DK_TEST
static int g_nohi;
#endif

static void rec_add(int x, int y, uint32_t g)
{
    int p, i;
    uint16_t v, *e;
    if (!g_hires || x < 0 || y < 0 || x >= SW || y >= SH) return;
    p = y * SW + x;
    v = (uint16_t)(g + 1);
    e = g_rec[p];
    for (i = 0; i < NREC - 1; i++) if (e[i] == v) break;
    for (; i > 0; i--) e[i] = e[i - 1];
    e[0] = v;
    if (!g_isact[p]) { g_isact[p] = 1; g_act[g_nact++] = (uint16_t)p; }
}
static const uint8_t *glyph_bm(int g) { return g_glyph + g * 12 + 4; }
static const uint8_t *glyph12(int g)
{
    const uint8_t *h = g_hi + g * 26;
    return *(const uint16_t*)h ? h + 2 : NULL;
}
static __inline int bm_on(const uint8_t *bm, int c, int r)
{
    return c >= 0 && c < 8 && r >= 0 && r < 8 && (bm[r] & (0x80 >> c));
}
/* (x, y) に bm の字があるか（字の点が行ごとに 1 色で、まわりの点がほとんどその色でない）。
 * pass 1 は、上に重なった字の点（g_claim）を除いて確かめる */
static int test_glyph(int x, int y, const uint8_t *bm, int pass)
{
    static const int DX[4] = {-1, 1, 0, 0}, DY[4] = {0, 0, -1, 1};
    int r, c, k, on = 0, adj = 0, leak = 0;
    for (r = 0; r < 8; r++) {
        uint8_t b = bm[r], C = 0;
        int have = 0, yy = y + r;
        if (!b) continue;
        if (yy >= SH) return 0;
        for (c = 0; c < 8; c++) {
            int xx = x + c;
            uint8_t v;
            if (!(b & (0x80 >> c))) continue;
            if (xx >= SW) return 0;
            if (pass && g_claim[yy][xx]) continue;
            v = g_F[yy][xx];
            if (!have) { C = v; have = 1; } else if (v != C) return 0;
            on++;
            for (k = 0; k < 4; k++) {
                int nx = xx + DX[k], ny = yy + DY[k];
                if (nx < 0 || ny < 0 || nx >= SW || ny >= SH) continue;
                if (bm_on(bm, c + DX[k], r + DY[k])) continue;
                if (pass && g_claim[ny][nx]) continue;
                adj++;
                if (g_F[ny][nx] == C) leak++;
            }
        }
    }
    return on >= 3 && adj > 0 && leak * 4 <= adj;
}
static void claim_at(int x, int y, const uint8_t *bm, uint8_t val, int only_free)
{
    int r, c;
    for (r = 0; r < 8; r++)
        for (c = 0; c < 8; c++)
            if ((bm[r] & (0x80 >> c)) && x + c >= 0 && y + r >= 0 && x + c < SW && y + r < SH &&
                (!only_free || !g_claim[y + r][x + c])) g_claim[y + r][x + c] = val;
}
static __inline void put2(uint32_t *o, uint32_t pitch4, int x, int y, uint32_t v)
{
    uint32_t *p = o + (2 * y) * pitch4 + 2 * x;
    p[0] = v; p[1] = v; p[pitch4] = v; p[pitch4 + 1] = v;
}
/* 字の点 (x, y) の下の地の色: 同じ行の近い点、無ければ上下の点（どれも字の点でないもの） */
static int find_bg(int x, int y, uint8_t *out)
{
    int d;
    for (d = 1; d <= 8; d++) {
        if (x - d >= 0 && !g_claim[y][x - d]) { *out = g_F[y][x - d]; return 1; }
        if (x + d < SW && !g_claim[y][x + d]) { *out = g_F[y][x + d]; return 1; }
    }
    for (d = 1; d <= 3; d++) {
        if (y - d >= 0 && !g_claim[y - d][x]) { *out = g_F[y - d][x]; return 1; }
        if (y + d < SH && !g_claim[y + d][x]) { *out = g_F[y + d][x]; return 1; }
    }
    return 0;
}
static void erase_at(uint32_t *o, uint32_t pitch4, int x, int y, const uint8_t *bm)
{
    int r, c;
    for (r = 0; r < 8; r++)
        for (c = 0; c < 8; c++)
            if ((bm[r] & (0x80 >> c)) && x + c >= 0 && y + r >= 0 && x + c < SW && y + r < SH) {
                uint8_t bg;
                if (find_bg(x + c, y + r, &bg)) put2(o, pitch4, x + c, y + r, g_lut[bg]);
            }
}
static void row_colours(int x, int y, const uint8_t *bm, uint8_t *rowc)
{
    int r, c, d, have[8] = {0};
    for (r = 0; r < 8; r++)
        for (c = 0; c < 8; c++)
            if ((bm[r] & (0x80 >> c)) && y + r < SH && x + c < SW) { rowc[r] = g_F[y + r][x + c]; have[r] = 1; break; }
    for (r = 0; r < 8; r++) {
        if (have[r]) continue;
        rowc[r] = 0;
        for (d = 1; d < 8; d++) {
            if (r - d >= 0 && have[r - d]) { rowc[r] = rowc[r - d]; break; }
            if (r + d < 8 && have[r + d]) { rowc[r] = rowc[r + d]; break; }
        }
    }
}
/* 12 ドットの字の、8 ドットの枠（出力で 16 ドット）の中での位置 */
#define OX12 2
#define OY12 2
/* 12 ドットの字を出力の (ox, oy) に描く。色は行ごと（rowc は拡大前の 8 行の色、NULL なら col 1 色） */
static void draw12(uint32_t *o, uint32_t pitch4, int ox, int oy, const uint8_t *h, const uint8_t *rowc, uint8_t col)
{
    int R, X;
    for (R = 0; R < 12; R++) {
        int yy = oy + R, gr = (OY12 + R) / 2;
        uint16_t bits = ((const uint16_t*)h)[R];
        uint32_t cv, *line;
        if (!bits || yy < 0) continue;
        if (yy >= 2 * SH) break;
        if (gr > 7) gr = 7;
        cv = g_lut[rowc ? rowc[gr] : col];
        line = o + yy * pitch4;
        for (X = 0; X < 12; X++)
            if ((bits & (0x8000 >> X)) && ox + X >= 0 && ox + X < 2 * SW) line[ox + X] = cv;
    }
}
/* 影・縁取り: 同じ字が 1 点ずれた所（8 方向）にも描かれていて、上の字に隠れていない点が 1 色なら、その字の影 */
typedef struct { uint16_t vi; int8_t dx, dy; uint8_t col; } shadow_t;
#define MAXSH 8000
static shadow_t g_sh[MAXSH];
static int g_nsh;
static uint8_t g_nsh_of[MAXVIS];
static int rec_has(int x, int y, uint16_t v)
{
    int p, k;
    if (x < 0 || y < 0 || x >= SW || y >= SH) return 0;
    p = y * SW + x;
    for (k = 0; k < NREC; k++) if (g_rec[p][k] == v) return 1;
    return 0;
}
static void hires_frame(uint32_t *o, uint32_t pitch4)
{
    int i, k, x, y;
    memcpy(g_F, (const void*)(uintptr_t)A_SRCCACHE, sizeof g_F);
    g_lut = (const uint32_t*)(uintptr_t)A_LUT;
    g_nvis = 0;
    for (i = 0; i < g_nact; i++) {
        int p = g_act[i];
        x = p % SW; y = p / SW;
        for (k = 0; k < NREC && g_rec[p][k]; k++) {
            int g = g_rec[p][k] - 1;
            if (test_glyph(x, y, glyph_bm(g), 0)) {
                if (g_nvis < MAXVIS) { g_vis[g_nvis].x = (int16_t)x; g_vis[g_nvis].y = (int16_t)y; g_vis[g_nvis].g = (uint16_t)g; g_nvis++; }
                break;
            }
        }
    }
    for (i = 0; i < g_nvis; i++) claim_at(g_vis[i].x, g_vis[i].y, glyph_bm(g_vis[i].g), 1, 0);
    /* 影・縁取り */
    g_nsh = 0;
    for (i = 0; i < g_nvis; i++) {
        const vis_t *g = &g_vis[i];
        const uint8_t *bm = glyph_bm(g->g);
        uint16_t v = (uint16_t)(g->g + 1);
        int dx, dy, r, c, cnt = 0, mainc = -1;
        for (r = 0; r < 8 && mainc < 0; r++)
            for (c = 0; c < 8; c++)
                if ((bm[r] & (0x80 >> c)) && g->y + r < SH && g->x + c < SW) { mainc = g_F[g->y + r][g->x + c]; break; }
        for (dy = -1; dy <= 1; dy++)
            for (dx = -1; dx <= 1; dx++) {
                int s = -1, ok = 1, n = 0;
                if ((!dx && !dy) || !rec_has(g->x + dx, g->y + dy, v) || g_nsh >= MAXSH) continue;
                for (r = 0; r < 8 && ok; r++)
                    for (c = 0; c < 8; c++) {
                        int X = g->x + c + dx, Y = g->y + r + dy;
                        if (!(bm[r] & (0x80 >> c)) || X < 0 || Y < 0 || X >= SW || Y >= SH) continue;
                        if (g_claim[Y][X] == 1) continue;
                        if (s < 0) s = g_F[Y][X];
                        else if (g_F[Y][X] != s) { ok = 0; break; }
                        n++;
                    }
                if (!ok || n < 2 || s == mainc) continue;
                g_sh[g_nsh].vi = (uint16_t)i; g_sh[g_nsh].dx = (int8_t)dx; g_sh[g_nsh].dy = (int8_t)dy; g_sh[g_nsh].col = (uint8_t)s;
                g_nsh++; cnt++;
            }
        g_nsh_of[i] = (uint8_t)cnt;
    }
    for (i = 0; i < g_nsh; i++) {
        const vis_t *g = &g_vis[g_sh[i].vi];
        claim_at(g->x + g_sh[i].dx, g->y + g_sh[i].dy, glyph_bm(g->g), 2, 1);
    }
    for (i = 0; i < g_nvis; i++) row_colours(g_vis[i].x, g_vis[i].y, glyph_bm(g_vis[i].g), g_rowc[i]);
    /* 8 ドットの字を地の色で消す（12 ドットの字形があるものだけ） */
    for (i = 0; i < g_nvis; i++)
        if (glyph12(g_vis[i].g)) erase_at(o, pitch4, g_vis[i].x, g_vis[i].y, glyph_bm(g_vis[i].g));
    for (i = 0; i < g_nsh; i++) {
        const vis_t *g = &g_vis[g_sh[i].vi];
        if (glyph12(g->g)) erase_at(o, pitch4, g->x + g_sh[i].dx, g->y + g_sh[i].dy, glyph_bm(g->g));
    }
    /* 12 ドットの字を描く（影、字の順）。縁取り（影が 3 つ以上）は 1 点、影は 2 点ずらす */
    for (i = 0; i < g_nsh; i++) {
        const vis_t *g = &g_vis[g_sh[i].vi];
        const uint8_t *h = glyph12(g->g);
        int sc = g_nsh_of[g_sh[i].vi] >= 3 ? 1 : 2;
        if (h) draw12(o, pitch4, 2 * g->x + OX12 + g_sh[i].dx * sc, 2 * g->y + OY12 + g_sh[i].dy * sc, h, NULL, g_sh[i].col);
    }
    for (i = 0; i < g_nvis; i++) {
        const vis_t *g = &g_vis[i];
        const uint8_t *h = glyph12(g->g);
        if (h) draw12(o, pitch4, 2 * g->x + OX12, 2 * g->y + OY12, h, g_rowc[i], 0);
    }
    for (i = 0; i < g_nsh; i++) {
        const vis_t *g = &g_vis[g_sh[i].vi];
        claim_at(g->x + g_sh[i].dx, g->y + g_sh[i].dy, glyph_bm(g->g), 0, 0);
    }
    for (i = 0; i < g_nvis; i++) claim_at(g_vis[i].x, g_vis[i].y, glyph_bm(g_vis[i].g), 0, 0);
}
static uint32_t __cdecl my_gstart(uint8_t **pix, uint32_t *pitch)
{
    uint32_t r = real_gstart(pix, pitch);
    if (r & 0xff) { g_fbuf = *pix; g_fpitch = *pitch; } else g_fbuf = NULL;
    return r;
}
static void __cdecl my_gend(const uint16_t *changed)
{
    int ok = changed && g_fbuf && changed[0] == 0 && changed[1] == 2 * SH && g_fpitch >= 2 * SW * 4 && !(g_fpitch & 3) &&
             *(const uint32_t*)(uintptr_t)A_INMODE == 0 && *(const uint32_t*)(uintptr_t)A_CACHEPITCH == SW;
    if (ok) {
        uint32_t lh = *(const uint32_t*)(uintptr_t)A_LINEHANDLER;
        ok = lh == A_N2X_L || lh == A_N2X_R;
    }
#ifdef DK_TEST
    if (g_nohi) ok = 0;
#endif
    if (ok) hires_frame((uint32_t*)g_fbuf, g_fpitch / 4);
#ifdef DK_TEST
    {   /* tools/win.py glshot: dump.req があれば出力の画面（640x400、32 ビット）を out.bin に書く */
        char rq[MAX_PATH], ob[MAX_PATH];
        FILE *f;
        wsprintfA(rq, "%s\\dump.req", g_dir);
        if (g_fbuf && g_fpitch >= 2560 && GetFileAttributesA(rq) != INVALID_FILE_ATTRIBUTES) {
            wsprintfA(ob, "%s\\out.bin", g_dir);
            if ((f = fopen(ob, "wb")) != NULL) {
                int yy;
                for (yy = 0; yy < 400; yy++) fwrite(g_fbuf + yy * g_fpitch, 4, 640, f);
                fclose(f);
            }
            DeleteFileA(rq);
        }
    }
    {
        static int nf;
        if ((nf++ % 700) == 0) dbg("frame %d: changed %d,%d buf %p pitch %u inmode %u cpitch %u lh %08x act %d vis %d sh %d\n", nf,
                                    changed ? changed[0] : -1, changed ? changed[1] : -1, g_fbuf, g_fpitch,
                                    *(const uint32_t*)(uintptr_t)A_INMODE, *(const uint32_t*)(uintptr_t)A_CACHEPITCH,
                                    *(const uint32_t*)(uintptr_t)A_LINEHANDLER, g_nact, g_nvis, g_nsh);
    }
#endif
    g_fbuf = NULL;
    *(volatile uint8_t*)(uintptr_t)A_CLRCACHE = 1;
    real_gend(changed);
}
/* DOSBox の中の GFX_StartUpdate / GFX_EndUpdate を呼ぶところ（call rel32）を、ここの関数へ向け直す */
static int redirect_calls(uint32_t target, const void *fn)
{
    uint8_t *base = (uint8_t*)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS *nh = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nh);
    int i, n = 0;
    for (i = 0; i < nh->FileHeader.NumberOfSections; i++, sh++) {
        uint8_t *p = base + sh->VirtualAddress;
        uint32_t len = sh->Misc.VirtualSize, k;
        if (!(sh->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        for (k = 0; k + 5 <= len; k++) {
            uint32_t at;
            if (p[k] != 0xe8) continue;
            at = (uint32_t)(uintptr_t)(p + k);
            if (at + 5 + (uint32_t)*(int32_t*)(p + k + 1) == target) {
                DWORD old;
                VirtualProtect(p + k + 1, 4, PAGE_EXECUTE_READWRITE, &old);
                *(int32_t*)(p + k + 1) = (int32_t)((uint32_t)(uintptr_t)fn - (at + 5));
                VirtualProtect(p + k + 1, 4, old, &old);
                n++;
                k += 4;
            }
        }
    }
    return n;
}
static void hires_init(void)
{
    static const uint8_t PS[] = {0x80, 0x3d, 0xb1, 0x5a, 0x2a, 0x02, 0x00}, PE[] = {0x80, 0x3d, 0xb2, 0x5a, 0x2a, 0x02, 0x00};
    int a, b;
    if (!g_hi) return;
    static const char N2X[] = "Normal2x";
    if (memcmp((const void*)(uintptr_t)A_GSTART, PS, sizeof PS) || memcmp((const void*)(uintptr_t)A_GEND, PE, sizeof PE) ||
        memcmp(*(const char *const *)(uintptr_t)0x5fd1d8u, N2X, sizeof N2X) ||               /* 拡大の表の Normal2x */
        ((const uint32_t*)(uintptr_t)0x5fd1e8u)[3] != A_N2X_L || ((const uint32_t*)(uintptr_t)0x5fd238u)[3] != A_N2X_R) {
        dbg("hires: prologue mismatch\n");
        return;
    }
    real_gstart = (gstart_t)(uintptr_t)A_GSTART;
    real_gend = (gend_t)(uintptr_t)A_GEND;
    a = redirect_calls(A_GSTART, (const void*)my_gstart);
    b = redirect_calls(A_GEND, (const void*)my_gend);
    dbg("hires: %d start / %d end calls redirected\n", a, b);
    g_hires = a > 0 && b > 0;
}
