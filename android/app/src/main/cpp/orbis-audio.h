#ifndef ORBIS_AUDIO_H
#define ORBIS_AUDIO_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void orbis_audio_push(
    const int16_t *samples,
    size_t sample_count,
    uint32_t sample_rate,
    uint32_t channels
);

#ifdef __cplusplus
}
#endif

#endif
