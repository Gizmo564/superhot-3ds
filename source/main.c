// Superhot 3DS: CageFight with the game's own enemies, gates, waves and weapons
#include <ctype.h>
#include <3ds.h>
#include <citro3d.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tune.h"
#include "vshader_shbin.h"
#include "crystal_shbin.h"
#include "shard_shbin.h"
#include "world.h"
#include "anim.h"
#include "sound.h"
#include "words.h"
#include "nav.h"
#include "glyphs.h"
#include "say.h"
#include "font.h"
#include "menu.h"
#include "story.h"
#include "crt.h"
#include "splash.h"
#include "ui.h"
#include "walk.h"

#define TRANSFER_FLAGS (GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8))
#define NEAR 0.1f
#define FAR 100.0f
#define FOCUS 3.0f     // metres: things at this distance sit at screen depth
#define MAX_CHUNKS 128
#define EYE_SPREAD 0.25f // stereo strength at the top of the slider

typedef struct { float c[3], r; u32 nv, ni; void *v; u16 *i; } Chunk;
typedef struct { Chunk *chunks; u32 n; } Level;
static Level level, shaded; // shaded: the same rooms cut finer, with darker corners
static const Level *drawn = &level;
static float spawn[4]; // eye x y z, yaw
// 22HACKER: the room seen through its security camera, which zooms out as you move (HackerCameraObjectTransformer)
static float seccam[5], camT, glitchT; // x y z yaw pitch

static void die(const char *msg) {
	consoleInit(GFX_BOTTOM, NULL);
	printf("%s\nSTART to exit\n", msg);
	while (aptMainLoop()) { hidScanInput(); if (hidKeysDown() & KEY_START) break; gspWaitForVBlank(); }
	exit(1);
}

static void read_chunk(Chunk *c, FILE *f) {
	fread(c->c, 4, 4, f); // center and radius
	fread(&c->nv, 4, 2, f);
	u32 vbytes = c->nv * 16, ibytes = (c->ni * 2 + 3) & ~3;
	c->v = linearAlloc(vbytes);
	c->i = linearAlloc(ibytes);
	if (!c->v || !c->i) die("out of memory");
	fread(c->v, 1, vbytes, f);
	fread(c->i, 1, ibytes, f);
	GSPGPU_FlushDataCache(c->v, vbytes);
	GSPGPU_FlushDataCache(c->i, ibytes);
}

// the game's lightmaps turn blue in the dark (about 3 : 4 : 4 red, green, blue); ours were baked grey
static void cool_shadows(Chunk *c) {
	Vtx *v = c->v;
	for (u32 n = 0; n < c->nv; n++) {
		int dark = 250 - v[n].r; // 5 on a face in full light, about 150 in a deep corner
		if (dark <= 0) continue;
		if (dark > 150) dark = 150;
		v[n].r -= v[n].r * dark / 600;  // up to a quarter less red
		v[n].g -= v[n].g * dark / 1900; // and a little less green
	}
	GSPGPU_FlushDataCache(v, c->nv * sizeof *v);
}

static void load_level(Level *l, const char *path) {
	FILE *f = fopen(path, "rb");
	char magic[4];
	if (!f || fread(magic, 1, 4, f) != 4 || memcmp(magic, "LVL1", 4)) die("level file missing");
	fread(&l->n, 4, 1, f);
	fread(spawn, 4, 4, f);
	l->chunks = calloc(l->n, sizeof(Chunk));
	for (u32 n = 0; n < l->n; n++) {
		read_chunk(&l->chunks[n], f);
		cool_shadows(&l->chunks[n]);
	}
	fclose(f);
}

// 32CORE's pyramid (the last piece, from tools/crystal.py) is red crystal while it can be entered, else concrete
static void paint_core(Level *l, bool open) {
	Chunk *c = &l->chunks[l->n - 1];
	Vtx *v = c->v;
	if ((v[0].r != v[0].g) == open) return;
	for (u32 n = 0; n < c->nv; n++) v[n].g = v[n].b = open ? v[n].r / 10 : v[n].r;
	GSPGPU_FlushDataCache(v, c->nv * sizeof *v);
}

static float *collTris;
static void load_collision(const char *path) {
	FILE *f = fopen(path, "rb");
	u32 n[2]; // triangles, first gate triangle
	if (!f || fread(n, 4, 2, f) != 2) die("coll.bin missing");
	float *tris = malloc(n[0] * 36);
	if (!tris || fread(tris, 36, n[0], f) != n[0] || !world_init(tris, n[0], n[1])) die("collision load failed");
	free(collTris);
	collTris = tris;
	fclose(f);
}

static Model model;
static Spawn spawns[MAX_SPAWNS];
static Gate gate;
static void free_chunk(Chunk *c) { linearFree(c->v); linearFree(c->i); }
static Chunk pane[MAX_PANES];
static int npanes;
static void load_glass(const char *path) {
	static uint32_t range[MAX_PANES][2];
	for (int k = 0; k < npanes; k++) free_chunk(&pane[k]);
	npanes = 0;
	FILE *f = fopen(path, "rb");
	uint32_t n = 0;
	if (!f || fread(&n, 4, 1, f) != 1 || n > MAX_PANES) die("glass.bin missing");
	for (; npanes < (int)n; npanes++) {
		if (fread(range[npanes], 4, 2, f) != 2) die("glass.bin short");
		read_chunk(&pane[npanes], f);
	}
	fclose(f);
	game_glass(npanes, range);
}

#define MAX_DOORS 8
static Chunk door[MAX_DOORS];
static float hinge[MAX_DOORS][4], slide[MAX_DOORS][3]; // x y z and swing angle; how far it slides
static int ndoors;

// read a whole block into memory the GPU can draw from

// what can be held: lying in the world, in an enemy's hand, and in yours
enum { IN_WORLD, IN_HAND, IN_VIEW };
static struct { Vtx *v; u32 n; } itemMesh[IT_COUNT][3];
static float muzzleAt[IT_COUNT][3]; // the far end of the thing in your hand
static struct { Vtx *v; u32 n; float mid[3], size; } prop[MAX_PROPS]; // throwables and terminals
#define FIST_VERTS 822              // the right fist; the left one follows it

static void *block(FILE *f, size_t bytes) {
	void *p = linearAlloc(bytes);
	if (!p || fread(p, 1, bytes, f) != bytes) die("enemy data failed to load");
	GSPGPU_FlushDataCache(p, bytes);
	return p;
}

#define LODS 4
static const float lodFrom[LODS] = {0, 4, 7, 10}; // metres
static const PoseVtx *lodPose[LODS];
static u32 lodNv[LODS];

static void load_lod(void) {
	FILE *f = fopen("romfs:/lod.bin", "rb");
	char magic[4];
	u32 n;
	if (!f || fread(magic, 1, 4, f) != 4 || memcmp(magic, "LOD1", 4) || fread(&n, 4, 1, f) != 1 || n != LODS - 1) die("lod.bin missing");
	lodPose[0] = model.pose; lodNv[0] = model.nv;
	if (fread(lodNv + 1, 4, n, f) != n) die("lod.bin missing");
	for (int k = 1; k < LODS; k++) lodPose[k] = block(f, (size_t)model.nframes * lodNv[k] * sizeof(PoseVtx));
	fclose(f);
}

// recordings are loaded once; any of the voices can play any of them
#define VOICES 12
static struct { u8 *data; u32 samples; u16 coefs[16]; } clips[CLIPS];
static struct { ndspWaveBuf buf; int kind; float pos[3], pitch; u32 age; } voice[VOICES];
static ndspAdpcmData silence; // the decoder's starting state
static bool sound;
static float soundScale;

static void load_sounds(void) {
	if (R_FAILED(ndspInit())) return; // needs the DSP firmware dumped to the SD card
	sound = true;
	ndspSetOutputMode(NDSP_OUTPUT_STEREO);
	for (int i = 0; i < CLIPS; i++) {
		char path[64], magic[4];
		snprintf(path, sizeof path, "romfs:/snd/%s.adp", clip_name[i]); // made by tools/adpcm.py
		FILE *f = fopen(path, "rb");
		if (!f || fread(magic, 4, 1, f) != 1 || fread(&clips[i].samples, 4, 1, f) != 1 || fread(clips[i].coefs, 2, 16, f) != 16) die("sound file missing");
		u32 bytes = clips[i].samples / 14 * 8;
		clips[i].data = block(f, bytes);
		DSP_FlushDataCache(clips[i].data, bytes);
		fclose(f);
	}
	for (int i = 0; i < VOICES; i++) {
		ndspChnReset(i);
		ndspChnSetInterp(i, NDSP_INTERP_LINEAR);
		ndspChnSetFormat(i, NDSP_FORMAT_MONO_ADPCM);
	}
}

static bool voice_busy(int i) { return voice[i].buf.status == NDSP_WBUF_QUEUED || voice[i].buf.status == NDSP_WBUF_PLAYING; }

// place and pace a voice for where you are now
static void voice_tune(int i, const float *ear, const float *right, float timePitch) {
	float mix[12] = {0};
	sound_mix(voice[i].kind, voice[i].pos, ear, right, &mix[0], &mix[1]);
	mix[0] *= set.volume / 8.0f, mix[1] *= set.volume / 8.0f;
	if (!set.slow) timePitch = 1;
	ndspChnSetMix(i, mix);
	ndspChnSetRate(i, CLIP_RATE * voice[i].pitch * (sound_slows(voice[i].kind) ? timePitch : 1));
}

// a long stereo piece, on two voices of its own
#define MUSIC_CH VOICES
#define MUSIC_RATE 22050
#define HUM_STAGE 11 // Hall of Fame
static struct { u8 *data; ndspWaveBuf buf; u16 coefs[16]; u32 samples; } side[2];

void music_stop(void) {
	for (int k = 0; k < 2; k++)
		if (side[k].data) ndspChnReset(MUSIC_CH + k), linearFree(side[k].data), side[k].data = NULL;
}

void music_start(const char *name) {
	if (!sound) return;
	music_stop();
	for (int k = 0; k < 2; k++) {
		char path[64], magic[4];
		snprintf(path, sizeof path, "romfs:/snd/%s_%d.adp", name, k); // made by tools/music.sh
		FILE *f = fopen(path, "rb");
		if (!f) continue;
		if (fread(magic, 4, 1, f) == 1 && fread(&side[k].samples, 4, 1, f) == 1 && fread(side[k].coefs, 2, 16, f) == 16) {
			u32 bytes = side[k].samples / 14 * 8;
			side[k].data = linearAlloc(bytes); // with too little room, one side plays on both
			if (side[k].data && fread(side[k].data, 1, bytes, f) == bytes) DSP_FlushDataCache(side[k].data, bytes);
			else if (side[k].data) linearFree(side[k].data), side[k].data = NULL;
		}
		fclose(f);
	}
	for (int k = 0; k < 2; k++) {
		if (!side[k].data) continue;
		float mix[12] = {0}, loud = 0.5f * set.volume / 8.0f; // AppMusic's volume
		if (k == 0 || !side[0].data) mix[0] = loud;
		if (k == 1 || !side[1].data) mix[1] = loud;
		ndspChnReset(MUSIC_CH + k);
		ndspChnSetInterp(MUSIC_CH + k, NDSP_INTERP_LINEAR);
		ndspChnSetFormat(MUSIC_CH + k, NDSP_FORMAT_MONO_ADPCM);
		ndspChnSetRate(MUSIC_CH + k, MUSIC_RATE);
		ndspChnSetMix(MUSIC_CH + k, mix);
		ndspChnSetAdpcmCoefs(MUSIC_CH + k, side[k].coefs);
		side[k].buf = (ndspWaveBuf){.data_vaddr = side[k].data, .nsamples = side[k].samples, .adpcm_data = &silence, .looping = !strcmp(name, "hum")};
		ndspChnWaveBufAdd(MUSIC_CH + k, &side[k].buf);
	}
}

// start what has just happened and keep everything already playing in its place
static void play_sounds(const float *ear, const float *right, float timeScale, float dt) {
	static u32 order;
	SoundEvent e[MAX_SOUNDS];
	int n = game_sounds(e);
	if (!sound) return;
	float timePitch = sound_time(&soundScale, timeScale, dt);
	for (int k = 0; k < n; k++) {
		if (set.mute_words && (e[k].kind == SND_SUPER || e[k].kind == SND_HOT)) continue;
		int v = 0; // a free voice, or else the one that started longest ago
		for (int i = 0; i < VOICES; i++) {
			if (!voice_busy(i)) { v = i; break; }
			if (voice[i].age < voice[v].age) v = i;
		}
		int c = sound_clip(e[k].kind);
		ndspChnWaveBufClear(v);
		ndspChnSetAdpcmCoefs(v, clips[c].coefs);
		voice[v].kind = e[k].kind;
		memcpy(voice[v].pos, e[k].pos, 12);
		voice[v].pitch = sound_pitch(e[k].kind);
		voice[v].age = ++order;
		voice_tune(v, ear, right, timePitch);
		voice[v].buf = (ndspWaveBuf){.data_vaddr = clips[c].data, .nsamples = clips[c].samples, .adpcm_data = &silence};
		ndspChnWaveBufAdd(v, &voice[v].buf);
	}
	for (int i = 0; i < VOICES; i++)
		if (voice_busy(i)) voice_tune(i, ear, right, timePitch);
}

// the walks through cyberspace have their own few sounds, read when first wanted
#define WALK_CLIPS 24
static struct { char name[12]; u8 *data; u16 coefs[16]; u32 samples; } walkClip[WALK_CLIPS];
static ndspWaveBuf walkBuf[3];

void walk_silence(int ch) {
	if (!sound) return;
	ndspChnWaveBufClear(ch);
	voice[ch].buf = (ndspWaveBuf){0};
}

void walk_tune(int ch, float volume, float pitch) {
	if (!sound) return;
	float mix[12] = {0};
	mix[0] = mix[1] = volume * set.volume / 8.0f;
	ndspChnSetMix(ch, mix);
	ndspChnSetRate(ch, CLIP_RATE * pitch);
}

