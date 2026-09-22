#include <stdio.h>

#include "abc80files.h"
#include "abcio.h"
#include "screen.h"
#include "trace.h"
#include "z80.h"
#include "z80irq.h"

static uchar inports[256];
static uchar outports[256];

#define READ_MODE 0
#define WRITE_MODE 1

/*
 * Emulator specific devices: UNX: (host files) on port 255 and LIB:
 * (directory listing) on port 254. The file work is done in
 * abc80files.cpp; here we only decode the protocol used by the device
 * driver in abcdev.asm. Register B holds the logical file number
 * (1-7), DE points to the 11 character file name and HL to the
 * 253 byte block buffer.
 */

static void set_in_port(int port, uchar value) { inports[port] = value; }

static int current_fileno(void) { return REG_B > 7 ? 0 : REG_B; }

static void file_io(uchar function) {
  int fileno = current_fileno();
  uchar *buf;

  switch (function) {
  case 0: /* Open for reading */
    set_in_port(255, (uchar)unxfile_open(fileno, mem_get_addr(REG_DE)));
    break;

  case 1: /* Prepare (open for writing) */
    set_in_port(255, (uchar)unxfile_prepare(fileno, mem_get_addr(REG_DE)));
    break;

  case 2: /* Close */
    unxfile_close(fileno);
    break;

  case 3: /* Read next block */
    buf = mem_get_addr(REG_HL);
    unxfile_read_block(fileno, buf);
    buf[ABC_BLOCK_SIZE] = 0x03; /* Marker after the block so INPUT
                                   knows where it ends */
    break;

  case 4: /* Write next block */
    unxfile_write_block(fileno, mem_get_addr(REG_HL));
    break;

  default:
    break;
  }
}

static void lib_io(uchar function) {
  switch (function) {
  case 0:
    REG_A = (uchar)libdir_open(); /* Status returned in A */
    break;
  case 1:
    libdir_close();
    break;
  default:
    break;
  }
}

/*
 * Keyboard, connected to PIO channel A: data on port 56, control
 * (including the interrupt vector) on port 57. Bit 7 of the data is
 * set while a key is held down.
 */
#define KEYB_DOWN 0x80

static struct z80_irq keyb_irq = IRQ(IRQ80_PIOA, NULL, NULL, NULL);
static unsigned int keyb_data;

void keyboard_down(int code) {
  keyb_data = (code & 0x7f) | KEYB_DOWN;
  z80_interrupt(&keyb_irq);
}

void keyboard_up(void) { keyb_data &= ~KEYB_DOWN; }

/* Select code for ABC/4680 bus */
int abcbus_select = -1;

#define ABCBUS_RTC 55

/*
 * This function is called from the z80 at an OUT instruction.
 * We check if any special port was accessed and
 * dispatch possible actions.
 */
void z80_out(int port, uchar value) {
  if (tracing(TRACE_IO))
    fprintf(tracef, "OUT: port 0x%02x (%3d) data 0x%02x (%3d) PC=%04x\n", port,
            port, value, value, REG_PC);

  if (port == 1)
    abcbus_select = value & 0x3f;

  if (port < 6 && abcbus_select != -1) {
    disk_out(abcbus_select, port, value);
  }

  if (port == 6) { /* SN76477 sound generator */
    sound_out(value);
  } else if (port == 57) { /* PIO A control: interrupt vector */
    if (!(value & 1))
      keyb_irq.vector = value;
  } else if (port == 255) { /* UNX: file device */
    file_io(value);
  } else if (port == 254) { /* LIB: directory device */
    lib_io(value);
  }
  outports[port] = value;
}

/*
 * This function is called from the z80 at an IN instruction.
 */
static int z80_in_value(int port);

int z80_in(int port) {
  int v = z80_in_value(port);
  if (tracing(TRACE_IO))
    fprintf(tracef, " IN: port 0x%02x (%3d) data 0x%02x (%3d) PC=%04x\n", port,
            port, v & 0xff, v & 0xff, REG_PC);
  return v;
}

static int z80_in_value(int port) {
  if (port == 7) {
    abcbus_select = -1;
    disk_reset(); /* Reset ALL devices */
  }

  if (port == 0 || port == 1) {
    int v = 0xff;

    if (abcbus_select == ABCBUS_RTC)
      v = rtc_in(port);
    else if (abcbus_select != -1)
      v = disk_in(abcbus_select, port);

    return v;
  }

  if (port == 254) { /* LIB: listing, one byte per read */
    return libdir_getchar();
  }

  if (port == 56) { /* Keyboard data */
    return keyb_data;
  }

  return (int)inports[port];
}

void io_init(void) { z80_register_irq(&keyb_irq); }

/*
 * Machine reset: forget keyboard state, bus selection, interrupt
 * vectors and open files, and silence the sound generator.
 */
void io_reset(void) {
  int i;

  keyb_data = 0;
  keyb_irq.vector = -1;
  abcbus_select = -1;
  for (i = 0; i < ABC_MAX_FILES; i++)
    unxfile_close(i);
  libdir_close();
  z80_irq_reset();
  sound_out(0);
}
