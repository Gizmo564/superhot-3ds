#!/usr/bin/env python3
"""The story scenes: read the game's scene scripts and its English words into romfs/story/NN.txt,
where NN is the level the scene comes before. Run from port/."""
import html, os, re, shutil, unicodedata

RES = '../ExportedProject/Assets/Resources/'
CODE = '../Assembly-CSharp/'
OUT = 'romfs/story/'
words = dict(re.findall(r'<data name="([^"]+)"[^>]*>\s*<value>(.*?)</value>',
                        open(RES + 'Language.en-US.en-us', encoding='utf-8-sig').read(), re.S))


def plain(s):
    s = s.replace('\\"', '"').replace('’', "'").replace('‘', "'").replace('“', '"').replace('”', '"')
    s = s.replace('Ł', 'L').replace('ł', 'l').replace('–', '-').replace('—', '-').replace('…', '...')
    return unicodedata.normalize('NFKD', s).encode('ascii', 'ignore').decode()


def said(expr):
    """"key".T() or a literal"""
    m = re.match(r'"((?:[^"\\]|\\.)*)"(\.T\(\))?', expr.strip())
    text = m.group(1)
    if m.group(2):
        text = html.unescape(words[text])
    return plain(text).replace('\n', ' ')


# call in the C# -> (letter, which argument is the words)
CALLS = {'AddOtherMessage': ('T', 1), 'AddMyMessage': ('M', 1), 'AddMyMessageChatOverride': ('O', 1),
         'AddPrompterToSpeakLab': ('P', 0), 'AddChatToSpeakLab': ('R', 0), 'AddChatToVoicesSimplePositioning': ('R', 0),
         'AddTalkingToMachinePhaseInstant': ('X', 0), 'AddCustomSkipMessage': ('N', 0), 'AddTransferInfo': ('U', 0),
         'AddRestrictInstruction': ('F', 0)}
BARE = {'AddMyQuit': 'Q', 'AddOtherQuit': 'Q', 'AddBrainScanPhase': 'B', 'AddClearToSpeakLab': 'K',
        'AddChoiceToSpeakLab': 'S', 'InitSpeakLab': 'L', 'StartVoicesSequence': 'L'}
ARG = r'("(?:[^"\\]|\\.)*"(?:\.T\(\))?)'


def scene(name):
    code = open(CODE + name + '.cs', encoding='utf-8-sig').read()
    start = code.find('void Start()')
    if start < 0:  # the secret chats say it all in their constructor
        start = code.index('public ' + name)
    code = code[start:].split('private void AddBrainScanPhase')[0]
    out = []
    chat = 'ShowChatFrames' in code
    for m in re.finditer(r'\b(\w+)\s*\(', code):
        call, rest = m.group(1), code[m.end():]
        if call == 'ShowChatFrames':
            out += ['I INCOMING MESSAGE', 'C']
        elif call in BARE:
            out.append(BARE[call])
        elif call in CALLS:
            letter, at = CALLS[call]
            got = re.match(r'\s*' + (ARG + r'\s*,\s*') * at + ARG, rest)
            if got:
                out.append(letter + ' ' + said(got.group(at + 1)))
        elif call == 'AddWait':
            w = re.match(r'\s*([\d.]+)f?\)', rest)
            if w:
                out.append('W ' + w.group(1))
        elif call == 'APPpopupflood':
            got = re.search(ARG, rest)
            out.append('V ' + said(got.group(1)))
    if 'displayBetaEnding' in code:
        out.append('E')  # back to the main menu, as the game does here
    return out


def credits():
    out = ['D']
    for line in open(RES + 'ascii/credits.txt', encoding='utf-8-sig').read().split('\n'):
        out.append(plain(line.rstrip()))
    return out


def last_words():
    text = plain(html.unescape(words['CREDITS_CONGRATULATIONS_NOREPLAY_INPUT_GENERIC']))
    return ['G ' + text.replace('\n', '|'), 'E']


if __name__ == '__main__':
    game = open(RES + 'GameData.txt', encoding='utf-8-sig').read()
    os.makedirs(OUT, exist_ok=True)
    seen, waiting = [], {}
    for m in re.finditer(r'<Level\b([^>]*?)/?>', game[game.index('<Story>'):game.index('</Story>')]):
        attr = dict(re.findall(r'(\w+)\s*=\s*"([^"]*)"', m.group(1)))
        where = attr['scene']
        if where == 'SHMenu':  # the opening, which the game plays the first time it is started
            waiting.setdefault(0, []).extend(scene('FirstLaunch'))
        elif where == '_SEGWAYSTUB':
            name = attr['addObject']
            lines = credits() + last_words() if name == 'Credits' else scene(name)
            waiting.setdefault(len(seen), []).extend(lines)
        elif os.path.isdir('../build/levels/' + re.sub(r'\W+', '_', where)) and where not in seen:
            seen.append(where)
    # the tunnels: in after the opening chat, and out after the levels that disconnect you
    waiting[0] = waiting[0] + ['H in']
    for after in ('LetelTest#54', 'TirAlley', 'hallOfFame'):  # LoadNextLevelWithTunnelsWithoutScramble
        at = next(i for i, w in enumerate(seen) if w.startswith(after)) + 1
        waiting[at] = ['H out'] + waiting.get(at, [])
    for at, lines in waiting.items():
        open(OUT + '%02d.txt' % at, 'w').write('\n'.join(lines) + '\n')
        print(at, len(lines), ''.join(l[0] for l in lines[:40] if l))
    for art in ('BrainFilled', 'Spoilers01_EN'):
        text = open(RES + 'ascii/%s.txt' % art, encoding='utf-8-sig').read()
        open(OUT + art.split('_')[0] + '.art', 'w').write(''.join(plain(l.rstrip()) + '\n' for l in text.split('\n')))
