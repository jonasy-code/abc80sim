/*
 * Test of the ABC-bus disk controller emulation (disk.c), driving the
 * controller protocol directly on generated image files: reading and
 * writing sectors, a read-only image, a missing drive, sector range
 * checks and the SF geometry. Written when the "sector to host" and
 * "sector from host" commands were found swapped, which broke writes.
 *
 * Run with: ctest --test-dir build
 */
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define mkdir(p, m) _mkdir(p)
#endif
#include "abcio.h"
#include "z80.h"
struct z80_state_struct z80_state;

#define DIR "disktest_images"

static void make_image(const char *name, int sectors, int pattern) {
  char path[256];
  snprintf(path, sizeof path, DIR "/%s", name);
  chmod(path, 0644);
  FILE *f = fopen(path, "wb");
  for (int s = 0; s < sectors; s++)
    for (int i = 0; i < 256; i++)
      fputc(pattern ? (s * 7 + i) & 0xff : 0, f);
  fclose(f);
}
#define MF 44
#define SF 46
static int fails;
static void expect(int cond, const char *what) {
  printf("%-58s %s\n", what, cond ? "ok" : "FAILED");
  if (!cond)
    fails++;
}
static void cmd(int sel, int k0, int k1, int k2, int k3) {
  disk_out(sel, 0, k0);
  disk_out(sel, 0, k1);
  disk_out(sel, 0, k2);
  disk_out(sel, 0, k3);
}
/* MF uses cluster addressing: 4 sectors per cluster; sector = cluster*4 + (k3 &
 * 31) */
static void addr(int sector, int *k2, int *k3) {
  int cl = sector / 4;
  *k2 = cl >> 3;
  *k3 = ((cl & 7) << 5) | (sector % 4);
}
static int status(int sel) {
  int s;
  for (int i = 0; i < 6; i++)
    s = disk_in(sel, 1);
  return s;
}
int main(void) {
  unsigned char buf[256];
  int k2, k3;
  mkdir(DIR, 0755);
  make_image("mf0", 80 * 2 * 16, 1);
  make_image("mf1", 80 * 2 * 16, 1);
  make_image("sf0", 153 * 26, 0);
  remove(DIR "/mf2");
#ifndef _WIN32
  chmod(DIR "/mf1", 0444); /* Read-only image */
#endif
  disk_set_directory(DIR);
  disk_in(MF, 1);
  status(MF);
  /* 1. read sector 1234 into buffer 0 and transfer it to the host */
  addr(1234, &k2, &k3);
  cmd(MF, 0x01 | 0x02, 0x00, k2, k3);
  for (int i = 0; i < 256; i++)
    buf[i] = disk_in(MF, 0);
  int ok = 1;
  for (int i = 0; i < 256; i++)
    if (buf[i] != ((1234 * 7 + i) & 0xff))
      ok = 0;
  expect(ok, "read sector 1234 to host (commands 01+02)");
  expect((status(MF) & 0x88) == 0x80, "status ready, no error after read");
  /* 2. write sector 99 from the host (commands 04+08), buffer 2 */
  addr(99, &k2, &k3);
  cmd(MF, 0x04 | 0x08, 0x80, k2, k3);
  for (int i = 0; i < 256; i++)
    disk_out(MF, 0, 255 - i);
  expect((status(MF) & 0x88) == 0x80, "status ready, no error after write");
  disk_out(MF, 4, 0); /* bus reset flushes */
  FILE *f = fopen(DIR "/mf0", "rb");
  fseek(f, 99 * 256, SEEK_SET);
  fread(buf, 1, 256, f);
  fclose(f);
  ok = 1;
  for (int i = 0; i < 256; i++)
    if (buf[i] != 255 - i)
      ok = 0;
  expect(ok, "sector 99 written to the image file (commands 04+08)");
  /* 3. read it back through the controller */
  cmd(MF, 0x01 | 0x02, 0x40, k2, k3);
  ok = 1;
  for (int i = 0; i < 256; i++)
    if (disk_in(MF, 0) != 255 - i)
      ok = 0;
  expect(ok, "sector 99 reads back through the controller");
  /* 4. neighbours untouched */
  addr(100, &k2, &k3);
  cmd(MF, 0x03, 0x00, k2, k3);
  ok = 1;
  for (int i = 0; i < 256; i++)
    if (disk_in(MF, 0) != ((100 * 7 + i) & 0xff))
      ok = 0;
  expect(ok, "sector 100 unchanged");
  /* 5. read-only image refuses writes */
  addr(5, &k2, &k3);
  cmd(MF, 0x0C, 0x01, k2, k3);
  for (int i = 0; i < 256; i++)
    disk_out(MF, 0, 0xAA);
  int st = status(MF), aux = disk_in(MF, 0);
  expect((st & 0x08) && aux == 0x40, "read-only image: error + write protect");
  /* 6. missing drive */
  cmd(MF, 0x03, 0x02, 0, 0);
  st = status(MF);
  aux = disk_in(MF, 0);
  expect((st & 0x08) && aux == 0x80, "missing image mf2: error + not ready");
  /* 7. sector beyond the end */
  addr(80 * 2 * 16, &k2, &k3);
  cmd(MF, 0x03, 0x00, k2, k3);
  st = status(MF);
  aux = disk_in(MF, 0);
  expect((st & 0x08) && aux == 0x10,
         "sector past end of MF: error + seek error");
  /* 8. SF geometry: last valid sector (77*2-1)*26-1 ok, the next one not */
  disk_in(SF, 1);
  status(SF);
  {
    int s = (77 * 2 - 1) * 26 - 1;
    int cl = s / 4;
    cmd(SF, 0x03, 0, cl >> 3, ((cl & 7) << 5) | (s % 4));
    for (int i = 0; i < 256; i++)
      disk_in(SF, 0);
    st = status(SF);
    expect(!(st & 0x08), "SF last sector (track 0 side 0 excluded) readable");
  }
  {
    int s = (77 * 2 - 1) * 26;
    int cl = s / 4;
    cmd(SF, 0x03, 0, cl >> 3, ((cl & 7) << 5) | (s % 4));
    st = status(SF);
    expect((st & 0x08) != 0, "SF one sector further is a seek error");
  }
  printf("%d failures\n", fails);
  return fails != 0;
}
