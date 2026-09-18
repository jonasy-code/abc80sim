/*
 * SN76477 "complex sound generator" as wired in the ABC80.
 *
 * The chip is controlled by a single 8-bit latch on port 6:
 *
 *   bit 0    system inhibit, inverted (1 = sound enabled)
 *   bit 1    external VCO control voltage: 0 = 0 V (high pitch),
 *            1 = 2 V (low pitch)
 *   bit 2    VCO select: 0 = external voltage, 1 = SLF triangle wave
 *   bit 3-5  mixer select
 *   bit 6-7  envelope select
 *
 * External components, from the schematic in "Mikrodatorns ABC":
 *
 *   SLF       220k / 1u        f = 0.64/(RC)      = 2.9 Hz
 *   VCO       100k / 10n       fmin = 0.64/(RC)   = 640 Hz, fmax = 10*fmin
 *   noise     47k clock, 330k / 390p filter  cutoff = 1.28/(RC) = 9.9 kHz
 *   one-shot  330k / 0.1u      t = 0.8*RC         = 26 ms
 *   attack    2.2k / 10u       t = RC             = 22 ms
 *   decay     47k / 10u        t = RC             = 470 ms
 *
 * The oscillators and mixer are modelled as logic levels, as on the
 * real chip; the envelope generator produces an amplitude that is
 * applied to the mixer output. The result is passed through a one-pole
 * low-pass filter standing in for the speaker and amplifier.
 */
#include "sound.h"

#include <math.h>
#include <string.h>

#define FS              ((double)SOUND_SAMPLE_RATE)

#define SLF_FREQ        2.9
#define VCO_FMIN        640.0
#define VCO_FMAX        (10.0 * VCO_FMIN)
#define VCO_VMAX        2.35            /* Control voltage giving fmin */
#define VCO_VEXT        2.0             /* Voltage when bit 1 is set */
#define ONESHOT_TIME    0.026
#define ATTACK_TIME     0.022
#define DECAY_TIME      0.47
#define NOISE_CUTOFF    9900.0
#define OUTPUT_CUTOFF   6000.0
#define AMPLITUDE       9000.0

/* Mixer sources */
#define SRC_VCO         1
#define SRC_NOISE       2
#define SRC_SLF         4

/* Mixer select (bits 3-5) to source mask, index = (reg >> 3) & 7 */
static const unsigned char mixer_table[8] = {
    SRC_VCO,                        /* 000 */
    SRC_NOISE,                      /* 001 */
    SRC_SLF,                        /* 010 */
    SRC_VCO | SRC_NOISE,            /* 011 */
    SRC_SLF | SRC_NOISE,            /* 100 */
    SRC_SLF | SRC_VCO,              /* 101 */
    SRC_SLF | SRC_VCO | SRC_NOISE,  /* 110 */
    0                               /* 111 = inhibit */
};

/* Envelope select (bits 6-7) */
#define ENV_VCO         0
#define ENV_MIXER       1
#define ENV_ONESHOT     2
#define ENV_VCO_ALT     3

static struct {
    uint8_t  reg;

    double   slf_phase;         /* 0 .. 1 */
    double   vco_phase;         /* 0 .. 1 */
    int      vco_out;           /* Current VCO logic level */
    int      vco_alt;           /* Toggles on each VCO rising edge */

    uint32_t lfsr;
    double   noise_lp;          /* Noise filter state */

    double   oneshot;           /* Seconds remaining, 0 = idle */
    double   level;             /* Envelope amplitude, 0 .. 1 */
    double   out_lp;            /* Output filter state */
} s;

static double noise_alpha, out_alpha;

void sound_reset(void)
{
    memset(&s, 0, sizeof s);
    s.lfsr = 0x1234567;
    /* One-pole low-pass coefficients */
    noise_alpha = 1.0 - exp(-2.0 * M_PI * NOISE_CUTOFF / FS);
    out_alpha   = 1.0 - exp(-2.0 * M_PI * OUTPUT_CUTOFF / FS);
}

void sound_write(uint8_t value)
{
    uint8_t old = s.reg;
    s.reg = value;

    /*
     * The one-shot is triggered by a high-to-low transition on the
     * system inhibit pin, i.e. when bit 0 goes from 0 to 1.
     */
    if (!(old & 1) && (value & 1))
        s.oneshot = ONESHOT_TIME;
}

