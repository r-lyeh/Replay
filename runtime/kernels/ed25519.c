// ed25519.c - runtime/ed25519.lua in C, run by C² (docs/C2.md): SHA-512 and Ed25519 (RFC 8032), the same bytes as
// the Lua. TweetNaCl's field (public domain: 16 limbs in int64_t) with ref10's ways to multiply: a table of the base
// point's multiples (made once: [s]B is 64 additions, its entries read in constant time), a 4-bit window for a
// public point (verify), a doubling formula and a squaring of their own. For who's who between peers
// (runtime/players.lua). Plain C99 (any compiler's).
//
// From Lua (ed25519.lua calls these when the host has `c2`): strings in (their bytes; n: how many), a u8
// buffer out.
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef int64_t gf[16];

// SHA-512 ---------------------------------------------------------------------------------------------------
static const uint64_t K[80] = {
    0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL, 0x3956c25bf348b538ULL,
    0x59f111f1b605d019ULL, 0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL, 0xd807aa98a3030242ULL, 0x12835b0145706fbeULL,
    0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL, 0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL,
    0xc19bf174cf692694ULL, 0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL, 0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
    0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL, 0x983e5152ee66dfabULL,
    0xa831c66d2db43210ULL, 0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL, 0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL,
    0x06ca6351e003826fULL, 0x142929670a0e6e70ULL, 0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL,
    0x53380d139d95b3dfULL, 0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
    0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL, 0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL, 0xd192e819d6ef5218ULL,
    0xd69906245565a910ULL, 0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL, 0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL,
    0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL, 0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL, 0x5b9cca4f7763e373ULL,
    0x682e6ff3d6b2b8a3ULL, 0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL, 0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
    0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL, 0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL, 0xca273eceea26619cULL,
    0xd186b8c721c0c207ULL, 0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL, 0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL,
    0x113f9804bef90daeULL, 0x1b710b35131c471bULL, 0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL,
    0x431d67c49c100d4cULL, 0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL, 0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL };

typedef struct { uint64_t h[8]; uint8_t buf[128]; uint64_t len; int fill; } Sha;   // (len: bytes so far)

