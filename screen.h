/*
 * Interface between the emulated ABC80 hardware (plain C) and the
 * host user interface (currently Qt, see abc80screen.cpp).
 *
 * The emulator core calls these; the UI layer implements them.
 */
#ifndef _SCREEN_H
#define _SCREEN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Called whenever a byte in video memory (offset 0 - 1023) changes. */
extern void screen_write(int addr, int value);

/* Called at the start of every video frame, when the 50 Hz NMI fires. */
extern void screen_frame(void);

/* Called when the Z80 writes to the sound generator (port 6). */
extern void sound_out(int value);

/* Called when the CPU has finished running a frame. */
extern void sound_sync(void);

#ifdef __cplusplus
}
#endif

#endif /* _SCREEN_H */
