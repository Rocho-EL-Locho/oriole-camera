/*
 * Trial run of Google's libgoog_pdaf2_core.so (Pixel 6 camera HAL) with a
 * captured PD frame of the main camera GN1 (camera K.6e). Structures and HAL
 * values: docs/kamera/k6/2026-10-25-k6e-pdaf-abi.md of the main project.
 *
 * Usage (bionic, via linker64 of the GPS environment):
 *   pdaf-test <libgoog_pdaf2_core.so> <pd-file> <offset> full|bin <dcc.bin> <lens-logical> <n>
 * pd-file from offset: PD lines densely packed (RAW10, L/R pixel by pixel),
 * dcc.bin: 48 floats of slope + 48 floats of offset (8 x 6, type "Normal").
 */
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint8_t b[0x288]; } PdafInit;
typedef struct { uint8_t b[0x130]; } PdafFrameInput;
typedef struct {			/* 0x80, passed as a pointer per AAPCS64 */
	float *disparity1;		/* 0x00 */
	float *confidence1;		/* 0x08 */
	float *unused10;		/* 0x10 */
	float *defocus1;		/* 0x18 */
	uint64_t r20;			/* 0x20 */
	uint32_t n1, r2c;		/* 0x28 capacity = number of tiles */
	float *disparity2;		/* 0x30 */
	float *confidence2;		/* 0x38 */
	float *unused40;		/* 0x40 */
	float *defocus2;		/* 0x48 */
	uint64_t r50;			/* 0x50 */
	uint32_t n2, r5c;		/* 0x58, 0 = off */
	float *debug;			/* 0x60 mandatory */
	uint32_t ndebug, r6c;		/* 0x68 = 40 */
	void *dump;			/* 0x70 */
	uint32_t ndump, r7c;		/* 0x78 = 0 */
} PdafApiOutput;
_Static_assert(sizeof(PdafApiOutput) == 0x80, "PdafApiOutput");

#define F32(s, o) (*(float *)((s)->b + (o)))
#define I32(s, o) (*(int32_t *)((s)->b + (o)))
#define U8(s, o)  (*(uint8_t *)((s)->b + (o)))
#define PTR(s, o) (*(void **)((s)->b + (o)))

typedef void *(*init_fn)(const PdafInit *, const PdafInit *);
typedef int (*frame_fn)(void *, const PdafFrameInput *, PdafApiOutput *);
typedef void (*destroy_fn)(void *);
typedef void (*loglevel_fn)(int);

static void *load(const char *path, size_t *n)
{
	FILE *f = fopen(path, "rb");
	void *p;

	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	*n = ftell(f);
	fseek(f, 0, SEEK_SET);
	p = malloc(*n);
	if (fread(p, 1, *n, f) != *n) {
		free(p);
		p = NULL;
	}
	fclose(f);
	return p;
}