void walk_sound(const char *name, int ch, float volume, float pitch) {
	if (!sound) return;
	int k = 0;
	while (k < WALK_CLIPS && walkClip[k].data && strcmp(walkClip[k].name, name)) k++;
	if (k == WALK_CLIPS) return;
	if (!walkClip[k].data) {
		char path[64], magic[4];
		snprintf(path, sizeof path, "romfs:/snd/%s.adp", name);
		FILE *f = fopen(path, "rb");
		if (!f) return;
		if (fread(magic, 4, 1, f) == 1 && fread(&walkClip[k].samples, 4, 1, f) == 1 && fread(walkClip[k].coefs, 2, 16, f) == 16) {
			u32 bytes = walkClip[k].samples / 14 * 8;
			walkClip[k].data = block(f, bytes);
			DSP_FlushDataCache(walkClip[k].data, bytes);
			snprintf(walkClip[k].name, sizeof walkClip[k].name, "%s", name);
		}
		fclose(f);
		if (!walkClip[k].data) return;
	}
	walk_silence(ch);
	ndspChnSetAdpcmCoefs(ch, walkClip[k].coefs);
	walk_tune(ch, volume, pitch);
	walkBuf[ch] = (ndspWaveBuf){.data_vaddr = walkClip[k].data, .nsamples = walkClip[k].samples, .adpcm_data = &silence, .looping = ch == 2};
	ndspChnWaveBufAdd(ch, &walkBuf[ch]);
}

static void walk_forget(void) {
	for (int ch = 0; ch < 3; ch++) walk_silence(ch);
	for (int k = 0; k < WALK_CLIPS; k++)
		if (walkClip[k].data) linearFree(walkClip[k].data), walkClip[k].data = NULL;
}

// the glowing things in the level
#define MAX_LIGHTS 32
static float lights[MAX_LIGHTS][3];
static u32 nlights;

static void load_lights(const char *path) {
	FILE *f = fopen(path, "rb");
	if (!f || fread(&nlights, 4, 1, f) != 1 || nlights > MAX_LIGHTS || fread(lights, 12, nlights, f) != nlights) die("lights.bin missing");
	fclose(f);
}

static void load_enemies(void) {
	FILE *f = fopen("romfs:/enemy.bin", "rb");
	char magic[4];
	u32 h[4]; // vertices, shards, clips, frames
	if (!f || fread(magic, 1, 4, f) != 4 || memcmp(magic, "ENM1", 4) || fread(h, 4, 4, f) != 4 || h[2] != CLIP_COUNT) die("enemy.bin missing");
	model.nv = h[0]; model.nshards = h[1]; model.nframes = h[3];
	model.shard = block(f, h[1] * sizeof(Range));
	model.clip = block(f, h[2] * sizeof(Clip));
	model.hand = block(f, h[3] * 48);
	model.pose = block(f, (size_t)h[3] * h[0] * sizeof(PoseVtx));
	fclose(f);

	f = fopen("romfs:/gun.bin", "rb");
	if (!f || fread(&model.gun_nv, 4, 1, f) != 1) die("gun.bin missing");
	model.gun = block(f, model.gun_nv * sizeof(Vtx));
	fclose(f);

	f = fopen("romfs:/bullet.bin", "rb");
	if (!f || fread(&model.bullet_nv, 4, 1, f) != 1) die("bullet.bin missing");
	model.bullet = block(f, model.bullet_nv * sizeof(Vtx));
	fclose(f);

	f = fopen("romfs:/items.bin", "rb");
	char tag[4];
	u32 kinds;
	if (!f || fread(tag, 1, 4, f) != 4 || memcmp(tag, "ITM1", 4) || fread(&kinds, 4, 1, f) != 1 || kinds != IT_PROP) die("items.bin missing");
	for (int k = 0; k < IT_PROP; k++)
		for (int w = 0; w < 3; w++) {
			if (fread(&itemMesh[k][w].n, 4, 1, f) != 1) die("items.bin missing");
			itemMesh[k][w].v = block(f, itemMesh[k][w].n * sizeof(Vtx));
		}
	fclose(f);

	f = fopen("romfs:/props.bin", "rb");
	if (!f || fread(tag, 1, 4, f) != 4 || memcmp(tag, "PRP1", 4) || fread(&kinds, 4, 1, f) != 1 || kinds > MAX_PROPS) die("props.bin missing");
	for (u32 k = 0; k < kinds; k++) {
		if (fread(&prop[k].n, 4, 1, f) != 1) die("props.bin missing");
		prop[k].v = block(f, prop[k].n * sizeof(Vtx));
		float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
		for (u32 i = 0; i < prop[k].n; i++) {
			const float *p = &prop[k].v[i].x;
			for (int a = 0; a < 3; a++) lo[a] = fminf(lo[a], p[a]), hi[a] = fmaxf(hi[a], p[a]);
		}
		for (int a = 0; a < 3; a++) prop[k].mid[a] = (lo[a] + hi[a]) / 2, prop[k].size = fmaxf(prop[k].size, hi[a] - lo[a]);
	}
	fclose(f);
	for (int k = 0; k < IT_PROP; k++) {
		const Vtx *v = itemMesh[k][IN_VIEW].v;
		float far = 0;
		int n = 0;
		for (u32 i = 0; i < itemMesh[k][IN_VIEW].n; i++) far = fminf(far, v[i].z);
		for (u32 i = 0; i < itemMesh[k][IN_VIEW].n; i++)
			if (v[i].z < far + 0.01f) muzzleAt[k][0] += v[i].x, muzzleAt[k][1] += v[i].y, muzzleAt[k][2] += v[i].z, n++;
		for (int a = 0; a < 3 && n; a++) muzzleAt[k][a] /= n;
	}

}

// ---- the level being played: its rooms, gates, enemies and things, read when it starts ----
#define MAX_STAGES 64
#define CAGE_STAGE 7 // 09FIGHTC.lvl, the one the stress test is measured on
static int stage, loaded = -1, give;

static void load_names(void) {
	FILE *f = fopen("romfs:/levels/list.txt", "r");
	if (!f) die("level list missing");
	char line[40];
	while (level_count < MAX_STAGES && fgets(line, sizeof line, f)) {
		line[strcspn(line, "\r\n")] = 0;
		snprintf(level_name[level_count++], sizeof level_name[0], "%.23s", line);
	}
	fclose(f);
	saves_load(SAVE, level_count);
	FILE *own = fopen(SAVE, "rb");
	if (own) fclose(own);
	else if ((own = fopen("sdmc:/superhot3ds.sav", "rb"))) { // carry the other version's progress over, once
		fclose(own);
		saves_load("sdmc:/superhot3ds.sav", level_count);
		saves_move(SAVE);
	}
	saved_level = slots[slot_now].level;
}
static void save_progress(int at) {
	saved_level = at;
	save_level(at);
}

// fans, wheels and turntables: each turns about its own axis, in game time (tools/spin.py)
#define MAX_SPIN 256
static struct { float pivot[3], axis[3], speed; Chunk c; } spin[MAX_SPIN];
static int nspin;

static void free_level(Level *l) {
	for (u32 n = 0; n < l->n; n++) free_chunk(&l->chunks[n]);
	free(l->chunks);
	l->chunks = NULL; l->n = 0;
}

static const char *in_stage(const char *name) {
	static char path[64];
	snprintf(path, sizeof path, "romfs:/levels/%02d/%s", loaded, name);
	return path;
}

static void load_spin(const char *path) {
	for (int k = 0; k < nspin; k++) free_chunk(&spin[k].c);
	nspin = 0;
	FILE *f = fopen(path, "rb"); // most levels have nothing that turns
	uint32_t n = 0;
	if (!f) return;
	if (fread(&n, 4, 1, f) != 1 || n > MAX_SPIN) die("spin.bin damaged");
	for (; nspin < (int)n; nspin++) {
		if (fread(spin[nspin].pivot, 4, 7, f) != 7) die("spin.bin short");
		read_chunk(&spin[nspin].c, f);
	}
	fclose(f);
}

// vis.bin (tools/vis.c): from each 3 m cell of the floor, which pieces of the rooms can be seen at all
typedef struct { u32 key, mask[2][4]; } Cell; // mask: level_full's pieces, level_ao's
static Cell *cells;
static u32 ncells, vis_pieces[2];
static int vis_stage = -1;

static void load_vis(const char *path) {
	free(cells);
	cells = NULL;
	ncells = 0;
	vis_stage = loaded;
	FILE *f = fopen(path, "rb");
	char magic[4];
	if (f && fread(magic, 1, 4, f) == 4 && !memcmp(magic, "VIS1", 4) && fread(vis_pieces, 4, 2, f) == 2 && fread(&ncells, 4, 1, f) == 1) {
		cells = malloc(ncells * sizeof *cells);
		if (!cells || fread(cells, sizeof *cells, ncells, f) != ncells) ncells = 0;
	}
	if (f) fclose(f);
}

// the pieces worth drawing from where the camera is, or NULL: all of them
static const u32 *visible(const float *eye, int which, u32 pieces) {
	if (set.drawall || vis_stage != loaded || vis_pieces[which] != pieces) return NULL;
	u32 key = 0;
	for (int k = 0; k < 3; k++) key = key << 10 | (u32)((int)floorf(eye[k] / 3.0f) + 512);
	u32 from = 0, to = ncells;
	while (from < to) {
		u32 mid = (from + to) / 2;
		if (cells[mid].key < key) from = mid + 1;
		else to = mid;
	}
	return from < ncells && cells[from].key == key ? cells[from].mask[which] : NULL;
}

static void load_stage(int which) {
	walk_forget();
	free_level(&level);
	free_level(&shaded);
	for (int k = 0; k < ndoors; k++) free_chunk(&door[k]);
	loaded = which;
	load_level(&level, in_stage("level_full.bin"));
	load_level(&shaded, in_stage("level_ao.bin"));
	load_vis(in_stage("vis.bin"));
	if (level.n > MAX_CHUNKS || shaded.n > MAX_CHUNKS) die("level too large");
	load_collision(in_stage("coll.bin"));
	load_glass(in_stage("glass.bin"));
	FILE *floor_map = fopen(in_stage("nav.bin"), "rb");
	nav_load(floor_map);
	if (floor_map) fclose(floor_map);
	load_lights(in_stage("lights.bin"));
	load_spin(in_stage("spin.bin"));

	FILE *f = fopen(in_stage("doors.bin"), "rb");
	if (!f) die("doors.bin missing");
	for (ndoors = 0; ndoors < MAX_DOORS && fread(hinge[ndoors], 4, 4, f) == 4; ndoors++) {
		read_chunk(&door[ndoors], f);
		cool_shadows(&door[ndoors]);
	}
	fclose(f);
	memset(slide, 0, sizeof slide);
	f = fopen(in_stage("slide.bin"), "rb");
	if (f) fread(slide, 12, ndoors, f), fclose(f);

	u32 n;
	f = fopen(in_stage("spawns.bin"), "rb");
	if (!f || fread(&n, 4, 1, f) != 1 || n > MAX_SPAWNS || fread(spawns, sizeof(Spawn), n, f) != n) die("spawns.bin missing");
	fclose(f);

	gate = (Gate){0};
	game_init(&model, spawns, n, &gate);
	FILE *last = fopen(in_stage("finale.txt"), "r");
	game_finale(last);
	if (last) fclose(last);
	float start[3] = {spawn[0], spawn[1] - PLAYER_EYE_DEFAULT, spawn[2]}, ground;
	if (world_ground(start, &ground)) start[1] = ground;
	f = fopen(in_stage("level.txt"), "r");
	if (!f) die("level.txt missing");
	char text[128];
	while (fgets(text, sizeof text, f))
		sscanf(text, "camera %f %f %f %f %f", seccam, seccam + 1, seccam + 2, seccam + 3, seccam + 4);
	rewind(f);
	if (game_level(f, start, spawn[3], &give) && ndoors == 2) gate = (Gate){hinge[0][0], hinge[0][2], hinge[1][0], hinge[1][2]};
	fclose(f);
}

// ---- gyro ----
static float dpsPerRaw = 14.375f, biasX, biasY, biasZ, sum[3];
static int warmup = 30, count, lo[3], hi[3];
static bool calibrated;

// whenever the console has been still for half a second, take that as the resting offset
static void calibrate(const angularRate *g) {
	if (warmup > 0) { warmup--; return; }
	int a[3] = {g->x, g->y, g->z};
	for (int k = 0; k < 3; k++) {
		if (count == 0) { lo[k] = hi[k] = a[k]; sum[k] = 0; }
		if (a[k] < lo[k]) lo[k] = a[k];
		if (a[k] > hi[k]) hi[k] = a[k];
		sum[k] += a[k];
	}
	if (++count < 30) return;
	bool still = true;
	for (int k = 0; k < 3; k++) {
		if (hi[k] - lo[k] > 3 * dpsPerRaw) still = false;
		// once calibrated, a slow steady turn must not be mistaken for the offset
		float old = k == 0 ? biasX : k == 1 ? biasY : biasZ;
		if (calibrated && fabsf(sum[k] / 30 - old) > 1.5f * dpsPerRaw) still = false;
	}
	if (still) { // later corrections are blended in gently
		float w = calibrated ? 0.25f : 1;
		biasX += (sum[0] / 30 - biasX) * w; biasY += (sum[1] / 30 - biasY) * w; biasZ += (sum[2] / 30 - biasZ) * w;
		calibrated = true;
	}
	count = 0;
}

static void note(const char *a, const char *b, const char *c) {
	ui_begin(GFX_BOTTOM);
	ui_frame("calibrate.exe");
	ui_center(4, UI_WHITE, "GYRO CALIBRATION");
	ui_center(7, UI_GREY, a);
	ui_center(8, UI_GREY, b);
	ui_center(11, UI_WHITE, c);
	ui_end();
}

// the last measured offset, so it need not be measured every time
#define GYRO_FILE "sdmc:/superhot3ds-gyro.cfg"

