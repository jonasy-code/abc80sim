/*
 * Emulation of the SN76477 sound generator in the ABC80.
 *
 * This module is plain C with no host dependencies. The host audio
 * layer calls sound_render() to pull samples; the emulated hardware
 * calls sound_write() when the Z80 writes to port 6. The host is
 * responsible for serializing those two calls if they happen on
 * different threads.
 */
#ifndef _SOUND_H
#define _SOUND_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SOUND_SAMPLE_RATE 44100

extern void sound_reset(void);
extern void sound_write(uint8_t value);
extern void sound_render(int16_t *out, int nsamples);

/* Non-zero if the generator is producing anything but silence. */
extern int  sound_active(void);

#ifdef __cplusplus
}
#endif

#endif /* _SOUND_H */