int main(int argc, char **argv)
{
	if (argc < 8) {
		fprintf(stderr, "Usage: %s lib pd offset full|bin dcc lens n\n", argv[0]);
		return 2;
	}
	const int bin = !strcmp(argv[4], "bin");
	const int lens = atoi(argv[6]), n = atoi(argv[7]);
	/* PD stream: full 4064 x 768, 2x2 2016 x 384; pd_frame = pairs per line */
	const int pdw = bin ? 1008 : 2032, pdh = bin ? 384 : 768;
	size_t npd, ndcc;
	uint8_t *pd = load(argv[2], &npd);
	float *dcc = load(argv[5], &ndcc);
	size_t off = strtoul(argv[3], NULL, 0);

	if (!pd || !dcc || ndcc != 96 * sizeof(float) ||
	    off + (size_t)pdw * 2 * pdh * 5 / 4 > npd) {
		fprintf(stderr, "inputs do not match\n");
		return 1;
	}

	void *lib = dlopen(argv[1], RTLD_NOW);
	if (!lib) {
		fprintf(stderr, "dlopen: %s\n", dlerror());
		return 1;
	}
	init_fn pinit = (init_fn)dlsym(lib, "PdafInitialize");
	frame_fn pframe = (frame_fn)dlsym(lib, "PdafFrameToDefocus");
	destroy_fn pdestroy = (destroy_fn)dlsym(lib, "PdafDestroy");
	loglevel_fn plog = (loglevel_fn)dlsym(lib, "PdafSetLogLevel");
	if (!pinit || !pframe || !pdestroy) {
		fprintf(stderr, "symbols missing\n");
		return 1;
	}
	if (plog && getenv("PDAF_LOG"))
		plog(atoi(getenv("PDAF_LOG")));

	static PdafInit in;
	I32(&in, 0x00) = 324;			/* infinity logical (HAL) */
	I32(&in, 0x04) = 0;			/* macro logical */
	I32(&in, 0x08) = 416;			/* infinity physical: AF calibration (K.6d) */
	I32(&in, 0x0c) = 3443;			/* macro physical */
	I32(&in, 0x10) = bin ? 2 : 1;		/* sensor_downsample_factor */
	I32(&in, 0x14) = 1;			/* calibration_strategy: offset map present */
	PTR(&in, 0x20) = dcc;			/* slope */
	I32(&in, 0x28) = 8;
	I32(&in, 0x2c) = 6;
	PTR(&in, 0x30) = dcc + 48;		/* offset */
	I32(&in, 0x38) = 8;
	I32(&in, 0x3c) = 6;
	I32(&in, 0x50) = pdw;			/* pd_frame_width (pairs) */
	I32(&in, 0x54) = pdh;
	U8(&in, 0x60) = 1;			/* RAW10 packed */
	I32(&in, 0x64) = 2032;			/* pd_sensor: full PD 4064/2 x 3072/4 */
	I32(&in, 0x68) = 768;
	F32(&in, 0x6c) = 0.1f;			/* actuator_sensitivity */
	I32(&in, 0x70) = 1;			/* kNagual_4Sum */
	I32(&in, 0x74) = (int32_t)0xae3275a9;
	I32(&in, 0x78) = 1;			/* lens_type */
	I32(&in, 0x80) = 1;			/* pd_format */
	*(int64_t *)(in.b + 0x268) = -1;
	I32(&in, 0x270) = -1;
	F32(&in, 0x274) = -1.0f;
	F32(&in, 0x278) = -1.0f;

	void *h = pinit(&in, &in);
	fprintf(stderr, "PdafInitialize -> %p\n", h);
	if (!h)
		return 1;

	static PdafFrameInput fi;
	PTR(&fi, 0x00) = pd + off;
	I32(&fi, 0x08) = -1;
	I32(&fi, 0x40) = -1;
	I32(&fi, 0x44) = n;
	I32(&fi, 0x48) = n;
	F32(&fi, 0x4c) = 0.25f;			/* ROI: central quarter */
	F32(&fi, 0x50) = 0.25f;
	F32(&fi, 0x54) = 0.75f;
	F32(&fi, 0x58) = 0.75f;
	I32(&fi, 0x5c) = 1;
	U8(&fi, 0x61) = 1;			/* prepend_unbinned */
	I32(&fi, 0xd0) = 30;			/* sensor_fps */
	I32(&fi, 0xd4) = lens;			/* lens_position_logical */
	F32(&fi, 0xd8) = 8.0f;			/* total_sensor_gain */
	F32(&fi, 0xdc) = 20e6f;			/* exposure_time_ns */
	F32(&fi, 0xe4) = 0.0f;			/* brightness_value */
	F32(&fi, 0xe8) = -1.0f;
	I32(&fi, 0xec) = 2;
	I32(&fi, 0xf8) = 0;			/* focus_mode: photo preview */
	I32(&fi, 0xfc) = 1;			/* disparity_estimation_mode */
	F32(&fi, 0x110) = 1.0f;
	*(int64_t *)(fi.b + 0x120) = -1;

	const int tiles = n * n;
	float *disp = calloc(tiles, sizeof(float));
	float *conf = calloc(tiles, sizeof(float));
	float *defo = calloc(tiles, sizeof(float));
	static float dbg[40];
	PdafApiOutput o = {
		.disparity1 = disp, .confidence1 = conf, .defocus1 = defo, .n1 = tiles,
		.debug = dbg, .ndebug = 40,
	};

	int r = pframe(h, &fi, &o);
	fprintf(stderr, "PdafFrameToDefocus -> %d\n", r);
	for (int i = 0; i < tiles; i++)
		printf("Tile %2d (%d,%d): disparity %8.3f confidence %8.1f defocus %8.1f\n",
		       i, i % n, i / n, disp[i], conf[i], defo[i]);
	printf("Debug:");
	for (int i = 0; i < 40; i++)
		printf(" %.3g", dbg[i]);
	printf("\n");

	pdestroy(h);
	return r;
}