// ask for the console to be set down, then take two quiet seconds of readings
static void calibration_screen(void) {
	const char *a = "Set the 3DS down on a flat,", *b = "steady surface, then press A.";
	float last[3];
	FILE *f = fopen(GYRO_FILE, "rb");
	bool have = f && fread(last, sizeof last, 1, f) == 1;
	if (f) fclose(f);
	const char *other = have ? "Y reuses last one, B skips" : "B skips this";
	note(a, b, other);
	while (aptMainLoop()) {
		gspWaitForVBlank();
		hidScanInput();
		u32 down = hidKeysDown();
		if (down & KEY_B) break;
		if (have && (down & KEY_Y)) {
			biasX = last[0]; biasY = last[1]; biasZ = last[2];
			calibrated = true;
			warmup = 30; count = 0;
			break;
		}
		if (!(down & KEY_A)) continue;
		note(a, b, "measuring...");
		float total[3] = {0, 0, 0};
		int low[3], high[3];
		bool moved = false;
		for (int i = -30; i < 120 && !moved && aptMainLoop(); i++) { // the first half second lets the press settle
			gspWaitForVBlank();
			hidScanInput();
			angularRate g;
			hidGyroRead(&g);
			if (i < 0) continue;
			int v[3] = {g.x, g.y, g.z};
			for (int k = 0; k < 3; k++) {
				if (i == 0) low[k] = high[k] = v[k];
				if (v[k] < low[k]) low[k] = v[k];
				if (v[k] > high[k]) high[k] = v[k];
				total[k] += v[k];
				if (high[k] - low[k] > 3 * dpsPerRaw) moved = true;
			}
		}
		if (moved) { note(a, b, "It moved. Press A to retry."); continue; }
		biasX = total[0] / 120; biasY = total[1] / 120; biasZ = total[2] / 120;
		calibrated = true;
		warmup = 30; count = 0;
		float now[3] = {biasX, biasY, biasZ};
		if ((f = fopen(GYRO_FILE, "wb"))) fwrite(now, sizeof now, 1, f), fclose(f);
		break;
	}
}

// ---- drawing ----
static int uMvp;
// the levels whose scenes in the game hold the body swap (TeleportPower): 25FALL to 31LOBBY, and 32CORE
static bool swap_level(int stage) { return stage >= 20 && stage <= 28 && stage != 27; }
static Vtx *dyn;
static int ndyn;
static float cam[3], cr[3], cu[3], cf[3];
static float aimDist = 10; // to whatever is under the crosshair
static int nclear;         // see-through vertices at the end of the moving geometry
static u32 tris;

static void set_buffer(const void *data) {
	C3D_BufInfo *buf = C3D_GetBufInfo();
	BufInfo_Init(buf);
	BufInfo_Add(buf, data, 16, 2, 0x10);
}

// the two stored poses an animation is between
static void set_poses(const PoseVtx *base, u32 nv, Pose p) {
	C3D_BufInfo *buf = C3D_GetBufInfo();
	BufInfo_Init(buf);
	BufInfo_Add(buf, base + (size_t)p.a * nv, sizeof(PoseVtx), 2, 0x10);
	BufInfo_Add(buf, base + (size_t)p.b * nv, sizeof(PoseVtx), 2, 0x32);
}

static C3D_AttrInfo worldAttr, poseAttr;
static shaderProgram_s program, glass, piece; // baked colours; crystal enemies; broken pieces
static int gMvp, gEye, gLight, gBlend, gShine;
static int pMvp, pEye, pLight, pBlend, pFall, pHitAt, pHitDir, pRows, pInner, pFlash, pLegL, pLegR, gLegL, gLegR;

// where every broken piece is this frame, worked out once for both eyes
#define PIECES 160
static struct { bool on; float fall[4], rows[12]; } shardNow[MAX_BURSTS][PIECES];
static BurstInfo burstNow[MAX_BURSTS];
static bool burstOn[MAX_BURSTS];

static void update_pieces(void) {
	for (int n = 0; n < MAX_BURSTS; n++) {
		burstOn[n] = game_burst(n, &burstNow[n]);
		if (!burstOn[n]) continue;
		for (u32 i = 0; i < model.nshards && i < PIECES; i++)
			shardNow[n][i].on = game_shard(n, i, shardNow[n][i].fall, shardNow[n][i].rows);
	}
}

// world matrix times a move-turn-scale about the point h
static void object_mtx(C3D_Mtx *out, const C3D_Mtx *mvp, float x, float y, float z, float yaw, float scale, float lean) {
	C3D_Mtx m;
	float s = sinf(yaw) * scale, c = cosf(yaw) * scale, ls = sinf(lean), lc = cosf(lean);
	m.r[0] = FVec4_New(c, s * ls, s * lc, x);
	m.r[1] = FVec4_New(0, scale * lc, -scale * ls, y);
	m.r[2] = FVec4_New(-s, c * ls, c * lc, z);
	m.r[3] = FVec4_New(0, 0, 0, 1);
	Mtx_Multiply(out, mvp, &m);
}

static void draw_chunk(const Chunk *c) {
	set_buffer(c->v);
	C3D_DrawElements(GPU_TRIANGLES, c->ni, C3D_UNSIGNED_SHORT, c->i);
	tris += c->ni / 3;
}

// how the legs are turned under the body; unit turns metres into what the shader works in
static void set_legs(int left, int right, const Pose *p, float unit) {
	C3D_FVUnifSet(GPU_VERTEX_SHADER, left, cosf(p->leg[0]), sinf(p->leg[0]), p->leg[2] * unit, 0);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, right, cosf(p->leg[1]), sinf(p->leg[1]), p->leg[3] * unit, 0);
}

// enemies on their way in: the same pieces they break into, flying up into place (the shard shader is bound)
static void draw_arrivals(const C3D_Mtx *mvp) {
	C3D_Mtx m;
	C3D_FVUnifSet(GPU_VERTEX_SHADER, pInner, 0, 0, 0, 0);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, pFall, 1, 0, 0, 0); // not collapsing
	C3D_FVUnifSet(GPU_VERTEX_SHADER, pHitAt, 0, 0, 0, 0);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, pHitDir, 0, 0, 0, 0);
	for (int i = 0; i < MAX_SPAWNS; i++) {
		Pose pose;
		float p[3], yaw, appear;
		if (!game_enemy(i, &pose, p, &yaw, &appear) || appear >= 1) continue;
		object_mtx(&m, mvp, p[0], p[1], p[2], yaw, 1, 0);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, pMvp, &m);
		float s = sinf(yaw), c = cosf(yaw), ex = cam[0] - p[0], ez = cam[2] - p[2];
		C3D_FVUnifSet(GPU_VERTEX_SHADER, pEye, c * ex - s * ez, cam[1] - p[1], s * ex + c * ez, 0);
		C3D_FVUnifSet(GPU_VERTEX_SHADER, pLight, c * LIGHT[0] - s * LIGHT[2], LIGHT[1], s * LIGHT[0] + c * LIGHT[2], 0);
		C3D_FVUnifSet(GPU_VERTEX_SHADER, pBlend, pose.mix, 0, 0, 0);
		set_legs(pLegL, pLegR, &pose, 1);
		set_poses(model.pose, model.nv, pose);
		for (u32 n = 0; n < model.nshards && n < PIECES; n++) {
			float white, r[12];
			if (!game_assemble(i, n, &white, r)) continue;
			C3D_FVUnifSet(GPU_VERTEX_SHADER, pFlash, white, 0, 0, 0);
			for (int k = 0; k < 3; k++) C3D_FVUnifSet(GPU_VERTEX_SHADER, pRows + k, r[k * 4], r[k * 4 + 1], r[k * 4 + 2], r[k * 4 + 3]);
			C3D_DrawArrays(GPU_TRIANGLES, model.shard[n].start, model.shard[n].count);
			tris += model.shard[n].count / 3;
		}
	}
}

// see-through, so drawn after whatever stands behind it and without hiding anything itself
static void door_mtx(C3D_Mtx *m, const C3D_Mtx *mvp, int k) {
	float open = game_doors(), off[3];
	bool moving = k == game_ride(off);
	float a = hinge[k][3] * open + (moving ? off[2] : 0), s = sinf(a), c = cosf(a), hx = hinge[k][0], hz = hinge[k][2];
	object_mtx(m, mvp, hx - (c * hx + s * hz) + slide[k][0] * open + (moving ? off[0] : 0), slide[k][1] * open,
	           hz - (-s * hx + c * hz) + slide[k][2] * open + (moving ? off[1] : 0), a, 1, 0);
}

static void draw_glass(const C3D_Mtx *mvp) {
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
	C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR);
	for (int k = 0; k < npanes; k++)
		if (!game_pane_broken(k)) {
			int leaf = game_pane_door(k);
			C3D_Mtx m;
			if (leaf >= 0 && leaf < ndoors) door_mtx(&m, mvp, leaf); else Mtx_Copy(&m, mvp);
			C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMvp, &m);
			draw_chunk(&pane[k]);
		}
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMvp, mvp);
	C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
}

static void draw_actors(const C3D_Mtx *mvp, float tx, float ty) {
	C3D_Mtx m;
	for (int k = 0; k < ndoors; k++) {
		door_mtx(&m, mvp, k);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMvp, &m);
		draw_chunk(&door[k]);
	}
	C3D_BindProgram(&glass);
	C3D_SetAttrInfo(&poseAttr);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, gShine, set.shine, 0, 0, 0);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
	for (int i = 0; i < MAX_SPAWNS; i++) {
		Pose pose;
		float p[3], yaw, appear;
		if (!game_enemy(i, &pose, p, &yaw, &appear) || appear < 1) continue; // arrivals are drawn as pieces below
		float d[3] = {p[0] - cam[0], p[1] + 1 - cam[1], p[2] - cam[2]};
		float z = d[0] * cf[0] + d[1] * cf[1] + d[2] * cf[2];
		float x = d[0] * cr[0] + d[1] * cr[1] + d[2] * cr[2];
		float y = d[0] * cu[0] + d[1] * cu[1] + d[2] * cu[2];
		if (z < -1.2f || fabsf(x) > z * tx * 1.1f + 1.9f || fabsf(y) > z * ty + 1.7f) continue;
		int lod = 0;
		float far = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
		while (!set.detail && lod + 1 < LODS && far > lodFrom[lod + 1] * lodFrom[lod + 1]) lod++;
		object_mtx(&m, mvp, p[0], p[1], p[2], yaw, 0.001f, 0); // poses are stored in millimetres
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, gMvp, &m);
		// the viewer and the light, seen from the enemy
		float s = sinf(yaw), c = cosf(yaw), ex = cam[0] - p[0], ez = cam[2] - p[2];
		C3D_FVUnifSet(GPU_VERTEX_SHADER, gEye, (c * ex - s * ez) * 1000, (cam[1] - p[1]) * 1000, (s * ex + c * ez) * 1000, 0);
		C3D_FVUnifSet(GPU_VERTEX_SHADER, gLight, c * LIGHT[0] - s * LIGHT[2], LIGHT[1], s * LIGHT[0] + c * LIGHT[2], 0);
		C3D_FVUnifSet(GPU_VERTEX_SHADER, gBlend, pose.mix, 0, 0, 0);
		set_legs(gLegL, gLegR, &pose, 1000);
		set_poses(lodPose[lod], lodNv[lod], pose);
		C3D_DrawArrays(GPU_TRIANGLES, 0, lodNv[lod]);
		tris += lodNv[lod] / 3;
	}
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
	C3D_BindProgram(&piece);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, pInner, set.glow, 0, 0, 0);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, pFlash, 0, 0, 0, 0);
	for (int n = 0; n < MAX_BURSTS; n++) {
		if (!burstOn[n]) continue;
		const BurstInfo *b = &burstNow[n];
		object_mtx(&m, mvp, b->pos[0], b->pos[1], b->pos[2], b->yaw, 1, 0);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, pMvp, &m);
		float s = sinf(b->yaw), c = cosf(b->yaw), ex = cam[0] - b->pos[0], ez = cam[2] - b->pos[2];
		C3D_FVUnifSet(GPU_VERTEX_SHADER, pEye, c * ex - s * ez, cam[1] - b->pos[1], s * ex + c * ez, 0);
		C3D_FVUnifSet(GPU_VERTEX_SHADER, pLight, c * LIGHT[0] - s * LIGHT[2], LIGHT[1], s * LIGHT[0] + c * LIGHT[2], 0);
		C3D_FVUnifSet(GPU_VERTEX_SHADER, pBlend, b->pose.mix, 0, 0, 0);
		set_legs(pLegL, pLegR, &b->pose, 1);
		C3D_FVUnifSet(GPU_VERTEX_SHADER, pHitAt, b->at[0], b->at[1], b->at[2], 0);
		C3D_FVUnifSet(GPU_VERTEX_SHADER, pHitDir, b->dir[0], b->dir[1], b->dir[2], 0);
		set_poses(model.pose, model.nv, b->pose);
		for (u32 i = 0; i < model.nshards && i < PIECES; i++) {
			if (!shardNow[n][i].on) continue;
			const float *f = shardNow[n][i].fall, *r = shardNow[n][i].rows;
			C3D_FVUnifSet(GPU_VERTEX_SHADER, pFall, f[0], f[1], f[2], f[3]);
			for (int k = 0; k < 3; k++) C3D_FVUnifSet(GPU_VERTEX_SHADER, pRows + k, r[k * 4], r[k * 4 + 1], r[k * 4 + 2], r[k * 4 + 3]);
			C3D_DrawArrays(GPU_TRIANGLES, model.shard[i].start, model.shard[i].count);
			tris += model.shard[i].count / 3;
		}
	}
	draw_arrivals(mvp);
	C3D_BindProgram(&program);
	C3D_SetAttrInfo(&worldAttr);
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMvp, mvp);
}

