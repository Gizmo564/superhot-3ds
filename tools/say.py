#!/usr/bin/env python3
"""The words each level flashes up, and when, read from its flow script into romfs/levels/NN/say.txt.
Run from port/ after tools/pack.py. Lines: "g secs" wait in game time, "r secs" in real time,
"t secs speed" lets time run,
"n count" until fewer than that many enemies stand, "s secs text|text" show the words."""
import glob, html, re, sys

sys.path.insert(0, 'tools')
from story import CODE, plain, words

def pieces(text):
    """one entry per screen. "D>a;b" is two, and both keep the code the game reads from in front of '>'"""
    for line in re.split(r'\||\n|\\n', text):
        line = plain(line).strip()
        code = re.match(r'[^>;]*>|', line).group(0)
        rest = [w.strip() for w in line[len(code):].split(';') if w.strip()]
        for w in rest or ([''] if code else []):
            yield code + w


CALL = re.compile(r'\b(Wait|WaitRealtime|DisplayText|BlackSegway|EnemyCountBelow|EnemyCountBelowWithSpawners|KillemAllEnding|Timeshift)\(')
ARG = r'\s*("(?:[^"\\]|\\.)*"(?:\.T\(\))?)\s*(?:,\s*([\d.]+)f?)?'

for level in sorted(glob.glob('romfs/levels/*/level.txt')):
    name = re.search(r'^script (\S+)', open(level).read(), re.M).group(1)
    code = open(CODE + name + '.cs', encoding='utf-8-sig').read()
    code = code[code.index(' Start()'):]
    out = []
    for m in CALL.finditer(code):
        call, rest = m.group(1), code[m.end():]
        if call == 'KillemAllEnding':
            break
        if call in ('DisplayText', 'BlackSegway'):
            got = re.match(ARG, rest)
            if got:
                text = got.group(1)[1:].split('"')[0]
                if got.group(1).endswith('.T()'):
                    text = html.unescape(words[text])
                text = '|'.join(pieces(text))
                if text:
                    out.append('s %s %s' % (got.group(2) or '0.4', text))
        elif call == 'Timeshift':  # the level lets time run for a moment
            got = re.match(r'([\d.]+)f?,\s*([\d.]+)f?\)', rest)
            if got:
                out.append('t %s %s' % got.groups())
        else:
            got = re.match(r'([\d.]+)f?\)', rest)
            if got:
                out.append('%s %s' % ({'Wait': 'g', 'WaitRealtime': 'r'}.get(call, 'n'), got.group(1)))
    open(level.replace('level.txt', 'say.txt'), 'w').write(''.join(l + '\n' for l in out))
    print(level.split('/')[2], name, sum(l[0] == 's' for l in out))

import flows  # 99DOG1 and 22HACKER, which need more than words and waits