static uint64_t ror(uint64_t x, int n) { return (x >> n) | (x << (64 - n)); }
static void sha_block(Sha *s, const uint8_t *p) {
    uint64_t w[80], a[8];
    for (int i = 0; i < 16; i++) {
        uint64_t v = 0;
        for (int b = 0; b < 8; b++) v = (v << 8) | p[i * 8 + b];
        w[i] = v;
    }
    for (int i = 16; i < 80; i++) {
        uint64_t s0 = ror(w[i - 15], 1) ^ ror(w[i - 15], 8) ^ (w[i - 15] >> 7);
        uint64_t s1 = ror(w[i - 2], 19) ^ ror(w[i - 2], 61) ^ (w[i - 2] >> 6);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    for (int i = 0; i < 8; i++) a[i] = s->h[i];
    for (int i = 0; i < 80; i++) {
        uint64_t S1 = ror(a[4], 14) ^ ror(a[4], 18) ^ ror(a[4], 41);
        uint64_t ch = (a[4] & a[5]) ^ (~a[4] & a[6]);
        uint64_t t1 = a[7] + S1 + ch + K[i] + w[i];
        uint64_t S0 = ror(a[0], 28) ^ ror(a[0], 34) ^ ror(a[0], 39);
        uint64_t mj = (a[0] & a[1]) ^ (a[0] & a[2]) ^ (a[1] & a[2]);
        uint64_t t2 = S0 + mj;
        a[7] = a[6]; a[6] = a[5]; a[5] = a[4]; a[4] = a[3] + t1;
        a[3] = a[2]; a[2] = a[1]; a[1] = a[0]; a[0] = t1 + t2;
    }
    for (int i = 0; i < 8; i++) s->h[i] += a[i];
}
static void sha_init(Sha *s) {
    static const uint64_t H0[8] = { 0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL, 0x3c6ef372fe94f82bULL, 0xa54ff53a5f1d36f1ULL,
                                    0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL, 0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL };
    memcpy(s->h, H0, sizeof H0);
    s->len = 0; s->fill = 0;
}
static void sha_add(Sha *s, const uint8_t *p, int64_t n) {
    s->len += (uint64_t)n;
    while (n > 0) {
        if (s->fill == 0 && n >= 128) { sha_block(s, p); p += 128; n -= 128; continue; }
        int k = 128 - s->fill;
        if (k > n) k = (int)n;
        memcpy(s->buf + s->fill, p, (size_t)k);
        s->fill += k; p += k; n -= k;
        if (s->fill == 128) { sha_block(s, s->buf); s->fill = 0; }
    }
}
static void sha_end(Sha *s, uint8_t *out) {
    uint64_t bits = s->len * 8;
    uint8_t pad[144] = { 0x80 };
    int n = s->fill < 112 ? 112 - s->fill : 240 - s->fill;   // (to 16 bytes short of a block; the length's 16 last)
    uint8_t lenb[16] = { 0 };
    for (int i = 0; i < 8; i++) lenb[15 - i] = (uint8_t)(bits >> (8 * i));
    uint64_t keep = s->len;
    sha_add(s, pad, n);
    sha_add(s, lenb, 16);
    s->len = keep;
    for (int i = 0; i < 8; i++) for (int b = 0; b < 8; b++) out[i * 8 + b] = (uint8_t)(s->h[i] >> (56 - 8 * b));
}

// SHA-512 of msg (n bytes) -> out (64)
void ed_sha512(uint8_t *out, const uint8_t *msg, int64_t n) {
    Sha s;
    sha_init(&s); sha_add(&s, msg, n); sha_end(&s, out);
}

// the field ---------------------------------------------------------------------------------------------------
static const gf gf0 = { 0 }, gf1 = { 1 },
    D = { 0x78a3, 0x1359, 0x4dca, 0x75eb, 0xd8ab, 0x4141, 0x0a4d, 0x0070, 0xe898, 0x7779, 0x4079, 0x8cc7, 0xfe73, 0x2b6f, 0x6cee, 0x5203 },
    D2 = { 0xf159, 0x26b2, 0x9b94, 0xebd6, 0xb156, 0x8283, 0x149a, 0x00e0, 0xd130, 0xeef3, 0x80f2, 0x198e, 0xfce7, 0x56df, 0xd9dc, 0x2406 },
    X = { 0xd51a, 0x8f25, 0x2d60, 0xc956, 0xa7b2, 0x9525, 0xc760, 0x692c, 0xdc5c, 0xfdd6, 0xe231, 0xc0a4, 0x53fe, 0xcd6e, 0x36d3, 0x2169 },
    Y = { 0x6658, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666 },
    I = { 0xa0b0, 0x4a0e, 0x1b27, 0xc4ee, 0xe478, 0xad2f, 0x1806, 0x2f43, 0xd7a7, 0x3dfb, 0x0099, 0x2b4d, 0xdf0b, 0x4fc1, 0x2480, 0x2b83 };
static const int64_t L[32] = { 0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
                               0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x10 };

static void set(gf r, const gf a) { for (int i = 0; i < 16; i++) r[i] = a[i]; }
static void car(gf o) {
    for (int i = 0; i < 16; i++) {
        o[i] += (int64_t)1 << 16;
        int64_t c = o[i] >> 16;                    // (arithmetic shift: floor, as the Lua's)
        if (i < 15) o[i + 1] += c - 1; else o[0] += 38 * (c - 1);
        o[i] -= c * 65536;
    }
}
static void sel(gf p, gf q, int b) {
    int64_t t, c = ~(int64_t)(b - 1);
    for (int i = 0; i < 16; i++) { t = c & (p[i] ^ q[i]); p[i] ^= t; q[i] ^= t; }
}
static void pack25519(uint8_t *o, const gf n) {
    gf m, t;
    set(t, n);
    car(t); car(t); car(t);
    for (int j = 0; j < 2; j++) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; i++) { m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1); m[i - 1] &= 0xffff; }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        int b = (int)((m[15] >> 16) & 1);
        m[14] &= 0xffff;
        sel(t, m, 1 - b);
    }
    for (int i = 0; i < 16; i++) { o[2 * i] = (uint8_t)(t[i] & 0xff); o[2 * i + 1] = (uint8_t)((t[i] >> 8) & 0xff); }
}
static void unpack25519(gf o, const uint8_t *n) {
    for (int i = 0; i < 16; i++) o[i] = n[2 * i] + ((int64_t)n[2 * i + 1] << 8);
    o[15] &= 0x7fff;
}
static void A(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] + b[i]; }
static void Z(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] - b[i]; }
static void M(gf o, const gf a, const gf b) {
    int64_t t[31];
    for (int i = 0; i < 31; i++) t[i] = 0;
    for (int i = 0; i < 16; i++) for (int j = 0; j < 16; j++) t[i + j] += a[i] * b[j];
    for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16];
    for (int i = 0; i < 16; i++) o[i] = t[i];
    car(o); car(o);
}
static void S(gf o, const gf a) {                  // a squared: each cross product once, doubled (136 products, not 256)
    int64_t t[31];
    for (int i = 0; i < 31; i++) t[i] = 0;
    for (int i = 0; i < 16; i++) {
        t[2 * i] += a[i] * a[i];
        for (int j = i + 1; j < 16; j++) t[i + j] += 2 * a[i] * a[j];
    }
    for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16];
    for (int i = 0; i < 16; i++) o[i] = t[i];
    car(o); car(o);
}
static void inv25519(gf o, const gf i) {
    gf c;
    set(c, i);
    for (int a = 253; a >= 0; a--) { S(c, c); if (a != 2 && a != 4) M(c, c, i); }
    set(o, c);
}
static void pow2523(gf o, const gf i) {
    gf c;
    set(c, i);
    for (int a = 250; a >= 0; a--) { S(c, c); if (a != 1) M(c, c, i); }
    set(o, c);
}
static int neq(const gf a, const gf b) {
    uint8_t x[32], y[32];
    pack25519(x, a); pack25519(y, b);
    return memcmp(x, y, 32) != 0;
}
static int par(const gf a) { uint8_t d[32]; pack25519(d, a); return d[0] & 1; }

