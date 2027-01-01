# The two builds

`sh release.sh X.Y.Z` makes both. They have their own title IDs, icons, settings and save files, so both can be installed.

## How the 3DS build differs from the Faithful build

| | 3DS | Faithful (values from the PC game) |
|---|---|---|
| Enemy bullet speed (m/s at full time) | 6 | 28 |
| Your bullet speed | 18 | 36 |
| Time speed when you are still | 0.03 | 0.005 |
| Enemy walk / run (m/s) | 1.1 / 2.2 | 2 / 5 |
| First shot | at once if on screen, after 1.2 s if not | after 0.5 s of aiming |
| Pistol / shotgun wait | about 2 s / 2.8 s plus the animation | 0.5 s / 0.6 s |
| Enemy rifle | 3 bullets at once | strings of 8, 0.1 s apart, 0.5 s rest |
| Gunmen | stop at 4 to 6 m and stand to shoot | shoot from 30 m, keep walking until 10 m |
| Shotgun pellets (enemy / yours) | 5 / 9 | 6 / 8 |
| Melee enemy reach | 1.1 to 1.4 m | 2 m |

## Where the Faithful build still differs from the PC game

- The per-enemy weapon speed multipliers set in the level scenes (0.5 to 2) are not read yet.
- Enemies do not blend walking and aiming: they show the walk while they move and shoot.
- Levels are simplified to about 30,000 triangles, and enemies use fewer pieces.
- At most 8 enemies are in a level at once; larger waves take turns.

## 0.12.0

- Body swap: aim at an enemy and press L and R together. You take his place and he is left in yours, unarmed and stunned. 3 second wait. By default it works in the levels whose scripts allow it (Settings, PLAY: story, always, off). L alone throws. The Faithful build keeps the story rule.
- PLAY page: endless enemies (the level's enemies come back once all are down, and a count is shown), challenges (katana only, bare hands, throw only), restart level.
- GFX page: crosshair (cross, dot, off), scanlines, film grain, colour tint. All effects are off by default. Colour fringing is not done.
- INPUT page: look speed, Circle Pad dead zone, which trigger takes and which throws.
- AUDIO page: word sounds on or off.
- Faster collision checks: game logic took about 27% less time across all levels when timed on a computer. Not measured on a 3DS.
- Levels can be replayed from the LEVELS folder, as before.