// everything lying about, flying, or carried by an enemy (the plain shader is bound)
static void draw_items(const C3D_Mtx *mvp, float tx, float ty) {
	static ItemDraw list[MAX_ITEM_DRAWS];
	int n = game_items(list);
	for (int i = 0; i < n; i++) {
		const float *r = list[i].rows;
		float d[3] = {r[3] - cam[0], r[7] - cam[1], r[11] - cam[2]};
		float z = d[0] * cf[0] + d[1] * cf[1] + d[2] * cf[2];
		float x = d[0] * cr[0] + d[1] * cr[1] + d[2] * cr[2];
		float y = d[0] * cu[0] + d[1] * cu[1] + d[2] * cu[2];
		if (z < -1 || fabsf(x) > z * tx * 1.1f + 1.5f || fabsf(y) > z * ty + 1.5f) continue;
		C3D_Mtx m, all;
		for (int k = 0; k < 3; k++) m.r[k] = FVec4_New(r[k * 4], r[k * 4 + 1], r[k * 4 + 2], r[k * 4 + 3]);
		m.r[3] = FVec4_New(0, 0, 0, 1);
		Mtx_Multiply(&all, mvp, &m);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMvp, &all);
		int w = list[i].held ? IN_HAND : IN_WORLD;
		bool is_prop = list[i].kind == IT_PROP;
		u32 count = is_prop ? prop[list[i].model].n : itemMesh[list[i].kind][w].n;
		set_buffer(is_prop ? prop[list[i].model].v : itemMesh[list[i].kind][w].v);
		C3D_DrawArrays(GPU_TRIANGLES, 0, count);
		tris += count / 3;
	}
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMvp, mvp);
}

// turn about a point: around x (tip forward and back) then around z (roll)
static void turn_about(C3D_Mtx *m, float px, float py, float pz, float pitch, float roll, float dx, float dy, float dz) {
	float cp = cosf(pitch), sp = sinf(pitch), cr_ = cosf(roll), sr = sinf(roll);
	float r[3][3] = {{cr_, -sr * cp, sr * sp}, {sr, cr_ * cp, -cr_ * sp}, {0, sp, cp}};
	float p[3] = {px, py, pz}, d[3] = {dx, dy, dz};
	for (int k = 0; k < 3; k++)
		m->r[k] = FVec4_New(r[k][0], r[k][1], r[k][2], p[k] - r[k][0] * px - r[k][1] * py - r[k][2] * pz + d[k]);
	m->r[3] = FVec4_New(0, 0, 0, 1);
}

static Vtx *flashV; // your muzzle flash, in view space
static int nflash;

// your hands and what is in them: view space, in a depth range in front of the whole world
static void draw_hands(float iod, float fovy) {
	const Player *me = game_player();
	C3D_Mtx own, move, all;
	Mtx_PerspStereoTilt(&own, fovy, C3D_AspectRatioTop, NEAR, FAR, iod * 0.15f, FOCUS, false);
	C3D_DepthMap(true, -0.1f, 0.9f);
	if (nflash) { // first, so that the gun stands in front of its own flash
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMvp, &own);
		set_buffer(flashV);
		C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
		C3D_DrawArrays(GPU_TRIANGLES, 0, nflash);
		C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
	}
	if (me->held == IT_PROP) { // the thing itself, held up in the lower right corner
		float at = 1.2f, f = 120 / tanf(C3D_AngleFromDegrees(30)), k = 0.42f / fmaxf(prop[me->model].size, 0.12f);
		const float *c = prop[me->model].mid;
		turn_about(&move, 0, 0, 0, 0, 0, 150 * at / f - c[0] * k, -75 * at / f - c[1] * k - 0.4f * me->raise, -at - c[2] * k);
		for (int r = 0; r < 3; r++) move.r[r] = FVec4_New(r == 0 ? k : 0, r == 1 ? k : 0, r == 2 ? k : 0, move.r[r].w);
		Mtx_Multiply(&all, &own, &move);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMvp, &all);
		set_buffer(prop[me->model].v);
		C3D_DrawArrays(GPU_TRIANGLES, 0, prop[me->model].n);
		C3D_DepthMap(true, -1.0f, 0.0f);
		return;
	}
	int posed = me->held == IT_CLUB || me->held == IT_PIPE ? IT_BAT : me->held; // club and pipe swing as the bat does
	set_buffer(itemMesh[me->held][IN_VIEW].v);
	float sw = me->swing < 0 ? 0 : me->swing, drop = -0.4f * me->raise; // taking a thing brings it up from below
	if (me->held == IT_FIST) {
		if (me->swing >= 0) { // as in the game, empty hands are not seen until one of them hits
			int h = me->hand; // 0 right, 1 left
			float e = sw < 0.3f ? sw / 0.3f : sw < 0.65f ? 1 : (1 - sw) / 0.35f, away = 1 - (e < 0 ? 0 : e);
			turn_about(&move, 0, 0, 0, 0, 0, (h ? -0.9f : 0.9f) * away, -0.6f * away, 0.12f * away);
			Mtx_Multiply(&all, &own, &move);
			C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMvp, &all);
			int first = h ? FIST_VERTS : 0;
			C3D_DrawArrays(GPU_TRIANGLES, first, h ? itemMesh[IT_FIST][IN_VIEW].n - FIST_VERTS : FIST_VERTS);
		}
	} else {
		turn_about(&move, 0, -0.45f, -0.8f, -0.5f * me->raise, 0, 0, drop, 0);
		const float (*table)[12] = NULL;
		int len = 0;
#define USE(name) table = name, len = sizeof name / sizeof *name
		if (me->held == IT_PISTOL) USE(anim_pistol);
		else if (me->held == IT_SHOTGUN) USE(anim_shotgun);
		else if (me->held == IT_RIFLE) USE(anim_rifle);
		else if (me->held == IT_KATANA) USE(anim_katana);
		else if (posed == IT_BAT) USE(anim_bat);
		if (table && me->anim >= 0) { // the game's own tween, a sample every 1/ANIM_RATE of a game second
			int i = me->anim * ANIM_RATE;
			const float *r = table[i < len ? i : len - 1];
			C3D_Mtx a, b = move;
			for (int k = 0; k < 3; k++) a.r[k] = FVec4_New(r[k * 4], r[k * 4 + 1], r[k * 4 + 2], r[k * 4 + 3]);
			a.r[3] = FVec4_New(0, 0, 0, 1);
			Mtx_Multiply(&move, &b, &a);
		}
		Mtx_Multiply(&all, &own, &move);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMvp, &all);
		int n = itemMesh[me->held][IN_VIEW].n;
		if (me->held == IT_BAT) n = bat_verts[me->ammo < 0 ? 0 : me->ammo > 4 ? 4 : me->ammo]; // it loses its end, piece by piece
		C3D_DrawArrays(GPU_TRIANGLES, 0, n);
	}
	C3D_DepthMap(true, -1.0f, 0.0f);
}

// the red streak behind the katana's edge
static int slash_trail(Vtx *v, float t) {
	const float cut = 0.15f * 0.9f * 0.3f, fade = 0.25f;
	if (t < 0 || t > cut + fade) return 0;
	int n = t < cut ? 6 * (int)(12 * t / cut) : 72;
	float left = t < cut ? 1 : 1 - (t - cut) / fade;
	for (int i = 0; i < n; i++)
		v[i] = (Vtx){katana_trail[i].x, katana_trail[i].y, katana_trail[i].z, katana_trail[i].r, katana_trail[i].g, katana_trail[i].b, katana_trail[i].a * left};
	return n;
}

// the burst at the end of your gun, in view space; about 40 pixels across from its middle, more for the shotgun
static void build_flash(Vtx *v) {
	static const float right[3] = {1, 0, 0}, up[3] = {0, 1, 0};
	const Player *me = game_player();
	const float *m = muzzleAt[me->held];
	nflash = 0;
	if (me->held == IT_KATANA) nflash = slash_trail(v, me->anim);
	if (me->flash <= 0 || (me->held != IT_PISTOL && me->held != IT_SHOTGUN && me->held != IT_RIFLE)) return;
	float at[3] = {m[0], m[1], m[2] - 0.05f}, radius = -m[2] * (me->held == IT_SHOTGUN ? 0.25f : 0.19f);
	nflash = flash_burst(v, at, right, up, radius, 1 - me->flash, me->shot * 13);
}

// darker towards the edges of the screen
static int vignette(Vtx *v, float unit) {
	static const float out[4][2] = {{-60, -40}, {460, -40}, {460, 280}, {-60, 280}}, in[4][2] = {{90, 55}, {310, 55}, {310, 185}, {90, 185}};
	static const int order_[6] = {0, 1, 2, 0, 2, 3};
	int n = 0;
	for (int e = 0; e < 4; e++) {
		const float *q[4] = {out[e], out[(e + 1) % 4], in[(e + 1) % 4], in[e]};
		for (int k = 0; k < 6; k++, n++) {
			int c = order_[k];
			float r = (q[c][0] - 200) * unit, u = (120 - q[c][1]) * unit;
			v[n] = (Vtx){cam[0] + cf[0] * FOCUS + cr[0] * r + cu[0] * u, cam[1] + cf[1] * FOCUS + cr[1] * r + cu[1] * u,
			             cam[2] + cf[2] * FOCUS + cr[2] * r + cu[2] * u, 0, 0, 0, c < 2 ? 140 : 0};
		}
	}
	return n;
}

// a box in screen pixels, in front of everything at the depth 3D leaves alone
static int tint_box(Vtx *v, float unit, float x0, float y0, float x1, float y1, int r, int g, int b, int a) {
	static const int corner[6][2] = {{0, 0}, {0, 1}, {1, 1}, {0, 0}, {1, 1}, {1, 0}};
	for (int k = 0; k < 6; k++) {
		float x = ((corner[k][0] ? x1 : x0) - 200) * unit, y = (120 - (corner[k][1] ? y1 : y0)) * unit;
		v[k] = (Vtx){cam[0] + cf[0] * FOCUS + cr[0] * x + cu[0] * y, cam[1] + cf[1] * FOCUS + cr[1] * x + cu[1] * y,
		             cam[2] + cf[2] * FOCUS + cr[2] * x + cu[2] * y, r, g, b, a};
	}
	return 6;
}

static int screen_effects(Vtx *v, float unit) {
	static const u8 tints[5][3] = {{0, 0, 0}, {255, 150, 60}, {60, 140, 255}, {70, 230, 110}, {255, 190, 0}};
	int n = 0;
	if (set.tint) n += tint_box(v + n, unit, -60, -40, 460, 280, tints[set.tint][0], tints[set.tint][1], tints[set.tint][2], 30);
	if (set.scan)
		for (int y = 0; y < 240; y += 3) n += tint_box(v + n, unit, -60, y, 460, y + 1, 0, 0, 0, 55);
	if (set.grain) { // new specks every frame
		static u32 seed = 1;
		for (int i = 0; i < 220; i++) {
			seed = seed * 1664525u + 1013904223u;
			float x = (seed >> 8) % 400, y = (seed >> 20) % 240;
			int white = seed >> 31 ? 255 : 0;
			n += tint_box(v + n, unit, x, y, x + 1.5f, y + 1.5f, white, white, white, 70);
		}
	}
	return n;
}

// level pieces nearest first, so hidden pixels behind them are never shaded
static u16 order[MAX_CHUNKS];
static void sort_chunks(void) {
	float key[MAX_CHUNKS];
	for (u32 n = 0; n < drawn->n; n++) {
		const Chunk *c = &drawn->chunks[n];
		float k = (c->c[0] - cam[0]) * cf[0] + (c->c[1] - cam[1]) * cf[1] + (c->c[2] - cam[2]) * cf[2] - c->r * 0.5f;
		u32 i = n;
		for (; i > 0 && key[i - 1] > k; i--) { key[i] = key[i - 1]; order[i] = order[i - 1]; }
		key[i] = k; order[i] = n;
	}
}

static float crt; // seconds of loading card left
static int nover; // vertices drawn over everything: dimming, words, crosshair, vignette
static void draw_spin(const C3D_Mtx *mvp) {
	for (int k = 0; k < nspin; k++) {
		const float *p = spin[k].pivot, *u = spin[k].axis;
		float a = set.nospin ? 0 : fmodf(spin[k].speed * game_time(), 6.2831853f), s = sinf(a), c = cosf(a);
		float d[3] = {p[0] - cam[0], p[1] - cam[1], p[2] - cam[2]};
		float e[3] = {spin[k].c.c[0] - p[0], spin[k].c.c[1] - p[1], spin[k].c.c[2] - p[2]};
		float reach = spin[k].c.r + sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
		float z = d[0] * cf[0] + d[1] * cf[1] + d[2] * cf[2];
		float x = d[0] * cr[0] + d[1] * cr[1] + d[2] * cr[2];
		float y = d[0] * cu[0] + d[1] * cu[1] + d[2] * cu[2];
		if (z < NEAR - reach || fabsf(x) > z + 1.8f * reach || fabsf(y) > z * 0.6f + 1.4f * reach) continue;
		C3D_Mtx turn, m;
		for (int i = 0; i < 3; i++) {
			int j = (i + 1) % 3, l = (i + 2) % 3;
			float row[3];
			row[i] = c + u[i] * u[i] * (1 - c);
			row[j] = u[i] * u[j] * (1 - c) - u[l] * s;
			row[l] = u[i] * u[l] * (1 - c) + u[j] * s;
			turn.r[i] = FVec4_New(row[0], row[1], row[2], p[i] - (row[0] * p[0] + row[1] * p[1] + row[2] * p[2]));
		}
		turn.r[3] = FVec4_New(0, 0, 0, 1);
		Mtx_Multiply(&m, mvp, &turn);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMvp, &m);
		draw_chunk(&spin[k].c);
	}
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMvp, mvp);
}

