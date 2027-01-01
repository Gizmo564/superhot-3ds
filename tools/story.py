#!/usr/bin/env python3
"""The story scenes: read the game's scene scripts and its English words into romfs/story/NN.txt,
where NN is the level the scene comes before. Run from port/."""
import html, os, re, shutil, sys, unicodedata
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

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
    return out


# the text the walks show (source/walk.c): what their triggers say, and the lines their timelines use
WALK_LINES = ['piCyberSpace1_EFlowControlVariant_0.01.THE_SYSTEM_WILL_SET_YOU_FREE', 'piCyberSpace1_EFlowControlVariant_0.02.YOU_NEED_TO_BE_SHAPED',
              'APProar.01.YOUR_MIND_IS_SOFTWARE', 'APProar.02.YOUR_BODY_IS_DISPOSABLE', 'APProar.03.THE_SYSTEM_WILL_SET_YOU_FREE',
              'PRESS_TO_SUPER_INPUT_GAMEPAD', 'PRESS_FOR_HOT_INPUT_GAMEPAD', 'MOVE_TUTORIAL_INPUT_GAMEPAD',
              'piCyberSpace1_EFlowControlVariant_1.01.YOU_ARE_STILL_WEAK_NOW_BACK_TO',
              'piCyberSpace1_EFlowControlVariant_1.01.SOMETHING_IS_HOLDING_YOU_BACK',
              'piCyberSpace1_EFlowControlVariant_1.02.YOU_MUST_SET_YOURSELF_FREE']


def walk_text():
    import functools, level as L  # the triggers stand in the scene
    L.guid_map = functools.lru_cache(L.guid_map)
    sc = L.Scene('piCyberSpace#1_E')
    out = []
    for _, script, go, body in sc.scripts():
        if script not in ('CyberTextTrigger', 'CyberVoicesTextTrigger'):
            continue
        f = dict(re.findall(r'\n  (\w+): ?(.*)', body))
        text = f.get('text', f.get('Text', ''))
        if f.get('UseLocalizedText') == '1':
            text = html.unescape(words[text])
        text = re.sub(r'\^[CFM].|\^.\d?', '', plain(text.strip('"\' '))).replace('\n', ' ')
        style = ('V' if script == 'CyberVoicesTextTrigger' else 'P' if f.get('isPrompter') == '1' else
                 'F' if f.get('isFiglet') == '1' else 'R' if f.get('isRed') == '1' else 'D')
        seconds = f.get('Timeout' if style == 'V' else 'destroyFigletAfter', '1')
        out.append('T %.1f %s %s %s %s' % (sc.place(go)[0][2], style, f.get('delay', '0'), seconds, text))
    for k, key in enumerate(WALK_LINES):
        text = plain(html.unescape(words[key])).replace('\n', ' ').replace('[Left Stick]', '[Circle Pad]').replace('[Right Stick]', '[3DS]')
        text = re.sub(r'\^[CFM].|\^.\d?', '', text)
        out.append('S %d %s' % (k, text))
    open(OUT + 'walk.txt', 'w').write('\n'.join(out) + '\n')


def cipher():
    """ReturnThroughCipherSpace.cs: the broken boot, the message, and the chat that ends in punches."""
    def line(n):
        key = next(k for k in words if k.startswith('ReturnThroughCipherSpace.%02d.' % n))
        return plain(html.unescape(words[key])).replace('\n', ' ')
    out = ['b', 'y ' + line(1), 'C', 'N ERROR', 'm ' + line(1), 'W 0.1', 'O ' + line(2), 'W 0.1']
    for n, who in zip(range(3, 14), 'TMOTMOTMOTM'):
        out.append('%s %s' % (who, line(n)))
    out += ['z cy_ping', 'W 1', 'o', 'z cy_ping', 'W 0.5'] + ['W 0.2', 'z cy_punch'] * 5 + ['W 0.1', 'z cy_final', 'W 0.6']
    return out


def revisit(name):
    """A repeat visit to the dog's room, which this port tells on screen: the chat, then the game's captions."""
    code = open(CODE + name + '.cs', encoding='utf-8-sig').read()
    out, lab = [], False
    for m in re.finditer(r'\b(ChatIntro|AddCustomChatIntro|DisplayText|ShowNextScreenshot|ShowCurrentScreenshot|WaitRealtime)\(', code):
        call, rest = m.group(1), code[m.end():]
        if call == 'WaitRealtime':
            w = re.match(r'\s*([\d.]+)f?\)', rest)
            if w and lab:
                out.append('W %s' % min(float(w.group(1)), 2))
            continue
        got = re.match(r'\s*' + ARG + (r'\s*,\s*' + ARG if call == 'AddCustomChatIntro' else ''), rest)
        if not got:
            continue
        texts = [said(g) for g in got.groups() if g != '""']
        if not texts:
            continue
        if 'ChatIntro' in call:
            out += ['I INCOMING MESSAGE', 'C'] + ['T ' + t for t in texts]
            lab = False
        else:
            out += ([] if lab else ['L']) + ['K'] + ['P ' + t for t in texts] + ['W 1']
            lab = True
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
            # the game's error screen (GuruMeditation, 4 s) goes between the last fight and the credits
            lines = ['Y'] + credits() + last_words() if name == 'Credits' else scene(name)
            waiting.setdefault(len(seen), []).extend(lines)
        elif attr.get('flowControl') == 'LevelFlowControlCyber':
            waiting.setdefault(len(seen), []).extend(cipher() + ['J 0'])
        elif attr.get('flowControl') == 'LevelFlowControlCage':
            waiting.setdefault(len(seen), []).extend(['J 1'])
        elif attr.get('flowControl') in ('LevelFlowControlDog1', 'LevelFlowControlH4x0rR00m'):
            name = ('TheyAreYourTools_C_2FlowControlVariantDog1' if attr['flowControl'].endswith('Dog1')
                    else 'LevelTest77_HackerRoomFlowControlVariantH4x0rR00m')
            key = re.search(r'ChatIntro\("([^"]+)"', open(CODE + name + '.cs', encoding='utf-8-sig').read()).group(1)
            waiting.setdefault(len(seen), []).extend(['I INCOMING MESSAGE', 'C', 'T ' + said('"%s".T()' % key)])
            if where not in seen:
                seen.append(where)
        elif attr.get('flowControl') in ('LevelFlowControlDog2', 'LevelFlowControlDog3'):
            waiting.setdefault(len(seen), []).extend(revisit('TheyAreYourTools_C_2FlowControlVariant' + attr['flowControl'][-4:]))
        elif os.path.isdir('../build/levels/' + re.sub(r'\W+', '_', where)) and where not in seen:
            seen.append(where)
    walk_text()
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
