#include "launch_detector.h"
#include <math.h>
#include <string.h>

void launch_detector_reset(launch_detector *d)
{
    memset(d, 0, sizeof(*d));
}

static int descending_at_threshold(launch_altitude earlier, launch_altitude later)
{
    float seconds = (float)(later.time_us - earlier.time_us) * 0.000001f;
    return earlier.altitude - later.altitude >= LAUNCH_DESCENT_M_S * seconds;
}

static unsigned check_descent(launch_detector *d, uint64_t time, float altitude)
{
    const launch_altitude *start = NULL;
    const launch_altitude *middle = NULL;
    for (unsigned i = 0; i < d->descent_count; ++i)
    {
        const launch_altitude *point = &d->descent[i];
        uint64_t age = time - point->time_us;
        if (age >= LAUNCH_DESCENT_WINDOW_US && (!start || point->time_us > start->time_us))
            start = point;
        if (age >= LAUNCH_DESCENT_WINDOW_US / 2 && (!middle || point->time_us > middle->time_us))
            middle = point;
    }
    launch_altitude current = {time, altitude};
    unsigned reason = 0;
    /* Require descent in both halves so a single pressure step followed by
     * level readings cannot look like a sustained shallow drop. */
    if (start && middle && start->time_us < middle->time_us &&
        descending_at_threshold(*start, *middle) && descending_at_threshold(*middle, current))
    {
        if (!d->descent_reported && ++d->descent_hits >= 3)
        {
            reason = LAUNCH_DESCENT;
            d->descent_reported = 1;
        }
    }
    else
        d->descent_hits = d->descent_reported = 0;

    /* Downsample history by time so faster polling cannot shorten the window. */
    if (!d->descent_count || time - d->descent_checkpoint_us >= LAUNCH_DESCENT_CHECKPOINT_US)
    {
        d->descent[d->descent_next] = current;
        d->descent_next = (d->descent_next + 1) % LAUNCH_DESCENT_CHECKPOINTS;
        if (d->descent_count < LAUNCH_DESCENT_CHECKPOINTS)
            ++d->descent_count;
        d->descent_checkpoint_us = time;
    }
    return reason;
}

unsigned launch_detector_update(launch_detector *d, uint64_t time, const sensor_processed *p)
{
    /* A long gap or a clock reset invalidates the debounce history. */
    if (d->have_sample && (time < d->last_us || time - d->last_us > 200000))
        launch_detector_reset(d);
    d->last_us = time;
    d->have_sample = 1;
    unsigned reason = 0;
    /* Require both valid and fresh acceleration. Compare squared magnitudes
     * so spike and freefall detection do not need a square root. */
    int accel_ok = (p->flags & 0x11) == 0x11;
    float a2 = p->accel[0] * p->accel[0] + p->accel[1] * p->accel[1] + p->accel[2] * p->accel[2];
    float spike = LAUNCH_ACCEL_G * 9.80665f, freefall = LAUNCH_FREEFALL_G * 9.80665f;
    if (accel_ok && isfinite(a2) && a2 >= spike * spike)
    {
        if (!d->spike_active)
        {
            d->spike_us = time;
            d->spike_active = 1;
        }
        if (time - d->spike_us >= 20000 && !d->spike_reported)
        {
            reason |= LAUNCH_ACCEL;
            d->spike_reported = 1;
        }
    }
    else
        d->spike_active = d->spike_reported = 0;
    if (accel_ok && isfinite(a2) && a2 <= freefall * freefall)
    {
        if (!d->freefall_active)
        {
            d->freefall_us = time;
            d->freefall_active = 1;
        }
        if (time - d->freefall_us >= 100000 && !d->freefall_reported)
        {
            reason |= LAUNCH_FREEFALL;
            d->freefall_reported = 1;
        }
    }
    else
        d->freefall_active = d->freefall_reported = 0;
    /* Consider only fresh altitude conversions. Compare to the oldest
     * reading still in the one-second window and debounce the shift. */
    if ((p->flags & 0x1cc) == 0x1cc && p->baro_age_us <= SENSOR_BARO_MAX_AGE_US &&
        isfinite(p->altitude_m))
    {
        if (d->baro_count && time - d->last_baro_us > SENSOR_BARO_MAX_AGE_US)
        {
            d->baro_count = d->baro_hits = 0;
            d->descent_count = d->descent_next = d->descent_hits = d->descent_reported = 0;
        }
        d->last_baro_us = time;
        float reference = p->altitude_m;
        uint64_t oldest = time;
        for (unsigned i = 0; i < d->baro_count; ++i)
        {
            uint64_t t = d->baro[i].time_us;
            if (t <= time && time - t <= 1000000 && t < oldest)
            {
                oldest = t;
                reference = d->baro[i].altitude;
            }
        }
        if (time - oldest >= 200000 && fabsf(p->altitude_m - reference) >= LAUNCH_BARO_SHIFT_M)
        {
            if (++d->baro_hits >= 3 && !d->baro_reported)
            {
                reason |= LAUNCH_BARO;
                d->baro_reported = 1;
            }
        }
        else
            d->baro_hits = d->baro_reported = 0;
        d->baro[d->baro_next].time_us = time;
        d->baro[d->baro_next].altitude = p->altitude_m;
        d->baro_next = (d->baro_next + 1) % 32;
        if (d->baro_count < 32)
            ++d->baro_count;
        reason |= check_descent(d, time, p->altitude_m);
    }
    return reason;
}
