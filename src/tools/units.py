# 訳す単位を作る: text/units.json と text/chunks/*.json
#   EXE の文字列（00 = キャラクター作成, 01 = ゲーム本体）と REG.7C1 の会話（行の束 = 文のまとまり）
#   REG の束は「行末が . ! ? : ; で終わるまで」を 1 単位とし、訳はこちらで元の行数に割り振る。
import os, sys, json, re
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
sys.path.insert(0, os.path.dirname(__file__))
import regtext, exetext

LINE_MAX = 17          # メッセージ欄の 1 行の全角字数

# 訳さない EXE の文字列（ファイル名・内部の略号・作者名・キー配列など）
SKIP_RE = re.compile(r'^(drk\d|drksv|game\.\dAL|end\.\dAL|intro\.\dC1|IFGM|IEOE12|BIDON BIDON|nx|OK|tR="| tB=|jeu:|salle:|'
                     r'AZERTYUIOP|QSDFGHJKLM|WXCVBN|U+|DMNR.*|[A-Z][a-z]{2}|BBCar|La |DrM|DrG|DrP|DrD|bat|save|'
                     r'[A-Z]{3}|.*SALMERON|.*HENNEBOIS|.*INFOGRAMES 1990)$')
NAMES = {'Stephane BAUDET', 'Richard BOTTET', 'Michel ROYER', 'Laurent SALMERON', 'Marcela Froideval', 'Dominique GIROU',
         'Frederic BASCOU', 'Frederic MENTZEN', 'Charles CALLET'}
# 連結に使う断片（雛形で訳す）
FRAGMENTS = {'greets you', 'Oh you,', 'loses his protection', 'is now at level', 'and ', 'sees', 'finds', 'jade coins',
             'receives', 'inflicts', 'damage points', 'gets ', ' Hit points', 'has been poisoned', 'poisoned', 'is protected',
             'by a magic field', 'is no longer protected', 'cures the group', 'invokes the thunder', 'I will buy it for ',
             'Price: ', ' Jades.', 'Qty: ', 'are not in the same room', 'there is nobody', 'mighty warrior',
             'great among the greats', 'sublime splendour', 'right now...'}


def standalone(s):
    # 句読点で終わらないが 1 行で完結する行（呪文の詠唱・「You see」の後に物の名前が別に出る）
    return s in ('You see',) or s.startswith('Hak')


def exe_note(k, s):
    if s in FRAGMENTS:
        return 'fragment joined with a character name or number into one message line (e.g. "NIKKY receives" / "3 damage points")'
    if re.fullmatch(r'[A-Z]{4,7}', s):
        return 'spell name (short code shown in the spell list)'
    if s in ('Fighter', 'Scout', 'Magician', 'Priest', 'Amazon', 'Sorceress', 'Priestess'):
        return 'character class (male: Fighter/Scout/Magician/Priest, female: Amazon/Scout/Sorceress/Priestess)'
    if s in ('Woman', 'Man'):
        return 'sex of a character (character creation)'
    if s in ('spell book', 'sceptre', 'phial', 'ring', 'shoes', 'boots', 'mail coat', 'shirt', 'jacket', 'leather', 'cuirass',
             'robe', 'greave', 'helmet', 'buckler', 'shield', 'dagger', 'sword', 'sword lg', 'sabre', 'drags', 'rod',
             'bludgeon', 'arch', 'torch', 'key'):
        return 'item kind (short label; "sword lg" = long sword, "drags" = throwing weapon, "arch" = bow)'
    if s in ('Power', 'Invisibility', 'Acceleration', 'Understanding', 'Recuperation', 'Protection', 'Impalpability'):
        return 'magic effect name'
    if s in ('Strength', 'Dexterity', 'Constitution', 'Intelligence', 'Education', 'Luck', 'Level', 'Life points', 'Gold coins',
             'Magic', 'Prot:', 'Strgt', 'Dext:', 'Intel:', 'Const:', 'Educ:', 'XP', 'Hpt', 'Treasure', 'Name:', 'Name', 'Class', 'Ability'):
        return 'character sheet label (narrow column: keep it very short)'
    if s in ('CONCEPTION', 'SCENARIO', 'GRAPHICS', 'MUSIC and FX'):
        return 'credits heading'
    if 'DRAKKHEN' in s and len(s) < 30 and 'copy' not in s:
        return 'disk name request; keep "DRAKKHEN n" and "CHARACTERS" in English (they are disk labels)'
    return 'message / menu text (one line in a small box)'


def build():
    units = {'exe': [], 'reg': []}
    seen = {}
    for k, img in enumerate(exetext.exe_images()):
        for off, s in exetext.strings(img):
            if SKIP_RE.match(s) or s in NAMES:
                continue
            if s in seen:
                continue
            uid = 'e%d_%05x' % (k, off)
            seen[s] = uid
            units['exe'].append({'id': uid, 'en': s, 'note': exe_note(k, s), 'max': LINE_MAX if len(s) > 12 else max(2, (len(s.strip()) + 1) // 2 + 1)})
    for r in regtext.reg_strings():
        strs = r['strs']
        i = 1
        while i < len(strs):
            j = i
            while j < len(strs) - 1 and not standalone(strs[j]) and not re.search(r'[.!?:;]["\']?$', strs[j].rstrip()) and strs[j + 1] and not strs[j].isupper():
                j += 1
            lines = strs[i:j + 1]
            units['reg'].append({'id': 'r%d_%03d' % (r['entry'], i), 'lines': lines, 'en': ' '.join(l.strip() for l in lines),
                                 'n': len(lines), 'max': LINE_MAX * len(lines)})
            i = j + 1
    json.dump(units, open(os.path.join(ROOT, 'text', 'units.json'), 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
    return units


if __name__ == '__main__':
    u = build()
    print('exe', len(u['exe']), 'reg', len(u['reg']), 'reg lines', sum(x['n'] for x in u['reg']))
    # 訳す束: 同じ英文はまとめる（REG の 6 地域で同じ文が多い）
    out = os.path.join(ROOT, 'text', 'chunks')
    os.makedirs(out, exist_ok=True)
    regs = {}
    for x in u['reg']:
        regs.setdefault(x['en'], x)
    items = [{'id': x['id'], 'en': x['en'], 'note': 'dialogue / narration shown in the message box, %d line(s) of the original' % x['n'],
              'max': x['max']} for x in regs.values()]
    ex = [{'id': x['id'], 'en': x['en'], 'note': x['note'], 'max': x['max']} for x in u['exe']]
    json.dump(ex, open(os.path.join(out, 'exe.json'), 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
    h = (len(items) + 2) // 3
    for k in range(3):
        json.dump(items[k * h:(k + 1) * h], open(os.path.join(out, 'reg%d.json' % (k + 1)), 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
    print('chunks: exe', len(ex), 'reg', len(items))
