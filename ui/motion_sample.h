/* SPDX-License-Identifier: MIT
 * Provenance carried with the light, then with the GPU serial and presented frame.
 * sample_ns is the replay schedule's CLOCK_MONOTONIC timestamp. It is zero for IIO/sysfs:
 * those inputs currently expose no kernel sample timestamp; observed_ns is the actual read time.
 */
#ifndef A22X_MOTION_SAMPLE_H
#define A22X_MOTION_SAMPLE_H
#include <stdint.h>
typedef enum {
    MOTION_SOURCE_NONE=0,
    MOTION_SOURCE_IIO=1,
    MOTION_SOURCE_SYSFS=2,
    MOTION_SOURCE_RAW_REPLAY=3,
    /* Value 4 is reserved for the glass trace light sweep. */
    MOTION_SOURCE_ANDROID_GRAVITY=5,
    MOTION_SOURCE_SYSFS_PROCESSED=6
} MotionSource;
typedef struct {
    uint64_t generation,seq,sample_ns,observed_ns,apply_ns;
    MotionSource source;
    int32_t raw[3];
    float accel_scale,lux_raw,lux_scale,up[3];
} MotionSampleStamp;
/* Main/UI thread only: the exact published sample last passed through motion_light(). */
static MotionSampleStamp motion_frame_source(void);
#endif