static void draw_eye(C3D_RenderTarget *target, float iod, float fovy, float tx, float ty) {
	C3D_Mtx proj, view, mvp;
	Mtx_PerspStereoTilt(&proj, fovy, C3D_AspectRatioTop, NEAR, FAR, iod, FOCUS, false);
	view.r[0] = FVec4_New(cr[0], cr[1], cr[2], -(cr[0] * cam[0] + cr[1] * cam[1] + cr[2] * cam[2]));
	view.r[1] = FVec4_New(cu[0], cu[1], cu[2], -(cu[0] * cam[0] + cu[1] * cam[1] + cu[2] * cam[2]));
	view.r[2] = FVec4_New(-cf[0], -cf[1], -cf[2], cf[0] * cam[0] + cf[1] * cam[1] + cf[2] * cam[2]);
	view.r[3] = FVec4_New(0, 0, 0, 1);
	Mtx_Multiply(&mvp, &proj, &view);

	C3D_RenderTargetClear(target, C3D_CLEAR_ALL, game_player_hit() ? 0xB02020FF : 0xD8D8D8FF, 0);
	C3D_FrameDrawOn(target);
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMvp, &mvp);
	C3D_CullFace(GPU_CULL_BACK_CCW);
	C3D_FogGasMode(set.haze ? GPU_FOG : GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
	tris = 0;
	const u32 *seen = visible(cam, drawn == &shaded, drawn->n);
	for (u32 n = 0; n < drawn->n; n++) {
		const Chunk *c = &drawn->chunks[order[n]];
		if (seen && !(seen[order[n] / 32] >> (order[n] % 32) & 1)) continue;
		float d[3] = {c->c[0] - cam[0], c->c[1] - cam[1], c->c[2] - cam[2]};
		float z = d[0] * cf[0] + d[1] * cf[1] + d[2] * cf[2];
		float x = d[0] * cr[0] + d[1] * cr[1] + d[2] * cr[2];
		float y = d[0] * cu[0] + d[1] * cu[1] + d[2] * cu[2];
		if (z < NEAR - c->r || z > FAR + c->r) continue;
		// 1.1: the stereo views see a little further to each side
		if (fabsf(x) > z * tx * 1.1f + c->r * sqrtf(1 + tx * tx * 1.21f)) continue;
		if (fabsf(y) > z * ty + c->r * sqrtf(1 + ty * ty)) continue;
		draw_chunk(c);
	}
	draw_spin(&mvp);
	C3D_CullFace(GPU_CULL_NONE);
	draw_actors(&mvp, tx, ty);
	draw_items(&mvp, tx, ty);
	draw_glass(&mvp);
	set_buffer(dyn);
	if (ndyn > nclear) C3D_DrawArrays(GPU_TRIANGLES, 0, ndyn - nclear);
	if (nclear) {
		C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR);
		C3D_DrawArrays(GPU_TRIANGLES, ndyn - nclear, nclear);
	}
	if (game_taken() < 0 && !say_camera) draw_hands(iod, fovy);
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMvp, &mvp);
	C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
	set_buffer(dyn);
	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR); // crosshair over everything
	C3D_DrawArrays(GPU_TRIANGLES, ndyn, nover);
	C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
}

// four ticks placed at the depth of whatever is under them, so they look right in 3D
static int crosshair(Vtx *v) {
	float dist = fmaxf(aimDist, 0.4f);
	float s = dist * 0.006f;
	static const float quad[6][2] = {{0, -1}, {1, -1}, {1, 1}, {0, -1}, {1, 1}, {0, 1}};
	static const float axis[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
	int n = 0;
	if (set.cross == 2) return 0;
	if (set.cross == 1) { // a dot
		for (int k = 0; k < 6; k++) {
			float x = s * 1.4f * (quad[k][0] * 2 - 1), y = s * 1.4f * quad[k][1];
			v[n++] = (Vtx){cam[0] + cf[0] * dist + cr[0] * x + cu[0] * y, cam[1] + cf[1] * dist + cr[1] * x + cu[1] * y,
			               cam[2] + cf[2] * dist + cr[2] * x + cu[2] * y, 20, 20, 20, 255};
		}
		return n;
	}
	for (int a = 0; a < 4; a++)
		for (int k = 0; k < 6; k++) {
			float along = s * (1.5f + 2.5f * quad[k][0]), across = s * 0.45f * quad[k][1];
			float x = axis[a][0] * along - axis[a][1] * across, y = axis[a][1] * along + axis[a][0] * across;
			v[n++] = (Vtx){cam[0] + cf[0] * dist + cr[0] * x + cu[0] * y, cam[1] + cf[1] * dist + cr[1] * x + cu[1] * y,
			               cam[2] + cf[2] * dist + cr[2] * x + cu[2] * y, 20, 20, 20, 255};
		}
	return n;
}

// the little glitch squares where your sight meets what you could become
static int sparks(Vtx *v, const float at[3], unsigned seed) {
	static const float quad[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}};
	int n = 0;
	for (int i = 0; i < 14; i++) {
		unsigned r = (seed + i * 97u) * 2654435761u;
		float dx = ((r >> 4 & 255) - 128) / 900.0f, dy = ((r >> 12 & 255) - 128) / 900.0f, s = 0.008f + (r >> 20 & 7) * 0.002f;
		uint8_t shade = r >> 25 & 1 ? 20 : 250;
		for (int k = 0; k < 6; k++) {
			float x = dx + quad[k][0] * s, y = dy + quad[k][1] * s;
			v[n++] = (Vtx){at[0] - cf[0] * 0.25f + cr[0] * x + cu[0] * y, at[1] - cf[1] * 0.25f + cr[1] * x + cu[1] * y,
			               at[2] - cf[2] * 0.25f + cr[2] * x + cu[2] * y, shade, shade, shade, 220};
		}
	}
	return n;
}

// four corner ticks round the crosshair: a swap is there to be had (HotswitchCrosshair's Active)
static int swap_mark(Vtx *v) {
	float dist = fmaxf(aimDist, 0.4f), s = dist * 0.006f;
	static const float quad[6][2] = {{0, -1}, {1, -1}, {1, 1}, {0, -1}, {1, 1}, {0, 1}};
	static const float axis[4][2] = {{.707f, .707f}, {-.707f, .707f}, {.707f, -.707f}, {-.707f, -.707f}};
	int n = 0;
	for (int a = 0; a < 4; a++)
		for (int k = 0; k < 6; k++) {
			float along = s * (5 + 3 * quad[k][0]), across = s * 0.6f * quad[k][1];
			float x = axis[a][0] * along - axis[a][1] * across, y = axis[a][1] * along + axis[a][0] * across;
			v[n++] = (Vtx){cam[0] + cf[0] * dist + cr[0] * x + cu[0] * y, cam[1] + cf[1] * dist + cr[1] * x + cu[1] * y,
			               cam[2] + cf[2] * dist + cr[2] * x + cu[2] * y, 220, 20, 20, 255};
		}
	return n;
}

// a box on the screen, in front of everything, at the depth where 3D has no offset
static int screen_box(Vtx *v, float x, float y, float w, float h, float unit, uint8_t shade, uint8_t alpha) {
	static const int corner[6][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 1}, {1, 0}, {0, 0}};
	for (int k = 0; k < 6; k++) {
		float r = (x + w * corner[k][0] - 200) * unit, u = (120 - y - h * corner[k][1]) * unit;
		v[k] = (Vtx){cam[0] + cf[0] * FOCUS + cr[0] * r + cu[0] * u, cam[1] + cf[1] * FOCUS + cr[1] * r + cu[1] * u,
		             cam[2] + cf[2] * FOCUS + cr[2] * r + cu[2] * u, shade, shade, shade, alpha};
	}
	return 6;
}

static int crt_box(Vtx *v, float x, float y, float w, float h, float unit, uint8_t r, uint8_t g, uint8_t b) {
	int n = screen_box(v, x, y, w, h, unit, 0, 255);
	for (int i = 0; i < n; i++) v[i].r = r, v[i].g = g, v[i].b = b;
	return n;
}

// the loading card over the top screen; the bars bow a little, like the glass of an old tube
static int crt_vertices(Vtx *v, float unit, float left) {
	float t = 1 - left / CRT_TIME;
	bool card = t >= CRT_IN && t < CRT_OUT; // white behind the bars, or the level showing through
	float open_ = t < CRT_IN ? t / CRT_IN : t >= CRT_OUT ? (t - CRT_OUT) / (1 - CRT_OUT) : 0;
	float side = card ? 30 : t < CRT_IN ? 30 + 14 * (1 - open_) : 30 * (1 - open_);
	int n = card ? crt_box(v, -100, -60, 600, 360, unit, 255, 255, 255) : 0;
	int roll = crt_roll(left);
	for (unsigned i = 0; i < sizeof crtRows / sizeof *crtRows; i++) {
		int kind = crtRows[i].kind;
		if (!card && kind == CRT_FAINT) continue;
		for (int s = 0; s < 10; s++) { // ten pieces across, to curve
			float x = s * 40, mid = (x + 20 - 200) / 200.0f, y = (crtRows[i].y + roll) % 226 + 7, h = crtRows[i].h;
			y += (120 - y) / 120.0f * 5 * mid * mid;
			if (kind == CRT_BAR) n += crt_box(v + n, x, y, 40, h, unit, 12, 45, 58);
			else if (kind == CRT_COMB)
				for (int c = 0; c < 40; c += 8) n += crt_box(v + n, x + c, y, 3, h, unit, 85, 140, 160);
			else if (kind == CRT_DOTS) {
				if (card) n += crt_box(v + n, x, y, 40, h, unit, 185, 220, 230);
				for (int c = 0; c < 40; c += 8) n += crt_box(v + n, x + c + 2, y + 3, 3, h - 6, unit, 95, 150, 170);
			} else
				for (int c = 2; c < h; c += 4) n += crt_box(v + n, x, y + c, 40, 1, unit, 222, 240, 245);
		}
	}
	// the dark rim of the tube
	n += crt_box(v + n, -100, -60, 600, 66, unit, 4, 14, 20);
	n += crt_box(v + n, -100, 234, 600, 66, unit, 4, 14, 20);
	n += crt_box(v + n, -100, -60, 100 + side, 360, unit, 4, 14, 20);
	n += crt_box(v + n, 400 - side, -60, 100 + side, 360, unit, 4, 14, 20);
	return n;
}

// and the same card on the bottom screen, drawn by hand
static void crt_bottom(float left) {
	int roll = crt_roll(left);
	ui_begin(GFX_BOTTOM);
	ui_fill(0, 0, 320, 240, 0x040E14);
	ui_fill(8, 6, 304, 228, 0xFFFFFF);
	for (unsigned i = 0; i < sizeof crtRows / sizeof *crtRows; i++) {
		int y = (crtRows[i].y + roll) % 226 + 7, h = crtRows[i].h;
		if (y + h > 234) h = 234 - y;
		if (crtRows[i].kind == CRT_BAR) ui_fill(8, y, 304, h, 0x0C2D3A);
		else if (crtRows[i].kind == CRT_COMB) for (int x = 10; x < 310; x += 8) ui_fill(x, y, 3, h, 0x558CA0);
		else if (crtRows[i].kind == CRT_DOTS) {
			ui_fill(8, y, 304, h, 0xB9DCE6);
			for (int x = 10; x < 310; x += 8) ui_fill(x, y + 3, 3, h - 6, 0x5F96AA);
		} else for (int t = 2; t < h; t += 4) ui_fill(8, y + t, 304, 1, 0xDEF0F5);
	}
	ui_end();
}

// SUPER and HOT over a dimmed view, then the fade once the pyramid is taken; 0 when neither
static int ending_vertices(Vtx *v, float unit) {
	int word = game_ending(), n = 0;
	float taken = game_taken();
	if (taken >= 0) return screen_box(v, -100, -60, 600, 360, unit, 255, 255 * fminf(1, taken / 0.8f));
	if (!word) return 0;
	n += screen_box(v, -100, -60, 600, 360, unit, 0, 110);
	const WordRect *r = word == 1 ? word_super : word_hot;
	int count = word == 1 ? sizeof word_super / sizeof *r : sizeof word_hot / sizeof *r;
	for (int i = 0; i < count; i++) n += screen_box(v + n, r[i].x, r[i].y, r[i].w, r[i].h, unit, 255, r[i].a);
	return n;
}

// how some levels end: the connection goes. Which sound each uses, or NULL.
static const char *bye_track(int stage) {
	return stage == 4 ? "bye4" : stage == 10 || stage == 11 ? "bye1" : stage == 18 ? "bye2" : NULL;
}
static float bye_length(int stage) { return stage == 4 || stage == 10 ? 13.2f : 2.5f; } // then out through the tunnel

static int say_vertices(Vtx *v, const char *word, float unit);

// torn bars of static and the red box
static int bye_vertices(Vtx *v, float unit, int stage, float t) {
	bool told = stage == 4 || stage == 10; // subway and alley say why
	bool punch = told ? (t > 7 && t < 7.6f) || t > 12.4f : (t > 0.7f && t < 1.2f) || t > 1.9f;
	int bars = punch ? 70 : 3, n = 0;
	unsigned seed = (unsigned)(t * 24);
	for (int i = 0; i < bars; i++) {
		unsigned r = (seed * 131u + i * 97u) * 2654435761u;
		r ^= r >> 15, r *= 2246822519u, r ^= r >> 13;
		float w = 10 + (r >> 8 & 255), h = 1 + (r >> 20 & 7);
		n += screen_box(v + n, (int)(r % 440) - 40, (r >> 12) % 240, w, h, unit, r >> 24 & 1 ? 230 : r >> 25 & 127, punch ? 230 : 150);
	}
	if (told && t > 9 && t < 12.4f) {
		int red = n;
		n += say_vertices(v + n, "UNAUTHORIZED ACCESS", unit);
		for (int i = red; i < n; i++)
			if (v[i].r > 100) v[i].g = v[i].b = 20;
	}
	return n;
}

