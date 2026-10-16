// sfxr.c - runtime/sfxr.lua's synth in C, run by C² (docs/C2.md): a sound's samples (DrPetter's sfxr, 2007, MIT:
// see sfxr.lua), and 16-bit PCM of them. sfxr.lua keeps the parameters, the generators and the WAV, and calls these
// when the host has `c2`. The same samples as the Lua, to the bit (Lua 5.4's ^: a * a for ^ 2, pow for the rest;
// libm's sin and pow: the host's, as Lua's math). Plain C99 (any compiler's).
#include <math.h>
#include <stdint.h>
#include <stdlib.h>

static const double PI = 3.141592653589793;
// a sound (sfxr.lua's render_params): P[...]
enum { P_WAVE, P_BASE_FREQ, P_FREQ_LIMIT, P_FREQ_RAMP, P_FREQ_DRAMP, P_DUTY, P_DUTY_RAMP, P_VIB_STRENGTH, P_VIB_SPEED,
       P_ENV_ATTACK, P_ENV_SUSTAIN, P_ENV_DECAY, P_ENV_PUNCH, P_LPF_RESONANCE, P_LPF_FREQ, P_LPF_RAMP, P_HPF_FREQ,
       P_HPF_RAMP, P_PHA_OFFSET, P_PHA_RAMP, P_REPEAT_SPEED, P_ARP_SPEED, P_ARP_MOD, P_VOLUME, P_COUNT };

static int64_t lmod(int64_t a, int64_t m) { int64_t r = a % m; return r < 0 ? r + m : r; }   // (Lua's %)
static double sq(double a) { return a * a; }       // (Lua's a ^ 2)

typedef struct {
    const double *p;
    int64_t s;                                     // (the noise's random stream: sfxr.lua's rng)
    int64_t phase, period, arp_time, arp_limit, env_length[3], iphase, ipp, rep_time, rep_limit;
    int env_stage;
    int64_t env_time;
    double fperiod, fmaxperiod, fslide, fdslide, square_duty, square_slide, arp_mod;
    double fltp, fltdp, fltw, fltw_d, fltdmp, fltphp, flthp, flthp_d, vib_phase, vib_speed, vib_amp, env_vol, fphase, fdphase;
    double phaser[1024], noise[32];
} Synth;

static double frnd(Synth *z, double range) { z->s = z->s * 16807 % 2147483647; return (double)(z->s - 1) / 2147483646.0 * range; }

static void reset(Synth *z, int restart) {
    const double *p = z->p;
    if (!restart) z->phase = 0;
    z->fperiod = 100 / (p[P_BASE_FREQ] * p[P_BASE_FREQ] + 0.001);
    z->period = (int64_t)floor(z->fperiod);
    z->fmaxperiod = 100 / (p[P_FREQ_LIMIT] * p[P_FREQ_LIMIT] + 0.001);
    z->fslide = 1 - pow(p[P_FREQ_RAMP], 3) * 0.01;
    z->fdslide = -pow(p[P_FREQ_DRAMP], 3) * 0.000001;
    z->square_duty = 0.5 - p[P_DUTY] * 0.5;
    z->square_slide = -p[P_DUTY_RAMP] * 0.00005;
    if (p[P_ARP_MOD] >= 0) z->arp_mod = 1 - sq(p[P_ARP_MOD]) * 0.9; else z->arp_mod = 1 + sq(p[P_ARP_MOD]) * 10;
    z->arp_time = 0;
    z->arp_limit = (int64_t)floor(sq(1 - p[P_ARP_SPEED]) * 20000 + 32);
    if (p[P_ARP_SPEED] == 1) z->arp_limit = 0;
    if (!restart) {
        z->fltp = 0; z->fltdp = 0;
        z->fltw = pow(p[P_LPF_FREQ], 3) * 0.1;
        z->fltw_d = 1 + p[P_LPF_RAMP] * 0.0001;
        z->fltdmp = 5 / (1 + sq(p[P_LPF_RESONANCE]) * 20) * (0.01 + z->fltw);
        if (z->fltdmp > 0.8) z->fltdmp = 0.8;
        z->fltphp = 0;
        z->flthp = sq(p[P_HPF_FREQ]) * 0.1;
        z->flthp_d = 1 + p[P_HPF_RAMP] * 0.0003;
        z->vib_phase = 0;
        z->vib_speed = sq(p[P_VIB_SPEED]) * 0.01;
        z->vib_amp = p[P_VIB_STRENGTH] * 0.5;
        z->env_vol = 0; z->env_stage = 0; z->env_time = 0;
        z->env_length[0] = (int64_t)floor(p[P_ENV_ATTACK] * p[P_ENV_ATTACK] * 100000);
        z->env_length[1] = (int64_t)floor(p[P_ENV_SUSTAIN] * p[P_ENV_SUSTAIN] * 100000);
        z->env_length[2] = (int64_t)floor(p[P_ENV_DECAY] * p[P_ENV_DECAY] * 100000);
        z->fphase = sq(p[P_PHA_OFFSET]) * 1020;
        if (p[P_PHA_OFFSET] < 0) z->fphase = -z->fphase;
        z->fdphase = sq(p[P_PHA_RAMP]) * 1;
        if (p[P_PHA_RAMP] < 0) z->fdphase = -z->fdphase;
        z->iphase = llabs((int64_t)floor(z->fphase));
        z->ipp = 0;
        for (int i = 0; i < 1024; i++) z->phaser[i] = 0;
        for (int i = 0; i < 32; i++) z->noise[i] = frnd(z, 2) - 1;
        z->rep_time = 0;
        z->rep_limit = (int64_t)floor(sq(1 - p[P_REPEAT_SPEED]) * 20000 + 32);
        if (p[P_REPEAT_SPEED] == 0) z->rep_limit = 0;
    }
}

