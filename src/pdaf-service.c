/*
 * PDAF service: runs Google's libgoog_pdaf2_core.so (Pixel 6 camera HAL) for
 * libcamera. Bionic program (NDK), protocol in pdaf-protocol.h, structures and
 * HAL values in docs/kamera/k6/2026-10-25-k6e-pdaf-abi.md of the main project.
 * Local to the Pixel 6 port (camera K.6e), not for upstream.
 *
 *   pdaf-service <libgoog_pdaf2_core.so> [socket-path]
 *
 * With systemd socket activation (LISTEN_FDS=1) the listening socket arrives
 * as fd 3 and the service exits after 60 s without a connection. Without
 * activation it binds to the path (for testing) and keeps running. Every
 * connection has its own PDAF instance (PDAF_START), read/write timeout per
 * connection 1 s.
 */
#include <dlfcn.h>
#include <errno.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "pdaf-protocol.h"

#define MAX_CLIENTS 4

typedef struct { uint8_t b[0x288]; } PdafInit;
typedef struct { uint8_t b[0x130]; } PdafFrameInput;
typedef struct {			/* 0x80, passed as a pointer per AAPCS64 */
	float *disparity1, *confidence1, *unused10, *defocus1;
	uint64_t r20;
	uint32_t n1, r2c;		/* capacity = number of tiles */
	float *disparity2, *confidence2, *unused40, *defocus2;
	uint64_t r50;
	uint32_t n2, r5c;		/* 0 = off */
	float *debug;			/* mandatory */
	uint32_t ndebug, r6c;		/* 40 */
	void *dump;
	uint32_t ndump, r7c;
} PdafApiOutput;
_Static_assert(sizeof(PdafApiOutput) == 0x80, "PdafApiOutput");

#define F32(s, o) (*(float *)((s)->b + (o)))
#define I32(s, o) (*(int32_t *)((s)->b + (o)))
#define U8(s, o)  (*(uint8_t *)((s)->b + (o)))
#define PTR(s, o) (*(void **)((s)->b + (o)))

static void *(*pdaf_init)(const PdafInit *, const PdafInit *);
static int (*pdaf_frame)(void *, const PdafFrameInput *, PdafApiOutput *);
static void (*pdaf_end)(void *);

struct client {
	int fd;
	void *pdaf;			/* instance from PdafInitialize */
	uint32_t pd_width, pd_height;
	float dcc[2 * PDAF_MAX_DCC];	/* stays as long as the instance lives */
};

static uint8_t pd[PDAF_MAX_PD];
static float values[3 * PDAF_MAX_TILES];

static double now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static bool read_all(int fd, void *p, size_t n)
{
	uint8_t *b = p;

	while (n) {
		ssize_t r = read(fd, b, n);
		if (r < 0 && errno == EINTR)
			continue;
		if (r <= 0)
			return false;
		b += r;
		n -= r;
	}
	return true;
}

static bool write_all(int fd, const void *p, size_t n)
{
	const uint8_t *b = p;

	while (n) {
		ssize_t r = write(fd, b, n);
		if (r < 0 && errno == EINTR)
			continue;
		if (r <= 0)
			return false;
		b += r;
		n -= r;
	}
	return true;
}

static void finish(struct client *u)
{
	if (u->pdaf)
		pdaf_end(u->pdaf);
	u->pdaf = NULL;
}