// a level's word, as large as it will fit, in the terminal's own letters
static int say_vertices(Vtx *v, const char *word, float unit) {
	if (!*word) return 0; // a pause
	int face = *word == '/'; // thin like SUPER, bold like HOT after a /
	if (face || *word == '\\') word++;
	char up[96]; // the game shows its big words in capitals
	size_t u = 0;
	for (; word[u] && u < sizeof up - 1; u++) up[u] = toupper((unsigned char)word[u]);
	up[u] = 0;
	word = up;
	int rows = 0, size[4], width[4], widest = 1, n = screen_box(v, -100, -60, 600, 360, unit, 0, 90);
	const char *line[4];
	for (const char *p = word; *p && rows < 4; rows++) { // long ones break at a space
		int k = strlen(p);
		if (k > 12) for (k = 12; k > 0 && p[k] != ' '; k--);
		if (!k) k = strcspn(p, " ");
		line[rows] = p; size[rows] = k; width[rows] = 0;
		for (int c = 0; c < k; c++) if (p[c] > 32 && p[c] < 127) width[rows] += GLYPH[face][p[c] - 32].advance; else width[rows] += GLYPH[face][0].advance;
		if (width[rows] > widest) widest = width[rows];
		p += k;
		while (*p == ' ') p++;
	}
	if (!rows) return n;
	float s = fminf(360.0f / widest, 220.0f / (GLYPH_EM * rows)) * say_size; // each word as large as the screen takes
	for (int i = 0; i < rows; i++) {
		float x = 200 - width[i] * s / 2, y = 120 + (i - rows * 0.5f) * GLYPH_EM * s;
		for (int c = 0; c < size[i]; c++) {
			int ch = (unsigned char)line[i][c] - 32;
			const Glyph *g = &GLYPH[face][ch > 0 && ch < 95 ? ch : 0];
			for (int r = g->first; r < g->first + g->n && n < 12000; r++) {
				const GlyphRect *q = &GLYPH_RECT[r];
				n += screen_box(v + n, x + q->x * s, y + q->y * s, q->w * s, q->h * s, unit, 255, 255);
			}
			x += g->advance * s;
		}
	}
	return n;
}

// everyone in, shattering three at a time: 20 s flat then 20 s in 3D, logged to the SD card
typedef struct { int frames, over17, over34, over50; float ms, cpu, gpu, maxMs, maxCpu, maxGpu; } Stats;
static Stats stats[2];
static float stressT = -1, breakT;
static int breakNext;
#define STRESS_LOG "sdmc:/superhot_stress.txt"

static void stress_wave(void) {
	game_reset(FOES_PISTOLS);
	game_stress();
	breakT = 2.5f; breakNext = 0;
}

static void stress_record(float ms) {
	Stats *s = &stats[stressT >= 20];
	float cpu = C3D_GetProcessingTime(), gpu = C3D_GetDrawingTime();
	s->frames++; s->ms += ms; s->cpu += cpu; s->gpu += gpu;
	s->maxMs = fmaxf(s->maxMs, ms); s->maxCpu = fmaxf(s->maxCpu, cpu); s->maxGpu = fmaxf(s->maxGpu, gpu);
	s->over17 += ms > 20; s->over34 += ms > 36; s->over50 += ms > 51;
}

static void stress_report(void) {
	FILE *f = fopen(STRESS_LOG, "a");
	if (f) fprintf(f, "Superhot 3DS " VERSION "  aa %d, corners %d, shadows %d, bloom %d, full detail %d\n", set.aa, set.corners, set.shadows, set.bloom, set.detail);
	ui_begin(GFX_BOTTOM);
	ui_frame("stress.txt");
	for (int k = 0; k < 2; k++) {
		const Stats *s = &stats[k];
		float n = s->frames ? s->frames : 1, fps = 1000 * n / (s->ms ? s->ms : 1);
		int row = 1 + k * 5;
		ui_text(2, row, UI_WHITE, "%s  avg %.1f fps", k ? "3D on " : "3D off", fps);
		ui_text(2, row + 1, UI_GREY, "worst frame %.1f ms", s->maxMs);
		ui_text(2, row + 2, UI_GREY, "CPU %.1f (%.1f)  GPU %.1f (%.1f)", s->cpu / n, s->maxCpu, s->gpu / n, s->maxGpu);
		ui_text(2, row + 3, UI_GREY, "below 60:%d 30:%d 20:%d", s->over17, s->over34, s->over50);
		if (f) fprintf(f, "%s: avg %.1f fps, worst %.1f ms, CPU %.1f/%.1f, GPU %.1f/%.1f, %d frames: %d below 60, %d below 30, %d below 20\n",
		               k ? "3D on" : "3D off", fps, s->maxMs, s->cpu / n, s->maxCpu, s->gpu / n, s->maxGpu, s->frames, s->over17, s->over34, s->over50);
	}
	if (f) fclose(f);
	ui_text(2, 12, UI_WHITE, f ? "saved to superhot_stress.txt" : "could not write to the SD card");
	ui_text(2, 13, UI_GREY, "A carry on");
	ui_end();
	while (aptMainLoop()) { gspWaitForVBlank(); hidScanInput(); if (hidKeysDown() & KEY_A) break; }
}

// ---- the top screen's targets: plain, anti-aliased (drawn twice the size), or 800 wide without 3D ----
enum { VIEW_PLAIN, VIEW_AA, VIEW_WIDE };
static C3D_RenderTarget *left, *right;
static int viewMode = -1;
static bool noAA3d; // there is no room for anti-aliasing twice over

static void drop_targets(void) {
	if (viewMode < 0) return;
	// closing from the HOME Menu leaves us without the screen: no refresh ever comes, so do not wait for one
	if (!aptShouldClose()) C3D_FrameSync();
	if (left) C3D_RenderTargetDelete(left);
	if (right) C3D_RenderTargetDelete(right);
	left = right = NULL;
	viewMode = -1;
}

static void set_view(int mode) {
	if (mode == viewMode) return;
	drop_targets();
	gfxSetWide(false);
	gfxSet3D(mode != VIEW_WIDE);
	if (mode == VIEW_WIDE) gfxSetWide(true);
	int h = mode == VIEW_AA ? 480 : 240, w = mode == VIEW_PLAIN ? 400 : 800;
	u32 flags = TRANSFER_FLAGS | (mode == VIEW_AA ? GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_XY) : 0);
	left = C3D_RenderTargetCreate(h, w, GPU_RB_RGBA8, GPU_RB_DEPTH24);
	right = mode == VIEW_WIDE ? NULL : C3D_RenderTargetCreate(h, w, GPU_RB_RGBA8, GPU_RB_DEPTH24);
	viewMode = mode;
	if (!left || (mode != VIEW_WIDE && !right)) { // not enough video memory: fall back
		if (mode == VIEW_PLAIN) die("no video memory");
		if (mode == VIEW_AA && osGet3DSliderState() > 0) noAA3d = true; // leave the setting alone
		else set.aa = set.hires = 0;
		set_view(VIEW_PLAIN);
		return;
	}
	C3D_RenderTargetSetOutput(left, GFX_TOP, GFX_LEFT, flags);
	if (right) C3D_RenderTargetSetOutput(right, GFX_TOP, GFX_RIGHT, flags);
}

// One walk through cyberspace: the rooms are drawn out of sight, then shown as the game shows them, in blocks.
// False if the app is being closed.
static bool run_walk(int which, float fovy) {
	if (viewMode >= 0) { drop_targets(); gfxSetWide(false); gfxSet3D(false); gspWaitForVBlank(); }
	walk_forget();
	free_level(&level);
	free_level(&shaded);
	loaded = WALK_STAGE + which; // whatever comes next reads its own rooms again
	load_level(&level, in_stage("level_full.bin"));
	load_collision(in_stage("coll.bin"));
	static Chunk extra[3]; // the cage's door, its back wall, the light
	FILE *f = fopen(in_stage("extra.bin"), "rb");
	if (!f) die("extra.bin missing");
	for (int k = 0; k < 3; k++) read_chunk(&extra[k], f);
	fclose(f);
	C3D_RenderTarget *unseen = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24);
	u8 *pixels = linearAlloc(400 * 240 * 3);
	if (!unseen || !pixels) die("no video memory");

	static u8 grid[WALK_ROWS][WALK_COLS], red[WALK_ROWS][WALK_COLS];
	static const float speeds[6] = {0.5f, 0.75f, 1, 1.25f, 1.5f, 2};
	walk_begin(which);
	u64 last = svcGetSystemTick();
	bool open = false, over = false;
	while (!over && (open = aptMainLoop())) {
		hidScanInput();
		u32 down = hidKeysDown(), held = hidKeysHeld();
		u64 now = svcGetSystemTick();
		float dt = (now - last) / (float)SYSCLOCK_ARM11;
		last = now;
		if (dt > 0.1f) dt = 0.1f;
		angularRate g;
		hidGyroRead(&g);
		calibrate(&g);
		float look = speeds[set.look], dyaw = 0, dpitch = 0;
		if (set.gyro && calibrated) {
			float rx = (g.x - biasX) / dpsPerRaw, rz = (g.z - biasZ) / dpsPerRaw;
			if (fabsf(rz) >= 1.5f) dyaw = (set.turnflip ? -1 : 1) * C3D_AngleFromDegrees(rz * dt) * look;
			if (fabsf(rx) >= 1.5f) dpitch = (set.tiltflip ? 1 : -1) * C3D_AngleFromDegrees(rx * dt) * look;
		}
		circlePosition pad;
		hidCircleRead(&pad);
		float side = abs(pad.dx) > 20 ? pad.dx / 156.0f : 0, ahead = abs(pad.dy) > 20 ? pad.dy / 156.0f : 0;
		float len = hypotf(side, ahead);
		if (len > 1) side /= len, ahead /= len;
		WalkView v;
		over = walk_step(down, held, 1.5f * look * dt, dt, side, ahead, dyaw, dpitch, &v) || (down & KEY_START);

		if (v.show) {
			float cp = cosf(v.pitch), fw[3] = {-sinf(v.yaw) * cp, sinf(v.pitch), -cosf(v.yaw) * cp}, rt[3] = {cosf(v.yaw), 0, -sinf(v.yaw)};
			float up[3] = {rt[1] * fw[2] - rt[2] * fw[1], rt[2] * fw[0] - rt[0] * fw[2], rt[0] * fw[1] - rt[1] * fw[0]};
			C3D_Mtx proj, view, mvp;
			Mtx_PerspStereoTilt(&proj, fovy, C3D_AspectRatioTop, NEAR, 150, 0, FOCUS, false);
			view.r[0] = FVec4_New(rt[0], rt[1], rt[2], -(rt[0] * v.eye[0] + rt[1] * v.eye[1] + rt[2] * v.eye[2]));
			view.r[1] = FVec4_New(up[0], up[1], up[2], -(up[0] * v.eye[0] + up[1] * v.eye[1] + up[2] * v.eye[2]));
			view.r[2] = FVec4_New(-fw[0], -fw[1], -fw[2], fw[0] * v.eye[0] + fw[1] * v.eye[1] + fw[2] * v.eye[2]);
			view.r[3] = FVec4_New(0, 0, 0, 1);
			Mtx_Multiply(&mvp, &proj, &view);
			C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
			C3D_RenderTargetClear(unseen, C3D_CLEAR_ALL, 0x000000FF, 0);
			C3D_FrameDrawOn(unseen);
			C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMvp, &mvp);
			C3D_CullFace(GPU_CULL_BACK_CCW);
			C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
			for (u32 n = 0; n < level.n; n++) draw_chunk(&level.chunks[n]);
			C3D_CullFace(GPU_CULL_NONE);
			if (v.door) draw_chunk(&extra[0]);
			if (v.back) draw_chunk(&extra[1]);
			if (v.light) draw_chunk(&extra[2]);
			C3D_FrameEnd(0);
			C3D_SyncDisplayTransfer((u32 *)unseen->frameBuf.colorBuf, GX_BUFFER_DIM(240, 400), (u32 *)pixels, GX_BUFFER_DIM(240, 400), TRANSFER_FLAGS);
			GSPGPU_InvalidateDataCache(pixels, 400 * 240 * 3);
			for (int j = 0; j < WALK_ROWS; j++)
				for (int i = 0; i < WALK_COLS; i++) {
					const u8 *p = pixels + ((i * 400 / 64 + 3) * 240 + 239 - (j * 10 + 5)) * 3; // blue green red
					red[j][i] = p[2] > 60 && p[2] * 2 > p[1] * 5;
					grid[j][i] = red[j][i] ? p[2] : (p[0] + p[1] + p[2]) / 3;
				}
		} else memset(grid, 0, sizeof grid), memset(red, 0, sizeof red);
		walk_draw(grid, red);
		gfxFlushBuffers();
		gfxScreenSwapBuffers(GFX_TOP, false);
		gspWaitForVBlank();
	}

	walk_forget();
	linearFree(pixels);
	if (!aptShouldClose()) C3D_FrameSync();
	C3D_RenderTargetDelete(unseen);
	for (int k = 0; k < 3; k++) free_chunk(&extra[k]);
	loaded = -1;
	return open;
}

int main(void) {
	gfxInitDefault();
	gfxSetDoubleBuffering(GFX_BOTTOM, false);
	C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 2);
	romfsInit();
	settings_load();
	load_enemies();
	load_lod();
	load_sounds();
	load_names();

	DVLB_s *dvlb = DVLB_ParseFile((u32 *)vshader_shbin, vshader_shbin_size);
	shaderProgramInit(&program);
	shaderProgramSetVsh(&program, &dvlb->DVLE[0]);
	C3D_BindProgram(&program);
	uMvp = shaderInstanceGetUniformLocation(program.vertexShader, "mvp");
	DVLB_s *glassDvlb = DVLB_ParseFile((u32 *)crystal_shbin, crystal_shbin_size);
	shaderProgramInit(&glass);
	shaderProgramSetVsh(&glass, &glassDvlb->DVLE[0]);
	gMvp = shaderInstanceGetUniformLocation(glass.vertexShader, "mvp");
	gEye = shaderInstanceGetUniformLocation(glass.vertexShader, "eye");
	gLight = shaderInstanceGetUniformLocation(glass.vertexShader, "light");
	gBlend = shaderInstanceGetUniformLocation(glass.vertexShader, "blend");
	gShine = shaderInstanceGetUniformLocation(glass.vertexShader, "shine");
	gLegL = shaderInstanceGetUniformLocation(glass.vertexShader, "legl");
	gLegR = shaderInstanceGetUniformLocation(glass.vertexShader, "legr");
	DVLB_s *pieceDvlb = DVLB_ParseFile((u32 *)shard_shbin, shard_shbin_size);
	shaderProgramInit(&piece);
	shaderProgramSetVsh(&piece, &pieceDvlb->DVLE[0]);
