/*
 * Calls Google's gcam AE (libgcam_ae.so, Pixel 6 camera HAL) with synthetic
 * statistics: a uniformly gray scene at several brightness levels. Checks the
 * ABI from docs/kamera/k5c/2026-10-24-gcam-ae-abi.md of the main project and
 * measures the run time.
 * Local to the Pixel 6 port (camera K.5c), not for upstream.
 *
 *   gcam-ae-test [path/to/libgcam_ae.so] [sensor_id]
 */
#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct SensorInfo {			/* 0x28 */
	const char *make;
	const char *device;
	int32_t sensor_id;
	float max_analog_gain;
	float frame_readout_time_ms;
	float min_iso;
	float f_number;
	uint8_t rest[0x28 - 0x24];
};

struct HalAeStats {			/* 0x90 */
	int32_t white_level_for_stats;
	uint32_t h_num;
	uint32_t v_num;
	uint32_t pad;
	uint32_t *sum_r, *sum_gr, *sum_gb, *sum_b;
	uint16_t *cnt_r, *cnt_gr, *cnt_gb, *cnt_b;
	uint32_t *sat_sum_r, *sat_sum_b, *sat_sum_gr, *sat_sum_gb;	/* R, B, Gr, Gb! */
	uint16_t *sat_cnt_r, *sat_cnt_gr, *sat_cnt_gb, *sat_cnt_b;
};

struct ProcessAeStatsOutput {		/* 0x38 */
	float final_short_tet, final_long_tet, final_portrait_tet;
	float ideal_short_tet, ideal_long_tet, ideal_portrait_tet;
	float predicted_image_brightness, log_scene_brightness;
	float pure_fraction_of_pixels, weighted_fraction_of_pixels;
	float motion_magnitude_pix, metering_interval_ms, filtered_motion_speed_pix_per_ms;
	float safe_underexposure;
};

typedef int (*process_ae_stats_t)(const struct SensorInfo *si, float viewfinder_display_tet,
				  float max_underexposure, float max_hdr_ratio_override,
				  float manual_short_tet, float manual_long_tet,
				  float manual_portrait_tet, float night_factor,
				  float exposure_time_ms, float gain_applied_so_far,
				  long timestamp_ns, const float *wb_gains_rggb, const float *rgb2rgb,
				  const void *rects, int rect_count, const void *faces, int face_count,
				  int ux_mode, int log_level, const struct HalAeStats *stats,
				  bool motion_metering_enable, const void *mm_cfg, const void *mm_data,
				  const void *seg, struct ProcessAeStatsOutput *out);

typedef int (*run_factorize_tet_t)(const struct SensorInfo *si, int ux_mode, int log_level,
				   float short_tet, float long_tet, float min_exposure_time_ms,
				   float max_exposure_time_ms, bool use_motion_tet_model,
				   bool time_from_long_tet, float night_factor, const void *overrides,
				   float *out_exposure_time_ms, float *out_overall_gain);

#define H_NUM 64
#define V_NUM 48
#define ZONES (H_NUM * V_NUM)

static double now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