/* Create the instance like the HAL (G:0xfd5cf0) */
static int start(struct client *u, const struct pdaf_request *a)
{
	static PdafInit in;
	const uint32_t nfields = a->dcc_width * a->dcc_height;

	finish(u);
	memset(&in, 0, sizeof(in));
	I32(&in, 0x00) = 324;			/* infinity logical (HAL) */
	I32(&in, 0x04) = 0;			/* macro logical */
	I32(&in, 0x08) = a->infinity_dac;	/* infinity/macro physical */
	I32(&in, 0x0c) = a->macro_dac;
	I32(&in, 0x10) = a->downsample;		/* sensor_downsample_factor */
	I32(&in, 0x14) = a->dcc_offset ? 1 : 0;	/* calibration_strategy */
	PTR(&in, 0x20) = u->dcc;
	I32(&in, 0x28) = a->dcc_width;
	I32(&in, 0x2c) = a->dcc_height;
	if (a->dcc_offset) {
		PTR(&in, 0x30) = u->dcc + nfields;
		I32(&in, 0x38) = a->dcc_width;
		I32(&in, 0x3c) = a->dcc_height;
	}
	I32(&in, 0x50) = a->pd_width;		/* pd_frame_width (pairs) */
	I32(&in, 0x54) = a->pd_height;
	U8(&in, 0x60) = 1;			/* RAW10 packed */
	I32(&in, 0x64) = a->pd_sensor_width;
	I32(&in, 0x68) = a->pd_sensor_height;
	F32(&in, 0x6c) = 0.1f;			/* actuator_sensitivity */
	I32(&in, 0x70) = 1;			/* camera_id kNagual_4Sum */
	I32(&in, 0x74) = (int32_t)0xae3275a9;	/* product ID, log only */
	I32(&in, 0x78) = 1;			/* lens_type */
	I32(&in, 0x80) = 1;			/* pd_format */
	*(int64_t *)(in.b + 0x268) = -1;
	I32(&in, 0x270) = -1;
	F32(&in, 0x274) = -1.0f;
	F32(&in, 0x278) = -1.0f;

	u->pdaf = pdaf_init(&in, &in);
	if (!u->pdaf)
		return -1;
	u->pd_width = a->pd_width;
	u->pd_height = a->pd_height;
	return 0;
}

/* Evaluate one PD frame like the HAL (G:0xfda040), grid n x n */
static int compute(struct client *u, const struct pdaf_request *a)
{
	static PdafFrameInput fi;
	static float dbg[40];
	const uint32_t n = a->tiles * a->tiles;

	memset(&fi, 0, sizeof(fi));
	PTR(&fi, 0x00) = pd;
	I32(&fi, 0x08) = -1;			/* no dma-buf */
	I32(&fi, 0x40) = -1;
	I32(&fi, 0x44) = a->tiles;
	I32(&fi, 0x48) = a->tiles;
	F32(&fi, 0x4c) = a->left;
	F32(&fi, 0x50) = a->top;
	F32(&fi, 0x54) = a->right;
	F32(&fi, 0x58) = a->bottom;
	I32(&fi, 0x5c) = 1;			/* roi_type */
	U8(&fi, 0x61) = 1;			/* prepend_unbinned */
	I32(&fi, 0xd0) = a->fps;
	I32(&fi, 0xd4) = a->lens_logical;
	F32(&fi, 0xd8) = a->gain;
	F32(&fi, 0xdc) = a->exposure_ns;
	F32(&fi, 0xe4) = a->brightness_bv;
	F32(&fi, 0xe8) = -1.0f;
	I32(&fi, 0xec) = 2;
	/* stats_process_algo like the HAL: 2 for ROI type 1, BV > -0.39, ROI > 12 % */
	I32(&fi, 0xf0) = a->brightness_bv > -0.39f &&
			 a->right - a->left > 0.12f && a->bottom - a->top > 0.12f ? 2 : 0;
	I32(&fi, 0xf8) = 0;			/* focus_mode: photo preview */
	I32(&fi, 0xfc) = 1;			/* disparity_estimation_mode */
	F32(&fi, 0x110) = 1.0f;
	*(int64_t *)(fi.b + 0x120) = -1;

	PdafApiOutput o;
	memset(&o, 0, sizeof(o));
	o.disparity1 = values;
	o.confidence1 = values + n;
	o.defocus1 = values + 2 * n;
	o.n1 = n;
	o.debug = dbg;
	o.ndebug = 40;
	return pdaf_frame(u->pdaf, &fi, &o);
}