#define U(name) shaderInstanceGetUniformLocation(piece.vertexShader, name)
	pMvp = U("mvp"); pEye = U("eye"); pLight = U("light"); pBlend = U("blend");
	pFall = U("fall"); pHitAt = U("hitat"); pHitDir = U("hitdir"); pRows = U("rows"); pInner = U("inner"); pFlash = U("flash"); pLegL = U("legl"); pLegR = U("legr");
#undef U

	AttrInfo_Init(&worldAttr);
	AttrInfo_AddLoader(&worldAttr, 0, GPU_FLOAT, 3);
	AttrInfo_AddLoader(&worldAttr, 1, GPU_UNSIGNED_BYTE, 4);
	AttrInfo_Init(&poseAttr);
	AttrInfo_AddLoader(&poseAttr, 0, GPU_SHORT, 4);
	AttrInfo_AddLoader(&poseAttr, 1, GPU_BYTE, 4);
	AttrInfo_AddLoader(&poseAttr, 2, GPU_SHORT, 4);
	AttrInfo_AddLoader(&poseAttr, 3, GPU_BYTE, 4);
	C3D_SetAttrInfo(&worldAttr);

	// pass the vertex color straight through
	C3D_TexEnv *env = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, 0, 0);
	C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);

	dyn = linearAlloc(MAX_DYN_VERTS * sizeof(Vtx));
	flashV = linearAlloc(FLASH_VERTS * sizeof(Vtx));
	if (!dyn || !flashV) die("out of memory");
	static C3D_FogLut fog;
	FogLut_Exp(&fog, 0.05f, 1.5f, NEAR, FAR);
	C3D_FogColor(0xD8D8D8);
	C3D_FogLutBind(&fog);

	const float fovy = C3D_AngleFromDegrees(60), ty = tanf(fovy / 2), tx = ty * C3D_AspectRatioTop;

	HIDUSER_EnableGyroscope();
	HIDUSER_GetGyroscopeRawToDpsCoefficient(&dpsPerRaw);
	splash_play();
	calibration_screen();

	float eye = PLAYER_EYE_DEFAULT, start[3] = {0, 0, 0};
	float feet[3], vy = 0, yaw = 0, pitch = 0, timeScale = MIN_TIME;
	float air = -1; // real seconds since you jumped, below zero otherwise
	bool trigger = false; // the attack button went down to attack, and is still down
	const char *word = NULL; // what the level is saying just now
	int phase = -2;          // of the last level
	enum { AT_MENU, PLAYING, PAUSED, STORY } at = AT_MENU;
	bool restart = true, quit = false, redraw = true, onward = false, atTerminal = false; // reading a secret
	float replaying = -1; // seconds into the replay of the run just finished
	bool aimSwap = false;
	float good[3], offTime = 0; // the last spot on the level's floor, and how long you have been off it
	bool haveGood = false;
	float bye = -1; // seconds into the level's disconnect
	bool byeDone = false;
	float age = 0, pendL = 0, pendR = 0, fpsShown = 60;
	int frame = 0;
	main_open();
	music_start("boot"); // piOS coming up
	u64 last = svcGetSystemTick();

	while (aptMainLoop() && !quit) {
		hidScanInput();
		u32 down = hidKeysDown(), held = hidKeysHeld();

		u64 now = svcGetSystemTick();
		float dt = (now - last) / (float)SYSCLOCK_ARM11;
		last = now;
		float ms = dt * 1000;
		if (dt > 0.1f) dt = 0.1f;

		angularRate g;
		hidGyroRead(&g);
		calibrate(&g);

		touchPosition touch;
		hidTouchRead(&touch);

		if (at == STORY) {
			int r = story_step(down, dt);
			gfxFlushBuffers();
			gfxScreenSwapBuffers(GFX_TOP, false);
			gspWaitForVBlank();
			if (r == STORY_ON) continue;
			if (r == STORY_WALK) {
				if (!run_walk(story_walk(), fovy)) break;
				story_walked();
				last = svcGetSystemTick();
				continue;
			}
			if (r == STORY_MENU) { at = AT_MENU; main_open(); continue; }
			at = PLAYING, restart = !atTerminal, redraw = true, down = 0, atTerminal = trigger = false;
		}

		if (at == AT_MENU) {
			if (viewMode >= 0) { // the menu draws straight to the screen, in 2D
				drop_targets();
				gfxSetWide(false);
				gfxSet3D(false);
				gspWaitForVBlank();
			}
			int r = main_step(down, &touch);
			if (r == DO_QUIT) break;
			if (r == DO_CALIBRATE) calibration_screen(), main_open();
			if (r == DO_START) {
				at = PLAYING, restart = true, stage = menu_level, loaded = -1, save_progress(stage);
				// what the game says before this level, unless you only want to carry on
				bool skip = set.quick && menu_continue && stage > 0;
				if (!skip && (story_open(stage) || story_tunnel())) { at = STORY; continue; }
			}
			if (r == DO_STRESS) at = PLAYING, memset(stats, 0, sizeof stats), stressT = 0, stage = CAGE_STAGE;
			gfxFlushBuffers();
			gfxScreenSwapBuffers(GFX_TOP, false);
			gspWaitForVBlank();
			if (at == AT_MENU) continue;
						down = 0;
			redraw = true;
		}

		bool wasPaused = at == PAUSED;
		if (at == PAUSED) {
			int r = pause_step(down, &touch);
			if (r != DO_NOTHING) at = PLAYING, redraw = true;
			if (r == DO_RESTART) restart = true, loaded = -1; // the last level goes back to its first fight
			if (r == DO_CALIBRATE) calibration_screen();
			if (r == DO_STRESS) memset(stats, 0, sizeof stats), stressT = 0, stage = CAGE_STAGE, restart = true;
			if (r == DO_NEXT) onward = true;
			if (r == DO_MENU) { music_stop(); at = AT_MENU; main_open(); continue; }
		} else if ((down & KEY_START) && stressT < 0 && bye < 0 && crt <= 0) { // the loading card draws over the menu
			at = PAUSED;
			wasPaused = true;
			pause_open();
			pause_step(0, &touch);
		}

		if (onward && !byeDone && bye_track(stage)) { // some levels disconnect you first
			onward = false;
			bye = 0;
			music_start(bye_track(stage));
		}
		if (onward) { // the next level, by way of any story that comes first
			onward = false;
			int next = stage + 1;
			stage = next % level_count, save_progress(stage), restart = true;
			// after a disconnect you always leave by the tunnel, story or not
			if (story_open(next) || (byeDone && story_out())) {
				if (viewMode >= 0) { drop_targets(); gfxSetWide(false); gfxSet3D(false); gspWaitForVBlank(); }
				at = STORY;
				continue;
			}
		}
		game_options(set.endless, set.bounce, set.muzzle);
		unsigned mods = settings_mods();
		game_rules(set.waves, mods);
#ifdef FAITHFUL
		// endless play has it everywhere, as in the game (HotswitchMod)
		game_swap_rule(HAS(mods, MOD_HOTSWITCH) || set.waves || swap_level(stage) ? 1 : 0);
#else
		game_swap_rule(HAS(mods, MOD_HOTSWITCH) || set.swap == 1 || (set.swap == 0 && swap_level(stage)));
#endif
		drawn = set.corners ? &shaded : &level;
		if (set.waves) save_kills(game_kills());
		if (restart) {
			if (set.waves) saves_write();
			if (stage != loaded) {
				C3D_FrameBegin(0); // waits for the GPU to finish with the old rooms
				load_stage(stage);
				C3D_FrameEnd(0);
				last = svcGetSystemTick();
			}
			if (stage == HUM_STAGE) music_start("hum"); else music_stop();
			// stand on the floor under the level's camera
			float ground;
			eye = PLAYER_EYE_DEFAULT;
			start[0] = spawn[0]; start[1] = spawn[1] - PLAYER_EYE_DEFAULT; start[2] = spawn[2];
			if (world_ground(start, &ground)) {
				float h = spawn[1] - ground;
				if (h > 1.4f && h < 1.8f) eye = h;
				start[1] = ground;
			}
			drawn = set.corners ? &shaded : &level;
			memcpy(feet, start, sizeof feet);
			haveGood = false, offTime = 0;
			yaw = spawn[3]; pitch = 0; vy = 0; air = -1; trigger = false; timeScale = MIN_TIME; age = 0; pendL = pendR = 0;
			game_loadout(set.weapon == OWN_WEAPON ? give : set.weapon, set.layout, feet, yaw);
			game_reset(set.foes);
			replaying = -1, bye = -1, byeDone = false;
			// these two are nothing but their script, whatever the enemy setting
			say_load(set.foes == FOES_LEVEL || stage == 12 || stage == 19 ? in_stage("say.txt") : "");
			camT = glitchT = 0;
			hud_said(NULL);
			word = NULL;
			phase = -2;
			if (stressT >= 0) stress_wave(); // the same level and spot every time
			restart = false;
			redraw = true;
			if (stressT < 0) crt = CRT_TIME;
		}
		float moved[3];
		if (game_warp(moved, &yaw, &pitch)) { // the last level has put you somewhere
			haveGood = false, offTime = 0;
			eye = PLAYER_EYE_DEFAULT; vy = 0;
			feet[0] = moved[0]; feet[1] = moved[1] - eye; feet[2] = moved[2];
			float ground;
			if (!game_hover() && world_ground(feet, &ground)) feet[1] = ground;
		}
		if (game_phase() != phase && stressT < 0) { // each fight has its own words
			phase = game_phase();
			if (phase >= -1 && set.foes == FOES_LEVEL) {
				char name[16];
				snprintf(name, sizeof name, "say_%d.txt", phase);
				say_load(in_stage(name));
				word = NULL;
				if (phase >= 0 && phase < 5) hud_said("L+R at the core: jump in");
			}
		}
		if (crt > 0) {
			static int shown = -1;
			if (crt_roll(crt) != shown) crt_bottom(crt), shown = crt_roll(crt);
			if ((crt -= dt) <= 0) redraw = true, shown = -1;
		}

		if (stressT >= 0) {
			if (down & (KEY_START | KEY_B)) { stressT = -1; restart = true; redraw = true; }
			else {
				stressT += dt;
				breakT -= dt;
				if (breakT <= 0) {
					if (breakNext >= MAX_ENEMIES) stress_wave();
					else {
						for (int k = 0; k < 3 && breakNext < MAX_ENEMIES; k++) game_break(breakNext++, cam);
						breakT = breakNext >= MAX_ENEMIES ? 3.0f : 1.5f;
					}
				}
				// look at whoever is left
				float sx = 0, sz = 0;
				int live = 0;
				for (int i = 0; i < MAX_SPAWNS; i++) {
					Pose pose;
					float p[3], eyaw, appear;
					if (game_enemy(i, &pose, p, &eyaw, &appear)) { sx += p[0] - feet[0]; sz += p[2] - feet[2]; live++; }
				}
				if (live) yaw = atan2f(-sx, -sz);
				pitch = -0.05f;
				float look[3] = {-sinf(yaw), 0, -cosf(yaw)};
				game_update(dt * 0.4f, dt, feet, eye, look);
			}
		} else if (at == PLAYING && bye >= 0) {
			bye += dt;
			if (bye >= bye_length(stage) || (bye > 2 && (down & KEY_A))) music_stop(), bye = -1, byeDone = onward = true;
		} else if (at == PLAYING && replaying >= 0) {
			replaying += dt;
			if ((down & (KEY_A | KEY_B | KEY_R)) || !game_replay_step(dt, feet, &eye, &yaw, &pitch)) replaying = -1, onward = true;
		} else if (at == PLAYING && !wasPaused && !restart && crt <= 0) {
			float turnRate = 0;
			static const float speeds[6] = {0.5f, 0.75f, 1, 1.25f, 1.5f, 2};
			float look_speed = speeds[set.look];
			if (set.gyro && calibrated) {
				float rx = (g.x - biasX) / dpsPerRaw, rz = (g.z - biasZ) / dpsPerRaw; // x tilts, z turns
				if (fabsf(rz) < 1.5f) rz = 0;
				if (fabsf(rx) < 1.5f) rx = 0;
				yaw += (set.turnflip ? -1 : 1) * C3D_AngleFromDegrees(rz * dt) * look_speed;
				pitch += (set.tiltflip ? 1 : -1) * C3D_AngleFromDegrees(rx * dt) * look_speed;
				turnRate = hypotf(rx, rz);
			}
			// buttons: looking around that does not move time, for when you cannot turn your body
			if (held & KEY_Y) yaw += 1.5f * look_speed * dt;
			if (held & KEY_A) yaw -= 1.5f * look_speed * dt;
			if (held & KEY_X) pitch += 1.5f * look_speed * dt;
			if ((held & KEY_B) && !(set.jump == 1 && set.gyro)) pitch -= 1.5f * look_speed * dt;
			if (pitch > 1.5f) pitch = 1.5f;
			if (pitch < -1.5f) pitch = -1.5f;

			float walked = 0;
			bool slomo = false; // jump held in the air
			if (!game_player_hit() && !game_hover()) {
				circlePosition pad;
				hidCircleRead(&pad);
				int dead = set.pad == 0 ? 10 : set.pad == 2 ? 45 : 20;
				float side = abs(pad.dx) > dead ? pad.dx / 156.0f : 0, fwd = abs(pad.dy) > dead ? pad.dy / 156.0f : 0;
				float len = hypotf(side, fwd);
				if (len > 1) side /= len, fwd /= len;
				if (say_block) side = fwd = len = 0, down &= ~(KEY_DUP | KEY_TOUCH), held &= ~KEY_TOUCH;
				float sy = sinf(yaw), cy = cosf(yaw), ox = feet[0], oz = feet[2];
				float speed = WALK_SPEED * (HAS(mods, MOD_FASTMOVE) ? 1.1f : 1);
				float mx = -sy * fwd + cy * side, mz = -cy * fwd - sy * side;
				// B jumps only while the gyro does the looking; without it the bottom screen stands in
				u32 JUMP = set.jump == 4 ? (set.lefty ? KEY_R : KEY_L) : set.jump == 0 ? KEY_DUP : set.jump == 1 && set.gyro ? KEY_B : set.jump == 3 ? 0 : KEY_TOUCH;
				bool grounded = vy <= 0 && world_grounded(feet);
				if (grounded) air = -1;
				bool hop = set.jump == 3 && len > 0.5f && world_hoppable(feet, mx / hypotf(mx, mz), mz / hypotf(mx, mz));
				if (grounded && ((down & JUMP) || hop)) vy = JUMP_SPEED, air = 0;
				if (air >= 0) air += dt, speed *= 1.5f; // jumpSpeedupMultiplier
				slomo = air > SLOMO_AFTER && (held & JUMP);
				float mdt = slomo ? dt * SLOMO_SCALE : dt;
				world_move(feet, mx * speed * mdt, mz * speed * mdt);
				world_fall(feet, &vy, mdt);
				// climbed out of the level (there is no dying out there): back to the last spot on its floor
				if (world_grounded(feet)) {
					if (nav_near(feet)) memcpy(good, feet, sizeof good), haveGood = true, offTime = 0;
					else if (haveGood && (offTime += dt) > 1.5f) memcpy(feet, good, sizeof feet), vy = 0, offTime = 0;
				}
				walked = mdt > 0 ? hypotf(feet[0] - ox, feet[2] - oz) / mdt : 0; // pushing on a wall does not count
				say_player(feet, len > 0);
				if (say_camera) camT += hypotf(feet[0] - ox, feet[2] - oz) * 0.05f + dt * 0.01f;
				if (camT >= 1) say_camera_done();
			}

			age += dt;
			if (crt <= 0 && stressT < 0) {
				word = say_step(dt, dt * fmaxf(timeScale, game_shift()), game_standing());
				if (say_new && *word) hud_said(word);
				const char *track = say_music();
				if (track) { if (!strcmp(track, "stop")) music_stop(); else music_start(track); }
				if (say_glitch) glitchT = 0.3f, music_start("glitch");
				if (say_end) { // the script moves on by itself
					save_cleared(stage);
					if (!settings_mods()) save_time(stage, game_time());
					if (stage == 19) byeDone = true; // out by the tunnel
					say_load("");
					onward = true;
				}
			}
			float cp = cosf(pitch), fw[3] = {-sinf(yaw) * cp, sinf(pitch), -cosf(yaw) * cp};
			float head[3] = {feet[0], feet[1] + eye, feet[2]}, aim[3] = {-sinf(yaw), 0, -cosf(yaw)};
			if (game_taken() > 2) { // on to the next, by way of the run played back
				save_cleared(stage);
				if (!settings_mods()) save_time(stage, game_time()); // cheats and challenges do not set records
				if (!set.no_replay && stressT < 0 && game_replay_start()) replaying = 0, crt = 0, hud_said("A: skip replay");
				else onward = true;
			}
			if (feet[1] < start[1] - 15) restart = true; // fell out of the level

			// what the shoulder buttons ask for
			bool use = false, take = false, toss = false;
			u32 TAKE = set.lefty ? KEY_L : KEY_R, SIDE = set.lefty ? KEY_R : KEY_L;
			u32 TOSS = set.jump == 4 ? KEY_DUP | KEY_DDOWN | KEY_DLEFT | KEY_DRIGHT : SIDE;
			if (game_player_hit()) {
				if (down & (KEY_R | KEY_L)) {
					if (HAS(mods, MOD_NORESTART)) { at = AT_MENU; main_open(); } // norestarts: back to piOS
					else restart = true;
				}
			} else { // R takes what you look at or uses what you hold; L throws; both together swap bodies
				bool can_swap = game_swap_ready();
				bool r = down & TAKE;
				// only when a swap is possible does either button wait a moment for the other
				if (set.jump != 4) {
					if (down & TOSS) pendL = can_swap ? 0.16f : 0.001f;
				} else { // the other shoulder button jumps, so a swap is that one with take, and a throw is at once
					toss = down & TOSS;
					if (can_swap && (((down & SIDE) && (r || pendR > 0 || (held & TAKE))) || (r && (held & SIDE)))) {
						pendR = 0; r = false;
						if (game_swap(feet, head, fw, &yaw)) vy = 0, haveGood = false, offTime = 0;
					}
				}
				if (r && can_swap) pendR = 0.16f, r = false;
				if (pendL > 0 && (pendR > 0 || (down & TAKE))) {
					pendL = pendR = 0; r = false;
					if (game_swap(feet, head, fw, &yaw)) vy = 0, haveGood = false, offTime = 0;
				}
				if (pendL > 0 && (pendL -= dt) <= 0) toss = true;
				if (pendR > 0 && (pendR -= dt) <= 0) r = true;
				if (r) {
					const Player *me = game_player();
					bool gunless = me->held == IT_FIST || ((me->held == IT_PISTOL || me->held == IT_SHOTGUN || me->held == IT_RIFLE) && me->ammo <= 0);
					if (game_target(head, fw) >= 0 && (gunless || me->aimed)) take = true;
					else use = true;
				}
			}
			if (game_hover()) use = take = toss = false; // nothing to do up here but jump
			if (say_block || say_camera) use = take = toss = false;
			if ((use || take) && game_secret(head, fw)) { // time stands still while you read
				save_secret(stage);
				if (story_secret(stage)) {
					if (viewMode >= 0) { drop_targets(); gfxSetWide(false); gfxSet3D(false); gspWaitForVBlank(); }
					at = STORY, atTerminal = true;
					continue;
				}
			}
			if ((use || take) && game_grab(feet, aim)) use = take = false;
			if ((use || take) && game_snatch(head, fw)) use = take = false;
			if (take) game_take(head, fw);
			if (toss) game_throw(head, fw);
			if (use) game_attack(head, fw), trigger = true;
			else if (!(held & TAKE)) trigger = false;
			else if (trigger) game_hold(dt, head, fw);

			float target = time_scale_target(walked, HAS(mods, MOD_FREELOOK) ? 0 : turnRate);
			if (HAS(mods, MOD_TIMEZERO) && target <= MIN_TIME) target = 0;
			if (HAS(mods, MOD_FASTTIME)) target = fmaxf(target, 0.03f); // TimeControl's higher floor
			if (HAS(mods, CHEAT_PAUSE)) target = 0.05f; // PlayablePause
			if (air >= 0) target = fmaxf(target, 0.75f); // the jump's own time shifter
			if (slomo) target = timeScale = SLOMO_SCALE;
			timeScale += (target - timeScale) * fminf(1, dt * 12);
			float now = game_hover() ? 0 : fmaxf(timeScale, game_shift());
			game_hands(dt * now, head, fw);
			float look[3] = {-sinf(yaw), 0, -cosf(yaw)};
			game_update(dt * now, dt, feet, eye, look);
			const char *hint = game_hint();
			if (hint) hud_said(hint);
			if (stressT < 0) game_record(dt * now, dt, feet, eye, yaw, pitch);
		}

		float sy = sinf(yaw), cy = cosf(yaw), sp = sinf(pitch), cp = cosf(pitch);
		cam[0] = feet[0]; cam[1] = feet[1] + eye; cam[2] = feet[2];
		cr[0] = cy; cr[1] = 0; cr[2] = -sy;
		cu[0] = sy * sp; cu[1] = cp; cu[2] = cy * sp;
		cf[0] = -sy * cp; cf[1] = sp; cf[2] = -cy * cp;
		float view_fovy = fovy, view_ty = ty;
		if (say_camera && at == PLAYING) {
			float p = fminf(1, fmaxf(0.01f, camT)), a = powf(p, 4.5f), s = a / (a + powf(1 - p, 4.5f));
			view_fovy = C3D_AngleFromDegrees(3.5f + 56.5f * s);
			view_ty = tanf(view_fovy / 2);
			memcpy(cam, seccam, sizeof cam);
			sy = sinf(seccam[3]), cy = cosf(seccam[3]), sp = sinf(seccam[4]), cp = cosf(seccam[4]);
			cr[0] = cy; cr[1] = 0; cr[2] = -sy;
			cu[0] = sy * sp; cu[1] = cp; cu[2] = cy * sp;
			cf[0] = -sy * cp; cf[1] = sp; cf[2] = -cy * cp;
		}

		play_sounds(cam, cr, replaying >= 0 ? 1 : fmaxf(timeScale, game_shift()), dt);

		// ease the stereo strength off as you aim at something close, so it does not split in two
		float hitDist = world_ray(cam, cf, 30, 0);
		for (int i = 0; i < MAX_SPAWNS; i++) { // an enemy in front of the wall counts too
			Pose pose;
			float p[3], eyaw, appear;
			if (!game_enemy(i, &pose, p, &eyaw, &appear)) continue;
			float d[3] = {p[0] - cam[0], p[1] + 1.2f - cam[1], p[2] - cam[2]};
			float z = d[0] * cf[0] + d[1] * cf[1] + d[2] * cf[2];
			if (z > 0 && z < hitDist && d[0] * d[0] + d[1] * d[1] + d[2] * d[2] - z * z < 0.25f) hitDist = z;
		}
		aimDist += (hitDist - aimDist) * fminf(1, dt * 10);
		float strength = fminf(1, fmaxf(0.13f, aimDist / FOCUS));
		float slider = stressT >= 0 ? (stressT >= 20 ? 1.0f : 0.0f) : osGet3DSliderState(), iod = slider * EYE_SPREAD * strength;
		// 3D draws everything twice: "Lighter 3D" drops the heavy settings while the slider is up
		bool lite = slider > 0 && set.lite3d;
		drawn = set.corners && !lite ? &shaded : &level;
		if (game_core() >= 0) paint_core(set.corners && !lite ? &shaded : &level, game_core());
		set_view(set.aa && !lite && !(slider > 0 && noAA3d) ? VIEW_AA : set.hires && slider == 0 ? VIEW_WIDE : VIEW_PLAIN);
		float fwd[3] = {cf[0], cf[1], cf[2]};
		game_target(cam, fwd);
		float unit = 2 * FOCUS * view_ty / 240;
		C3D_FrameRate(set.cap30 ? 30 : 60);
		C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
		ndyn = game_vertices(dyn, cam, &nclear);
		if (set.shadows) { // shadows first, so that light and bullets lie over them
			int dark = game_shadows(dyn + ndyn);
			ndyn += dark; nclear += dark;
		}
		if (set.bloom && !lite) {
			int lit = glow_vertices(dyn + ndyn, cam, lights, nlights);
			ndyn += lit; nclear += lit;
		}
		int flashes = game_flashes(dyn + ndyn, cr, cu);
		ndyn += flashes; nclear += flashes;
		float spot[3], body[3];
		int swap = at == PLAYING && replaying < 0 && crt <= 0 ? game_swap_aim(cam, fwd, spot, body) : 0;
		aimSwap = swap != 0;
		if (swap) { // it lights up, and sparks where you look
			int lit = glow_vertices(dyn + ndyn, cam, (const float (*)[3])body, 1);
			lit += sparks(dyn + ndyn + lit, spot, (unsigned)(age * 20));
			ndyn += lit; nclear += lit;
		}
		if (crt > 0 && at == PLAYING) nover = crt_vertices(dyn + ndyn, unit, crt);
		else if (bye >= 0) nover = bye_vertices(dyn + ndyn, unit, stage, bye);
		else {
			nover = ending_vertices(dyn + ndyn, unit);
			if (replaying >= 0) { // the two words over the run, turn and turn about
				if (!game_ending()) nover += say_vertices(dyn + ndyn + nover, (int)(replaying / 0.6f) & 1 ? "/HOT" : "\\SUPER", unit);
			} else if (!nover && !say_camera) {
				nover = crosshair(dyn + ndyn);
				if (swap) nover += swap_mark(dyn + ndyn + nover);
			}
			if (word && !game_won()) nover += say_vertices(dyn + ndyn + nover, word, unit);
			if (glitchT > 0) glitchT -= 1 / 60.0f, nover += bye_vertices(dyn + ndyn + nover, unit, 18, 1.0f);
			if (set.vignette) nover += vignette(dyn + ndyn + nover, unit);
			nover += screen_effects(dyn + ndyn + nover, unit);
		}
		GSPGPU_FlushDataCache(dyn, (ndyn + nover) * sizeof(Vtx));
		build_flash(flashV);
		GSPGPU_FlushDataCache(flashV, FLASH_VERTS * sizeof(Vtx));
		update_pieces();
		sort_chunks();
		draw_eye(left, viewMode == VIEW_WIDE ? 0 : -iod, view_fovy, view_ty * C3D_AspectRatioTop, view_ty);
		if (slider > 0 && right) draw_eye(right, iod, view_fovy, view_ty * C3D_AspectRatioTop, view_ty);
		C3D_FrameEnd(0);

		if (stressT >= 0) {
			if (stressT > 1 && !(stressT >= 20 && stressT < 21)) stress_record(ms);
			if (stressT >= 40) {
				stress_report();
				stressT = -1; restart = true; redraw = true;
				last = svcGetSystemTick();
			}
		}

		if (frame++ % 20 == 0 && ms > 0) fpsShown = 1000 / ms;
		if (at == PLAYING && crt <= 0) {
			const Player *me = game_player();
			static float cpuShown, gpuShown;
			if (frame % 20 == 1) cpuShown = C3D_GetProcessingTime(), gpuShown = C3D_GetDrawingTime();
			Hud hud = {me->held, me->ammo, me->target, game_enemies_left(), game_ending(), me->aimed, game_player_hit(),
			           set.foes != FOES_OFF && game_phase() == -2 && !game_enemies_left() && game_taken() < 0, sound, game_swap_ready(), set.waves ? game_kills() : -1, fpsShown, cpuShown, gpuShown, age, tris, level_name[loaded],
			           !HAS(mods, MOD_TIMERS) ? -1 : HAS(mods, MOD_REALTIMERS) ? age : game_time(), aimSwap};
			hud_draw(&hud, redraw);
			redraw = false;
		}
	}

	settings_save();
	saves_write();
	drop_targets();
	HIDUSER_DisableGyroscope();
	if (sound) ndspExit();
	romfsExit();
	C3D_Fini();
	gfxExit();
	return 0;
}
