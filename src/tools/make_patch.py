# 訳と字形をまとめて build/patch.bin を作る（DLL のリソースになる）
#   'G' 字形（美咲 8x8）  'H' 12 ドットの字形（東雲 12）  'T' 完全一致の訳  'C' 前の行つきの訳（メッセージ欄の続きの行）  'P' %s/%d の雛形
# 日本語はゲームの文字列の中で 2 バイト（0x80|g>>7, 0x80|g&0x7f、g = 字形の番号）で表す。半角はそのまま。
import os, sys, json, struct, re, glob, zlib
sys.path.insert(0, os.path.dirname(__file__))
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
T = lambda *p: os.path.join(ROOT, *p)
LINE_MAX = 17          # メッセージ欄の 1 行（全角の字数）
BOX_W = 142            # メッセージ欄の幅（ドット）


def bdf(path):
    g, cur, rows, bbx, asc, dw = {}, None, None, None, 7, 8
    for line in open(path, encoding='latin1'):
        t = line.split()
        if not t: continue
        if t[0] == 'FONT_ASCENT': asc = int(t[1])
        elif t[0] == 'ENCODING': cur = int(t[1])
        elif t[0] == 'DWIDTH': dw = int(t[1])
        elif t[0] == 'BBX': bbx = list(map(int, t[1:5]))
        elif t[0] == 'BITMAP': rows = []
        elif t[0] == 'ENDCHAR':
            w, h, ox, oy = bbx
            top = asc - (oy + h)
            fr = [0] * 8
            for i, r in enumerate(rows):
                y = top + i
                if 0 <= y < 8: fr[y] = (int(r[:2], 16) >> ox) & 0xff
            g[cur] = (bytes(fr), dw)
            rows = None
        elif rows is not None:
            rows.append(t[0])
    return g


# 東雲 12（JIS の符号）: {文字: 12 行（各 12 ビット、左詰め 16 ビット）}
ALIAS12 = {'～': ('〜',), '－': ('−',), '—': ('―',), '‖': ('∥',), '¢': ('￠',), '£': ('￡',), '¬': ('￢',)}
def shnm12(path):
    f, cur, rows = {}, None, None
    for line in open(path, encoding='latin1'):
        if line.startswith('ENCODING'): cur = int(line.split()[1])
        elif line.startswith('BITMAP'): rows = []
        elif line.startswith('ENDCHAR'):
            try: f[bytes([(cur >> 8) | 0x80, (cur & 0xff) | 0x80]).decode('euc_jp')] = (rows + [0] * 12)[:12]
            except Exception: pass
            rows = None
        elif rows is not None: rows.append(int(line.strip(), 16))
    return f


def fnv64(b):
    h = 14695981039346656037
    for c in b: h = ((h ^ c) * 1099511628211) & 0xffffffffffffffff
    return h


# 半角のまま描く字（ゲームのフォントにある字）
def norm(s):
    out = []
    for ch in s:
        o = ord(ch)
        if 0xff01 <= o <= 0xff5e and (ch.isalnum() or ch in '％'):   # 全角英数は半角に（ゲームの字で描く）
            ch = chr(o - 0xfee0)
        if ch == '...':
            ch = '…'
        out.append(ch)
    return re.sub('…+', '…', ''.join(out).replace('...', '…')).replace('！ ', '！').replace('？ ', '？').replace('　', '').strip()


KIN_HEAD = set('、。，．）」』！？ー…ぁぃぅぇぉっゃゅょァィゥェォッャュョ・：')
KIN_TAIL = set('（「『')


def width_of(s):
    return sum(8 if ord(c) >= 0x80 else 4 for c in s)   # 目安（半角はゲームの字で 3〜6 ドット）


def kind(ch):
    o = ord(ch)
    if 0x30a0 <= o <= 0x30ff or ch == 'ー': return 'K'
    if 0x4e00 <= o <= 0x9fff or ch in '々〆': return 'H'
    if 0x3040 <= o <= 0x309f: return 'h'
    if o < 0x80: return 'a'
    return 'o'


