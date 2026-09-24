/*
 * ABC-bus disk controllers, for use with UFD-DOS.
 *
 * Emulates the controllers for the MO (5.25" single sided), MF (5.25"
 * double sided), SF (8") and HD (hard disk) drives. Each drive is a raw
 * image file of 256-byte sectors, sector N at offset N * 256, named after
 * the controller and drive number: mf0 ... mf7, hd0 and so on, in the
 * directory set with disk_set_directory() (default "abcdisk"). A missing
 * image reports "drive not ready"; a read-only one reports "write
 * protected" on writes.
 *
 * Protocol: the host writes four command bytes to port 0 (K0-K3). K0 is
 * a bit mask of operations, executed in this order:
 *   0x01  read the sector into a buffer
 *   0x02  transfer the buffer to the host (256 reads from port 0)
 *   0x04  transfer from the host into the buffer (256 writes to port 0)
 *   0x08  write the buffer to the sector
 * K1 holds the drive (bits 0-2) and buffer (bits 6-7); K2 and K3 hold the
 * sector address. Port 1 is the status register; port 2 or 4 resets.
 *
 * Only UFD-DOS (ufddos.hex) uses these controllers; BASIC alone does not.
 * Based on H. Peter Anvin's abc80sim, including the corrections from his
 * later version.
 */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "abcio.h"
#include "trace.h"
#include "z80.h"

/* This is the interpretation of an "out" command */
enum out_state {
  disk_need_init,
  disk_k0,
  disk_k1,
  disk_k2,
  disk_k3,
  disk_upload,  /* Receiving a sector from the host */
  disk_download /* Sending a sector to the host */
};

/* Status register bits */
#define ST_READY 0x80 /* Controller ready for a new command */
#define ST_ERROR 0x08 /* Last command failed, see aux status */
#define ST_ALIVE 0x01

/* Auxiliary status (read from port 0 when no data is pending) */
#define AUX_NOT_READY 0x80
#define AUX_WRITE_PROTECT 0x40
#define AUX_SEEK_ERROR 0x10

struct ctl_state {
  enum out_state state;
  uint8_t k[4];
  unsigned int secperclust;
  unsigned int sectors;
  uint8_t ilmsk, ilfac; /* Interlacing parameters */
  uint8_t new;          /* "New addressing" */
  const char name[3];
  int out_ptr;               /* Position in buffer, data from host */
  int in_ptr;                /* Position in buffer, data to host */
  int status;                /* Primary status */
  int aux_status;            /* Auxilliary status */
  int notready_ctr;          /* How many times are we not ready? */
  FILE *files[8];            /* Image file for each drive */
  uint8_t writable[8];       /* Image opened for writing */
  unsigned char buf[4][256]; /* 4 buffers @ 256 bytes */
};

// clang-format off
static struct ctl_state mo_state = {
    .secperclust = 1,
    .sectors     = 40 * 1 * 16,
#if 0
    .ilmsk       = 15,
    .ilfac       = 7,
#endif
    .name        = "mo"};
static struct ctl_state mf_state = {
    .secperclust = 4,
    .sectors     = 80 * 2 * 16,
    .name        = "mf"};
static struct ctl_state sf_state = {
    .secperclust = 4,
    .sectors     = (77 * 2 - 1) * 26, /* Track 0, side 0 is not used */
    .name        = "sf"};
static struct ctl_state hd_state = {
    .secperclust = 32,
    .new         = 1, /* Actually irrelevant when secperclust = 32 */
    .sectors     = 238 * 8 * 32,
    .name        = "hd"};
// clang-format on

static struct ctl_state *const sel_to_state[64] = {
    [36] = &hd_state,
    [44] = &mf_state,
    [45] = &mo_state,
    [46] = &sf_state,
};

static char disk_path[1024] = "abcdisk";

void disk_set_directory(const char *path) {
  snprintf(disk_path, sizeof disk_path, "%s", path);
}

static inline unsigned int cur_sector(struct ctl_state *state) {
  uint8_t k2 = state->k[2], k3 = state->k[3];

  if (state->new)
    return (k2 << 8) + k3;
  else
    return (((k2 << 3) + (k3 >> 5)) * state->secperclust) + (k3 & 31);
}

static inline int file_pos_valid(struct ctl_state *state) {
  return cur_sector(state) < state->sectors;
}

static inline long file_pos(struct ctl_state *state) {
  unsigned int ilmsk = state->ilmsk;
  unsigned int sector = cur_sector(state);

  sector = (sector & ~ilmsk) | ((sector * state->ilfac) & ilmsk);

  return (long)sector << 8;
}

static void disk_reset_state(struct ctl_state *state) {
  int i;

  state->state = disk_k0;
  state->status = state->aux_status = 0;
  state->in_ptr = -1;
  state->out_ptr = 0;
  state->notready_ctr = 4;

  for (i = 0; i < 8; i++)
    if (state->files[i])
      fflush(state->files[i]);
}

