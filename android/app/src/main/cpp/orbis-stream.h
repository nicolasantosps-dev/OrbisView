#ifndef ORBIS_STREAM_H
#define ORBIS_STREAM_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <android/log.h>

#define ORBIS_TAG "OrbisView"
#define ORBIS_PORT 8090

static uint64_t orbis_samples = 0;
static uint64_t orbis_bytes = 0;

static inline void orbis_stream_push(
    const uint8_t *data,
    size_t size)
{
    if (!data || size == 0)
        return;

    uint64_t samples = __atomic_add_fetch(
        &orbis_samples, 1, __ATOMIC_RELAXED);

    uint64_t bytes = __atomic_add_fetch(
        &orbis_bytes, size, __ATOMIC_RELAXED);

    if (samples % 120 == 0)
    {
        __android_log_print(
            ANDROID_LOG_INFO,
            ORBIS_TAG,
            "Video samples: %llu | Bytes: %llu",
            (unsigned long long)samples,
            (unsigned long long)bytes);
    }
}

#endif
