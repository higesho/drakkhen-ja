# Drakkhen の圧縮コンテナ（*.CC1, *.?C1, *.?C0）を読む / 展開する（DRAKKHEN.COM 0x0a8d の移植）
#   python tools/cc.py list FILE
#   python tools/cc.py unpack FILE OUTDIR
import sys, os, struct

def bpe(src, pos=0):
    out = bytearray()
    while True:
        n, more, ln = src[pos], src[pos + 1], struct.unpack_from('<H', src, pos + 2)[0]
        pos += 4
        if n == 0:
            out += src[pos:pos + ln]; pos += ln
        else:
            A = [0] + list(src[pos:pos + n]); pos += n
            L = [0] + list(src[pos:pos + n]); pos += n
            R = [0] + list(src[pos:pos + n]); pos += n
            H = [0] * 256; NX = [0] * (n + 1)
            for i in range(1, n + 1):
                NX[i] = H[A[i]]; H[A[i]] = i
            def pick(c, parent):
                i = H[c]
                if i == 0: return 0
                if parent > i: return i
                i = NX[i]
                while i:
                    if i < parent: return i
                    i = NX[i]
                return 0
            for k in range(ln):
                c = src[pos]; pos += 1
                if H[c] == 0:
                    out.append(c); continue
                st = [(L[H[c]], H[c]), (R[H[c]], H[c])][::-1]
                # 深さ優先: 左から
                stack = [(R[H[c]], H[c]), (L[H[c]], H[c])]
                while stack:
                    b, par = stack.pop()
                    i = pick(b, par)
                    if i == 0: out.append(b)
                    else:
                        stack.append((R[i], i)); stack.append((L[i], i))
        if not more: break
    return bytes(out), pos

def entries(d):
    n = struct.unpack_from('>H', d, 0)[0]
    offs = struct.unpack_from('>%dI' % n, d, 2)
    base = 2 + 4 * n
    res = []
    for o in offs:
        p = base + o
        pk, un = struct.unpack_from('>II', d, p)
        res.append((p, pk, un))
    return res

def unpack_entry(d, p, pk, un):
    out, end = bpe(d, p + 8)
    return out

if __name__ == '__main__':
    c = sys.argv[1]
    d = open(sys.argv[2], 'rb').read()
    if c == 'list':
        for i, (p, pk, un) in enumerate(entries(d)):
            out = unpack_entry(d, p, pk, un)
            print(i, hex(p), pk, un, len(out), 'OK' if len(out) == un else 'SIZE?')
    elif c == 'unpack':
        os.makedirs(sys.argv[3], exist_ok=True)
        bn = os.path.basename(sys.argv[2])
        for i, (p, pk, un) in enumerate(entries(d)):
            out = unpack_entry(d, p, pk, un)
            open(os.path.join(sys.argv[3], '%s.%02d' % (bn, i)), 'wb').write(out)
