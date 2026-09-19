/*
 * Host file access for the emulator-specific UNX: and LIB: devices.
 *
 * The device driver in the emulated machine (abcdev.asm) talks to
 * io.c through ports 254 and 255; io.c calls these functions, which
 * are implemented with Qt in abc80files.cpp so that the same code
 * works on every host platform.
 *
 * Files are ABC80 files: a sequence of 253-byte blocks. Text files on
 * the host are converted to and from that format transparently.
 */
#ifndef ABC80FILES_H
#define ABC80FILES_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ABC_BLOCK_SIZE 253
#define ABC_MAX_FILES  8    /* File numbers 1-7 are used, 0 is spare */

/* Directory the devices operate in. Default is the current directory. */
extern int  abcfiles_set_directory(const char *path);
extern const char *abcfiles_directory(void);

/*
 * UNX: file device. abcname is the 11 character ABC80 file name
 * (8 name characters + 3 extension characters, space padded, as the
 * ROM stores it). Open/prepare return 0 on success, 1 on failure.
 */
extern int  unxfile_open(int fileno, const uint8_t abcname[11]);
extern int  unxfile_prepare(int fileno, const uint8_t abcname[11]);
extern void unxfile_close(int fileno);
extern void unxfile_read_block(int fileno, uint8_t *block);
extern void unxfile_write_block(int fileno, const uint8_t *block);

/*
 * LIB: directory device. Only one listing can be open at a time;
 * getchar returns the listing as text lines ending in CR (13), and
 * ETX (3) at the end.
 */
extern int  libdir_open(void);
extern void libdir_close(void);
extern int  libdir_getchar(void);

#ifdef __cplusplus
}
#endif

#endif /* ABC80FILES_H */