// a sound's samples (-1..1) into out, at most max -> how many. noise_seed: the noise wave's numbers; gain: 4 as
// the original's export, 1 as its live playback
int sfxr_render(double *out, int max, const double *p, double noise_seed, double gain_x) {
    Synth *z = (Synth *)calloc(1, sizeof(Synth));
    if (!z) return 0;
    z->p = p;
    int64_t s = lmod((int64_t)floor(noise_seed), 2147483647);
    if (s <= 0) s = s + 2147483646;
    for (int k = 0; k < 3; k++) s = s * 48271 % 2147483647;
    z->s = s;
    reset(z, 0);
    int n = 0, playing = 1, wave = (int)p[P_WAVE];
    double punch = p[P_ENV_PUNCH];
    double gain = 2 * p[P_VOLUME] * 0.05 / 8 * gain_x;
    while (playing && n < max) {
        z->rep_time++;
        if (z->rep_limit != 0 && z->rep_time >= z->rep_limit) { z->rep_time = 0; reset(z, 1); }
        z->arp_time++;
        if (z->arp_limit != 0 && z->arp_time >= z->arp_limit) { z->arp_limit = 0; z->fperiod = z->fperiod * z->arp_mod; }
        z->fslide = z->fslide + z->fdslide;
        z->fperiod = z->fperiod * z->fslide;
        if (z->fperiod > z->fmaxperiod) {
            z->fperiod = z->fmaxperiod;
            if (p[P_FREQ_LIMIT] > 0) playing = 0;
        }
        double rfperiod = z->fperiod;
        if (z->vib_amp > 0) {
            z->vib_phase = z->vib_phase + z->vib_speed;
            rfperiod = z->fperiod * (1 + sin(z->vib_phase) * z->vib_amp);
        }
        z->period = (int64_t)floor(rfperiod);
        if (z->period < 8) z->period = 8;
        z->square_duty = z->square_duty + z->square_slide;
        if (z->square_duty < 0) z->square_duty = 0;
        if (z->square_duty > 0.5) z->square_duty = 0.5;
        z->env_time++;                             // the volume envelope
        if (z->env_time > z->env_length[z->env_stage]) {
            z->env_time = 0;
            z->env_stage++;
            if (z->env_stage == 3) { playing = 0; z->env_stage = 2; }
        }
        int64_t *L = z->env_length;
        if (z->env_stage == 0) z->env_vol = L[0] > 0 ? (double)z->env_time / (double)L[0] : 0;
        if (z->env_stage == 1) z->env_vol = 1 + (1 - (L[1] > 0 ? (double)z->env_time / (double)L[1] : 0)) * 2 * punch;
        if (z->env_stage == 2) z->env_vol = 1 - (L[2] > 0 ? (double)z->env_time / (double)L[2] : 1);
        if (!playing) break;
        z->fphase = z->fphase + z->fdphase;       // the phaser's step
        z->iphase = llabs((int64_t)floor(z->fphase));
        if (z->iphase > 1023) z->iphase = 1023;
        if (z->flthp_d != 0) {
            z->flthp = z->flthp * z->flthp_d;
            if (z->flthp < 0.00001) z->flthp = 0.00001;
            if (z->flthp > 0.1) z->flthp = 0.1;
        }
        double ssample = 0;
        for (int k = 0; k < 8; k++) {              // 8x supersampling
            double sample = 0;
            z->phase++;
            if (z->phase >= z->period) {
                z->phase = z->phase % z->period;
                if (wave == 3) for (int i = 0; i < 32; i++) z->noise[i] = frnd(z, 2) - 1;
            }
            double fp = (double)z->phase / (double)z->period;
            if (wave == 0) sample = fp < z->square_duty ? 0.5 : -0.5;
            else if (wave == 1) sample = 1 - fp * 2;
            else if (wave == 2) sample = sin(fp * 2 * PI);
            else {
                double q = floor((double)(z->phase * 32) / (double)z->period);
                sample = (q >= 0 && q < 32) ? z->noise[(int)q] : 0;
            }
            double pp = z->fltp;                   // the low-pass filter
            z->fltw = z->fltw * z->fltw_d;
            if (z->fltw < 0) z->fltw = 0;
            if (z->fltw > 0.1) z->fltw = 0.1;
            if (p[P_LPF_FREQ] != 1) {
                z->fltdp = z->fltdp + (sample - z->fltp) * z->fltw;
                z->fltdp = z->fltdp - z->fltdp * z->fltdmp;
            } else { z->fltp = sample; z->fltdp = 0; }
            z->fltp = z->fltp + z->fltdp;
            z->fltphp = z->fltphp + z->fltp - pp;  // the high-pass filter
            z->fltphp = z->fltphp - z->fltphp * z->flthp;
            sample = z->fltphp;
            z->phaser[z->ipp % 1024] = sample;     // the phaser
            sample = sample + z->phaser[(z->ipp - z->iphase + 1024) % 1024];
            z->ipp = (z->ipp + 1) % 1024;
            ssample = ssample + sample * z->env_vol;
        }
        ssample = ssample * gain;
        if (ssample > 1) ssample = 1; else if (ssample < -1) ssample = -1;
        out[n++] = ssample;
    }
    free(z);
    return n;
}

// samples -> 16-bit little-endian PCM (o: 2 bytes a sample)
void sfxr_pcm16(uint8_t *o, const double *s, int n) {
    for (int i = 0; i < n; i++) {
        int64_t v = (int64_t)floor(s[i] * 32767 + 0.5);
        if (v < 0) v = v + 65536;
        o[i * 2] = (uint8_t)(v % 256); o[i * 2 + 1] = (uint8_t)(v / 256);
    }
}
