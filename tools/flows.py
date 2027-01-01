#!/usr/bin/env python3
"""99DOG1 and 22HACKER as the game scripts them (TheyAreYourTools_C_2 Dog1, HackerRoom H4x0rR00m).
Words, trigger boxes and the camera are read from the game's files. Run from port/; say.py runs it too.
say.txt ops beyond say.py's: b hold still, m wait for the signal, w keep walking, h stand still,
k loop words until n stand, @ wait in a box, a words armed in a box, c security camera,
q one glitch, z music, e level over."""
import functools, html, re, struct, sys
import numpy as np
sys.path.insert(0, 'tools')
import level as L
from story import CODE, plain, words

L.guid_map = functools.lru_cache(L.guid_map)


def pieces(text):
    out = []
    for line in re.split(r'\||\n|\\n', text):
        line = plain(line).strip()
        code = re.match(r'[^>;]*>|', line).group(0)
        out += [code + w.strip() for w in line[len(code):].split(';') if w.strip()]
    return '|'.join(out)


def say(key):
    return pieces(html.unescape(words[key]))


def listed(key):  # ListT
    return '~'.join(p for p in map(pieces, html.unescape(words[key]).split(':::')) if p)


def key_like(code, start):
    return re.search(r'"(%s[^"]*)"' % re.escape(start), code).group(1)


def read(name):
    return open(CODE + name + '.cs', encoding='utf-8-sig').read()


def objects(sc, name):
    return [g for g in sc.parts if sc.name(g) == name]


def field(sc, script, key):
    """the game object a field of the level's script points at"""
    for _, s, _, body in sc.scripts():
        if s == script:
            i = L.ref(body, key)
            return i if sc.docs[i][0] == 1 else L.ref(sc.text(i), 'm_GameObject')


def box(sc, go):
    """centre and half size of a trigger's mesh, in the port's space"""
    m = re.search(r'm_Mesh: \{fileID: -?\d+, guid: (\w+)', sc.text(sc.parts[go][33]))
    V = L.read_mesh(sc.guid[m.group(1)])[0]
    W = sc.world(sc.transform(go))
    P = (V @ W[:3, :3].T + W[:3, 3]) * L.MIRROR
    lo, hi = P.min(0), P.max(0)
    return ' '.join('%.2f' % v for v in [*(lo + hi) / 2, *(hi - lo) / 2])


def rewrite(folder, script, start, extra, spawns):
    path = folder + '/level.txt'
    keep = [l for l in open(path).read().splitlines()
            if l.split(' ')[0] not in ('enemy', 'camp', 'quiet', 'camera', 'give', 'see')]
    keep = ['script ' + script if l.startswith('script ') else
            'start %.3f %.3f %.3f %.3f' % start if l.startswith('start ') else l for l in keep]
    keep += ['quiet'] + extra
    keep += ['enemy 0 fist %.3f %.3f %.3f %.3f 1.00 1.00 0 0' % s for s in spawns]
    open(path, 'w').write('\n'.join(keep) + '\n')
    with open(folder + '/spawns.bin', 'wb') as o:
        o.write(struct.pack('<I', len(spawns)) + b''.join(struct.pack('<I4f', 0, *s) for s in spawns))


def facing(a, b):
    return float(np.arctan2(-(b[0] - a[0]), -(b[2] - a[2])))


def dog():
    name = 'TheyAreYourTools_C_2FlowControlVariantDog1'
    code = read(name)
    sc = L.Scene('TheyAreYourTools_C_2')
    at = sc.place(field(sc, name, 'TeleportToDog'))[0]
    look = sc.place(field(sc, name, 'DogLookAt'))[0]
    rewrite('romfs/levels/12', name, (*at, facing(at, look)), [], [])
    t = lambda n: say(key_like(code, '%s.%02d.' % (name, n)))
    timeline = read('LevelTimeline')
    hot = 's 0.6 SUPER|HOT|SUPER|HOT|SUPER|HOT'
    return ['b 1',
            'm 6 ' + say(key_like(timeline, 'LevelTimeline.03.WAIT')), 'r 1.5', 'b 0',
            's 1 ' + t(2), 'w 6 ' + listed(key_like(timeline, 'LevelTimeline.01.')), 'r 0.5',
            's 0.6 ' + t(3), 'q 1', 'r 0.5',
            'h 8 ' + listed('STAND_STILL_TEXTS'), 'r 1',
            's 1.5 ' + t(4), 'r 2', hot,
            'z hum', 'r 3.5', 's 0.6 ' + t(5), 'z stop', 'r 0.5', hot, 'r 1', 'e 1']


def hacker():
    name = 'LevelTest77_HackerRoomFlowControlVariantH4x0rR00m'
    code = read(name)
    sc = L.Scene('LevelTest#77 HackerRoom')
    go = lambda key: field(sc, name, key)
    at = sc.place(go('TeleportToHacker'))[0]
    look = sc.place(go('LookAtOrigins3'))[0]
    body, turn = sc.place(go('HackerEnemyBody'))
    cam = sc.world(sc.transform(go('SecurityCamera')))
    eye, f = cam[:3, 3] * L.MIRROR, cam[:3, 2] / np.linalg.norm(cam[:3, 2]) * L.MIRROR
    camera = 'camera %.3f %.3f %.3f %.3f %.3f' % (*eye, facing((0, 0, 0), f), np.arcsin(f[1]))
    rewrite('romfs/levels/19', name, (*at, facing(at, look)), [camera], [(*body, turn)])
    out = []
    root = objects(sc, 'HackerTextTriggers')[0]
    for g in sc.parts:
        if root not in list(sc.chain(g))[1:]:
            continue
        for _, s, obj, b in sc.scripts():
            if obj == g and s == 'SimpleTextTrigger':
                key = re.search(r'\n  Text: (.*)', b).group(1).strip().strip('"\'')
                delay = re.search(r'\n  delay: (\S+)', b).group(1)
                out.append('a %s %s %s' % (box(sc, g), delay, say(key)))
    t = lambda part: say(key_like(code, '%s.%s.' % (name, part)))
    return out + [
        'r 1', 's 1 ' + say(key_like(code, name + '.01.PAY')), 'r 0.5',
        '@ ' + box(sc, go('TriggerMonitor')), 'r 0.25', 'z camera',
        'c ' + box(sc, go('TriggerSecurityCamOff')), 'q 1',
        '@ ' + box(sc, go('TriggerPersistentStatic')), 'q 1',
        '@ ' + box(sc, go('TriggerIntensifyLight')),
        '@ ' + box(sc, go('TriggerPokojHackera')), 'q 1', 'r 0.3',
        's 1 ' + say(key_like(code, name + '.03.')), 'k 1 ' + listed('HackerFlowControl.01.DO_IT__NO_OTHER_WAY__DISCONNECT'),
        'b 1', 'q 1', 'z bye2', 'r 5', 'e 1']


for folder, lines in (('romfs/levels/12', dog()), ('romfs/levels/19', hacker())):
    open(folder + '/say.txt', 'w').write(''.join(l + '\n' for l in lines))
    print(folder[-2:], len(lines), 'steps')
