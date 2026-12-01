#include "launch_detector.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static void test_shallow_descent(void)
{
    launch_detector d;
    launch_detector_reset(&d);
    sensor_processed s = {.accel = {0, 0, 9.80665f}};
    unsigned detected = 0;
    for (unsigned i = 0; i < 600; ++i)
    {
        /* The barometer updates at 25 Hz while acceleration stays near 1 g. */
        s.flags = i % 4 == 0 ? 0x1dd : 0x11d;
        s.altitude_m = -0.0065f * i + (i % 8 == 0 ? 0.02f : -0.02f);
        unsigned reason = launch_detector_update(&d, i * 10000, &s);
        if (reason)
        {
            assert(reason == LAUNCH_DESCENT && i >= 200 && i <= 230);
            ++detected;
        }
    }
    assert(detected == 1);

    /* A shallow step, level noise, ascent, or a slow drift must not trigger. */
    for (unsigned scenario = 0; scenario < 4; ++scenario)
    {
        launch_detector_reset(&d);
        s.flags = 0x1dd;
        for (unsigned i = 0; i < 150; ++i)
        {
            switch (scenario)
            {
            case 0: s.altitude_m = i < 50 ? 0 : -1.5f; break;
            case 1: s.altitude_m = i % 2 ? -0.05f : 0.05f; break;
            case 2: s.altitude_m = 0.026f * i; break;
            default: s.altitude_m = -0.008f * i; break;
            }
            assert(!launch_detector_update(&d, i * 40000, &s));
        }
    }

    /* A gap in fresh altitude conversions discards the old trend even if
     * fresh acceleration samples keep arriving. */
    launch_detector_reset(&d);
    for (unsigned i = 0; i < 90; ++i)
    {
        s.flags = i < 40 || i >= 48 ? 0x1dd : 0x11d;
        s.altitude_m = -0.026f * i;
        assert(!launch_detector_update(&d, i * 40000, &s));
    }
}

int main(void)
{
    launch_detector d;
    launch_detector_reset(&d);
    sensor_processed s = {.flags = 0x11, .accel = {0, 0, 9.80665f}};
    for (unsigned i = 0; i < 200; ++i)
        assert(!launch_detector_update(&d, i * 10000, &s));
    s.accel[2] = 30;
    assert(!launch_detector_update(&d, 2000000, &s));
    s.accel[2] = 9.80665f;
    assert(!launch_detector_update(&d, 2010000, &s)); /* One-sample bump is rejected. */
    s.accel[2] = 30;
    assert(!launch_detector_update(&d, 2020000, &s));
    assert(!launch_detector_update(&d, 2030000, &s));
    assert(launch_detector_update(&d, 2040000, &s) == LAUNCH_ACCEL);
    for (unsigned i = 205; i < 220; ++i)
        assert(!launch_detector_update(&d, i * 10000, &s));
    s.accel[2] = 0;
    for (unsigned i = 220; i < 230; ++i)
        assert(!launch_detector_update(&d, i * 10000, &s));
    assert(launch_detector_update(&d, 2300000, &s) == LAUNCH_FREEFALL);
    for (unsigned i = 231; i < 250; ++i)
        assert(!launch_detector_update(&d, i * 10000, &s));
    s.flags = 0;
    s.accel[2] = 100;
    for (unsigned i = 250; i < 400; ++i)
        assert(!launch_detector_update(&d, i * 10000, &s));
    launch_detector_reset(&d);
    s = (sensor_processed){.flags = 0x1cc, .altitude_m = 0};
    for (unsigned i = 0; i < 25; ++i)
        assert(!launch_detector_update(&d, i * 40000, &s));
    s.altitude_m = 3.5f;
    assert(!launch_detector_update(&d, 1000000, &s));
    assert(!launch_detector_update(&d, 1040000, &s));
    assert(launch_detector_update(&d, 1080000, &s) == LAUNCH_BARO);
    for (unsigned i = 28; i < 60; ++i)
        assert(!launch_detector_update(&d, i * 40000, &s));
    launch_detector_reset(&d);
    s.baro_age_us = 300000;
    for (unsigned i = 0; i < 40; ++i)
    {
        s.altitude_m = (float)i;
        assert(!launch_detector_update(&d, i * 40000, &s));
    }
    s.flags = 0x11;
    s.accel[2] = NAN;
    for (unsigned i = 0; i < 20; ++i)
        assert(!launch_detector_update(&d, i * 10000, &s));
    test_shallow_descent();
    puts("Launch/drop thresholds, shallow descent, debounce and stale barometer tests passed.");
    return 0;
}