def split_lines(s, n, maxc=LINE_MAX):
    """訳文 s を n 行（各 maxc 全角字まで）に分ける。行の幅をそろえ、句読点の後で切るのを好む。行頭禁則あり"""
    s = s.strip()
    if n <= 1:
        return [s]
    units = [m.group() for m in re.finditer(r'[ -~]+|.', s)]   # 半角の並びは分けない
    W = [sum(1 if ord(c) >= 0x80 else 0.5 for c in u) for u in units]
    m = len(units)
    pre = [0]
    for w in W: pre.append(pre[-1] + w)
    total = pre[-1]
    ideal = total / n
    INF = float('inf')
    best = {}
    def cost(i, j):        # units[i:j] を 1 行に
        w = pre[j] - pre[i]
        if w > maxc: return INF
        if j < m and units[j][0] in KIN_HEAD: return INF
        if i < j and units[j - 1][-1] in KIN_TAIL: return INF
        c = (w - ideal) ** 2 * 0.3
        if j < m:
            a, b = units[j - 1][-1], units[j][0]
            if a in '、。！？…」': c -= 6
            elif kind(a) == kind(b) and kind(a) in ('K', 'H'): c += 25     # カタカナ語・漢字の熟語の途中
            elif kind(a) == 'h' and kind(b) != 'h': c -= 2                # 助詞の後
            elif kind(a) == 'h' and kind(b) == 'h': c += 6
        return c
    from functools import lru_cache
    @lru_cache(None)
    def f(i, k):           # units[i:] を k 行に
        if k == 1:
            c = cost(i, m)
            return (c, (m,))
        res = (INF, ())
        for j in range(i, m + 1):
            c = cost(i, j)
            if c == INF:
                if pre[j] - pre[i] > maxc: break
                continue
            r = f(j, k - 1)
            if c + r[0] < res[0]: res = (c + r[0], (j,) + r[1])
        return res
    c, cuts = f(0, n)
    if c == INF:
        raise ValueError('does not fit in %d lines: %s' % (n, s))
    out, i = [], 0
    for j in cuts:
        out.append(''.join(units[i:j]).strip()); i = j
    return out