/* Read and answer one request; false: close the connection. */
static bool serve(struct client *u)
{
	struct pdaf_request a;
	struct pdaf_response w = { .magic = PDAF_MAGIC, .rc = -1 };
	uint32_t n = 0;

	if (!read_all(u->fd, &a, sizeof(a)) || a.magic != PDAF_MAGIC)
		return false;

	double t0 = now_ms();
	if (a.kind == PDAF_START) {
		const size_t nfields = (size_t)a.dcc_width * a.dcc_height;
		if (!nfields || nfields > PDAF_MAX_DCC || !a.pd_width || !a.pd_height ||
		    !a.downsample ||
		    (size_t)a.pd_width * 2 * a.pd_height * 5 / 4 > PDAF_MAX_PD)
			return false;
		if (!read_all(u->fd, u->dcc, nfields * (a.dcc_offset ? 2 : 1) * sizeof(float)))
			return false;
		w.rc = start(u, &a);
	} else if (a.kind == PDAF_FRAME) {
		const size_t size = (size_t)u->pd_width * 2 * u->pd_height * 5 / 4;
		if (!u->pdaf || !a.tiles || a.tiles * a.tiles > PDAF_MAX_TILES)
			return false;
		if (!read_all(u->fd, pd, size))
			return false;
		w.rc = compute(u, &a);
		if (!w.rc)
			n = a.tiles * a.tiles;
	} else {
		return false;
	}
	w.tiles = n;
	w.duration_ms = now_ms() - t0;

	if (!write_all(u->fd, &w, sizeof(w)))
		return false;
	/* Triple per tile: disparity, confidence, defocus */
	for (uint32_t i = 0; i < n; i++) {
		const float t[3] = { values[i], values[n + i], values[2 * n + i] };
		if (!write_all(u->fd, t, sizeof(t)))
			return false;
	}
	return true;
}

int main(int argc, char **argv)
{
	if (argc < 2) {
		fprintf(stderr, "Usage: %s <libgoog_pdaf2_core.so> [socket-path]\n", argv[0]);
		return 2;
	}

	void *h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
	if (!h) {
		fprintf(stderr, "pdaf-service: %s\n", dlerror());
		return 1;
	}
	pdaf_init = dlsym(h, "PdafInitialize");
	pdaf_frame = dlsym(h, "PdafFrameToDefocus");
	pdaf_end = dlsym(h, "PdafDestroy");
	if (!pdaf_init || !pdaf_frame || !pdaf_end) {
		fprintf(stderr, "pdaf-service: functions missing\n");
		return 1;
	}

	int listen_fd;
	bool activated = getenv("LISTEN_FDS") && atoi(getenv("LISTEN_FDS")) == 1;
	if (activated) {
		listen_fd = 3;
	} else {
		if (argc < 3) {
			fprintf(stderr, "pdaf-service: without socket activation give a path\n");
			return 2;
		}
		struct sockaddr_un sa;
		memset(&sa, 0, sizeof(sa));
		sa.sun_family = AF_UNIX;
		snprintf(sa.sun_path, sizeof(sa.sun_path), "%s", argv[2]);
		unlink(argv[2]);
		listen_fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
		if (listen_fd < 0 || bind(listen_fd, (struct sockaddr *)&sa, sizeof(sa)) ||
		    listen(listen_fd, 4)) {
			perror("pdaf-service: socket");
			return 1;
		}
		chmod(argv[2], 0660);
	}

	/*
	 * p[0] listens, p[1..n] are the connections (clients[i - 1]). The clients
	 * live on the heap individually: the PDAF instance holds pointers to its
	 * DCC map, only the pointers are moved.
	 */
	struct client *clients[MAX_CLIENTS];
	struct pollfd p[1 + MAX_CLIENTS];
	unsigned int n = 0;
	p[0].fd = listen_fd;
	p[0].events = POLLIN;

	for (;;) {
		/* Idle without a connection: exit, systemd restarts on demand. */
		int r = poll(p, 1 + n, activated && !n ? 60000 : -1);
		if (r == 0)
			return 0;
		if (r < 0) {
			if (errno == EINTR)
				continue;
			perror("pdaf-service: poll");
			return 1;
		}

		for (unsigned int i = 1; i <= n;) {
			if (p[i].revents && !serve(clients[i - 1])) {
				close(p[i].fd);
				finish(clients[i - 1]);
				free(clients[i - 1]);
				p[i] = p[n];
				clients[i - 1] = clients[n - 1];
				n--;
				continue;
			}
			i++;
		}

		if (p[0].revents & POLLIN) {
			int fd = accept4(listen_fd, NULL, NULL, SOCK_CLOEXEC);
			if (fd < 0) {
				if (errno == EINTR || errno == EAGAIN)
					continue;
				perror("pdaf-service: accept");
				return 1;
			}
			struct client *u = n < MAX_CLIENTS ? calloc(1, sizeof(*u)) : NULL;
			if (!u) {
				fprintf(stderr, "pdaf-service: too many connections\n");
				close(fd);
				continue;
			}
			struct timeval tv = { .tv_sec = 1 };
			setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
			setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
			n++;
			p[n].fd = fd;
			p[n].events = POLLIN;
			p[n].revents = 0;
			u->fd = fd;
			clients[n - 1] = u;
		}
	}
}
