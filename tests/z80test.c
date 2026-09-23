/*
 * Z80 core exerciser.
 *
 * Runs single instructions through the real CPU core (z80.c) and compares
 * the result and the documented flags (S Z H P/V N C) with reference
 * formulas: every shift and rotate, the 8-bit ALU for all operand pairs,
 * INC/DEC/NEG, the accumulator rotates, CPL/SCF/CCF, DAA, BIT and random
 * samples of 16-bit ADD/ADC/SBC. Written after SLA, SRA, SLL, NEG, CCF,
 * DAA and BIT were all found to be wrong, which broke the decompressor
 * in the demo MIDLIFE.BAC.
 *
 * Build and run with: cmake --build build && ctest --test-dir build
 */
#include "z80.h"
#include <stdio.h>
#include <stdlib.h>
void screen_write(int a, int v) {
  (void)a;
  (void)v;
}
void z80_out(int p, uint8_t v) {
  (void)p;
  (void)v;
}
int z80_in(int p) {
  (void)p;
  return 0xff;
}
static uint64_t stop_at;
bool z80_poll_external(void) { return TSTATE >= stop_at; }
#define S 0x80
#define Z 0x40
#define H 0x10
#define P 0x04
#define N 0x02
#define C 0x01
#define DOC (S | Z | H | P | N | C)
static int par(unsigned v) {
  v &= 0xff;
  v ^= v >> 4;
  v ^= v >> 2;
  v ^= v >> 1;
  return !(v & 1);
}
static uint8_t *mem;
static void run1(const uint8_t *code, int len) {
  for (int i = 0; i < len; i++)
    mem[0x8000 + i] = code[i];
  REG_PC = 0x8000;
  z80_state.iff1 = 0;
  stop_at = TSTATE + 1;
  z80_run(true, false);
}
static long fails;
static const char *cur, *lastcur;
static int shown;
static void check(unsigned exp_r, unsigned got_r, unsigned exp_f,
                  unsigned got_f, unsigned mask, const char *ctx, int a, int b,
                  int cin) {
  if (exp_r != got_r || (exp_f & mask) != (got_f & mask)) {
    if (cur != lastcur) {
      lastcur = cur;
      shown = 0;
    }
    if (shown++ < 4)
      printf("FAIL %-8s %s a=%02x b=%02x c=%d: result %02x want %02x, flags "
             "%02x want %02x (diff %02x)\n",
             cur, ctx, a, b, cin, got_r, exp_r, got_f & mask, exp_f & mask,
             (got_f ^ exp_f) & mask);
    fails++;
  }
}
static unsigned szp(unsigned r) {
  return (r & 0x80 ? S : 0) | ((r & 0xff) == 0 ? Z : 0) | (par(r) ? P : 0);
}
int main(void) {
  mem = mem_get_addr(0);
  z80_reset();
  long total = 0;
  /* ---- CB shifts/rotates on register B: CB 00+op*8 */
  const char *names[8] = {"RLC", "RRC", "RL", "RR", "SLA", "SRA", "SLL", "SRL"};
  for (int op = 0; op < 8; op++) {
    long before = fails;
    cur = names[op];
    for (int v = 0; v < 256; v++)
      for (int cin = 0; cin < 2; cin++) {
        unsigned r, c;
        switch (op) {
        case 0:
          r = ((v << 1) | (v >> 7)) & 0xff;
          c = v >> 7;
          break;
        case 1:
          r = ((v >> 1) | (v << 7)) & 0xff;
          c = v & 1;
          break;
        case 2:
          r = ((v << 1) | cin) & 0xff;
          c = v >> 7;
          break;
        case 3:
          r = (v >> 1) | (cin << 7);
          c = v & 1;
          break;
        case 4:
          r = (v << 1) & 0xff;
          c = v >> 7;
          break;
        case 5:
          r = (v >> 1) | (v & 0x80);
          c = v & 1;
          break;
        case 6:
          r = ((v << 1) | 1) & 0xff;
          c = v >> 7;
          break;
        default:
          r = v >> 1;
          c = v & 1;
          break;
        }
        uint8_t code[2] = {0xCB, (uint8_t)(op * 8)};
        REG_B = v;
        REG_F = cin ? C : 0;
        run1(code, 2);
        check(r, REG_B, szp(r) | c, REG_F, DOC, "", v, 0, cin);
        total++;
      }
    printf("%-4s %s\n", names[op], fails == before ? "ok" : "FAILED");
  }
  /* ---- 8-bit ALU A,B: 80 ADD 88 ADC 90 SUB 98 SBC A0 AND A8 XOR B0 OR B8 CP
   */
  const char *alu[8] = {"ADD", "ADC", "SUB", "SBC", "AND", "XOR", "OR", "CP"};
  for (int op = 0; op < 8; op++) {
    long before = fails;
    cur = alu[op];
    for (int a = 0; a < 256; a++)
      for (int b = 0; b < 256; b++)
        for (int cin = 0; cin < 2; cin++) {
          int c = (op == 1 || op == 3) ? cin : 0;
          int r;
          unsigned f;
          switch (op) {
          case 0:
          case 1:
            r = a + b + c;
            f = ((r & 0xff) & 0x80 ? S : 0) | ((r & 0xff) == 0 ? Z : 0) |
                (((a & 15) + (b & 15) + c) > 15 ? H : 0) |
                ((~(a ^ b) & (a ^ r) & 0x80) ? P : 0) | (r > 0xff ? C : 0);
            break;
          case 2:
          case 3:
          case 7:
            r = a - b - c;
            f = ((r & 0xff) & 0x80 ? S : 0) | ((r & 0xff) == 0 ? Z : 0) |
                ((a & 15) < (b & 15) + c ? H : 0) |
                (((a ^ b) & (a ^ r) & 0x80) ? P : 0) | N | (r < 0 ? C : 0);
            break;
          case 4:
            r = a & b;
            f = szp(r) | H;
            break;
          case 5:
            r = a ^ b;
            f = szp(r);
            break;
          default:
            r = a | b;
            f = szp(r);
            break;
          }
          uint8_t code[1] = {(uint8_t)(0x80 + op * 8)};
          REG_A = a;
          REG_B = b;
          REG_F = cin ? C : 0;
          run1(code, 1);
          check(op == 7 ? a : (r & 0xff), REG_A, f, REG_F, DOC, "", a, b, cin);
          total++;
        }
    printf("%-4s %s\n", alu[op], fails == before ? "ok" : "FAILED");
  }
  /* ---- INC B (04), DEC B (05), NEG (ED 44) */
  {
    long before = fails;
    cur = "INC";
    for (int a = 0; a < 256; a++)
      for (int cin = 0; cin < 2; cin++) {
        int r = (a + 1) & 0xff;
        unsigned f = szp(r) | ((a & 15) == 15 ? H : 0) | (a == 0x7f ? P : 0) |
                     (cin ? C : 0);
        f &= ~P;
        f |= (a == 0x7f ? P : 0);
        uint8_t code[1] = {0x04};
        REG_B = a;
        REG_F = cin ? C : 0;
        run1(code, 1);
        check(r, REG_B, f, REG_F, DOC, "", a, 0, cin);
        total++;
      }
    printf("INC  %s\n", fails == before ? "ok" : "FAILED");
  }
  {
    long before = fails;
    cur = "DEC";
    for (int a = 0; a < 256; a++)
      for (int cin = 0; cin < 2; cin++) {
        int r = (a - 1) & 0xff;
        unsigned f = (szp(r) & ~P) | ((a & 15) == 0 ? H : 0) |
                     (a == 0x80 ? P : 0) | N | (cin ? C : 0);
        uint8_t code[1] = {0x05};
        REG_B = a;
        REG_F = cin ? C : 0;
        run1(code, 1);
        check(r, REG_B, f, REG_F, DOC, "", a, 0, cin);
        total++;
      }
    printf("DEC  %s\n", fails == before ? "ok" : "FAILED");
  }
  {
    long before = fails;
    cur = "NEG";
    for (int a = 0; a < 256; a++) {
      int r = 0 - a;
      unsigned f = ((r & 0x80) ? S : 0) | ((r & 0xff) == 0 ? Z : 0) |
                   ((a & 15) ? H : 0) | (a == 0x80 ? P : 0) | N | (a ? C : 0);
      uint8_t code[2] = {0xED, 0x44};
      REG_A = a;
      REG_F = 0;
      run1(code, 2);
      check(r & 0xff, REG_A, f, REG_F, DOC, "", a, 0, 0);
      total++;
    }
    printf("NEG  %s\n", fails == before ? "ok" : "FAILED");
  }
  /* ---- 16-bit: ADD HL,DE (19), ADC HL,DE (ED 5A), SBC HL,DE (ED 52), random
   * samples */
  srand(1);
  const char *w[3] = {"ADD16", "ADC16", "SBC16"};
  for (int op = 0; op < 3; op++) {
    long before = fails;
    cur = w[op];
    for (int k = 0; k < 300000; k++) {
      int hl = rand() & 0xffff, de = rand() & 0xffff, cin = rand() & 1;
      if (k < 4) {
        hl = k & 1 ? 0xffff : 0x7fff;
        de = k & 2 ? 1 : 0x8000;
      }
      int r;
      unsigned f, mask = DOC;
      int f0 = (cin ? C : 0) | (rand() & (S | Z | P));
      if (op == 0) {
        r = hl + de;
        f = (f0 & (S | Z | P)) |
            (((hl & 0xfff) + (de & 0xfff)) > 0xfff ? H : 0) |
            (r > 0xffff ? C : 0);
      } else if (op == 1) {
        r = hl + de + cin;
        f = ((r & 0x8000) ? S : 0) | ((r & 0xffff) == 0 ? Z : 0) |
            (((hl & 0xfff) + (de & 0xfff) + cin) > 0xfff ? H : 0) |
            ((~(hl ^ de) & (hl ^ r) & 0x8000) ? P : 0) | (r > 0xffff ? C : 0);
      } else {
        r = hl - de - cin;
        f = ((r & 0x8000) ? S : 0) | ((r & 0xffff) == 0 ? Z : 0) |
            ((hl & 0xfff) < (de & 0xfff) + cin ? H : 0) |
            (((hl ^ de) & (hl ^ r) & 0x8000) ? P : 0) | N | (r < 0 ? C : 0);
      }
      uint8_t c0[1] = {0x19}, c1[2] = {0xED, 0x5A}, c2[2] = {0xED, 0x52};
      REG_HL = hl;
      REG_DE = de;
      REG_F = f0;
      if (op == 0)
        run1(c0, 1);
      else
        run1(op == 1 ? c1 : c2, 2);
      if ((r & 0xffff) != REG_HL || (f & mask) != (REG_F & mask)) {
        if (fails < 12)
          printf("FAIL %s hl=%04x de=%04x c=%d: %04x want %04x flags %02x want "
                 "%02x\n",
                 cur, hl, de, cin, REG_HL, r & 0xffff, REG_F & mask, f & mask);
        fails++;
      }
      total++;
    }
    printf("%-5s %s\n", w[op], fails == before ? "ok" : "FAILED");
  }

  /* ---- accumulator rotates 07 RLCA 0F RRCA 17 RLA 1F RRA: S Z P kept */
  {
    const char *rn[4] = {"RLCA", "RRCA", "RLA", "RRA"};
    const uint8_t oc[4] = {0x07, 0x0F, 0x17, 0x1F};
    for (int op = 0; op < 4; op++) {
      long before = fails;
      cur = rn[op];
      for (int a = 0; a < 256; a++)
        for (int f0 = 0; f0 < 256; f0 += 0x45)
          for (int cin = 0; cin < 2; cin++) {
            unsigned r, c;
            switch (op) {
            case 0:
              r = ((a << 1) | (a >> 7)) & 0xff;
              c = a >> 7;
              break;
            case 1:
              r = ((a >> 1) | (a << 7)) & 0xff;
              c = a & 1;
              break;
            case 2:
              r = ((a << 1) | cin) & 0xff;
              c = a >> 7;
              break;
            default:
              r = (a >> 1) | (cin << 7);
              c = a & 1;
              break;
            }
            unsigned fin = (f0 & ~C) | (cin ? C : 0);
            unsigned f = (fin & (S | Z | P)) | c;
            uint8_t code[1] = {oc[op]};
            REG_A = a;
            REG_F = fin;
            run1(code, 1);
            check(r, REG_A, f, REG_F, DOC, "", a, fin, cin);
            total++;
          }
      printf("%-4s %s\n", rn[op], fails == before ? "ok" : "FAILED");
    }
  }
  /* ---- CPL 2F, SCF 37, CCF 3F */
  {
    long before = fails;
    cur = "CPL/SCF/CCF";
    for (int a = 0; a < 256; a++)
      for (int f0 = 0; f0 < 256; f0++) {
        uint8_t c1[1] = {0x2F};
        REG_A = a;
        REG_F = f0;
        run1(c1, 1);
        check((~a) & 0xff, REG_A, (f0 & (S | Z | P | C)) | H | N, REG_F, DOC,
              "CPL", a, f0, 0);
        uint8_t c2[1] = {0x37};
        REG_A = a;
        REG_F = f0;
        run1(c2, 1);
        check(a, REG_A, (f0 & (S | Z | P)) | C, REG_F, DOC, "SCF", a, f0, 0);
        uint8_t c3[1] = {0x3F};
        REG_A = a;
        REG_F = f0;
        run1(c3, 1);
        check(a, REG_A, (f0 & (S | Z | P)) | ((f0 & C) ? H : C), REG_F, DOC,
              "CCF", a, f0, 0);
        total += 3;
      }
    printf("CPL/SCF/CCF %s\n", fails == before ? "ok" : "FAILED");
  }
  /* ---- DAA 27 */
  {
    long before = fails;
    cur = "DAA";
    for (int a = 0; a < 256; a++)
      for (int fl = 0; fl < 8; fl++) {
        int n = fl & 1, h = (fl >> 1) & 1, c = (fl >> 2) & 1, diff = 0,
            cout = 0;
        if (h || (a & 15) > 9)
          diff |= 6;
        if (c || a > 0x99) {
          diff |= 0x60;
          cout = 1;
        }
        int r = (n ? a - diff : a + diff) & 0xff;
        int hout = n ? (h && (a & 15) < 6) : ((a & 15) > 9);
        unsigned fin = (n ? N : 0) | (h ? H : 0) | (c ? C : 0);
        unsigned f = szp(r) | (hout ? H : 0) | (n ? N : 0) | (cout ? C : 0);
        uint8_t code[1] = {0x27};
        REG_A = a;
        REG_F = fin;
        run1(code, 1);
        check(r, REG_A, f, REG_F, DOC, "", a, fin, c);
        total++;
      }
    printf("DAA  %s\n", fails == before ? "ok" : "FAILED");
  }
  /* ---- BIT n,B: CB 40+n*8 ; Z and P = bit clear, H=1, N=0, S = bit 7 set, C
   * kept */
  {
    long before = fails;
    cur = "BIT";
    for (int n = 0; n < 8; n++)
      for (int v = 0; v < 256; v++)
        for (int cin = 0; cin < 2; cin++) {
          int set = (v >> n) & 1;
          unsigned f = (set ? 0 : (Z | P)) | H | ((n == 7 && set) ? S : 0) |
                       (cin ? C : 0);
          uint8_t code[2] = {0xCB, (uint8_t)(0x40 + n * 8)};
          REG_B = v;
          REG_F = cin ? C : 0;
          run1(code, 2);
          check(v, REG_B, f, REG_F, DOC, "", v, n, cin);
          total++;
        }
    printf("BIT  %s\n", fails == before ? "ok" : "FAILED");
  }
  printf("%ld cases, %ld failures\n", total, fails);
  return fails != 0;
}
