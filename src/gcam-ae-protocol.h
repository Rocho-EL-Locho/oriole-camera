/* SPDX-License-Identifier: LGPL-2.1-or-later */
/*
 * Protocol between libcamera (soft IPA, algorithm GcamAe) and the gcam AE
 * service, which runs Google's libgcam_ae.so (Pixel 6 camera HAL).
 * Local to the Pixel 6 port (camera K.5c), not for upstream.
 *
 * Unix stream socket, one response per request, everything in the byte order
 * of the phone (little endian). A request is directly followed by the grid
 * data: h_num * v_num zones; per channel R, Gr, Gb, B first the non-saturated
 * sums (uint32), then their pixel counts (uint16), then the saturated sums
 * (uint32) and pixel counts (uint16), each channel by channel as whole planes:
 * sum[4][zones], cnt[4][zones], sat_sum[4][zones], sat_cnt[4][zones].
 * The values are black-level corrected and after LSC, without white balance.
 */

#ifndef GCAM_AE_PROTOCOL_H
#define GCAM_AE_PROTOCOL_H

#include <stdint.h>

#define GCAM_AE_MAGIC 0x31454147u	/* "GAE1" */
#define GCAM_AE_MAX_ZONES (64 * 48)

/* Kind of request */
#define GCAM_AE_FULL 0		/* ProcessAeStats + factorization of the short TET, with grid data */
#define GCAM_AE_FACTORIZE 1	/* only RunFactorizeTet for factorize_tet, no grid data */

/*
 * A place in the picture that counts more, e.g. where the user tapped: left,
 * right, top and bottom in 1/255 of the picture. Older services ignore it.
 */
#define GCAM_AE_REGION(x0, x1, y0, y1) \
	((uint32_t)(x0) | (uint32_t)(x1) << 8 | (uint32_t)(y0) << 16 | (uint32_t)(y1) << 24)

struct gcam_ae_request {			/* 144 bytes, no padding */
	uint32_t magic;
	uint32_t kind;			/* GCAM_AE_FULL or GCAM_AE_FACTORIZE */
	uint32_t zones_h;		/* bg_region_h_num */
	uint32_t zones_v;		/* bg_region_v_num */
	int32_t white_level;		/* saturation of the statistics (without black level) */
	uint32_t region;		/* place to meter: GCAM_AE_REGION(), with region_weight */
	int64_t timestamp_ns;

	/* SensorInfo */
	int32_t sensor_id;
	int32_t ux_mode;		/* HalUxMode, 5 = third-party app */
	float max_analog_gain;
	float frame_readout_time_ms;
	float min_iso;
	float f_number;

	/* ProcessAeStats */
	float viewfinder_display_tet;
	float max_underexposure;
	float night_factor;
	float exposure_time_ms;		/* of the statistics frame */
	float gain_applied_so_far;	/* total gain of the statistics frame, >= 1 */
	float wb_rggb[4];
	float rgb2rgb[9];

	/* RunFactorizeTet */
	float min_exposure_time_ms;
	float max_exposure_time_ms;
	float factorize_tet;		/* only for GCAM_AE_FACTORIZE: TET to factorize */
	float region_weight;		/* 0 = no region, meter the whole picture (all older clients) */
};

struct gcam_ae_response {			/* 60 bytes */
	uint32_t magic;
	int32_t rc_process;		/* 0 = ok */
	float final_short_tet;
	float final_long_tet;
	float final_portrait_tet;
	float ideal_short_tet;
	float ideal_long_tet;
	float ideal_portrait_tet;
	float predicted_image_brightness;
	float log_scene_brightness;
	float safe_underexposure;
	int32_t rc_factorize;		/* 0 = ok */
	float exposure_time_ms;		/* factorization of the short TET */
	float overall_gain;
	float duration_ms;			/* computation time in the service */
};

#ifdef __cplusplus
static_assert(sizeof(struct gcam_ae_request) == 144, "layout of the request");
static_assert(sizeof(struct gcam_ae_response) == 60, "layout of the response");
#else
_Static_assert(sizeof(struct gcam_ae_request) == 144, "layout of the request");
_Static_assert(sizeof(struct gcam_ae_response) == 60, "layout of the response");
#endif

#endif
