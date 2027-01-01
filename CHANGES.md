# 0.15.0

- The name is "Superhot 3DS" again, with its old title ID, so it installs over that icon. The "Superhot Faithful"
  icon can be deleted. Saved progress carries over.
- The loose objects and melee weapons of the levels are in: things to pick up and throw, golf clubs and pipes.
  Things you can pick up are no longer also baked into the level geometry (the doubled bats and floating guns).
  The shovel some enemies carry uses the pipe's shape.
- Secrets: the 27 hidden terminals and their chats, with a count on the Saves screen. The transmission for finding
  all of them is not ported.
- Enemies keep aiming while they walk or run.
- The step ladder in 26STAIR and the train in 28STATION are no longer crushed by the simplifier.
- HOME Menu banner: the full-screen black backing, which showed as an oval, is gone. The pieces now float over
  the menu's background and only the lettering has a black plate.

# 0.14.0 (Faithful only from here on)

- Enemies now have the game's AI types. Campers hold their post, idle ones only watch, brawlers take melee weapons
  only, defensive ones keep their distance, and spawners that forbid picking up are obeyed.
- Each enemy scatters his shots by the game's Spread setting.
- You can take a weapon straight out of an enemy's hand (empty-handed or with an empty gun, within 1.9 m).
- Enemy bullets break other enemies, and an enemy holds fire while another is in the line. The second part was asked
  for; no such rule was found in the game's code.
- The pyramid breaks apart when taken, shot or hit.
- Story words stay up for the game's time (they stayed twice as long), and none appear after the last enemy.
- The cables and control desks of the last two levels are no longer crushed by the simplifier.
- One build, with the original icon. A missing Faithful save is filled from the old 3DS-tuned one.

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

## 0.13.0

- Replay: after you take the pyramid your run plays back at full speed. A, B or R skips it. It can be switched off (Settings, PLAY).
- SAVES folder: three save files, each with its own level, finished levels and best endless count. X twice erases one. The single save from older versions becomes slot 1. Settings are shared.
- LEVELS marks finished levels with *.
- Your bullets and enemy bullets destroy each other when they meet, as in the game's Bullet script.
- Faithful build: the enemies whose spawner sets a weapon speed multiplier (0.7 to 1.2) now use it.

- Faithful icon: the red band that covered the title is gone; a small "F" tag marks it instead.

Known issues found in 0.13.0

- The level geometry in this release is the same as 0.12.0. A fresh conversion does not reproduce it for 13TIRALL, 14SERV and 22HACKER: they come out far over the triangle budget. Do not reconvert without checking sizes.
- The simplifier has damaged some objects before: check the cabinets in 28STATION, the long pipes in 32LONGWAY and the console desks in 32CORE.
