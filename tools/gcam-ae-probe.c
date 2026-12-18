/*
 * Checks whether Google's libgcam_ae.so (Pixel 6 camera HAL) loads in the
 * bionic environment and finds the exported AE functions. Calls nothing.
 * Local to the Pixel 6 port (camera K.5b), not for upstream.
 *
 *   gcam-ae-probe [path/to/libgcam_ae.so]
 */
#include <dlfcn.h>
#include <stdio.h>

static const char *const symbole[] = {
	"_ZN4gcam2ae6driver14ProcessAeStatsERKNS1_10SensorInfoEffffffffflPKfS6_PKNS1_25HalWeightedNormalizedRectEiPKNS1_11HalFaceInfoEiNS1_9HalUxModeEiPKNS1_10HalAeStatsEbPKNS1_31MotionMeteringStatsConfigResultEPKNS1_23MotionMeteringStatsDataEPKNS1_16SegmentationMaskEPNS1_20ProcessAeStatsOutputE",
	"_ZN4gcam2ae6driver15RunFactorizeTetERKNS1_10SensorInfoENS1_9HalUxModeEiffffbbfPKNS1_30ExposureFactorizationOverridesEPfS9_",
	"_ZN4gcam2ae6driver28GetMotionMeteringStatsConfigEPKNS1_16RegionOfInterestEiPNS1_32MotionMeteringStatsConfigRequestE",
	"_ZN4gcam2ae6driver14EstimateMotionERKNS1_10SensorInfoEffliPKNS1_10HalAeStatsEPKNS1_31MotionMeteringStatsConfigResultEPKNS1_23MotionMeteringStatsDataEPNS1_22MotionEstimationOutputE",
};

int main(int argc, char **argv)
{
	const char *path = argc > 1 ? argv[1] : "libgcam_ae.so";
	void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
	if (!h) {
		printf("dlopen %s: %s\n", path, dlerror());
		return 1;
	}
	int missing = 0;
	for (unsigned int i = 0; i < sizeof(symbole) / sizeof(symbole[0]); i++) {
		void *p = dlsym(h, symbole[i]);
		printf("%-14s %p\n", p ? "found" : "MISSING", p);
		missing += !p;
	}
	return missing ? 2 : 0;
}
