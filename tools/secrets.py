#!/usr/bin/env python3
"""The secret terminals: adds a "secret x y z" line to each level's level.txt and writes the chat it
opens to romfs/secret/NN.txt. Run from port/, after tools/level.py."""
import os, re
import level, story

OUT = 'romfs/secret/'

if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    for i in range(29):
        path = 'romfs/levels/%02d/level.txt' % i
        lines = [l for l in open(path).read().split('\n') if l and not l.startswith('secret ')]
        sc = level.Scene(lines[0].split(' ', 1)[1].strip())
        for _, script, go, body in sc.scripts():
            app = re.search(r'  SHGUIApp: (\S+)', body)
            if script != 'TerminalActivator' or not app or not sc.active(go):
                continue
            p, _ = sc.place(go)
            lines.append('secret %.3f %.3f %.3f' % (p[0], p[1], p[2]))
            open(OUT + '%02d.txt' % i, 'w').write('\n'.join(story.scene(app.group(1))) + '\n')
            print(i, app.group(1), flush=True)
            break
        open(path, 'w').write('\n'.join(lines) + '\n')
