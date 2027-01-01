"""Every level converted again, several at once. Then: tools/pack.py, tools/say.py."""
import concurrent.futures as pool, os, re, subprocess, sys

os.chdir(os.path.dirname(os.path.abspath(__file__)) + '/..')


def one(i):
    scene = open('romfs/levels/%02d/level.txt' % i).readline().split(' ', 1)[1].strip()
    out = '../build/levels/' + re.sub(r'\W+', '_', scene)
    r = subprocess.run([sys.executable, 'tools/level.py', scene, '--out', out], capture_output=True, text=True)
    print(i, scene, 'ok' if r.returncode == 0 else 'FAILED ' + r.stderr[-400:], flush=True)


with pool.ThreadPoolExecutor(6) as p:
    list(p.map(one, range(len(open('romfs/levels/list.txt').readlines()))))
print('finished')
