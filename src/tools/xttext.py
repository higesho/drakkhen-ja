# *.?XT（圧縮なし）の文字列: 先頭 BE u16 のオフセット表、各項目 = 5 バイトの頭（幅?, 行数, x, y, 0）+ 0 終わりの行
import os, struct
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))


def xt_entries(fn):
    d = open(os.path.join(ROOT, 'orig', 'game', fn), 'rb').read()
    n = struct.unpack('>H', d[0:2])[0] // 2
    offs = [struct.unpack('>H', d[2 * i:2 * i + 2])[0] for i in range(n)] + [len(d)]
    out = []
    for i in range(n):
        e = d[offs[i]:offs[i + 1]]
        lines = e[5:].split(b'\0')
        k = e[1]
        out.append({'i': i, 'hdr': list(e[:5]), 'lines': [l.decode('latin-1') for l in lines[:k]], 'rest': [l.decode('latin-1') for l in lines[k:] if l]})
    return out


if __name__ == '__main__':
    import sys
    for fn in ('0.1XT', '1.1XT', '2.1XT'):
        es = xt_entries(fn)
        print('==', fn, len(es), sum(len(e['lines']) for e in es), max(max(len(l) for l in e['lines']) for e in es))
        for e in es:
            if e['rest'] or len(e['lines']) != e['hdr'][1]: print('  odd', e['i'], e['hdr'], e['rest'])
        if len(sys.argv) > 1:
            for e in es: print(e['i'], e['hdr'], e['lines'])
