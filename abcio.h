/*
 * ABC80 I/O: ports, keyboard, ABC-bus devices.
 */
#ifndef ABCIO_H
#define ABCIO_H

#include "compiler.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Interrupt priorities. The Z80 PIO channels in the ABC80 form the
 * daisy chain; A (keyboard) has higher priority than B (cassette).
 */
enum abc80_irq { IRQ80_PIOA, IRQ80_PIOB };

extern void io_init(void);
extern void io_reset(void);

/* Keyboard: called by the UI when a key goes down (ABC80 code 0-127)
   and when it is released. */
extern void keyboard_down(int code);
extern void keyboard_up(void);

/* ABC-bus devices */
extern void disk_set_directory(const char *path); /* Default "abcdisk" */
extern void disk_reset(void);
extern void disk_out(int sel, int port, int value);
extern int disk_in(int sel, int port);
extern int rtc_in(int port);

#ifdef __cplusplus
}
#endif

#endif /* ABCIO_H */
