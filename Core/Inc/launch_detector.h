#pragma once
#include "records.h"

enum
{
    LAUNCH_ACCEL = 1,
    LAUNCH_FREEFALL = 2,
    LAUNCH_BARO = 4,
    LAUNCH_DESCENT = 8,
    LAUNCH_REASON_MASK = LAUNCH_ACCEL | LAUNCH_FREEFALL | LAUNCH_BARO | LAUNCH_DESCENT
};
#define LAUNCH_PRE_US UINT64_C(20000000)
#define LAUNCH_POST_US UINT64_C(300000000)
#define LAUNCH_ACCEL_G 2.5f
#define LAUNCH_FREEFALL_G 0.35f
#define LAUNCH_BARO_SHIFT_M 3.0f
#define LAUNCH_DESCENT_M_S 0.5f
#define LAUNCH_DESCENT_WINDOW_US UINT64_C(2000000)
#define LAUNCH_DESCENT_CHECKPOINT_US UINT64_C(100000)
#define LAUNCH_DESCENT_CHECKPOINTS 24U

typedef struct
{
    uint64_t time_us;
    float altitude;
} launch_altitude;

typedef struct
{
    uint64_t last_us, spike_us, freefall_us, last_baro_us;
    uint32_t have_sample, spike_active, freefall_active, baro_count, baro_next, baro_hits;
    uint32_t spike_reported, freefall_reported, baro_reported;
    launch_altitude baro[32];
    uint64_t descent_checkpoint_us;
    unsigned descent_count, descent_next, descent_hits, descent_reported;
    launch_altitude descent[LAUNCH_DESCENT_CHECKPOINTS];
} launch_detector;
void launch_detector_reset(launch_detector *detector);
unsigned
launch_detector_update(launch_detector *detector, uint64_t time_us, const sensor_processed *sample);
