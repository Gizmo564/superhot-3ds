#!/usr/bin/env python3
"""The last level's chain of fights (TowerTop3FlowControlVariant0-4) into romfs/levels/28/finale.txt and say_N.txt.
Run from port/. Lines: "core x y z r", "p phase x y z yaw pitch wait", "f phase group weapon x y z yaw ai",
"n phase group below" (that group comes when fewer stand), "s phase max x y z" (endless spawner point),
"t phase z" (phase 0: walking past z starts it), "b phase x y z dx dy dz speed", "k phase text"."""
import html, re, sys
import numpy as np
sys.path.insert(0, 'tools')
import level
from story import CODE, plain, words

OUT = 'romfs/levels/28/'
sc = level.Scene('TowerTop3')
factories = {go: b for _, s, go, b in sc.scripts() if s == 'PejAiFactory'}
initers = {go: b for _, s, go, b in sc.scripts() if s == 'PejAiIniter'}
variant = {s[-1]: b for _, s, go, b in sc.scripts() if s.startswith('TowerTop3FlowControlVariant')}


def obj(k, field):
    i = re.search(r'^  %s: \{fileID: (-?\d+)' % field, variant[str(k)], re.M).group(1)
    return i if sc.docs[i][0] == 1 else level.ref(sc.text(i), 'm_GameObject')


def place(k, field):
    return sc.place(obj(k, field))


def under(k, field, but=()):
    """The switched-on enemy factories below one of the script's objects, less those below the others."""
    root, skip = obj(k, field), [obj(k, f) for f in but]
    out = []
    for go in factories:
        chain = list(sc.chain(go))
        if root not in chain or any(s in chain for s in skip):
            continue
        if all('m_IsActive: 1' in sc.text(g) for g in chain[:chain.index(root)]):
            out.append(go)
    return out


def enemy(go):
    init = initers.get(level.ref(factories[go], 'Initer'), '')
    weapon = level.WEAPONS[int(re.search(r'  Weapon: (\d+)', init).group(1))]
    pos, yaw = sc.place(go)
    if weapon == 'random_gun':
        weapon = ('pistol', 'shotgun', 'rifle')[int(abs(pos[0] * 7 + pos[2] * 3)) % 3]
    if weapon == 'random_attacker':
        weapon = 'bat'
    ai = int(re.search(r'  AIArchetype: (\d+)', init).group(1))
    return '%s %.3f %.3f %.3f %.3f %d' % (weapon, *pos, yaw, ai)


def toward(a, b):
    d = b - a
    flat = (d[0] ** 2 + d[2] ** 2) ** 0.5
    import math
    return math.atan2(-d[0], -d[2]), math.atan2(d[1], flat)


def pieces(text):
    for line in re.split(r'\||\n|\\n', text):
        line = plain(line).strip()
        code = re.match(r'[^>;]*>|', line).group(0)
        for w in [w.strip() for w in line[len(code):].split(';') if w.strip()]:
            yield code + w


def said(key):
    return '|'.join(pieces(html.unescape(words[key])))


out = ['core 6.250 2.430 -2.900 2.900']
cool = {0: 0, 1: 6, 2: 15, 3: 18, 4: 0}     # SetHotswitchReady: 3 s times the script's multiplier
# where you arrive in each phase, and what you look at
spots = {0: ('TeleportTarget0', 'LookAtLevel0'), 1: ('TeleportToLevel1', 'PlayerLookatLevel1'),
         2: ('TeleportToLevel2', 'PlayerLookatLevel2'), 3: ('TeleportToLevel3', 'PlayerLookatLevel3'),
         4: ('TeleportToLevel4', None), 5: ('TeleportToLevel4', None)}
for k, (here, there) in spots.items():
    v = min(k, 4)
    pos = place(v, here)[0]
    at = place(v, there)[0] if there else place(4, 'PyramidCenter')[0]
    if k == 4:      # held above the core, looking down into it
        at = at + (0.4, 0, 0)
    if k == 5:      # the jump drops you through the core to the floor under it
        pos, at = np.array((6.5, -0.49, -3.0)), np.array((16.0, -1.0, -3.0))
    yaw, pitch = toward(pos, at)
    out.append('p %d %.3f %.3f %.3f %.3f %.3f %d' % (k, *pos, yaw, max(-1.4, min(0.3, pitch)), cool[v]))


def group(k, n, gos, below=None):
    out.extend('f %d %d %s' % (k, n, enemy(g)) for g in gos)
    if below is not None:
        out.append('n %d %d %d' % (k, n, below))


