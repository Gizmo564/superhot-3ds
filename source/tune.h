// Every number that differs between the two builds.
// FAITHFUL uses the values read from the PC game's files; without it you get the values tuned for the 3DS.
#pragma once

#ifdef FAITHFUL
#define FOE_BULLET 28.0f     // PejAiWeapon projectileSpeed (metres a second at full time speed)
#define MY_BULLET 36.0f      // Gun bulletSpeed
#define MY_PELLETS 8         // ShotGun.prefab pelletsCount
#define FOE_PELLETS 6
#define FOE_PELLET_SPREAD 0.1f
#define FOE_AIM_WOBBLE 0.3f  // metres around you: Enemy.prefab Spread 1
#define MIN_TIME 0.005f      // TimeControl minTimescale
#define FOE_WALK 2.0f
#define FOE_RUN 5.0f
#define FOE_ALERT 0.5f       // seconds of aiming before the first shot, seen or not
#define FOE_SIGHT 30.0f
#define FOE_KEEP 10.0f       // gunmen walk no closer than this while they can see you
#define FOE_PISTOL_WAIT 0.5f
#define FOE_SHOTGUN_WAIT 0.6f
#define FOE_RIFLE_WAIT 0.1f  // between the shots of a string
#define FOE_RIFLE_STRING 8
#define FOE_RIFLE_REST 0.5f
#define FOE_MELEE 2.0f
#define SAVE "sdmc:/superhot3ds-faithful.sav"
#define CFG "sdmc:/superhot3ds-faithful.cfg"
#else
#define FOE_BULLET 6.0f      // slow enough to see and step round on a small screen
#define MY_BULLET 18.0f
#define MY_PELLETS 9
#define FOE_PELLETS 5
#define FOE_PELLET_SPREAD 0.06f
#define FOE_AIM_WOBBLE 0.0f
#define MIN_TIME 0.03f
#define FOE_WALK 1.1f
#define FOE_RUN 2.2f
#define FOE_ALERT 1.2f       // only for an enemy you cannot see
#define FOE_MELEE 0.0f       // each melee weapon has its own reach
#define SAVE "sdmc:/superhot3ds.sav"
#define CFG "sdmc:/superhot3ds.cfg"
#endif