int main(int argc, char **argv)
{
	const char *path = argc > 1 ? argv[1] : "libgcam_ae.so";
	int sensor_id = argc > 2 ? atoi(argv[2]) : 1;
	void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
	if (!h) {
		printf("dlopen: %s\n", dlerror());
		return 1;
	}
	process_ae_stats_t process = (process_ae_stats_t)dlsym(h,
		"_ZN4gcam2ae6driver14ProcessAeStatsERKNS1_10SensorInfoEffffffffflPKfS6_PKNS1_25HalWeightedNormalizedRectEiPKNS1_11HalFaceInfoEiNS1_9HalUxModeEiPKNS1_10HalAeStatsEbPKNS1_31MotionMeteringStatsConfigResultEPKNS1_23MotionMeteringStatsDataEPKNS1_16SegmentationMaskEPNS1_20ProcessAeStatsOutputE");
	run_factorize_tet_t factorize = (run_factorize_tet_t)dlsym(h,
		"_ZN4gcam2ae6driver15RunFactorizeTetERKNS1_10SensorInfoENS1_9HalUxModeEiffffbbfPKNS1_30ExposureFactorizationOverridesEPfS9_");
	if (!process || !factorize) {
		printf("symbols missing\n");
		return 1;
	}

	struct SensorInfo si;
	memset(&si, 0, sizeof(si));
	si.make = "Google";
	si.device = "oriole";
	si.sensor_id = sensor_id;
	si.max_analog_gain = 16.0f;
	si.frame_readout_time_ms = -1.0f;
	si.min_iso = 100.0f;
	si.f_number = 2.0f;

	static uint32_t sum[4][ZONES], sat_sum[4][ZONES];
	static uint16_t cnt[4][ZONES], sat_cnt[4][ZONES];
	struct HalAeStats st;
	memset(&st, 0, sizeof(st));
	st.white_level_for_stats = 959;	/* 10 bit without black level 64 */
	st.h_num = H_NUM;
	st.v_num = V_NUM;
	st.sum_r = sum[0]; st.sum_gr = sum[1]; st.sum_gb = sum[2]; st.sum_b = sum[3];
	st.cnt_r = cnt[0]; st.cnt_gr = cnt[1]; st.cnt_gb = cnt[2]; st.cnt_b = cnt[3];
	st.sat_sum_r = sat_sum[0]; st.sat_sum_b = sat_sum[3]; st.sat_sum_gr = sat_sum[1]; st.sat_sum_gb = sat_sum[2];
	st.sat_cnt_r = sat_cnt[0]; st.sat_cnt_gr = sat_cnt[1]; st.sat_cnt_gb = sat_cnt[2]; st.sat_cnt_b = sat_cnt[3];

	const float wb[4] = { 2.0f, 1.0f, 1.0f, 1.6f };
	const float ccm[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
	const unsigned int pixel = 171;	/* pixels per channel and zone at 1936x1096 / 64x48 */
	const float exposure_ms = 10.0f, gain = 1.0f;

	printf("%6s %8s %8s %8s %8s %8s %8s %7s | %8s %6s %6s\n", "Gray", "rc", "f_short", "f_long",
	       "i_short", "i_long", "Bright", "ms", "Time_ms", "Gain", "rc");
	const unsigned int values[] = { 2, 10, 40, 120, 300, 600, 900 };
	for (unsigned int w = 0; w < sizeof(values) / sizeof(values[0]); w++) {
		/* gray scene: G = value, R = G/2, B = G/1.6 (raw, like daylight) */
		const float factor[4] = { 0.5f, 1.0f, 1.0f, 0.625f };
		for (unsigned int c = 0; c < 4; c++) {
			for (unsigned int z = 0; z < ZONES; z++) {
				sum[c][z] = (uint32_t)(values[w] * factor[c] * pixel);
				cnt[c][z] = pixel;
				sat_sum[c][z] = 0;
				sat_cnt[c][z] = 0;
			}
		}
		struct ProcessAeStatsOutput out;
		memset(&out, 0, sizeof(out));
		double t0 = now_ms();
		int rc = process(&si, exposure_ms * gain, 24.0f, 0.0f, 0.0f, 0.0f, 0.0f, -1.0f,
				 exposure_ms, gain, 0, wb, ccm, NULL, 0, NULL, 0,
				 5 /* third_party */, 0, &st, false, NULL, NULL, NULL, &out);
		double dt = now_ms() - t0;
		float exp_time = 0, total = 0;
		int frc = factorize(&si, 5, 0, out.final_short_tet, out.final_long_tet, 0.013f, 66.7f,
				    false, false, -1.0f, NULL, &exp_time, &total);
		printf("%6u %8d %8.2f %8.2f %8.2f %8.2f %8.3f %7.2f | %8.2f %6.2f %6d\n", values[w], rc,
		       out.final_short_tet, out.final_long_tet, out.ideal_short_tet, out.ideal_long_tet,
		       out.predicted_image_brightness, dt, exp_time, total, frc);
	}
	return 0;
}