group(0, 0, [obj(0, 'EnemyMan')] if obj(0, 'EnemyMan') in factories else under(0, 'EnemyMan'))
out.append('t 0 %.3f' % place(0, 'CanHotswitch')[0][2])
group(1, 0, under(1, 'Level1Enemies', ['SecondWave']))
group(1, 1, under(1, 'SecondWave'), 2)
group(2, 0, under(2, 'EnemiesA'))
group(2, 1, under(2, 'EnemiesB'), 3)
group(3, 0, under(3, 'EnemiesA'))
group(3, 1, under(3, 'EnemiesB'), 3)
group(4, 0, under(4, 'Level4LogicTowerTop', ['SecondEnemies', 'ThirdEnemies', 'FourthEnemies']))
rest = under(4, 'SecondEnemies') + under(4, 'ThirdEnemies') + under(4, 'FourthEnemies')
group(5, 0, under(4, 'Level4LogicTowerTop', ['SecondEnemies', 'ThirdEnemies', 'FourthEnemies']))
for n in range(0, len(rest), 3):        # no more than eight at once
    part = rest[n:n + 3]
    group(5, 1 + n // 3, part, 9 - len(part))

for k in (0, 1, 2, 3):
    root = obj(k, 'Spawner')
    for _, s, go, b in sc.scripts():
        if s == 'PejAiSpawner' and go == root:
            most = int(re.search(r'MaxEnemiesOnScene: (\d+)', b).group(1))
            for c in level.children(sc, go):
                if sc.name(c) == 'Points':
                    out.extend('s %d %d %.3f %.3f %.3f' % (k, most, *sc.place(p)[0]) for p in level.children(sc, c))
            for f in factories:     # what it makes
                if root in list(sc.chain(f)):
                    out.append('w %d %s' % (k, enemy(f).split()[0]))
for k, field, speed in ((2, 'bullet', 5), (3, 'b1', 6), (3, 'b2', 6)):  # the shots the script fires as you land
    out.append('b %d %.3f %.3f %.3f 1 0 0 %g' % (k, *place(k, field)[0], speed))

code = {k: open(CODE + 'TowerTop3FlowControlVariant%d.cs' % k, encoding='utf-8-sig').read() for k in range(5)}
for k in range(5):
    lines = []
    for key in re.findall(r'Display(?:Text|Quick)\("([^"]+)"\.T\(\)', code[k]):
        lines += ['r 0.5', 's 0.4 ' + said(key)]
    open(OUT + 'say_%d.txt' % k, 'w').write(''.join(l + '\n' for l in lines))
    keys = [x for x in re.findall(r'TextOnEnemyKill = "([^"]+)"', code[k]) if x in words and said(x)]
    if keys:
        out.append('k %d %s' % (k, said(keys[0])))
open(OUT + 'say_5.txt', 'w').write('')
open(OUT + 'finale.txt', 'w').write(''.join(l + '\n' for l in out))

# ---- the hacker's room, after the core: one man, one shot to the head, then the credits ----
import os, shutil, struct

ROOM, NEW = 'romfs/levels/19/', 'romfs/levels/29/'
os.makedirs(NEW, exist_ok=True)
for f in os.listdir(ROOM):
    if f not in ('level.txt', 'say.txt'):
        shutil.copy(ROOM + f, NEW + f)
room = level.Scene('LevelTest#77 HackerRoom')
ending = next(b for _, s, go, b in room.scripts() if s == 'LevelTest77_HackerRoomFlowControlVariantEnding')


def there(field):
    i = re.search(r'^  %s: \{fileID: (-?\d+)' % field, ending, re.M).group(1)
    return room.place(i if room.docs[i][0] == 1 else level.ref(room.text(i), 'm_GameObject'))


you, look, him = there('teleportToHackerEnd')[0], there('lookAtHackerEnd')[0], there('HackerEnemyBody')
start = (*you, toward(you, look)[0])
for f in ('level_full.bin', 'level_ao.bin'):
    with open(NEW + f, 'r+b') as out:
        out.seek(8)
        out.write(struct.pack('<4f', *start))
key = 'LevelTest77_HackerRoomFlowControlVariantEnding.'
no = [' '.join(plain(html.unescape(words[key + k])).replace('|', ' ').replace(';', ' ').replace('/', '').split())
      for k in ('01.KEEP_IT', '02.AIM_FOR_THE_HEAD')]
open(NEW + 'level.txt', 'w').write(
    'scene LevelTest#77 HackerRoom\nscript LevelTest77_HackerRoomFlowControlVariantEnding\ngive pistol\n'
    'headshot\nnothrow %s\nnohead %s\nenemy 0 fist %.3f %.3f %.3f %.3f 1 1 6\n' % (*no, *him[0], him[1]))
game = open('../ExportedProject/Assets/Resources/GameData.txt', encoding='utf-8-sig').read()
with open(NEW + 'spawns.bin', 'wb') as out:      # the one man
    out.write(struct.pack('<2I4f', 1, 0, *him[0], him[1]))
name = re.search(r'<Level\s+scene\s*=\s*"LevelTest#77 HackerRoom"\s+name\s*=\s*"([^"]*)"', game)
names = open('romfs/levels/list.txt').read().split('\n')[:29]
names.append(plain(words[name.group(1)]) if name and name.group(1) in words else 'HACKER.lvl')
open('romfs/levels/list.txt', 'w').write(''.join(n + '\n' for n in names))
# the credits were all before the last level: they belong after the hacker
lines = open('romfs/story/29.txt').read().split('\n')
if 'D' in lines:
    at = lines.index('D')
    open('romfs/story/29.txt', 'w').write('\n'.join(lines[:at]) + '\n')
    open('romfs/story/30.txt', 'w').write('\n'.join(lines[at:]))