int sound_active(void)
{
    return (s.reg & 1) && (s.level > 0.0005 || s.oneshot > 0.0);
}

/* Frequency of the VCO given the control voltage, per the data sheet:
   higher voltage gives lower frequency, range limited to 10:1. */
static double vco_freq_for_voltage(double v)
{
    double f;
    if (v <= 0.0)
        return VCO_FMAX;
    f = VCO_FMIN * (VCO_VMAX / v);
    if (f > VCO_FMAX) f = VCO_FMAX;
    if (f < VCO_FMIN) f = VCO_FMIN;
    return f;
}

void sound_render(int16_t *out, int nsamples)
{
    const uint8_t reg = s.reg;
    const int enabled  = reg & 1;
    const int vco_ext  = !(reg & 4);
    const double vext  = (reg & 2) ? VCO_VEXT : 0.0;
    const unsigned sources = mixer_table[(reg >> 3) & 7];
    const int envelope = (reg >> 6) & 3;
    const double attack_inc = 1.0 / (ATTACK_TIME * FS);
    const double decay_dec  = 1.0 / (DECAY_TIME * FS);
    const double dt = 1.0 / FS;
    int i;

    for (i = 0; i < nsamples; i++) {
        double slf_tri, vco_freq, sample;
        int slf_out, noise_out, mixed, gate, old_vco;

        /* Super low frequency oscillator: triangle to VCO, square to mixer */
        s.slf_phase += SLF_FREQ * dt;
        if (s.slf_phase >= 1.0) s.slf_phase -= 1.0;
        slf_tri = s.slf_phase < 0.5 ? s.slf_phase * 2.0 : 2.0 - s.slf_phase * 2.0;
        slf_out = s.slf_phase < 0.5;

        /* Voltage controlled oscillator */
        if (vco_ext)
            vco_freq = vco_freq_for_voltage(vext);
        else
            vco_freq = vco_freq_for_voltage(slf_tri * VCO_VMAX);
        old_vco = s.vco_out;
        s.vco_phase += vco_freq * dt;
        if (s.vco_phase >= 1.0) s.vco_phase -= 1.0;
        s.vco_out = s.vco_phase < 0.5;
        if (s.vco_out && !old_vco)
            s.vco_alt ^= 1;

        /* Noise: 31-bit LFSR, then the RC low-pass filter, then a slicer */
        {
            uint32_t bit = ((s.lfsr >> 30) ^ (s.lfsr >> 27)) & 1;
            s.lfsr = (s.lfsr << 1) | bit;
            s.noise_lp += noise_alpha * (((s.lfsr & 1) ? 1.0 : -1.0) - s.noise_lp);
            noise_out = s.noise_lp > 0.0;
        }

        /* Mixer: logical AND of the selected sources */
        if (sources == 0) {
            mixed = 0;
        } else {
            mixed = 1;
            if ((sources & SRC_VCO)   && !s.vco_out) mixed = 0;
            if ((sources & SRC_NOISE) && !noise_out) mixed = 0;
            if ((sources & SRC_SLF)   && !slf_out)   mixed = 0;
        }

        /* Envelope gate */
        switch (envelope) {
        case ENV_VCO:     gate = s.vco_out; break;
        case ENV_VCO_ALT: gate = s.vco_out && s.vco_alt; break;
        case ENV_ONESHOT: gate = s.oneshot > 0.0; break;
        default:          gate = 1; break;
        }
        if (s.oneshot > 0.0)
            s.oneshot -= dt;

        /* Attack / decay */
        if (!enabled) {
            s.level = 0.0;
        } else if (gate) {
            s.level += attack_inc;
            if (s.level > 1.0) s.level = 1.0;
        } else if (envelope == ENV_MIXER) {
            s.level = 0.0;          /* Decay does not apply to mixer-only */
        } else {
            s.level -= decay_dec;
            if (s.level < 0.0) s.level = 0.0;
        }

        sample = (enabled && sources) ? (mixed ? 1.0 : -1.0) * s.level * AMPLITUDE : 0.0;

        /* Speaker / amplifier roll-off */
        s.out_lp += out_alpha * (sample - s.out_lp);
        out[i] = (int16_t)s.out_lp;
    }
}
