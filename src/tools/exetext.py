# DRAKM.CC1 の 2 つの EXE（00 = キャラクター作成, 01 = ゲーム本体）から表示に使いそうな文字列を取り出す
import re, sys, os, struct
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
sys.path.insert(0, os.path.dirname(__file__))
import cc

SKIP = re.compile(r'(\.[0-9a-z]{2,3}$)|Turbo-C|Borland|scanf|floating|\(null\)|0123456789|Divide error|Abnormal program|^[^a-zA-Z]*$')


def exe_images(path=None):
    d = open(path or os.path.join(ROOT, 'orig', 'game', 'DRAKM.CC1'), 'rb').read()
    res = []
    for i, (p, pk, un) in enumerate(cc.entries(d)):
        res.append(cc.unpack_entry(d, p, pk, un))
    return res


def strings(img):
    out = []
    for m in re.finditer(rb'(?<=\x00)[\x20-\x7e]{2,}(?=\x00)', img):
        s = m.group().decode('latin-1')
        if SKIP.search(s):
            continue
        if not re.search(r'[A-Za-z]{2}', s):
            continue
        out.append((m.start(), s))
    return out


if __name__ == '__main__':
    for k, img in enumerate(exe_images()):
        ss = strings(img)
        print('== exe', k, len(ss))
        for a, s in ss:
            print('%05x %r' % (a, s))
