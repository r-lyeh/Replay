// paulstretch.c - runtime/soundgraph.lua's M.paulstretch in C (a Paulstretch node: a sound stretched many times
// slower, its phases randomized a window at a time). The same samples as the Lua, to the bit: its FFT step for
// step (its bit reversal's counters as Lua's numbers: doubles), its Park-Miller stream, its window.
// Plain C99: C² compiles it at run time (editor/c2_lua.c), any C compiler can build it in.
#include <math.h>
#include <stdlib.h>

static const double TAU = 6.2831853071795862;

static void fft(double *re, double *im, long long n, double dir) {   // radix 2, in place (dir -1: inverse)
  double j = 0;
  for (long long i = 0; i <= n - 2; i++) {
    if ((double)i < j) {
      long long a = i, b = (long long)j;
      double t = re[a]; re[a] = re[b]; re[b] = t;
      t = im[a]; im[a] = im[b]; im[b] = t;
    }
    double m = (double)n / 2;
    while (m >= 1 && j >= m) { j = j - m; m = m / 2; }
    j = j + m;
  }
  for (long long len = 2; len <= n; len *= 2) {
    double ang = dir * TAU / (double)len;
    double wr = cos(ang), wi = sin(ang);
    long long half = len / 2;
    for (long long st = 0; st <= n - 1; st += len) {
      double cr = 1, ci = 0;
      for (long long k = 0; k <= half - 1; k++) {
        long long a = st + k, b = st + k + half;
        double xr = re[b] * cr - im[b] * ci, xi = re[b] * ci + im[b] * cr;
        re[b] = re[a] - xr; im[b] = im[a] - xi;
        re[a] = re[a] + xr; im[a] = im[a] + xi;
        double ncr = cr * wr - ci * wi, nci = cr * wi + ci * wr;
        cr = ncr; ci = nci;
      }
    }
  }
  if (dir < 0) for (long long i = 0; i < n; i++) { re[i] = re[i] / (double)n; im[i] = im[i] / (double)n; }
}

// buf[len] stretched: up to `want` samples (a window's half at a time: a little more) into out[cap] -> how many
// (-1: no memory, or cap too small)
int ps_run(const double *buf, int len, double stretch, double window_s, int want, int seed, double *out, int cap) {
  long long n = 2;
  while ((double)n < window_s * 44100) n *= 2;
  long long half = n / 2;
  double *win = (double *)malloc((size_t)n * sizeof(double)), *re = (double *)malloc((size_t)n * sizeof(double));
  double *im = (double *)malloc((size_t)n * sizeof(double)), *old = (double *)malloc((size_t)half * sizeof(double));
  int count = 0;
  if (!win || !re || !im || !old) { count = -1; goto done; }
  for (long long i = 1; i <= n; i++) {
    double x = (double)(i - 1) / (double)(n - 1) * 2 - 1;
    win[i - 1] = pow(1 - x * x, 1.25);
  }
  for (long long i = 0; i < half; i++) old[i] = 0;
  double pos = 0, step = (double)half / stretch;
  long long rnd = (long long)seed * 7919 % 2147483646 + 1;
  while (count < want) {
    long long p0 = (long long)floor(pos);
    for (long long i = 1; i <= n; i++) {
      long long at = p0 + i;                       // (Lua's buf[p0 + i] or 0)
      re[i - 1] = (at >= 1 && at <= len ? buf[at - 1] : 0) * win[i - 1];
      im[i - 1] = 0;
    }
    fft(re, im, n, 1);
    for (long long i = 0; i < n; i++) {
      double mag = sqrt(re[i] * re[i] + im[i] * im[i]);
      rnd = rnd * 16807 % 2147483647;
      double ph = (double)rnd / 2147483647 * TAU;
      re[i] = mag * cos(ph); im[i] = mag * sin(ph);
    }
    fft(re, im, n, -1);
    if (count + half > cap) { count = -1; goto done; }
    for (long long i = 0; i < half; i++) {
      out[count++] = (old[i] + re[i] * win[i]) * 0.9;
      old[i] = re[half + i] * win[half + i];
    }
    pos = pos + step;
    if (pos >= len) break;
  }
  {
    double peak = 0, p1 = 0;                       // (as loud as the sound was)
    for (int i = 0; i < count; i++) if (fabs(out[i]) > peak) peak = fabs(out[i]);
    for (int i = 0; i < len; i++) if (fabs(buf[i]) > p1) p1 = fabs(buf[i]);
    if (peak > 0) { double k = p1 / peak; for (int i = 0; i < count; i++) out[i] = out[i] * k; }
  }
done:
  free(win); free(re); free(im); free(old);
  return count;
}
