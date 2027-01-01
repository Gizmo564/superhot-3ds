#!/usr/bin/env python3
# converts the game's own sounds to the 3DS audio chip's 4-bit format (DSP-ADPCM)
#   python3 tools/adpcm.py      (run from port/; needs ffmpeg and numpy)
import glob, os, struct, subprocess
import numpy as np

RATE = 32000
SRC = "../ExportedProject/Assets/Resources/sounds/source/"
SOUNDS = {  # name: (files played one after another, seconds kept); names as in source/sound.c
    "pistol": (["wpn_pistol_fire.wav"], 1.0), "shatter": (["crystal_death.wav"], 0.7),
    "crush1": (["crystal_crush.ogg"], 1.0), "crush2": (["crystal_crush2.ogg"], 1.0), "crush3": (["crystal_crush3.ogg"], 1.0),
    "piece1": (["glass_piece_1.wav"], 0.6), "piece2": (["glass_piece_2.wav"], 0.6), "piece3": (["glass_piece_3.wav"], 0.6),
    "wall": (["bullet_hit_wall.ogg"], 0.6), "whiz": (["bullet bziu.wav"], 0.8), "spawn": (["enemy_spawn.ogg"], 1.43),
    "hit": (["player_death.wav"], 2.0), "super": (["super2.wav"], 0.75), "hot": (["hot2.wav"], 0.75),
    "shotgun": (["shotgun_shot.wav"], 1.0), "rifle": (["wpn_machinegun_fire.wav"], 0.6), "empty": (["wpn_pistol_noammo.wav"], 0.4),
    "throw": (["wpn_pistol_throw.wav"], 0.7), "pickup": (["R_Melee_pickup.ogg"], 0.7), "swing": (["R_Bat_swing.ogg"], 0.6),
    "slash": (["katana_swing_1.wav"], 0.6), "thud": (["R_Bat_hit.ogg"], 0.7), "cut": (["katana_hit.wav"], 0.7),
    "break": (["glass_break.ogg"], 1.0), "clank": (["gun_bounce_off_wall.wav"], 0.5),
    # the walks through cyberspace (source/walk.c)
    "cy_in": (["CyberTunnelsIn.ogg"], 12), "cy_arrive": (["CyberAutoWalkEnd.ogg"], 4),
    "cy_close": (["CyberCageClose.ogg"], 4), "cy_shape": (["CyberShaping.ogg"], 10), "cy_shaped": (["CyberShapingEnd.ogg"], 4),
    "cy_ping": (["R_Terminal_redping.*"], 1), "cy_roar": (["R_Roar.*"], 12), "cy_wrong": (["R_Glitch_0.wav"], 2),
    "cy_denied": (["BrainCopyProgressInterruptedLast.*"], 3), "cy_last": (["Hotswitch_Used_End.ogg"], 4),
    "cy_appear": (["CyberCagePlayerAppear.ogg"], 5), "cy_wind": (["R_Wind_low_ominous_loop.*"], 12),
    "cy_open": (["CyberCageOpenDoor.ogg"], 4), "cy_boot": (["piOSLaunchBroken.ogg"], 5), "cy_logo": (["piOSShowLogoBroken.ogg"], 5),
    "cy_punch": (["WishToGoBackPunch.ogg"], 1.5), "cy_final": (["WishToGoBackPunchFinal.ogg"], 4),
}

def pcm(name):
    if name.endswith(".*"):
        name = os.path.basename(sorted(glob.glob(SRC + glob.escape(name[:-2]) + ".[wo][ag][vg]"))[0])
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", SRC + name, "-ac", "1", "-ar", str(RATE), "-f", "s16le", "-"],
                         check=True, capture_output=True).stdout
    return np.frombuffer(raw, "<i2").astype(int)

def predictors(x):
    # one best two-tap predictor per frame, then grouped into the 8 the format allows
    best = []
    for i in range(0, len(x) - 14, 14):
        a = np.stack([x[i + 1:i + 15], x[i:i + 14]], 1).astype(float)
        y = x[i + 2:i + 16].astype(float)
        if len(y) == 14 and np.abs(y).max() > 64:
            best.append(np.linalg.lstsq(a, y, rcond=None)[0])
    best = np.clip(np.array(best), -1.99, 1.99)
    mid = best[np.linspace(0, len(best) - 1, 8).astype(int)].copy()
    for _ in range(20):
        near = ((best[:, None] - mid[None]) ** 2).sum(2).argmin(1)
        for k in range(8):
            if (near == k).any():
                mid[k] = best[near == k].mean(0)
    return [(int(round(a * 2048)), int(round(b * 2048))) for a, b in mid]

def frame(x, h1, h2, c1, c2, shift):
    err, out = 0, []
    for s in x:
        guess = 1024 + c1 * h1 + c2 * h2
        n = max(-8, min(7, round((s * 2048 - guess) / (2048 << shift))))
        v = max(-32768, min(32767, (((n << shift) << 11) + guess) >> 11))
        err += (v - s) ** 2
        out.append(n & 15)
        h1, h2 = v, h1
    return err, out, h1, h2

def encode(x):
    x = np.append(x, [0] * (-len(x) % 14))
    coefs, data, h1, h2 = predictors(x), bytearray(), 0, 0
    for i in range(0, len(x), 14):
        part = [int(s) for s in x[i:i + 14]]
        best = None
        for p, (c1, c2) in enumerate(coefs):
            # smallest step that can reach the largest miss, and its neighbours
            hist = [h2, h1] + part
            miss = max(abs(hist[j + 2] - ((c1 * hist[j + 1] + c2 * hist[j]) >> 11)) for j in range(14))
            base = 0
            while base < 12 and miss > (7 << base):
                base += 1
            for shift in range(max(0, base - 1), min(12, base + 1) + 1):
                r = frame(part, h1, h2, c1, c2, shift)
                if best is None or r[0] < best[0]:
                    best = (r[0], r[1], r[2], r[3], p, shift)
        _, nib, h1, h2, p, shift = best
        data.append(p << 4 | shift)
        data += bytes(nib[j] << 4 | nib[j + 1] for j in range(0, 14, 2))
    return len(x), coefs, bytes(data)

def decode(n, coefs, data):  # what the chip does, to check the result
    out, h1, h2 = [], 0, 0
    for i in range(0, len(data), 8):
        c1, c2 = coefs[data[i] >> 4]
        shift = data[i] & 15
        for byte in data[i + 1:i + 8]:
            for v in (byte >> 4, byte & 15):
                v = v - 16 if v > 7 else v
                s = max(-32768, min(32767, (((v << shift) << 11) + 1024 + c1 * h1 + c2 * h2) >> 11))
                out.append(s)
                h1, h2 = s, h1
    return np.array(out[:n])

if __name__ == "__main__":
    for name, (files, seconds) in SOUNDS.items():
        x = np.concatenate([pcm(f) for f in files])[:int(seconds * RATE)]
        n, coefs, data = encode(x)
        with open(f"romfs/snd/{name}.adp", "wb") as f:
            f.write(b"ADP1" + struct.pack("<I", n) + struct.pack("<16h", *[c for p in coefs for c in p]) + data)
        y = decode(n, coefs, data)[:len(x)]
        noise = ((x - y) ** 2).sum()
        print(f"{name:8} {len(x) / RATE:.2f} s  {os.path.getsize(f'romfs/snd/{name}.adp'):6} bytes  signal/noise {10 * np.log10((x.astype(float) ** 2).sum() / max(noise, 1)):.1f} dB")