def wrap(s, maxc):
    """段落 s を幅 maxc（全角字数）で、できるだけ少ない行に分ける"""
    w = sum(1 if ord(c) >= 0x80 else 0.75 for c in s)
    n = max(1, int(-(-w // maxc)))
    while True:
        try:
            return split_lines(s, n, maxc)
        except ValueError:
            n += 1
            if n > 60: raise


def bad_breaks(lines):
    n = 0
    for a, b in zip(lines, lines[1:]):
        if a and b and kind(a[-1]) == kind(b[0]) and kind(a[-1]) in ('K', 'H'): n += 1
    return n


def px_of(line):
    return sum(8 if ord(c) >= 0x80 else 6 for c in line)


# 吹き出しの箱: 頭 = (幅/2, 行数, x, y, 色)。箱は x-6 .. x+幅+4、y-3 .. y+8*行数+3（3D の視界 x 64..319, y 0..130 の中）
VIEW = (72, 312, 5, 125)


def xt_layout(fn_digit, e, ja):
    hdr = e['hdr']
    paras = [norm(p) for p in ja.split('\n')]
    if fn_digit == '0' and e['i'] == 92:        # 最後の言葉（行の形をそのまま）
        lines = paras
        return [hdr[0], len(lines), hdr[2], hdr[3], hdr[4]], lines
    if fn_digit == '1':                          # 手紙: x = 191-幅/2.. の中央寄せ、行は 7 ドット間隔で y=68 中心（頭の x, y は使われない）
        x0, x1, y0, y1 = 0, 200, 0, 8 * 13
    else:
        x0, x1, y0, y1 = VIEW
    cx = hdr[2] + hdr[0]
    c_min = max(4, min(hdr[0] * 2 // 8, (x1 - x0) // 8))
    c_max = (x1 - x0) // 8
    cand = []
    for c in range(c_min, c_max + 1):
        lines = []
        for p in paras:
            lines += wrap(p, c) if p else ['']
        if 8 * len(lines) <= y1 - y0: cand.append(lines)
    if not cand: raise ValueError('does not fit: %s%d' % (fn_digit, e['i']))
    lines = None
    for extra in (0, 1, 2, 99):        # 元の行数に近い、いちばん狭い箱
        ok = [l for l in cand if len(l) <= hdr[1] + extra]
        if ok:
            good = [l for l in ok[:5] if not bad_breaks(l)]
            lines = good[0] if good else ok[0]
            break
    w2 = (max(px_of(l) for l in lines) + 1) // 2
    x = hdr[2] if fn_digit == '1' else min(max(cx - w2, x0), x1 - 2 * w2)
    y = hdr[3] if fn_digit == '1' else min(max(hdr[3], y0), y1 - 8 * len(lines))
    return [w2, len(lines), x, y, hdr[4]], lines


def main():
    units = json.load(open(T('text', 'units.json'), encoding='utf-8'))
    ja = {}
    for f in sorted(glob.glob(T('text', 'ja', '*.json'))):
        ja.update(json.load(open(f, encoding='utf-8')))
    fixes = json.load(open(T('text', 'fixes.json'), encoding='utf-8')) if os.path.exists(T('text', 'fixes.json')) else {}
    for k, v in fixes.items():
        if not k.startswith('_'): ja[k] = v
    # 同じ英文の REG の束は 1 つだけ訳してある
    by_en = {}
    for x in units['reg']:
        if x['id'] in ja: by_en.setdefault(x['en'], ja[x['id']])

    exact = {}          # en bytes -> ja str
    ctx = {}            # (prev en bytes, en bytes) -> ja str
    over = []
    for x in units['exe']:
        if x['id'] in ja and ja[x['id']]:
            j = norm(ja[x['id']])
            en = x['en']
            if en.startswith(' ') and en.strip():     # 先頭の空白 = 欄の中で中央に
                pad = max(0, (BOX_W - width_of(j)) // 2 // 3)
                j = ' ' * pad + j
            exact[en.encode('latin-1')] = j
    for x in units['reg']:
        j = ja.get(x['id']) or by_en.get(x['en'])
        if j is None: continue
        nb = [k for k, l in enumerate(x['lines']) if l.strip()]     # 空行は訳を割り振らない
        if not nb: continue
        try:
            parts = split_lines(norm(j), len(nb))
        except ValueError as e:
            over.append((x['id'], str(e))); continue
        for k, p in zip(nb, parts):
            en = x['lines'][k]
            if sum(1 if ord(c) >= 0x80 else 0.5 for c in p) > LINE_MAX + 0.5: over.append((x['id'], p))
            enb = en.encode('latin-1')
            if k == nb[0]:
                exact.setdefault(enb, p)
            if k > 0:
                ctx[(x['lines'][k - 1].encode('latin-1'), enb)] = p
    for k in [k for k, v in exact.items() if not k.strip() or k.decode('latin-1').strip() == v.strip()]:
        del exact[k]
    if os.path.exists(T('text', 'extra.json')):
        for x in json.load(open(T('text', 'extra.json'), encoding='utf-8')):
            exact[x['en'].encode('latin-1')] = norm(x['ja'])
    patterns = []
    if os.path.exists(T('text', 'patterns.json')):
        for x in json.load(open(T('text', 'patterns.json'), encoding='utf-8')):
            patterns.append((x['en'].encode('latin-1'), norm(x['ja'])))

    # 吹き出し（0/1/2.?XT）: 訳のある項目を組み直す
    import xttext
    xt = {}
    for d in '012':
        ents = []
        for e in xttext.xt_entries(d + '.1XT'):
            j = ja.get('x%s_%02d' % (d, e['i']))
            if j:
                try:
                    ents.append(xt_layout(d, e, j))
                except ValueError as ex:
                    over.append(('x%s_%02d' % (d, e['i']), str(ex))); ents.append((e['hdr'], e['lines']))
            else:
                ents.append((e['hdr'], e['lines']))
        xt[d] = ents

    # 字形
    font = bdf(T('font', 'misaki_gothic_2nd.bdf'))
    chars = set()
    for j in list(exact.values()) + list(ctx.values()) + [p[1] for p in patterns] + [l for d in xt.values() for h, ls in d for l in ls]:
        chars.update(c for c in j if ord(c) >= 0x80)
    chars.update('（答え：）')
    chars = sorted(chars)
    miss = [c for c in chars if ord(c) not in font]
    if miss: print('no glyph:', ''.join(miss))
    chars = [c for c in chars if ord(c) in font]
    gidx = {c: i for i, c in enumerate(chars)}

    def enc(s):
        b = bytearray()
        for c in s:
            o = ord(c)
            if o < 0x80:
                b.append(o)
            elif c in gidx:
                g = gidx[c]
                b += bytes([0x80 | (g >> 7), 0x80 | (g & 0x7f)])
            else:
                b += b'?'
        return bytes(b)

    def sect(tag, data): return tag.encode() + struct.pack('<I', len(data)) + data
    gb = struct.pack('<I', len(chars))
    for c in chars:
        bits, dw = font[ord(c)]
        fl = (1 if c in KIN_HEAD else 0) | (2 if c in KIN_TAIL else 0)
        gb += struct.pack('<HBB', ord(c), fl, 0) + bits
    tb = struct.pack('<I', len(exact))
    for en, j in sorted(exact.items()):
        e = enc(j)
        tb += struct.pack('<QH', fnv64(en), len(e)) + e
    cb = struct.pack('<I', len(ctx))
    for (pv, en), j in sorted(ctx.items()):
        e = enc(j)
        cb += struct.pack('<QQH', fnv64(pv), fnv64(en), len(e)) + e
    pb = struct.pack('<I', len(patterns))
    for en, j in patterns:
        e = enc(j.replace('{1}', '\x01').replace('{2}', '\x02').replace('{3}', '\x03'))
        pb += struct.pack('<HH', len(en), len(e)) + en + e
    xb = struct.pack('<I', 3)
    for d in '012':
        n = len(xt[d])
        datas = [bytes(h) + b''.join(enc(l) + bytes(1) for l in ls) for h, ls in xt[d]]
        tab, off = b'', 2 * n
        for x in datas:
            tab += struct.pack('>H', off); off += len(x)
        f = tab + b''.join(datas)
        assert len(f) < 0x10000
        for k, x in enumerate(datas):
            if len(x) > 0x320 and not (d == '0' and k == 92): over.append(('x%s_%02d' % (d, k), 'entry > 800 bytes'))
        xb += bytes([int(d)]) + struct.pack('<I', len(f)) + f
        open(T('build', 'xt%s.bin' % d), 'wb').write(f) if os.path.isdir(T('build')) else None
    # 12 ドット（東雲 12）: 字形の番号の順に {u16 有無, u16 行[12]}（DOSBox の 2 倍の画面に描き直す）
    f12 = shnm12(T('font', 'shnmk12.bdf'))
    hb = struct.pack('<I', len(chars))
    no12 = []
    for c in chars:
        rows = next((f12[a] for a in (c,) + ALIAS12.get(c, ()) if a in f12), None)
        if rows is None: no12.append(c); hb += bytes(26)
        else: hb += struct.pack('<13H', 1, *rows)
    if no12: print('no 12px glyph:', ''.join(no12))
    body = sect('G', gb) + sect('T', tb) + sect('C', cb) + sect('P', pb) + sect('X', xb) + sect('H', hb)
    blob = b'DKJ1' + struct.pack('<I', 6) + body
    os.makedirs(T('build'), exist_ok=True)
    open(T('build', 'patch.bin'), 'wb').write(blob)
    long_exe = [(en, j) for en, j in exact.items() if len(enc(j)) > 39]
    print('exact', len(exact), 'ctx', len(ctx), 'patterns', len(patterns), 'glyphs', len(chars), 'bytes', len(blob), 'crc %08X' % zlib.crc32(blob))
    for o in over: print('over:', o)
    for o in long_exe: print('long(>39 bytes):', o)
    xtv = {}
    for d in '012':
        for k, (h, ls) in enumerate(xt[d]): xtv['x%s_%02d' % (d, k)] = [list(h)] + ls
    json.dump({'xt': xtv}, open(T('build', 'xt_layout.json'), 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
    json.dump({'exact': {k.decode('latin-1'): v for k, v in exact.items()},
               'ctx': {k[0].decode('latin-1') + ' || ' + k[1].decode('latin-1'): v for k, v in ctx.items()}},
              open(T('build', 'table.json'), 'w', encoding='utf-8'), ensure_ascii=False, indent=1)


if __name__ == '__main__':
    main()
