# XT（吹き出し・手紙・掲示）の訳す単位を作る: text/chunks/xt1..3.json
import os, sys, json
sys.path.insert(0, os.path.dirname(__file__))
import xttext
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
VERSE = {('0', 14), ('0', 76), ('0', 86), ('0', 87), ('0', 89), ('0', 90), ('0', 91), ('0', 92)}
items = []
for k, kind in (('0', 'speech bubble of a person met on the island (villager, servant, guard, priest, hermit...) or an inscription'),
                ('1', 'letter found in a palace (written by Drakh princes/princesses or officers)'),
                ('2', 'sign / note / words of a hermit or wanderer met outside')):
    for e in xttext.xt_entries(k + '.1XT'):
        en = ' '.join(l.strip() for l in e['lines'] if l.strip())
        w = e['hdr'][0] * 2 * len(e['lines'])
        note = kind
        if (k, e['i']) in VERSE or k == '1':
            note += '. Put \n where a new line must start (poem lines, the signature of a letter, repeated chants); otherwise no line breaks'
        if k == '0' and e['i'] == 92:
            note = 'final words of the gods at the end of the game (victory). Keep the line structure: one \n per original line, empty lines as \n\n. Each line at most 24 full-width characters. Original lines: ' + ' | '.join(e['lines'])
        if k == '0' and e['i'] == 93:
            note = 'game over text (the whole party died)'
        items.append({'id': 'x%s_%02d' % (k, e['i']), 'en': en, 'note': note, 'max': max(8, int(w / 8 * 1.1))})
out = os.path.join(ROOT, 'text', 'chunks')
for n, (a, b) in enumerate(((0, 48), (48, 96), (96, len(items)))):
    json.dump(items[a:b], open(os.path.join(out, 'xt%d.json' % (n + 1)), 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
print(len(items), sum(len(x['en']) for x in items))
