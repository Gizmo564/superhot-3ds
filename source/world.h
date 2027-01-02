// Game simulation: collision, time, bullets, enemies. No 3DS calls, so it also builds on a computer for tests.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define PLAYER_EYE_DEFAULT 1.6f
#define WALK_SPEED 4.0f
// PlayerController: jumpForce 5.75, gravityModifier 5; take-off is 0.4 of their product
#define GRAVITY (9.81f * 5)
#define JUMP_SPEED (5.75f * 5 * 0.4f)
#define SLOMO_AFTER 0.12f // noSlomoJumpTime
#define SLOMO_SCALE 0.15f // forcedTimescaleOnSlomoJump
#define MAX_ENEMIES 8    // at once: a level with more sends them in turns
#define MAX_SPAWNS 24
#define MAX_PANES 96
#define MAX_DYN_VERTS 56000

typedef struct { float x, y, z; uint8_t r, g, b, a; } Vtx;
typedef struct { int16_t x, y, z, w; int8_t nx, ny, nz, nw; } PoseVtx; // millimetres, normal * 127
typedef struct { uint32_t start, count; } Range;
typedef struct { uint32_t first, n; float length; } Clip;
enum { CLIP_IDLE, CLIP_WALK, CLIP_RUN, CLIP_AIM, CLIP_SHOOT, CLIP_PUNCH, CLIP_WALK_AIM, CLIP_RUN_AIM, CLIP_STUN, CLIP_COUNT = CLIP_STUN + 3 };
typedef struct {
	uint32_t nv, nshards, nframes;
	const Range *shard;
	const Clip *clip;
	const float *hand; // per frame, a 3x4 matrix: pistol space to enemy space
	const PoseVtx *pose; // nframes * nv
	const Vtx *gun;
	uint32_t gun_nv;
	const Vtx *bullet; // x = side, y = up, z = along the flight
	uint32_t bullet_nv;
} Model;
typedef struct { uint32_t wave; float x, y, z, yaw; } Spawn;
typedef struct { float ax, az, bx, bz; } Gate; // the two hinges

enum { FOES_OFF, FOES_FISTS, FOES_PISTOLS, FOES_SHOTGUNS, FOES_RIFLES, FOES_BATS, FOES_MIXED, FOES_LEVEL, FOES_COUNT };
typedef struct { uint32_t a, b; float mix; float leg[4]; } Pose; // two stored frames, how far between them,
// and the legs: left and right turn from the way the body faces, then left and right lift (metres)
typedef struct { float pos[3], yaw; Pose pose; float at[3], dir[3]; } BurstInfo; // at and dir in the enemy's space
enum { SND_SHOT, SND_FOE_SHOT, SND_SHATTER, SND_CRUSH, SND_PIECE, SND_WALL, SND_WHIZ, SND_SPAWN, SND_HIT, SND_SUPER, SND_HOT,
       SND_SHOTGUN, SND_RIFLE, SND_EMPTY, SND_THROW, SND_PICKUP, SND_SWING, SND_SLASH, SND_THUD, SND_CUT, SND_BREAK, SND_CLANK, SND_COUNT };
typedef struct { int kind; float pos[3]; } SoundEvent; // what happened and where
#define MAX_SOUNDS 32
#define GLOW_VERTS 90 // per light
#define MAX_BURSTS 5

// things you and the enemies can hold
enum { IT_FIST, IT_PISTOL, IT_SHOTGUN, IT_RIFLE, IT_KATANA, IT_BAT, IT_BOTTLE, IT_VASE, IT_CLUB, IT_PIPE, IT_PROP, IT_COUNT };
#define MAX_PROPS 160 // different models among the throwables and terminals (props.bin)
#define MAX_ITEMS 96
#define MAX_ITEM_DRAWS (MAX_ITEMS + MAX_SPAWNS)
typedef struct { int kind, model; bool held; float rows[12]; } ItemDraw; // model: which one, for IT_PROP // held: by an enemy, so the mesh made for his hand
// your hands: target is the kind you would take (or -1); swing 0..1 while a fist punches or throws (else -1);
// anim is game seconds since the weapon was used (else -1); ammo: rounds, hits left on the bat, -1 once a gun has clicked empty
typedef struct { int held, ammo, target, hand, model; float swing, anim, raise; bool aimed; float flash; int shot; } Player; // flash: 1 as you fire, 0 when the burst is gone
// call before game_reset's effects are wanted: what you hold, and whether one of each lies ready
void game_loadout(int start, bool lay_out, const float feet[3], float yaw);
const Player *game_player(void);
int game_target(const float eye[3], const float fw[3]); // which thing that is, or -1
bool game_take(const float eye[3], const float fw[3]);
bool game_throw(const float eye[3], const float fw[3]);
bool game_attack(const float eye[3], const float fw[3]); // the button pressed: shoot, swing or throw what you hold
bool game_hold(float rdt, const float eye[3], const float fw[3]); // the button still down
bool game_secret(const float eye[3], const float fw[3]); // true once, when you use the level's terminal
void game_hands(float dt, const float eye[3], const float fw[3]); // every frame, in game time
float game_shift(void); // the time speed your last actions ask for
int game_items(ItemDraw *out);
int game_item_count(int kind);
void game_place_item(int kind, const float p[3]);
void game_options(bool endless_ammo, bool bounce, bool muzzle_flash);
int game_shadows(Vtx *out); // see-through
int game_flashes(Vtx *out, const float right[3], const float up[3]);
#define FLASH_VERTS 1500 // the most one muzzle flash can take
int flash_burst(Vtx *out, const float c[3], const float right[3], const float up[3], float radius, float age, unsigned seed);