// points: X, Y, Z, T ------------------------------------------------------------------------------------------
static void add(gf p[4], gf q[4]) {
    gf a, b, c, d, t, e, f, g, h;
    Z(a, p[1], p[0]); Z(t, q[1], q[0]); M(a, a, t);
    A(b, p[0], p[1]); A(t, q[0], q[1]); M(b, b, t);
    M(c, p[3], q[3]); M(c, c, D2);
    M(d, p[2], q[2]); A(d, d, d);
    Z(e, b, a); Z(f, d, c); A(g, d, c); A(h, b, a);
    M(p[0], e, f); M(p[1], h, g); M(p[2], g, f); M(p[3], e, h);
}
static void pack(uint8_t *r, gf p[4]) {
    gf tx, ty, zi;
    inv25519(zi, p[2]);
    M(tx, p[0], zi); M(ty, p[1], zi);
    pack25519(r, ty);
    r[31] ^= (uint8_t)(par(tx) << 7);
}
// [s]B: a table of the base point's multiples, j * 16^i * B (i 0..63, j 0..15), made once; then a 4-bit digit of s
// at a time, its entry picked by reading all 16 (no branch, no address on the secret: constant time), added: 64
// additions, no doublings (TweetNaCl's ladder: 256 of each)
static gf btab[64][16][4];
static int btab_made;
// p doubled (dbl-2008-hwcd, a = -1): 4 squarings and 4 products where add(p, p) takes 9 products
static void dbl(gf p[4]) {
    gf a, b, c, d, e, f, g, h, t;
    S(a, p[0]); S(b, p[1]); S(c, p[2]); A(c, c, c);
    Z(d, gf0, a);                                  // (a * X^2, a = -1)
    A(t, p[0], p[1]); S(e, t); Z(e, e, a); Z(e, e, b);
    A(g, d, b); Z(f, g, c); Z(h, d, b);
    M(p[0], e, f); M(p[1], g, h); M(p[3], e, h); M(p[2], f, g);
}
static void ident(gf p[4]) { set(p[0], gf0); set(p[1], gf1); set(p[2], gf1); set(p[3], gf0); }
static void cmov(gf p[4], gf q[4], int b) {        // p = q when b (1), else as it is: the same steps either way
    int64_t c = -(int64_t)b;
    for (int k = 0; k < 4; k++) for (int i = 0; i < 16; i++) p[k][i] ^= c & (p[k][i] ^ q[k][i]);
}
static void btab_make(void) {
    gf base[4];
    set(base[0], X); set(base[1], Y); set(base[2], gf1); M(base[3], X, Y);
    for (int i = 0; i < 64; i++) {
        ident(btab[i][0]);
        for (int k = 0; k < 4; k++) set(btab[i][1][k], base[k]);
        for (int j = 2; j < 16; j++) {
            for (int k = 0; k < 4; k++) set(btab[i][j][k], btab[i][j - 1][k]);
            add(btab[i][j], base);
        }
        for (int d = 0; d < 4; d++) dbl(base);     // (16 times it: the next digit's)
    }
    btab_made = 1;
}
static void scalarbase(gf p[4], const uint8_t *s) {
    if (!btab_made) btab_make();
    gf t[4];
    ident(p);
    for (int i = 0; i < 64; i++) {
        int nib = (s[i / 2] >> (4 * (i & 1))) & 15;
        ident(t);
        for (int j = 1; j < 16; j++) cmov(t, btab[i][j], ((nib ^ j) - 1) >> 31 & 1);   // (j == nib, without a branch)
        add(p, t);
    }
}
// [s]Q for a public Q and s (verify: nothing secret): Q's multiples 0..15, then 4 doublings and an addition a digit
static void scalarmult_pub(gf p[4], gf q[4], const uint8_t *s) {
    gf tab[16][4];
    ident(tab[0]);
    for (int k = 0; k < 4; k++) set(tab[1][k], q[k]);
    for (int j = 2; j < 16; j++) { for (int k = 0; k < 4; k++) set(tab[j][k], tab[j - 1][k]); add(tab[j], q); }
    ident(p);
    for (int i = 63; i >= 0; i--) {
        for (int d = 0; d < 4; d++) dbl(p);
        int nib = (s[i / 2] >> (4 * (i & 1))) & 15;
        if (nib) add(p, tab[nib]);
    }
}

