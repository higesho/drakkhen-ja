# REG.7C1 の 6 項目から文字列表を取り出す。
# 文字列の領域（先頭は 0 の 1 バイト）の直前に、小さいエンディアンの u16 オフセット表 [0, 1, ...] がある。
import struct, sys, os
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
sys.path.insert(0, os.path.dirname(__file__))
import cc


def find_table(d):
    for t in range(0, len(d) - 8):
        if d[t:t + 4] != b'\x00\x00\x01\x00':
            continue
        k = t
        offs = []
        while k + 2 <= len(d):
            o = struct.unpack_from('<H', d, k)[0]
            if offs and o <= offs[-1]:
                break
            offs.append(o)
            k += 2
        # 表の長さ m: 表のすぐ後が文字列の領域（先頭 0、次が文字）
        for m in range(len(offs), 9, -1):
            base = t + 2 * m
            if base + offs[m - 1] >= len(d) or d[base] != 0 or not (0x20 <= d[base + 1] < 0x7f):
                continue
            if all(d[base + o - 1] == 0 for o in offs[1:m]):
                return t, m, base, offs[:m]
    return None


def reg_strings(path=None):
    d = open(path or os.path.join(ROOT, 'orig', 'game', 'REG.7C1'), 'rb').read()
    res = []
    for i, (p, pk, un) in enumerate(cc.entries(d)):
        u = cc.unpack_entry(d, p, pk, un)
        t, n, base, offs = find_table(u)
        strs = []
        for o in offs:
            e = u.index(b'\0', base + o)
            strs.append(u[base + o:e].decode('latin-1'))
        res.append(dict(entry=i, table=t, base=base, n=n, end=u.index(b'\0', base + offs[-1]) + 1, size=len(u), strs=strs))
    return res


if __name__ == '__main__':
    for r in reg_strings():
        print(r['entry'], hex(r['table']), r['n'], hex(r['base']), hex(r['end']), hex(r['size']), r['strs'][:3])