int game_ending(void);      // after the last enemy: 1 while SUPER shows, 2 while HOT shows, else 0
float game_taken(void);
bool game_won(void);
bool game_snatch(const float eye[3], const float fw[3]); // take the weapon out of an enemy's hand
const float *game_prize(void);     // seconds since the pyramid was grabbed, or -1
bool game_grab(const float feet[3], const float look[3]); // true if that took the pyramid
bool world_init(const float *tris, uint32_t ntris, uint32_t door_first); // 9 floats per triangle
void world_set_doors(bool open);
float world_ray(const float o[3], const float d[3], float max, float *ny); // d is unit length
void game_glass(int n, uint32_t range[][2]); // breakable panes: first triangle and count, at the start of the collision
bool game_pane_broken(int k);
int game_pane_door(int k); // the door it travels with, or -1
bool world_ground(const float feet[3], float *y);
void world_move(float feet[3], float dx, float dz);
void world_fall(float feet[3], float *vy, float dt);
bool world_grounded(const float feet[3]);
bool world_hoppable(const float feet[3], float dx, float dz);

float time_scale_target(float walk_speed, float turn_dps);

// read a level's level.txt: who holds what, what lies about, and (CageFight only, from its script) that the gates
// wait for the first enemies to fall. Call after game_init and before game_reset. start is where you stand.
// Returns true for CageFight; *give is what the level puts in your hand.
bool game_level(FILE *txt, const float start[3], float yaw, int *give);
void game_init(const Model *model, const Spawn *spawns, int nspawns, const Gate *gate);
void game_reset(int mode);
void game_shoot(const float eye[3], const float forward[3]);
// gdt is game time, rdt real time; forward is where the player is looking
void game_update(float gdt, float rdt, const float feet[3], float eye, const float forward[3]);
int game_sounds(SoundEvent *out); // what has happened since the last call, at most MAX_SOUNDS
void game_stress(void);     // everyone in at once and the player cannot be hurt
bool game_break(int i, const float from[3]);
// replay: record every frame of play; afterwards step through it at full speed
void game_record(float gdt, float rdt, const float feet[3], float eye, float yaw, float pitch);
bool game_replay_start(void);
bool game_replay_step(float rdt, float feet[3], float *eye, float *yaw, float *pitch);
// modifiers: first the game's own (GameData.txt <Mod>), then the port's cheats
enum { MOD_HOTSWITCH, MOD_FREELOOK, MOD_TIMEZERO, MOD_FASTTIME, MOD_ONEBULL, MOD_NOPICKUP, MOD_NOGUNS, MOD_ONLYGUNS,
       MOD_KILPUNCH, MOD_KILTHROW, MOD_NOSHOOT, MOD_SHRTSTUN, MOD_LONGSTUN, MOD_SOFTPUNCH, MOD_NOTAKEDOWNS, MOD_FASTBULLETS,
       MOD_FASTMOVE, MOD_KATANA, MOD_NORESTART, MOD_TIMERS, MOD_REALTIMERS,
       CHEAT_GOD, CHEAT_AMMO, CHEAT_PAUSE, CHEAT_SLOWFOES, CHEAT_FASTFOES, MOD_COUNT };
#define HAS(mask, m) ((mask) >> (m) & 1)
void game_rules(bool endless_waves, unsigned mods);
float game_time(void); // game seconds since the level began
int game_kills(void);
// body swap: 0 in the levels the story gives it to you, 1 everywhere, 2 never
void game_swap_rule(int rule);
bool game_swap_ready(void);
int game_core(void); // the last level's crystal: 1 it can be entered, 0 it cannot, -1 not that level
// 0 nothing, 1 an enemy, 2 the core; at: where the sight meets it, body: its middle
int game_swap_aim(const float eye[3], const float fw[3], float at[3], float body[3]);
// trade places with the enemy under the crosshair: feet and yaw become his, he gets yours, unarmed and reeling
bool game_swap(float feet[3], const float eye[3], const float fw[3], float *yaw);
// bullets and guns; the last *clear vertices are see-through and must be drawn last
int game_vertices(Vtx *out, const float cam[3], int *clear);
// the crystal look, for unit vectors: surface normal and the way to the viewer
void crystal(const float n[3], const float view[3], uint8_t rgb[3]);
extern const float LIGHT[3];
// appear: 0 just arriving .. 1 fully there
bool game_enemy(int i, Pose *pose, float pos[3], float *yaw, float *appear);
// broken enemies: one call for the burst, then one per piece; rows is a 3x4 move, collapse is cos, sin, sink, jolt
bool game_burst(int n, BurstInfo *info);
bool game_shard(int n, uint32_t piece, float collapse[4], float rows[12]);
// an enemy arriving is drawn as its pieces flying up into place: where this one is, how white; false if not there yet
bool game_assemble(int i, uint32_t piece, float *white, float rows[12]);
// the soft light around each glowing thing, facing the camera; see-through, GLOW_VERTS per light
int glow_vertices(Vtx *out, const float cam[3], const float (*light)[3], int n);
float game_doors(void); // 0 shut .. 1 open
int game_ride(float off[3]); // the moving part that runs by itself (-1: none): x offset, z offset, turn
// the last level (finale.txt; NULL for every other one). game_warp: true once when you have been moved
void game_finale(FILE *txt);
bool game_warp(float eye[3], float *yaw, float *pitch);
bool game_hover(void);    // held above the core: you cannot move and time stands still
int game_phase(void);     // which say_N.txt: -2 not the last level, -1 not yet begun
const char *game_hint(void);
int game_enemies_left(void);
int game_standing(void);
void game_time_shift(float seconds, float speed); // lets time run, as a level script can     // those here now and not yet broken
bool game_player_hit(void);
