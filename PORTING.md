# Porting a SUPERHOT game to the 3DS: what this project taught

Written from the SUPERHOT port (version 1.0.0) for a later Mind Control Delete port. It holds no game content.

**What is not known:** nothing here was checked against Mind Control Delete's files. Treat every statement about
"the game" as a statement about the original SUPERHOT, and verify it again.

## Approach that worked

- Convert the owned copy's files; do not rebuild by hand. Levels, spawns, items, story text, timings, sounds and
  music all came from the exported Unity project and the decompiled C#.
- Keep only port code and converters in git. Game files and everything generated from them stay local.
- Read the source before writing a behaviour. Guessing was the main cause of wrong weapons, swings and AI.
- Keep game logic (world.c) free of 3DS calls, so it builds and runs on the Mac. Host tests caught most
  progression bugs long before a device build.

## First checks for a new game

1. Unity version, and whether the scripts decompile (Mono) or not (IL2CPP would change everything).
2. How levels are started and ended: which script per scene, and what each script spawns, waits for and removes.
3. Triangle counts per scene against the budget below.
4. Which things move: Animator and Animation clips, ObjectTransformer, moveObject, ObjectRotator, animation events.
5. Systems the first game did not have. MCD is known as a roguelite with powers and heavier enemy types, so expect
   run structure, procedural or reused arenas and new abilities. Verify from its files.

## Level pipeline (tools/)

- level.py parses one .unity scene: geometry, spawners and the waves the flow script releases, items, movers,
  glass, lights. Unity is left-handed and the port right-handed: multiply z by -1 and reverse winding.
- Budget: 30,000 triangles a level. Simplifying damages small things (ladders, cables, monitors, train parts):
  exempt them by scene (CARE) and look at every level afterwards.
- Loose objects must be removed from the static mesh, or they appear twice and one cannot be picked up.
- Objects the script deactivates, or glass it breaks at start, must be honoured, or levels cannot be finished.
- pack.py runs the whole packing when imported. Do not import it for one function. Give the next port a
  `__main__` guard from the start.
- A full reconversion with a newer converter can differ from, or exceed the budget of, what shipped. Keep the
  packed romfs of every release. To add one thing to a level, add just that thing.
- Vehicles: evaluate the animation clip, build the mesh and its collision where the run ends, and store sampled
  offsets (`drive` line). The editor position of an animated object can be far from anywhere it is ever seen.

## Story and text

- Level scripts are sequences (wait, display text, spawn, wait for count). Extract them in order; run waits on
  game time, as the scripts do.
- The game's font was Roboto; most on-screen words are capitals. Emphasised words are bold.
- Words left on screen too long hide the game: use the game's own durations.

## Play rules

- Time: a floor near zero, raised by walking and by looking (gyro), plus short pushes on shooting, picking up
  and throwing.
- Enemy AI types differ per spawner (camper, idle, brawler, defensive, no pick-up). Read them per spawner.
- Check every interaction pair: bullets against bullets, thrown objects, blades, glass, other enemies, the prize.
- Last levels have their own rules (jumping into the core, unlimited power, head shot only). Play them through
  with a test, including that every target can actually be seen and reached from where you are put.

## 3DS facts measured or learned here

- Frame rate reported on the owner's original 3DS XL (0.15.0 era): about 57 fps in 2D and 37 fps in 3D with full
  graphics. Heaviest costs: corner shading (4x level triangles), anti-aliasing, 3D itself.
- Controls: Circle Pad to walk, gyro to look (calibrate at rest; axes need flip options), R take/use, L throw,
  L+R swap with a short wait only when a swap is possible.
- Audio: the DSP needs the user's DSP firmware. Long music as DSP-ADPCM (tools/music.c): the 255 s stereo track
  at 22,050 Hz is 6.4 MB of linear memory. Check free linear memory per level.
- Banner: the CGFX bone lookup tables must match, or HOME Menu crashes (tools/check_cgfx.py).
- Launch splash: the logo carries an HMAC that HOME Menu checks. A custom logo without a valid one crashes it,
  and `Logo: None` stopped the title from starting. The .3dsx under Homebrew Launcher shows no title logo.
- .cia title ID and save file names: keep them stable, so updates install over the old icon and keep progress.

## Testing

- Host tests: items, world, every level to its end, reachability, saves, the finale and the ending.
- Emulator (Azahar): tests/levelshots.py patches a copy of the build to open every level and save both screens.
  About 12 minutes for 30 levels. It shows what is drawn, not speed on hardware.
- Only the real device settles speed, audio, gyro, HOME Menu behaviour and crashes.

## Found late
- The "entering" animation is APPtunnelsgeneric playing frames of MonoBehaviour/TunnelsSlow.asset (64 x 24
  shade codes). Start, end, duration and curve are on _Camera.prefab. See tools/tunnel.py.
- Level endings can do more than SUPER HOT: grep the FlowControl scripts for DisconnectPrompter,
  DisconnectStaticFadeToBlack and LoadNextLevelWithTunnels before calling a level finished.

## Learned between 0.16.0 and 1.0.0

- The game has scenes that are not in the level list's play flow (the cyberspace walks): list every scene a flow
  script can load before saying the port is complete.
- The ASCII look is cheap here: draw the room to a hidden render target and show a 64 x 24 grid of its
  brightness. Geometry needs no texture work.
- Spinning decorations: lift them out of the static rooms into their own meshes, share a triangle budget between
  them and cull each one. One level has 160.
- Enemies and props baked into a room mesh as set dressing can trap live enemies. Check what is inside what.
- A save that cannot be half written (temporary file, then rename, keep a .bak) is worth doing early.
