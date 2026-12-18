/* SPDX-License-Identifier: LGPL-2.1-or-later */
/*
 * Protocol between libcamera (soft IPA, algorithm Af) and the PDAF service,
 * which runs Google's libgoog_pdaf2_core.so (Pixel 6 camera HAL) for the main
 * camera GN1. Local to the Pixel 6 port (camera K.6e), not for upstream.
 *
 * Unix stream socket, one response per request, byte order of the phone.
 *  - PDAF_START: request, followed by dcc_width * dcc_height floats of slope
 *    and as many floats of offset (the offset map is omitted if dcc_offset = 0).
 *    The service creates one instance per connection (PdafInitialize).
 *  - PDAF_FRAME: request, followed by the PD lines densely packed (RAW10, left
 *    and right alternating pixel by pixel): pd_height * 2 * pd_width * 5 / 4 bytes.
 * Response: header; for PDAF_FRAME followed by tiles * {disparity, confidence,
 * defocus} floats (defocus in actuator DAC steps, target = current - defocus).
 */

#ifndef PDAF_PROTOCOL_H
#define PDAF_PROTOCOL_H

#include <stdint.h>

#define PDAF_MAGIC 0x31464450u		/* "PDF1" */
#define PDAF_START 0
#define PDAF_FRAME 1
#define PDAF_MAX_DCC 256		/* fields per map */
#define PDAF_MAX_TILES 64		/* n * n */
#define PDAF_MAX_PD (4064 * 768 * 5 / 4)

struct pdaf_request {				/* 88 bytes */
	uint32_t magic;
	uint32_t kind;

	/* PDAF_START */
	uint32_t pd_width;		/* pairs per line (pd_frame_width) */
	uint32_t pd_height;
	uint32_t pd_sensor_width;	/* full PD in pairs, pd_sensor_width */
	uint32_t pd_sensor_height;
	uint32_t downsample;		/* sensor_downsample_factor */
	int32_t infinity_dac;		/* infinity/macro_lens_position_physical */
	int32_t macro_dac;
	uint32_t dcc_width;
	uint32_t dcc_height;
	uint32_t dcc_offset;		/* 1: offset map follows */

	/* PDAF_FRAME */
	uint32_t tiles;		/* n, grid n x n */
	float left, top, right, bottom;	/* ROI, normalized */
	int32_t fps;
	int32_t lens_logical;
	float gain;
	float exposure_ns;
	float brightness_bv;
};

struct pdaf_response {				/* 16 bytes */
	uint32_t magic;
	int32_t rc;			/* 0 = ok */
	uint32_t tiles;		/* number of value triples that follow */
	float duration_ms;
};

#ifdef __cplusplus
static_assert(sizeof(struct pdaf_request) == 88, "layout of the request");
static_assert(sizeof(struct pdaf_response) == 16, "layout of the response");
#else
_Static_assert(sizeof(struct pdaf_request) == 88, "layout of the request");
_Static_assert(sizeof(struct pdaf_response) == 16, "layout of the response");
#endif

#endif /* PDAF_PROTOCOL_H */