static void disk_init(struct ctl_state *state) {
  char filename[1100];
  int i;

  /* If any of these don't exist we simply report device not ready */
  for (i = 0; i < 8; i++) {
    snprintf(filename, sizeof filename, "%s/%s%d", disk_path, state->name, i);
    state->files[i] = fopen(filename, "r+b");
    state->writable[i] = state->files[i] != NULL;
    if (!state->files[i])
      state->files[i] = fopen(filename, "rb"); /* Try open readonly */
    if (tracing(TRACE_DISK) && state->files[i])
      fprintf(tracef, "DISK: %s %s\n", filename,
              state->writable[i] ? "read/write" : "read only");
  }
  disk_reset_state(state);
}

static void do_next_command(struct ctl_state *state) {
  int drive = state->k[1] & 7;
  FILE *file = state->files[drive];
  unsigned char *buf = state->buf[state->k[1] >> 6];

  if (state->k[0] & 0x01) {
    /* READ SECTOR into the buffer */
    memset(buf, 0, 256); /* Past the end of a short image reads as zeros */
    fseek(file, file_pos(state), SEEK_SET);
    fread(buf, 1, 256, file);
    state->k[0] &= ~0x01; /* Command done */
  }
  if (state->k[0] & 0x02) {
    /* SECTOR TO HOST: the host reads the buffer from port 0 */
    state->in_ptr = 0;
    state->state = disk_download;
    state->k[0] &= ~0x02; /* Command done */
    return;
  }
  if (state->k[0] & 0x04) {
    /* SECTOR FROM HOST: the host writes the buffer to port 0 */
    state->out_ptr = 0;
    state->state = disk_upload;
    state->k[0] &= ~0x04; /* Command done */
    return;
  }
  if (state->k[0] & 0x08) {
    /* WRITE SECTOR from the buffer */
    if (!state->writable[drive]) {
      state->status = ST_ERROR;
      state->aux_status = AUX_WRITE_PROTECT;
    } else {
      clearerr(file);
      fseek(file, file_pos(state), SEEK_SET);
      fwrite(buf, 1, 256, file);
      if (ferror(file)) {
        state->status = ST_ERROR;
        state->aux_status = AUX_WRITE_PROTECT;
      }
    }
    state->k[0] &= ~0x08; /* Command done */
  }
  state->state = disk_k0;
}

void disk_reset(void) {
  int i;
  struct ctl_state *state;
  for (i = 0; i < 64; i++) {
    state = sel_to_state[i];
    if (state && state->state != disk_need_init)
      disk_reset_state(state);
  }
}

void disk_out(int sel, int port, int value) {
  struct ctl_state *state = sel_to_state[sel];

  if (!state)
    return; /* Not a disk drive */

  if (state->state == disk_need_init)
    disk_init(state);

  switch (port) {
  case 0:
    switch (state->state) {
    case disk_k0:
    case disk_k1:
    case disk_k2:
      state->status = state->aux_status = 0;
      state->k[state->state - disk_k0] = value;
      state->state++;
      break;
    case disk_k3:
      state->status = state->aux_status = 0;
      state->k[3] = value;
      state->state = disk_k0;

      if (tracing(TRACE_DISK))
        fprintf(tracef, "DISK: %s%d command %02X %02X %02X %02X PC=%04X\n",
                state->name, state->k[1] & 7, state->k[0], state->k[1],
                state->k[2], state->k[3], REG_PC);

      /* Bad drive/sector? */
      if (!state->files[state->k[1] & 7]) {
        state->status = ST_ERROR;
        state->aux_status = AUX_NOT_READY;
      } else if (!file_pos_valid(state)) {
        state->status = ST_ERROR;
        state->aux_status = AUX_SEEK_ERROR;
      } else {
        do_next_command(state);
      }
      break;
    case disk_upload:
      state->buf[state->k[1] >> 6][state->out_ptr++] = value;
      if (state->out_ptr >= 256)
        do_next_command(state);
      break;
    case disk_download:
    case disk_need_init:
      break;
    }
    break;

  case 2: /* Start command */
  case 4: /* Reset */
    disk_reset();
    break;

  default:
    /* Nothing */
    break;
  }
}

int disk_in(int sel, int port) {
  struct ctl_state *state = sel_to_state[sel];
  uint8_t v = 0xff;

  if (!state)
    return 0xff; /* Not a disk drive */

  if (state->state == disk_need_init)
    disk_init(state);

  switch (port) {
  case 0:
    if (state->in_ptr >= 0) {
      v = state->buf[state->k[1] >> 6][state->in_ptr++];
      if (state->in_ptr >= 256) {
        state->in_ptr = -1;
        do_next_command(state);
      }
    } else {
      v = state->aux_status;
    }
    break;

  case 1: /* Controller status */
    if (state->notready_ctr) {
      state->notready_ctr--;
      v = ST_READY;
    } else {
      v = ST_ALIVE | state->status | ((state->state == disk_k0) ? ST_READY : 0);
    }
    break;

  default:
    break;
  }

  return v;
}