static void modL(uint8_t *r, int64_t x[64]) {
    int64_t carry;
    int i, j;
    for (i = 63; i >= 32; --i) {
        carry = 0;
        for (j = i - 32; j < i - 12; ++j) {
            x[j] += carry - 16 * x[i] * L[j - (i - 32)];
            carry = (x[j] + 128) >> 8;
            x[j] -= carry * 256;
        }
        x[j] += carry;
        x[i] = 0;
    }
    carry = 0;
    for (j = 0; j < 32; ++j) {
        x[j] += carry - (x[31] >> 4) * L[j];
        carry = x[j] >> 8;
        x[j] &= 255;
    }
    for (j = 0; j < 32; ++j) x[j] -= carry * L[j];
    for (i = 0; i < 32; ++i) { x[i + 1] += x[i] >> 8; r[i] = (uint8_t)(x[i] & 255); }
}
static void reduce(uint8_t *r) {                   // (r: 64 bytes in, its first 32 the scalar)
    int64_t x[64];
    for (int i = 0; i < 64; i++) x[i] = r[i];
    for (int i = 0; i < 64; i++) r[i] = 0;
    modL(r, x);
}
static void expand(uint8_t *d, const uint8_t *seed) {   // the secret scalar (clamped), the prefix: d (64)
    ed_sha512(d, seed, 32);
    d[0] &= 248; d[31] &= 127; d[31] |= 64;
}

// the public key of a 32-byte seed -> pk (32)
void ed_keypair(uint8_t *pk, const uint8_t *seed) {
    uint8_t d[64];
    gf p[4];
    expand(d, seed);
    scalarbase(p, d);
    pack(pk, p);
}

// a signature of msg (n bytes) by seed (32) -> sig (64)
void ed_sign(uint8_t *sig, const uint8_t *seed, const uint8_t *msg, int64_t n) {
    uint8_t d[64], pk[32], r[64], h[64];
    gf p[4];
    int64_t x[64];
    Sha s;
    expand(d, seed);
    scalarbase(p, d); pack(pk, p);
    sha_init(&s); sha_add(&s, d + 32, 32); sha_add(&s, msg, n); sha_end(&s, r);
    reduce(r);
    scalarbase(p, r); pack(sig, p);
    sha_init(&s); sha_add(&s, sig, 32); sha_add(&s, pk, 32); sha_add(&s, msg, n); sha_end(&s, h);
    reduce(h);
    for (int i = 0; i < 64; i++) x[i] = 0;
    for (int i = 0; i < 32; i++) x[i] = r[i];
    for (int i = 0; i < 32; i++) for (int j = 0; j < 32; j++) x[i + j] += h[i] * (int64_t)d[j];
    modL(sig + 32, x);
}

static int unpackneg(gf r[4], const uint8_t *p) {   // the point -P from its 32 bytes -> 0: not a point
    gf t, chk, num, den, den2, den4, den6;
    set(r[2], gf1);
    unpack25519(r[1], p);
    S(num, r[1]);
    M(den, num, D);
    Z(num, num, r[2]);
    A(den, r[2], den);
    S(den2, den); S(den4, den2); M(den6, den4, den2);
    M(t, den6, num); M(t, t, den);
    pow2523(t, t);
    M(t, t, num); M(t, t, den); M(t, t, den); M(r[0], t, den);
    S(chk, r[0]); M(chk, chk, den);
    if (neq(chk, num)) M(r[0], r[0], I);
    S(chk, r[0]); M(chk, chk, den);
    if (neq(chk, num)) return 0;
    if (par(r[0]) == (p[31] >> 7)) Z(r[0], gf0, r[0]);
    M(r[3], r[0], r[1]);
    return 1;
}

// is sig (64) pk's (32) signature of msg (n bytes)?
bool ed_verify(const uint8_t *pk, const uint8_t *msg, int64_t n, const uint8_t *sig) {
    uint8_t h[64], t[32];
    gf p[4], q[4];
    Sha s;
    if (!unpackneg(q, pk)) return false;
    sha_init(&s); sha_add(&s, sig, 32); sha_add(&s, pk, 32); sha_add(&s, msg, n); sha_end(&s, h);
    reduce(h);
    scalarmult_pub(p, q, h);
    if (sig[63] >= 16) return false;               // (S under L: no second form of one signature)
    scalarbase(q, sig + 32);
    add(p, q);
    pack(t, p);
    return memcmp(t, sig, 32) == 0;
}
