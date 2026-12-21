/*
 * TURNA - kağıt bir turnanın ışık yolculuğu.
 *
 * Tek dosya. Hazır görsel, yazı tipi veya ses dosyası yok; her şey kodla üretilir.
 *
 * Derle:   gcc -O2 -std=gnu17 turna.c -o turna -lSDL3 -lGL -lm
 * Çalıştır: ./turna
 *
 * BOŞLUK / sol tık / dokunma : basılı tut = dal, bırak = süzül
 * P veya ESC: duraklat   R: yeniden başla   M: ses   F: tam ekran   Q: (duraklatınca) çık
 *
 * Yokuş aşağı dal, yokuş yukarı bırak. Fenerler ışığını tazeler, gölgeler çalar.
 */
#define GL_GLEXT_PROTOTYPES
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_opengl.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265f
#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

/* ------------------------------------------------------------------ */
/* Matematik                                                          */
/* ------------------------------------------------------------------ */

typedef struct { float x, y; } V2;
typedef struct { float r, g, b; } V3;

static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static float mixf(float a, float b, float t) { return a + (b - a) * t; }
static float smooth(float a, float b, float v)
{
    float t = clampf((v - a) / (b - a), 0, 1);
    return t * t * (3 - 2 * t);
}
/* Kare hızından bağımsız yumuşak takip katsayısı. */
static float follow(float rate, float dt) { return 1 - expf(-rate * dt); }
static V2 v2(float x, float y) { return (V2){x, y}; }
static V3 mix3(V3 a, V3 b, float t)
{
    return (V3){mixf(a.r, b.r, t), mixf(a.g, b.g, t), mixf(a.b, b.b, t)};
}
static V3 mul3(V3 a, float k) { return (V3){a.r * k, a.g * k, a.b * k}; }

static V3 hex(uint32_t c)
{
    return (V3){powf(((c >> 16) & 255) / 255.f, 2.2f), powf(((c >> 8) & 255) / 255.f, 2.2f),
                powf((c & 255) / 255.f, 2.2f)};
}

static float hashi(int n, int seed)
{
    uint32_t h = (uint32_t)n * 374761393u + (uint32_t)seed * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (h & 0xffffff) / 16777216.f;
}

static uint32_t rngState = 0x9e3779b9u;
static float rnd(void)
{
    rngState ^= rngState << 13;
    rngState ^= rngState >> 17;
    rngState ^= rngState << 5;
    return (rngState & 0xffffff) / 16777216.f;
}
static float rndr(float a, float b) { return a + (b - a) * rnd(); }

static float noise1(double x, int seed)
{
    double f = floor(x);
    float t = (float)(x - f);
    t = t * t * (3 - 2 * t);
    return mixf(hashi((int)f, seed), hashi((int)f + 1, seed), t);
}
static float ridge(double x, int seed, int oct)
{
    float s = 0, a = .5f, n = 0;
    for (int i = 0; i < oct; i++) {
        float v = 1 - fabsf(2 * noise1(x, seed + i * 17) - 1);
        s += a * v;
        n += a;
        a *= .48f;
        x = x * 2.07 + 3.1;
    }
    return s / n;
}

/* ------------------------------------------------------------------ */
/* Palet: her torii kapısı günün başka bir saatine açılır             */
/* ------------------------------------------------------------------ */

typedef struct {
    V3 top, mid, hor, sun, far, near, fog, ground, hi, accent;
    float stars, aurora, sunY, sunR, moon;
} Palette;

typedef struct {
    const char *name;
    uint32_t c[10];
    float f[5];
} PaletteDef;

static const PaletteDef PALETTES[] = {
    {"ALACAKARANLIK",
     {0x2b1b52, 0xa33f72, 0xff9a5c, 0xffc47a, 0xb4587f, 0x33194a, 0xff9f78, 0x2a1440, 0xff7d5e, 0xff6f91},
     {.25f, 0, .15f, .085f, 0}},
    {"KUTUP GECESİ",
     {0x050b22, 0x0d2a4d, 0x2b6a7c, 0xdff2ff, 0x275a74, 0x07172b, 0x4fa3a8, 0x07142a, 0x3fc9b4, 0x4aa3dc},
     {1, 1, .37f, .05f, 1}},
    {"ŞAFAK",
     {0x3d4f8f, 0xc58bb8, 0xffd0b0, 0xffe6bc, 0xb492c4, 0x3b3766, 0xffd6c8, 0x2f2b5c, 0xffa99c, 0xffb4d2},
     {.12f, 0, .12f, .07f, 0}},
    {"ALTIN SAAT",
     {0x1f6f9c, 0x6fbcc0, 0xffe2a0, 0xfff0c4, 0x84bcbc, 0x17505c, 0xf6e6b8, 0x0f3f4a, 0xd8d86a, 0xff8455},
     {0, 0, .30f, .06f, 0}},
    {"KIZIL AY",
     {0x12060f, 0x4a0f2a, 0xc0303a, 0xff8060, 0x7a1f38, 0x1a0613, 0xd04646, 0x1c0616, 0xff4d4d, 0xffa04c},
     {.7f, .0f, .27f, .13f, 1}},
};

static Palette pal, palFrom, palTo;
static float palT = 1;

static Palette loadPalette(int i)
{
    const PaletteDef *d = &PALETTES[i % COUNT(PALETTES)];
    Palette p;
    V3 *c = &p.top;
    for (int k = 0; k < 10; k++) c[k] = hex(d->c[k]);
    memcpy(&p.stars, d->f, sizeof d->f);
    return p;
}

static void updatePalette(float dt)
{
    palT = fminf(1, palT + dt / 5);
    float t = smooth(0, 1, palT);
    const float *a = (float *)&palFrom, *b = (float *)&palTo;
    float *o = (float *)&pal;
    for (size_t i = 0; i < sizeof(Palette) / sizeof(float); i++) o[i] = mixf(a[i], b[i], t);
}

/* ------------------------------------------------------------------ */
/* Ses: Karplus-Strong koto, pad, çan, rüzgâr ve yankı                */
/* ------------------------------------------------------------------ */

enum { SND_BELL, SND_SWOOP, SND_THUD, SND_GATE, SND_SHADOW, SND_END };
#define RATE 48000
#define KS_MAX 1200

typedef struct { float buf[KS_MAX]; int n, i; float amp, pan, lp; } Pluck;
typedef struct { float ph, freq, env, dec, pan, amp; } Bell;

static struct {
    SDL_AudioStream *stream;
    SDL_AtomicInt head, tail;
    struct { int type; float val; } queue[64];
    volatile float wind, major;
    volatile bool mute;
    /* Buradan sonrası yalnızca ses iş parçacığına ait. */
    Pluck pluck[12];
    Bell bell[16];
    int nextPluck, nextBell, step, degree;
    double untilStep;
    float padPh[6], padF[6], padTo[6], windLp, windLp2, windNow, swoop, swoopLp;
    float thud, thudPh, master;
    float comb[8][2400], combLp[8];
    int combI[8];
    float ap[4][700];
    int apI[4];
    uint32_t rng;
} snd;

static void sound(int type, float val)
{
    int h = SDL_GetAtomicInt(&snd.head);
    if (h - SDL_GetAtomicInt(&snd.tail) >= 64) return;
    snd.queue[h & 63].type = type;
    snd.queue[h & 63].val = val;
    SDL_SetAtomicInt(&snd.head, h + 1);
}

static float srnd(void)
{
    snd.rng = snd.rng * 1664525u + 1013904223u;
    return (snd.rng >> 8) / 8388608.f - 1;
}

static float degreeFreq(int d)
{
    static const int minor[5] = {0, 2, 3, 7, 8}, major[5] = {0, 2, 4, 7, 9};
    int o = d >= 0 ? d / 5 : -((4 - d) / 5);
    int k = d - o * 5;
    return 146.83f * powf(2, o + (snd.major > .5f ? major : minor)[k] / 12.f);
}

static void pluckNote(float f, float amp, float pan)
{
    Pluck *p = &snd.pluck[snd.nextPluck++ % COUNT(snd.pluck)];
    p->n = (int)clampf(RATE / f, 8, KS_MAX - 1);
    p->i = 0;
    p->amp = amp;
    p->pan = pan;
    p->lp = 0;
    float l = 0;
    for (int i = 0; i < p->n; i++) {
        l += (srnd() - l) * .55f;
        p->buf[i] = l;
    }
}

static void bellNote(float f, float amp, float pan, float dec)
{
    Bell *b = &snd.bell[snd.nextBell++ % COUNT(snd.bell)];
    *b = (Bell){0, f, 1, dec, pan, amp};
}

static void audioEvents(void)
{
    int t = SDL_GetAtomicInt(&snd.tail);
    while (t != SDL_GetAtomicInt(&snd.head)) {
        float v = snd.queue[t & 63].val;
        switch (snd.queue[t & 63].type) {
        case SND_BELL: bellNote(degreeFreq(10 + (int)v), .13f, srnd() * .5f, 2.2f); break;
        case SND_SWOOP:
            snd.swoop = 1;
            for (int i = 0; i < 3; i++) pluckNote(degreeFreq(5 + (int)v % 5 + i * 2), .32f, (i - 1) * .5f);
            break;
        case SND_THUD: snd.thud = v; break;
        case SND_GATE:
            for (int i = 0; i < 5; i++) bellNote(degreeFreq(5 + i * 2), .1f, (i - 2) * .35f, .7f);
            snd.swoop = 1;
            break;
        case SND_SHADOW:
            snd.thud = 1;
            bellNote(92, .22f, -.3f, 1.4f);
            bellNote(97.6f, .22f, .3f, 1.4f);
            break;
        case SND_END:
            for (int i = 0; i < 4; i++) pluckNote(degreeFreq(4 - i * 2), .4f, (i - 1.5f) * .4f);
            break;
        }
        SDL_SetAtomicInt(&snd.tail, ++t);
    }
}

static void musicStep(void)
{
    static const int chords[4][3] = {{-5, -2, 0}, {-6, -3, 1}, {-8, -4, -1}, {-7, -5, 2}};
    int s = snd.step++;
    if (s % 16 == 0)
        for (int i = 0; i < 6; i++)
            snd.padTo[i] = degreeFreq(chords[(s / 16) % 4][i % 3]) * (i < 3 ? 1.003f : .997f);
    if (s % 8 == 0) pluckNote(degreeFreq(chords[(s / 16) % 4][0]), .42f, -.15f);
    float play = (s % 4 == 0) ? .8f : (s % 2 == 0) ? .5f : .2f;
    if (srnd() * .5f + .5f < play) {
        snd.degree += (int)lroundf(srnd() * 2.4f);
        snd.degree = snd.degree < 0 ? 1 : snd.degree > 11 ? 9 : snd.degree;
        pluckNote(degreeFreq(snd.degree), .2f + .1f * (s % 4 == 0), srnd() * .6f);
    }
}

static void audioCallback(void *user, SDL_AudioStream *stream, int need, int total)
{
    (void)user;
    (void)total;
    static const int combN[8] = {1687, 1801, 2053, 2251, 1709, 1823, 2081, 2273};
    static const int apN[4] = {347, 613, 359, 631};
    static float out[2048];
    audioEvents();
    for (int frames = need / 8 + 1; frames > 0;) {
        int n = frames > 1024 ? 1024 : frames;
        for (int i = 0; i < n; i++) {
            if (--snd.untilStep <= 0) {
                musicStep();
                snd.untilStep += RATE * 60.0 / 76 / 2;
            }
            float l = 0, r = 0;
            for (int k = 0; k < COUNT(snd.pluck); k++) {
                Pluck *p = &snd.pluck[k];
                if (!p->n) continue;
                float a = p->buf[p->i], b = p->buf[(p->i + 1) % p->n];
                p->buf[p->i] = (a * .52f + b * .48f) * .9972f;
                p->i = (p->i + 1) % p->n;
                l += a * p->amp * (1 - p->pan);
                r += a * p->amp * (1 + p->pan);
            }
            for (int k = 0; k < COUNT(snd.bell); k++) {
                Bell *b = &snd.bell[k];
                if (b->env < .0005f) continue;
                b->ph += b->freq / RATE;
                b->ph -= floorf(b->ph);
                float w = b->ph * 2 * PI;
                float a = sinf(w + 1.4f * b->env * sinf(w * 3)) * b->env * b->amp;
                b->env *= 1 - b->dec / RATE;
                l += a * (1 - b->pan);
                r += a * (1 + b->pan);
            }
            for (int k = 0; k < 6; k++) {
                snd.padF[k] += (snd.padTo[k] - snd.padF[k]) * .00004f;
                snd.padPh[k] += snd.padF[k] / RATE;
                snd.padPh[k] -= floorf(snd.padPh[k]);
                float w = snd.padPh[k] * 2 * PI;
                float a = (sinf(w) + .25f * sinf(2 * w) + .1f * sinf(3 * w)) * .022f;
                if (k < 3) l += a; else r += a;
            }
            snd.windNow += (snd.wind - snd.windNow) * .0001f;
            snd.swoop *= .99993f;
            float nz = srnd();
            snd.windLp += (nz - snd.windLp) * (.008f + .05f * snd.windNow);
            snd.windLp2 += (snd.windLp - snd.windLp2) * .08f;
            snd.swoopLp += (nz - snd.swoopLp) * (.02f + .16f * snd.swoop);
            float air = snd.windLp2 * (.12f + .5f * snd.windNow) + snd.swoopLp * snd.swoop * snd.swoop * .16f;
            snd.thud *= .9998f;
            snd.thudPh += (38 + 50 * snd.thud) / RATE;
            snd.thudPh -= floorf(snd.thudPh);
            air += sinf(snd.thudPh * 2 * PI) * snd.thud * snd.thud * .4f;
            l += air;
            r += air;

            float wet[2] = {0, 0}, in = (l + r) * .22f;
            for (int k = 0; k < 8; k++) {
                float o = snd.comb[k][snd.combI[k]];
                snd.combLp[k] += (o - snd.combLp[k]) * .6f;
                snd.comb[k][snd.combI[k]] = in + snd.combLp[k] * .87f;
                snd.combI[k] = (snd.combI[k] + 1) % combN[k];
                wet[k / 4] += o * .3f;
            }
            for (int k = 0; k < 4; k++) {
                float o = snd.ap[k][snd.apI[k]], x = wet[k / 2];
                float y = x + o * .5f;
                snd.ap[k][snd.apI[k]] = y;
                snd.apI[k] = (snd.apI[k] + 1) % apN[k];
                wet[k / 2] = o - y * .5f;
            }
            snd.master += ((snd.mute ? 0 : 1) - snd.master) * .0003f;
            out[i * 2] = tanhf((l * .7f + wet[0] * .6f) * 1.1f) * snd.master;
            out[i * 2 + 1] = tanhf((r * .7f + wet[1] * .6f) * 1.1f) * snd.master;
        }
        SDL_PutAudioStreamData(stream, out, n * 8);
        frames -= n;
    }
}

static void initAudio(void)
{
    snd.rng = 12345;
    snd.degree = 5;
    for (int i = 0; i < 6; i++) snd.padF[i] = snd.padTo[i] = 110;
    SDL_AudioSpec spec = {SDL_AUDIO_F32, 2, RATE};
    snd.stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, audioCallback, NULL);
    if (snd.stream) SDL_ResumeAudioStreamDevice(snd.stream);
    else SDL_Log("Ses açılamadı, sessiz devam: %s", SDL_GetError());
}

/* ------------------------------------------------------------------ */
/* Gölgelendiriciler                                                  */
/* ------------------------------------------------------------------ */

#define GLSL(...) #__VA_ARGS__

static const char *GL_COMMON = "#version 330 core\n" GLSL(
    float hash(vec2 p) {
        vec3 q = fract(vec3(p.xyx) * .1031);
        q += dot(q, q.yzx + 33.33);
        return fract((q.x + q.y) * q.z);
    }
    float noise(vec2 p) {
        vec2 i = floor(p); vec2 f = fract(p);
        f = f * f * (3. - 2. * f);
        return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x),
                   mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
    }
    float fbm(vec2 p) {
        float s = 0.; float a = .5;
        for (int i = 0; i < 4; i++) {
            s += a * noise(p);
            p = mat2(1.6, 1.2, -1.2, 1.6) * p + 7.3;
            a *= .5;
        }
        return s / .9375;
    }
);

static const char *VS_FULL = GLSL(
    out vec2 uv;
    void main() {
        uv = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
        gl_Position = vec4(uv * 2. - 1., 0, 1);
    }
);

static const char *FS_SKY = GLSL(
    in vec2 uv;
    out vec4 o;
    uniform sampler2D hTex;
    uniform float time; uniform float hor; uniform float aspect; uniform float px; uniform float scroll;
    uniform float stars; uniform float aurora; uniform float moon;
    uniform vec3 sun;
    uniform vec3 cTop; uniform vec3 cMid; uniform vec3 cHor; uniform vec3 cSun;
    uniform vec3 cFar; uniform vec3 cNear; uniform vec3 cFog;

    float ht(float x, int i) { return texture(hTex, vec2(x / aspect * .9 + .05, (float(i) + .5) / 7.)).r; }

    vec3 sky(vec2 p) {
        float y = max(p.y, 0.);
        vec3 c = mix(cHor, cMid, smoothstep(0., .34, y));
        c = mix(c, cTop, smoothstep(.2, .85, y));
        vec2 d = p - sun.xy;
        float r = length(d);
        c += cSun * (.30 * exp(-r * 7.) + .13 * exp(-r * 2.2));

        if (stars > .01) {
            for (int k = 0; k < 2; k++) {
                vec2 g = p * (k == 0 ? 34. : 80.) + float(k) * 19.;
                vec2 id = floor(g);
                float h = hash(id + 3.7);
                vec2 q = fract(g) - .2 - .6 * vec2(hash(id + 1.3), hash(id + 9.1));
                float tw = .65 + .35 * sin(time * (1. + 3. * h) + h * 60.);
                float s = smoothstep(.72, 1., h) * exp(-dot(q, q) * (k == 0 ? 220. : 60.)) * tw;
                c += stars * s * smoothstep(.05, .5, y) * (k == 0 ? 2.2 : .8) * mix(vec3(.7, .85, 1), vec3(1, .85, .7), hash(id));
            }
            float mw = fbm(vec2(p.x * 1.1 + p.y * 1.7, p.y * 2.2 - p.x * 1.4) * 2.);
            float bandD = (p.y - .62) - (p.x - aspect * .4) * .35;
            c += stars * .10 * mw * mw * exp(-bandD * bandD * 22.) * mix(cSun, cFog, .5);
        }
        if (aurora > .01) {
            for (int k = 0; k < 3; k++) {
                float fk = float(k);
                float w = noise(vec2(p.x * 1.7 + time * .05 + fk * 9., time * .04 + fk));
                float yb = .27 + .11 * fk + .20 * (w - .5) + .04 * sin(p.x * 3.1 + fk * 2. + time * .1);
                float dy = p.y - yb;
                float ray = .35 + .65 * noise(vec2(p.x * 26. + w * 30., time * .25 + fk * 5.));
                ray *= .4 + .6 * noise(vec2(p.x * 3. - time * .08, fk * 3.));
                float a = smoothstep(-.015, .03, dy) * exp(-max(dy, 0.) * 6.5) * ray;
                vec3 ac = mix(vec3(.05, .95, .50), vec3(.45, .18, .95), smoothstep(.02, .30, dy));
                c += aurora * a * ac * (.75 - .16 * fk);
            }
        }

        float disc = smoothstep(px, -px, r - sun.z);
        float crater = 1. - moon * .42 * smoothstep(.42, .66, fbm(d / sun.z * 1.7 + 4.));
        vec3 sc = cSun * mix(2.3, .98, moon) * crater;
        sc *= mix(1., .72 + .5 * smoothstep(-1., 1., d.y / sun.z), 1. - moon);
        c = mix(c, sc, disc);

        vec2 q = vec2(p.x * 1.5 + scroll * .0011 + time * .006, y * 7.5);
        float n = fbm(q + .5 * fbm(q * 1.7));
        float n2 = fbm(q + vec2(clamp(-d.x, -.2, .2), clamp(-d.y, -.2, .2) * 2.) + .25);
        float den = smoothstep(.47, .78, n) * smoothstep(.03, .16, y) * smoothstep(.85, .35, y);
        vec3 cc = mix(mix(cMid, cHor, .45), cSun, .75 * exp(-r * 2.6));
        cc += cSun * clamp((n - n2) * 2.2, 0., .6) * exp(-r * 1.8);
        c = mix(c, cc, den * .72 * (1. - .55 * aurora));
        return c;
    }

    vec3 scene(vec2 p) {
        vec3 c = vec3(0);
        float open = 1.;
        for (int i = 5; i >= 0 && open > .004; i--) {
            float t = float(i) / 5.;
            float h = ht(p.x, i);
            float a = smoothstep(-px, px, h - p.y);
            if (a <= 0.) continue;
            float down = h - p.y;
            float xs = p.x + down * .55 * (1. - t);
            float sl = (ht(xs + .012, i) - ht(xs - .012, i)) / .024;
            float side = clamp((sun.x - p.x) * 2.2, -1., 1.);
            float lit = smoothstep(-.5, .7, -sl * side) * (1. - .8 * t);
            vec3 m = mix(cFar, cNear, pow(t, .8));
            m = mix(m * .84, mix(m, cSun, .30), lit);
            if (i < 2) {
                float line = (i == 0 ? .245 : .25) + .05 * (noise(vec2(p.x * 55. + float(i) * 7., 2.)) - .5) + .02 * sin(p.x * 90.);
                float snow = smoothstep(0., .02, p.y - line);
                m = mix(m, mix(mix(cFog, vec3(1), .35) * .72, mix(cSun, vec3(1), .4), lit), snow * .8);
            }
            m += cSun * exp(-down * 90.) * .22 * exp(-abs(p.x - sun.x) * 2.2) * (1. - .5 * t);
            float drift = noise(vec2(p.x * 3. + time * .03 + float(i) * 5., p.y * 9.));
            float mist = exp(-max(p.y, 0.) * mix(8., 26., t)) * (.55 + .5 * drift) * mix(.95, .5, t);
            m = mix(m, cFog, clamp(mist, 0., 1.));
            c += m * a * open;
            open *= 1. - a;
        }
        if (open > .004) c += sky(p) * open;
        return c;
    }

    void main() {
        vec2 p = vec2(uv.x * aspect, uv.y - hor);
        if (uv.y < ht(p.x, 6)) { o = vec4(0, 0, 0, 1); return; }
        vec3 c;
        if (p.y >= 0.) c = scene(p);
        else {
            float d = -p.y;
            vec2 w = vec2((p.x - aspect * .5) / (d + .07) + scroll * .02, 1.1 / (d + .05));
            float rip = noise(vec2(w.x * 1.3, w.y * 3.2 + time * .9)) - .5;
            rip += .5 * (noise(vec2(w.x * 3.1 + 4., w.y * 7. - time * 1.3)) - .5);
            vec2 q = vec2(p.x + rip * .012, d + abs(rip) * (.006 + d * .28));
            c = scene(q) * mix(.88, .55, smoothstep(0., .4, d));
            c = mix(c, cTop, .22 * smoothstep(0., .5, d));
            float gl = smoothstep(.62, .92, noise(vec2(w.x * 5., w.y * 12. + time * 2.)));
            c += cSun * gl * 1.6 * exp(-abs(p.x - sun.x) / (.03 + d * .45)) * (.25 + .75 * smoothstep(.45, .1, sun.y));
        }
        c = mix(c, mix(cFog, cHor, .3), .5 * exp(-abs(p.y) * 55.));
        o = vec4(c, 1);
    }
);

static const char *VS_BATCH = GLSL(
    layout(location = 0) in vec2 pos;
    layout(location = 1) in vec2 tuv;
    layout(location = 2) in vec4 tint;
    layout(location = 3) in vec2 kind;
    uniform float aspect;
    out vec2 uv; out vec4 col; out vec2 k;
    void main() {
        uv = tuv; col = tint; k = kind;
        gl_Position = vec4(pos.x / aspect * 2. - 1., pos.y * 2. - 1., 0, 1);
    }
);

/* Renkler önceden çarpılmış alfa taşır; alfa 0 ise toplamalı ışık olur. */
static const char *FS_BATCH = GLSL(
    in vec2 uv; in vec4 col; in vec2 k;
    out vec4 o;
    uniform sampler2D atlas;
    uniform float time;
    void main() {
        int kind = int(k.x + .5);
        float a = 1.;
        float r = length(uv);
        float fw = fwidth(r) + 1e-5;
        if (kind == 1) { a = max(0., 1. - r); a = a * a * (.35 + .65 * a * a); }
        else if (kind == 2) a = smoothstep(1., 1. - fw * 1.6, r);
        else if (kind == 3) {
            float d = texture(atlas, uv).r;
            float w = fwidth(uv.y) * 63. + 1e-4;
            a = k.y < 0. ? smoothstep(-k.y, 0., d) : smoothstep(k.y + w, k.y - w, d);
        }
        else if (kind == 4) a = smoothstep(fw * 1.5, 0., abs(r - 1. + k.y) - k.y + fw * 1.5);
        else if (kind == 5) { a = smoothstep(1., k.y, abs(uv.x)); }
        else if (kind == 6) {
            vec2 q = uv * 2.2;
            float n = fbm(q + vec2(time * .7, -time * .5) + k.y);
            float m = fbm(q * 1.8 - vec2(time * .4, time * .9) + n * 2. + k.y);
            float e = r + (m - .5) * .75;
            float body = smoothstep(.72, .50, e);
            float rim = smoothstep(.92, .62, e) - body;
            o = vec4(vec3(.012, .004, .022) * body + col.rgb * rim * 1.2, body * .96 + rim * .25) * col.a;
            return;
        }
        o = col * a;
    }
);

static const char *VS_LAND = GLSL(
    layout(location = 0) in vec2 pos;
    layout(location = 1) in vec2 tuv;
    layout(location = 2) in vec4 tint;
    uniform float aspect;
    out vec2 w; out float depth; out float slope;
    void main() {
        w = tuv; depth = tint.x; slope = tint.y;
        gl_Position = vec4(pos.x / aspect * 2. - 1., pos.y * 2. - 1., 0, 1);
    }
);

/* Üst üste serilmiş kağıt katmanları gibi görünen toprak. */
static const char *FS_LAND = GLSL(
    in vec2 w; in float depth; in float slope;
    out vec4 o;
    uniform vec3 ground; uniform vec3 hi; uniform vec3 cSun; uniform vec3 cFog;
    uniform vec2 glowPos; uniform vec3 glow;
    void main() {
        float n = fbm(vec2(w.x * .33, w.y * .42));
        float dd = depth + (n - .5) * 2.4 * smoothstep(0., 1.4, depth);
        float b = max(dd, 0.) / .92;
        float id = floor(b);
        float f = b - id;
        float aa = fwidth(b);
        float lit = clamp(.5 - slope * .62, 0., 1.);
        vec3 top = mix(ground, hi, .20 + .42 * lit);
        vec3 c = mix(top, ground * .62, clamp(pow(id / 4.5, .7), 0., 1.));
        float edge = smoothstep(0., aa * 1.5, f);
        if (id > .5) c *= mix(1., mix(.50, 1., 1. - exp(-f * 4.2)), edge);
        c += hi * .10 * smoothstep(1. - .06 - aa, 1. - .02, f) * exp(-id * .55);
        float rim = exp(-depth * 11.);
        c += mix(hi, cSun, .55) * rim * (.12 + .75 * lit);
        c *= .94 + .12 * noise(w * vec2(38., 30.));
        c += cFog * .05 * exp(-depth * .8);
        float gd = length(w - glowPos);
        c += glow * exp(-gd * 1.25) * (.25 + .75 * exp(-depth * 1.6));
        o = vec4(c, 1);
    }
);

static const char *FS_DOWN = GLSL(
    in vec2 uv; out vec4 o;
    uniform sampler2D src; uniform vec2 texel; uniform float first;
    vec3 tap(vec2 d) {
        vec3 c = min(texture(src, uv + d * texel).rgb, vec3(12.));
        if (first > .5) {
            float l = max(c.r, max(c.g, c.b));
            c *= smoothstep(.75, 1.5, l) / (1. + .12 * l);
        }
        return c;
    }
    void main() {
        vec3 c = tap(vec2(0)) * .25;
        c += (tap(vec2(1, 1)) + tap(vec2(-1, 1)) + tap(vec2(1, -1)) + tap(vec2(-1, -1))) * .125;
        c += (tap(vec2(2, 0)) + tap(vec2(-2, 0)) + tap(vec2(0, 2)) + tap(vec2(0, -2))) * .0625;
        o = vec4(c, 1);
    }
);

static const char *FS_UP = GLSL(
    in vec2 uv; out vec4 o;
    uniform sampler2D src; uniform vec2 texel;
    void main() {
        vec3 c = texture(src, uv).rgb * 4.;
        c += (texture(src, uv + texel * vec2(1, 0)).rgb + texture(src, uv - texel * vec2(1, 0)).rgb
            + texture(src, uv + texel * vec2(0, 1)).rgb + texture(src, uv - texel * vec2(0, 1)).rgb) * 2.;
        c += texture(src, uv + texel).rgb + texture(src, uv - texel).rgb
           + texture(src, uv + texel * vec2(1, -1)).rgb + texture(src, uv + texel * vec2(-1, 1)).rgb;
        o = vec4(c / 16., 1);
    }
);

static const char *FS_RAYS = GLSL(
    in vec2 uv; out vec4 o;
    uniform sampler2D src; uniform vec2 sunUv; uniform float aspect;
    void main() {
        vec2 st = (sunUv - uv) / 44.;
        vec2 p = uv + st * hash(gl_FragCoord.xy);
        vec3 s = vec3(0); float w = 1.;
        for (int i = 0; i < 44; i++) {
            vec2 d = (p - sunUv) * vec2(aspect, 1);
            s += min(texture(src, p).rgb, vec3(2.)) * w * exp(-dot(d, d) * 14.);
            w *= .968;
            p += st;
        }
        o = vec4(s / 24., 1);
    }
);

static const char *FS_POST = GLSL(
    in vec2 uv; out vec4 o;
    uniform sampler2D src; uniform sampler2D bloom; uniform sampler2D rays;
    uniform float time; uniform float aspect; uniform float gray; uniform float dark; uniform float rush;
    void main() {
        vec2 d = uv - .5;
        float r2 = dot(d, d);
        vec2 ca = d * r2 * (.006 + .016 * rush);
        vec3 c = vec3(texture(src, uv + ca).r, texture(src, uv).g, texture(src, uv - ca).b);
        c += texture(bloom, uv).rgb * .26 + texture(rays, uv).rgb * .42;
        float l = dot(c, vec3(.25, .6, .15));
        c = mix(vec3(l), c, 1.10 - gray * .85);
        d.x *= mix(1., aspect, .35);
        c *= 1. - smoothstep(.18, 1.05 - .45 * dark, length(d)) * (.55 + .4 * dark);
        vec3 hiC = .62 + .38 * tanh((c - .62) / .38);
        c = mix(c, hiC, step(.62, c));
        c = pow(max(c, 0.), vec3(1. / 2.2));
        c += (hash(gl_FragCoord.xy + fract(time) * 61.) - .5) * .022;
        o = vec4(c, 1);
    }
);

static GLuint compileShader(GLenum type, const char *body)
{
    const char *src[2] = {GL_COMMON, body};
    GLuint s = glCreateShader(type);
    glShaderSource(s, 2, src, NULL);
    glCompileShader(s);
    GLint ok;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        SDL_Log("Gölgelendirici hatası:\n%s\n%.200s", log, body);
        exit(1);
    }
    return s;
}

static GLuint makeProgram(const char *vs, const char *fs)
{
    GLuint p = glCreateProgram(), v = compileShader(GL_VERTEX_SHADER, vs), f = compileShader(GL_FRAGMENT_SHADER, fs);
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(p, sizeof log, NULL, log);
        SDL_Log("Bağlama hatası: %s", log);
        exit(1);
    }
    return p;
}

static GLuint curProg;
static void use(GLuint p) { glUseProgram(curProg = p); }
static GLint loc(const char *n) { return glGetUniformLocation(curProg, n); }
static void u1(const char *n, float v) { glUniform1f(loc(n), v); }
static void u2(const char *n, float a, float b) { glUniform2f(loc(n), a, b); }
static void u3(const char *n, V3 c) { glUniform3f(loc(n), c.r, c.g, c.b); }
static void uTex(const char *n, int unit, GLuint tex)
{
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, tex);
    glUniform1i(loc(n), unit);
}

/* ------------------------------------------------------------------ */
/* Çizim hedefleri                                                    */
/* ------------------------------------------------------------------ */

#define BLOOM 6
typedef struct { GLuint fbo, tex; int w, h; } Target;

static struct {
    int w, h;
    float aspect;
    GLuint msFbo, msRb, vao, vbo, emptyVao;
    GLuint pSky, pBatch, pLand, pDown, pUp, pRays, pPost;
    GLuint heights, atlas;
    Target scene, bloom[BLOOM], rays;
} gfx;

static Target makeTarget(int w, int h)
{
    Target t = {.w = w < 1 ? 1 : w, .h = h < 1 ? 1 : h};
    glGenTextures(1, &t.tex);
    glBindTexture(GL_TEXTURE_2D, t.tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, t.w, t.h, 0, GL_RGBA, GL_FLOAT, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &t.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.tex, 0);
    return t;
}
static void freeTarget(Target *t)
{
    glDeleteFramebuffers(1, &t->fbo);
    glDeleteTextures(1, &t->tex);
}

static void resizeTargets(int w, int h)
{
    if (w < 1 || h < 1 || (w == gfx.w && h == gfx.h)) return;
    if (gfx.w) {
        freeTarget(&gfx.scene);
        freeTarget(&gfx.rays);
        for (int i = 0; i < BLOOM; i++) freeTarget(&gfx.bloom[i]);
        glDeleteFramebuffers(1, &gfx.msFbo);
        glDeleteRenderbuffers(1, &gfx.msRb);
    }
    gfx.w = w;
    gfx.h = h;
    gfx.aspect = (float)w / h;
    gfx.scene = makeTarget(w, h);
    gfx.rays = makeTarget(w / 3, h / 3);
    for (int i = 0; i < BLOOM; i++) gfx.bloom[i] = makeTarget(w >> (i + 1), h >> (i + 1));
    GLint maxS = 0;
    glGetIntegerv(GL_MAX_SAMPLES, &maxS);
    glGenRenderbuffers(1, &gfx.msRb);
    glBindRenderbuffer(GL_RENDERBUFFER, gfx.msRb);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, maxS < 4 ? maxS : 4, GL_RGBA16F, w, h);
    glGenFramebuffers(1, &gfx.msFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, gfx.msFbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, gfx.msRb);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        SDL_Log("Çizim hedefi kurulamadı");
        exit(1);
    }
}

/* ------------------------------------------------------------------ */
/* Üçgen yığını. Konumlar ekran birimi: x 0..aspect, y 0..1           */
/* ------------------------------------------------------------------ */

typedef struct { float x, y, u, v, r, g, b, a, k, p; } Vert;
#define MAX_VERTS 150000
static Vert verts[MAX_VERTS];
static int nVerts;

typedef struct { float r, g, b, a; } Ink; /* önceden çarpılmış */
static Ink ink(V3 c, float a) { return (Ink){c.r * a, c.g * a, c.b * a, a}; }
static Ink light(V3 c, float k) { return (Ink){c.r * k, c.g * k, c.b * k, 0}; }

static void vert(V2 p, float u, float v, Ink c, float kind, float param)
{
    if (nVerts < MAX_VERTS) verts[nVerts++] = (Vert){p.x, p.y, u, v, c.r, c.g, c.b, c.a, kind, param};
}

static void uploadVerts(void)
{
    glBindVertexArray(gfx.vao);
    glBindBuffer(GL_ARRAY_BUFFER, gfx.vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof verts, NULL, GL_STREAM_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, nVerts * sizeof(Vert), verts);
}

static void flush(float time)
{
    if (!nVerts) return;
    uploadVerts();
    use(gfx.pBatch);
    u1("aspect", gfx.aspect);
    u1("time", fmodf(time, 1000));
    uTex("atlas", 0, gfx.atlas);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLES, 0, nVerts);
    glDisable(GL_BLEND);
    nVerts = 0;
}

static void tri(V2 a, V2 b, V2 c, Ink ca, Ink cb, Ink cc)
{
    vert(a, 0, 0, ca, 0, 0);
    vert(b, 0, 0, cb, 0, 0);
    vert(c, 0, 0, cc, 0, 0);
}
static void quad(V2 a, V2 b, V2 c, V2 d, Ink k)
{
    tri(a, b, c, k, k, k);
    tri(a, c, d, k, k, k);
}
static void sprite(V2 p, float rx, float ry, Ink c, float kind, float param)
{
    V2 q[4] = {{p.x - rx, p.y - ry}, {p.x + rx, p.y - ry}, {p.x + rx, p.y + ry}, {p.x - rx, p.y + ry}};
    static const float s[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    static const int ix[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; i++) vert(q[ix[i]], s[ix[i]][0], s[ix[i]][1], c, kind, param);
}
static void glow(V2 p, float r, Ink c) { sprite(p, r, r, c, 1, 0); }
static void disc(V2 p, float r, Ink c) { sprite(p, r, r, c, 2, 0); }

/* Kenarları yumuşak şerit; a ve b uçlarında ayrı genişlik ve renk. */
static void ribbon(V2 a0, V2 a1, V2 b0, V2 b1, Ink ca, Ink cb, float core)
{
    vert(a0, -1, 0, ca, 5, core);
    vert(a1, 1, 0, ca, 5, core);
    vert(b1, 1, 0, cb, 5, core);
    vert(a0, -1, 0, ca, 5, core);
    vert(b1, 1, 0, cb, 5, core);
    vert(b0, -1, 0, cb, 5, core);
}

/* ------------------------------------------------------------------ */
/* Yazı: çizgi ve yaylardan tanımlı harfler, SDF atlasına işlenir     */
/* ------------------------------------------------------------------ */

/* "xy xy.." kırık çizgi; "a" + merkez xy, yarıçap xy, başlangıç, bitiş (45 derece adım). */
static const struct { char c; const char *s; } GLYPHS[] = {
    {'A', "003860 1353"}, {'B', "38080030 0434 a36226: a32226:"}, {'C', "a343417"},
    {'D', "28080020 a24446:"}, {'E', "58080050 0444"}, {'F', "580800 0444"},
    {'G', "a343418 6434"}, {'H', "0008 6068 0464"}, {'I', "0008"}, {'J', "a222248 4842"},
    {'K', "0008 5803 2550"}, {'L', "080050"}, {'M', "0008326860"}, {'N', "00086068"},
    {'O', "a343408"}, {'P', "0008 0838 0434 a36226:"}, {'Q', "a343408 4260"},
    {'R', "0008 0838 0434 a36226: 2450"}, {'S', "a262216 a22225:"}, {'T', "0868 3830"},
    {'U', "0803 a333348 6368"}, {'V', "083068"}, {'W', "0820486088"}, {'X', "0068 0860"},
    {'Y', "083468 3430"}, {'Z', "08680060"}, {'0', "a242408"}, {'1', "062820"},
    {'2', "a26228< 460040"}, {'3', "a26226; a22225:"}, {'4', "30380242"},
    {'5', "48080424 a22226: 2000"}, {'6', "a222208 a424624"}, {'7', "084810"},
    {'8', "a262208 a222208"}, {'9', "a262208 a064668"}, {'.', "0000"}, {':', "0202 0606"},
    {'-', "0434"}, {'+', "0444 2226"}, {'/', "0048"}, {'!', "0000 0308"}, {'x', "0145 0541"},
};
#define ATLAS_W 1024
#define ATLAS_H 576
#define CELL_W 64
#define CELL_H 96
/* Hücre: x -1.5..9.5, y -3..11 (büyük harf yüksekliği 8). */
#define GX0 (-1.5f)
#define GX1 9.5f
#define GY0 (-3.f)
#define GY1 11.f

static float glyphW[128];
static int glyphCell[128];
enum { MARK_CEDILLA = 1, MARK_BREVE, MARK_DOT, MARK_DOTS };

static float segDist(float x, float y, const float *s)
{
    float dx = s[2] - s[0], dy = s[3] - s[1], l = dx * dx + dy * dy;
    float t = l > 0 ? clampf(((x - s[0]) * dx + (y - s[1]) * dy) / l, 0, 1) : 0;
    return hypotf(x - s[0] - dx * t, y - s[1] - dy * t);
}

static int addArc(float (*seg)[4], int n, float cx, float cy, float rx, float ry, float a0, float a1)
{
    int steps = 6 + (int)((a1 - a0) * 4);
    for (int i = 0; i < steps; i++) {
        float p = (a0 + (a1 - a0) * i / steps) * PI / 4, q = (a0 + (a1 - a0) * (i + 1) / steps) * PI / 4;
        seg[n][0] = cx + rx * cosf(p);
        seg[n][1] = cy + ry * sinf(p);
        seg[n][2] = cx + rx * cosf(q);
        seg[n][3] = cy + ry * sinf(q);
        n++;
    }
    return n;
}

static void bakeCell(float *atlas, int cell, float (*seg)[4], int n)
{
    int ox = cell % (ATLAS_W / CELL_W) * CELL_W, oy = cell / (ATLAS_W / CELL_W) * CELL_H;
    for (int y = 0; y < CELL_H; y++)
        for (int x = 0; x < CELL_W; x++) {
            float gx = mixf(GX0, GX1, (x + .5f) / CELL_W), gy = mixf(GY0, GY1, (y + .5f) / CELL_H), d = 9;
            for (int i = 0; i < n; i++) d = fminf(d, segDist(gx, gy, seg[i]));
            atlas[(oy + y) * ATLAS_W + ox + x] = d;
        }
}

static void bakeFont(void)
{
    float *atlas = malloc(sizeof(float) * ATLAS_W * ATLAS_H);
    if (!atlas) exit(1);
    for (int i = 0; i < ATLAS_W * ATLAS_H; i++) atlas[i] = 9;
    static float seg[256][4];
    for (int g = 0; g < COUNT(GLYPHS); g++) {
        int n = 0;
        for (const char *s = GLYPHS[g].s; *s;) {
            if (*s == 'a') {
                float v[6];
                for (int i = 0; i < 6; i++) v[i] = s[1 + i] - '0';
                n = addArc(seg, n, v[0], v[1], v[2], v[3], v[4], v[5]);
                s += 7;
            } else {
                float px = s[0] - '0', py = s[1] - '0';
                for (s += 2; *s && *s != ' '; s += 2) {
                    float x = s[0] - '0', y = s[1] - '0';
                    seg[n][0] = px;
                    seg[n][1] = py;
                    seg[n][2] = px = x;
                    seg[n][3] = py = y;
                    n++;
                }
            }
            while (*s == ' ') s++;
        }
        float w = 0;
        for (int i = 0; i < n; i++) w = fmaxf(w, fmaxf(seg[i][0], seg[i][2]));
        glyphW[(int)GLYPHS[g].c] = w;
        glyphCell[(int)GLYPHS[g].c] = g;
        bakeCell(atlas, g, seg, n);
    }
    /* Türkçe işaretler, x = 3 merkezli. */
    static const float ced[3][4] = {{3, 0, 3, -.7f}, {3, -.7f, 3.7f, -1.3f}, {3.7f, -1.3f, 2.6f, -2}};
    memcpy(seg, ced, sizeof ced);
    bakeCell(atlas, COUNT(GLYPHS) + MARK_CEDILLA, seg, 3);
    bakeCell(atlas, COUNT(GLYPHS) + MARK_BREVE, seg, addArc(seg, 0, 3, 10.4f, 1.3f, 1, 4, 8));
    float dot[2][4] = {{3, 9.8f, 3, 9.8f}, {0}};
    bakeCell(atlas, COUNT(GLYPHS) + MARK_DOT, dot, 1);
    float dots[2][4] = {{2, 9.8f, 2, 9.8f}, {4, 9.8f, 4, 9.8f}};
    bakeCell(atlas, COUNT(GLYPHS) + MARK_DOTS, dots, 2);

    glGenTextures(1, &gfx.atlas);
    glBindTexture(GL_TEXTURE_2D, gfx.atlas);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R16F, ATLAS_W, ATLAS_H, 0, GL_RED, GL_FLOAT, atlas);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    free(atlas);
}

static int nextGlyph(const char **s, int *mark)
{
    unsigned char c = (unsigned char)*(*s)++;
    *mark = 0;
    if (c < 128) return c;
    if (!**s) return ' ';
    int cp = (c & 31) << 6 | ((unsigned char)*(*s)++ & 63);
    switch (cp) {
    case 0xC7: *mark = MARK_CEDILLA; return 'C';
    case 0x15E: *mark = MARK_CEDILLA; return 'S';
    case 0x11E: *mark = MARK_BREVE; return 'G';
    case 0x130: *mark = MARK_DOT; return 'I';
    case 0xD6: *mark = MARK_DOTS; return 'O';
    case 0xDC: *mark = MARK_DOTS; return 'U';
    }
    return ' ';
}

static void glyphQuad(int cell, float x, float y, float s, Ink c, float weight)
{
    float cu = CELL_W / (float)ATLAS_W, cv = CELL_H / (float)ATLAS_H;
    float u0 = cell % (ATLAS_W / CELL_W) * cu, v0 = cell / (ATLAS_W / CELL_W) * cv;
    float eu = .5f / ATLAS_W, ev = .5f / ATLAS_H;
    float X[2] = {x + GX0 * s, x + GX1 * s}, Y[2] = {y + GY0 * s, y + GY1 * s};
    float U[2] = {u0 + eu, u0 + cu - eu}, V[2] = {v0 + ev, v0 + cv - ev};
    static const int ix[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
    for (int i = 0; i < 6; i++) vert(v2(X[ix[i][0]], Y[ix[i][1]]), U[ix[i][0]], V[ix[i][1]], c, 3, weight);
}

static float textWidth(const char *s, float size, float track)
{
    float w = 0;
    int mark;
    while (*s) {
        int c = nextGlyph(&s, &mark);
        w += c == ' ' ? 4 + track : glyphW[c] + track;
    }
    return (w - track) * size / 8;
}

static void textRun(float x, float y, float k, const char *s, Ink c, float weight, float track)
{
    int mark;
    while (*s) {
        int g = nextGlyph(&s, &mark);
        if (g != ' ') {
            glyphQuad(glyphCell[g], x, y, k, c, weight);
            if (mark) glyphQuad(COUNT(GLYPHS) + mark, x + (glyphW[g] / 2 - 3) * k, y, k, c, weight);
        }
        x += (g == ' ' ? 4 + track : glyphW[g] + track) * k;
    }
}

/* align: 0 sol, .5 orta, 1 sağ. size: büyük harf yüksekliği. Altına yumuşak gölge düşer. */
static void text(float x, float y, float size, const char *s, V3 col, float a, float align, float weight, float track)
{
    if (a <= .003f) return;
    x -= textWidth(s, size, track) * align;
    textRun(x, y - size * .04f, size / 8, s, (Ink){0, 0, 0, a * .42f}, -1.45f, track);
    textRun(x, y, size / 8, s, ink(col, a), weight, track);
}

/* ------------------------------------------------------------------ */
/* Oyun durumu                                                        */
/* ------------------------------------------------------------------ */

enum { ST_TITLE, ST_PLAY, ST_OVER };
enum { IT_NONE, IT_LANTERN, IT_SHADOW };
enum { PT_SPARK, PT_PETAL, PT_FLY, PT_DUST };

#define GATE_GAP 420.f
#define RADIUS .42f
#define TRAIL 72

typedef struct { int type; float x, y, seed, taken; } Item;
typedef struct { int type; float x, y, vx, vy, life, max, size, seed; V3 col; } Particle;
typedef struct { char s[48]; float t; V3 col; } Popup;

static struct {
    int state;
    bool paused, hold;
    float time, stateT, seed;
    float x, y, vx, vy, ang, wing, dive, air, flap;
    float lightLv, score, startX;
    int combo, lanterns, gate, best, bellRun;
    float comboT, bellT, bannerT, shake, flash, gray;
    bool newBest;
    float camX, camY, viewH, ground;
    float nextItem;
    Item items[160];
    Particle parts[900];
    int nPart;
    V2 trail[TRAIL];
    Popup popup;
    char prefs[1024];
} G;

static float landH(float x)
{
    float s = G.seed;
    float p = x * .42f + 1.3f * sinf(x * .061f + s) + .7f * sinf(x * .023f + s * 2);
    float amp = 1.3f + .45f * sinf(x * .047f + 1 + s) + .2f * sinf(x * .0131f);
    return amp * sinf(p) + .5f * sinf(x * .031f + s);
}
static float slopeAt(float x) { return (landH(x + .05f) - landH(x - .05f)) / .1f; }

static V2 view(float x, float y) { return v2((x - G.camX) / G.viewH, (y - G.camY) / G.viewH); }
static float gateX(int i) { return (i + 1) * GATE_GAP; }
static int multiplier(void) { return 1 + (G.combo > 7 ? 7 : G.combo); }

static Particle *spawn(int type, float x, float y, float vx, float vy, float life, float size, V3 col)
{
    Particle *p = &G.parts[G.nPart++ % COUNT(G.parts)];
    *p = (Particle){type, x, y, vx, vy, life, life, size, rnd() * 100, col};
    return p;
}

static void popup(const char *s, V3 col)
{
    snprintf(G.popup.s, sizeof G.popup.s, "%s", s);
    G.popup.t = 1.6f;
    G.popup.col = col;
}

static void addItem(int type, float x, float y)
{
    int slot = 0;
    float oldest = 1e30f;
    for (int i = 0; i < COUNT(G.items); i++) {
        float age = G.items[i].type ? G.items[i].x : -1e30f;
        if (age < oldest) oldest = age, slot = i;
    }
    G.items[slot] = (Item){type, x, y, rnd() * 10, 0};
}

static void spawnItems(void)
{
    while (G.nextItem < G.x + 70) {
        float x = G.nextItem;
        float r = rnd();
        bool nearGate = fabsf(fmodf(x + 12, GATE_GAP) - 12) < 16;
        if (r < .5f) { /* tepeyi izleyen dizi */
            int n = 5 + (int)(rnd() * 3);
            for (int i = 0; i < n; i++) addItem(IT_LANTERN, x + i * 1.5f, landH(x + i * 1.5f) + 1.0f);
        } else { /* havada kavis */
            int n = 6 + (int)(rnd() * 3);
            float h = rndr(2.4f, 4.6f), base = landH(x);
            for (int i = 0; i < n; i++) {
                float t = i / (n - 1.f) * 2 - 1;
                float lx = x + i * 1.6f;
                addItem(IT_LANTERN, lx, fmaxf(base + h + 1.6f * (1 - t * t), landH(lx) + 1));
            }
        }
        float hard = smooth(150, 2200, x - G.startX);
        if (x - G.startX > 160 && !nearGate && rnd() < .28f + .5f * hard) {
            float sx = x + rndr(14, 18);
            addItem(IT_SHADOW, sx, landH(sx) + rndr(1.6f, 5));
        }
        G.nextItem += rndr(20, 27);
    }
}

static void setPhase(int i, bool instant)
{
    palFrom = instant ? loadPalette(i) : pal;
    palTo = loadPalette(i);
    palT = instant ? 1 : 0;
    G.bannerT = instant ? 0 : 5;
    int k = i % COUNT(PALETTES);
    snd.major = k == 2 || k == 3;
}

static void resetRun(int state)
{
    G.state = state;
    G.stateT = 0;
    G.paused = false;
    G.seed = rndr(0, 6);
    G.x = G.startX = 0;
    G.y = landH(0) + 4;
    G.vx = 11;
    G.vy = 1;
    G.lightLv = 1;
    G.score = 0;
    G.combo = G.lanterns = G.gate = G.bellRun = 0;
    G.comboT = G.bellT = G.shake = G.gray = G.air = 0;
    G.popup.t = 0;
    G.newBest = false;
    G.nextItem = 26;
    memset(G.items, 0, sizeof G.items);
    memset(G.parts, 0, sizeof G.parts);
    for (int i = 0; i < TRAIL; i++) G.trail[i] = v2(G.x, G.y);
    G.ground = landH(4);
    G.viewH = 11;
    setPhase(0, true);
    spawnItems();
}

static void saveBest(void)
{
    FILE *f = G.prefs[0] ? fopen(G.prefs, "w") : NULL;
    if (!f) return;
    fprintf(f, "%d\n", G.best);
    fclose(f);
}

static void endRun(void)
{
    if (G.state == ST_TITLE) {
        G.lightLv = 1;
        return;
    }
    G.state = ST_OVER;
    G.stateT = 0;
    G.hold = false;
    sound(SND_END, 0);
    if ((int)G.score > G.best) {
        G.best = (int)G.score;
        G.newBest = true;
        saveBest();
    }
}

/* Basılı tutulursa nereye konulacağını hesaplayıp yokuş aşağıya nişan alır. */
static bool autopilot(void)
{
    if (G.air < .05f) return slopeAt(G.x + G.vx * .06f) < -.05f;
    float x = G.x, y = G.y, vy = G.vy, dt = .02f;
    for (int i = 0; i < 150; i++) {
        vy -= 34 * dt;
        x += G.vx * dt;
        y += vy * dt;
        if (y < landH(x) + RADIUS) return slopeAt(x) < -.25f;
    }
    return false;
}

static void landing(float slope, float align, float speed)
{
    if (slope < -.12f && align > .925f && speed > 9) {
        G.combo++;
        G.comboT = 7;
        G.vx *= 1.07f;
        G.vy *= 1.07f;
        G.lightLv = fminf(1, G.lightLv + .035f);
        G.score += 15 * multiplier();
        sound(SND_SWOOP, G.combo);
        if (G.state == ST_PLAY) {
            char s[48];
            snprintf(s, sizeof s, "%s x%d", G.combo >= 6 ? "EFSANEVİ" : G.combo >= 3 ? "KUSURSUZ" : "SÜZÜLÜŞ", multiplier());
            popup(s, mix3(pal.sun, pal.accent, .3f));
        }
        for (int i = 0; i < 22; i++)
            spawn(PT_SPARK, G.x + rndr(-.4f, .4f), landH(G.x) + .1f, G.vx * rndr(.1f, .8f), rndr(1, 6), rndr(.4f, 1), rndr(.03f, .08f), pal.sun);
    } else if (align < .74f) {
        if (G.combo && G.state == ST_PLAY) popup("RİTİM KAÇTI", pal.fog);
        G.combo = 0;
        G.shake = fminf(1, G.shake + .5f);
        sound(SND_THUD, .8f);
    }
    for (int i = 0; i < 9; i++)
        spawn(PT_DUST, G.x + rndr(-.3f, .5f), landH(G.x) + .1f, G.vx * rndr(.1f, .5f), rndr(.3f, 2), rndr(.4f, .9f), rndr(.15f, .4f), pal.hi);
}

static void physics(float dt, bool hold)
{
    float g = hold ? 34 : 8.5f;
    G.vy -= g * dt;
    if (!hold && G.vy < -7) G.vy += (-7 - G.vy) * follow(1.6f, dt);
    float sp = hypotf(G.vx, G.vy), drag = 1 - dt * (.010f + .0016f * sp);
    G.vx *= drag;
    G.vy *= drag;
    float over = G.y - landH(G.x) - 13;
    if (over > 0) G.vy -= over * 6 * dt;
    G.x += G.vx * dt;
    G.y += G.vy * dt;
    G.air += dt;

    float h = landH(G.x) + RADIUS;
    if (G.y <= h) {
        float s = slopeAt(G.x), k = 1 / sqrtf(1 + s * s);
        V2 t = {k, s * k};
        float vn = -G.vx * t.y + G.vy * t.x, vt = G.vx * t.x + G.vy * t.y;
        if (vn < 0) {
            float speed = hypotf(G.vx, G.vy), align = vt / fmaxf(speed, .01f);
            float keep = align > .9f ? mixf(vt, speed, .75f) : vt;
            G.vx = t.x * keep;
            G.vy = t.y * keep;
            if (G.air > .3f && G.state != ST_OVER) landing(s, align, speed);
            vt = keep;
        }
        if (vt < 7.5f && G.state != ST_OVER) {
            G.vx += t.x * (7.5f - vt) * follow(4, dt);
            G.vy += t.y * (7.5f - vt) * follow(4, dt);
        }
        if (G.state == ST_OVER) {
            G.vx *= 1 - follow(1.6f, dt);
            G.vy *= 1 - follow(1.6f, dt);
        }
        G.y = h;
        G.air = 0;
    } else if (G.vx < 5 && G.state != ST_OVER) G.vx += (5 - G.vx) * follow(2, dt);
    sp = hypotf(G.vx, G.vy);
    if (sp > 31) G.vx *= 31 / sp, G.vy *= 31 / sp;
}

static void updateItems(float dt)
{
    for (int i = 0; i < COUNT(G.items); i++) {
        Item *it = &G.items[i];
        if (!it->type) continue;
        if (it->x < G.camX - 6) {
            it->type = IT_NONE;
            continue;
        }
        if (it->taken > 0) continue;
        float dx = G.x - it->x, dy = G.y - it->y, d = hypotf(dx, dy);
        if (it->type == IT_LANTERN) {
            if (d < 2.4f) {
                it->x += dx * follow(9, dt);
                it->y += dy * follow(9, dt);
            }
            if (d < 1.0f && G.state != ST_OVER) {
                it->type = IT_NONE;
                G.lanterns++;
                G.lightLv = fminf(1, G.lightLv + .032f);
                G.score += 5 * multiplier();
                G.bellRun = G.bellT > 0 ? G.bellRun + 1 : 0;
                G.bellT = .9f;
                G.flash = fminf(1, G.flash + .35f);
                sound(SND_BELL, G.bellRun > 9 ? 9 : G.bellRun);
                for (int k = 0; k < 9; k++)
                    spawn(PT_SPARK, it->x, it->y, G.vx * .5f + rndr(-3, 3), rndr(-3, 4), rndr(.3f, .8f), rndr(.03f, .07f), hex(0xffb347));
            }
        } else {
            it->y += sinf(G.time * 1.3f + it->seed) * .5f * dt;
            if (d < 1.25f && G.state != ST_OVER) {
                it->taken = 1;
                G.lightLv -= G.state == ST_TITLE ? 0 : .22f;
                G.combo = 0;
                G.shake = 1;
                G.vx *= .72f;
                sound(SND_SHADOW, 0);
                if (G.state == ST_PLAY) popup("GÖLGE IŞIĞINI ÇALDI", hex(0xc58bff));
                for (int k = 0; k < 26; k++)
                    spawn(PT_SPARK, it->x, it->y, rndr(-6, 8), rndr(-5, 6), rndr(.4f, 1.1f), rndr(.04f, .1f), hex(0x9a4dff));
            }
        }
    }
}

static void updateParticles(float dt)
{
    /* Ortam: gece ateş böcekleri, gündüz taç yaprakları. */
    float w = gfx.aspect * G.viewH;
    float night = pal.stars > .5f ? 1 : 0;
    if (rnd() < dt * (night ? 16 : 13)) {
        float x = G.camX + rndr(0, 1.5f) * w;
        if (night) spawn(PT_FLY, x, landH(x) + rndr(.3f, 3), 0, 0, rndr(3, 6), rndr(.035f, .06f), mix3(hex(0xffe08a), pal.hi, .5f));
        else spawn(PT_PETAL, x, G.camY + G.viewH * rndr(.5f, 1.1f), rndr(-2, .5f), rndr(-1.1f, -.4f), 9, rndr(.07f, .14f), pal.accent);
    }
    for (int i = 0; i < COUNT(G.parts); i++) {
        Particle *p = &G.parts[i];
        if (p->life <= 0) continue;
        p->life -= dt;
        if (p->type == PT_SPARK) {
            p->vy -= 7 * dt;
            p->vx *= 1 - 1.4f * dt;
            p->vy *= 1 - 1.4f * dt;
        } else if (p->type == PT_DUST) {
            p->vx *= 1 - 2.5f * dt;
            p->vy *= 1 - 2.5f * dt;
        } else if (p->type == PT_FLY) {
            p->vx = sinf(G.time * 1.1f + p->seed) * .7f;
            p->vy = cosf(G.time * .9f + p->seed * 2) * .5f;
        } else {
            float dx = p->x - G.x, dy = p->y - G.y, d2 = dx * dx + dy * dy;
            if (d2 < 9) { /* turnanın rüzgârı yaprakları savurur */
                p->vx += G.vx * .9f * dt * (3 - sqrtf(d2));
                p->vy += (dy > 0 ? 5 : -2) * dt * (3 - sqrtf(d2));
            }
            p->vx += (-1 + sinf(G.time + p->seed) - p->vx) * follow(1, dt);
            p->vy += (-.8f + .5f * sinf(G.time * 1.7f + p->seed) - p->vy) * follow(1.2f, dt);
        }
        p->x += p->vx * dt;
        p->y += p->vy * dt;
    }
}

static void updateCamera(float dt, bool snap)
{
    float gnd = (landH(G.x) + landH(G.x + 5) + landH(G.x + 10)) / 3;
    G.ground += (gnd - G.ground) * (snap ? 1 : follow(1.5f, dt));
    float want = fmaxf(10.5f + .05f * hypotf(G.vx, G.vy), (G.y + 1.4f - G.ground) / .58f);
    float rate = want > G.viewH ? 4.5f : 1.1f;
    G.viewH += (want - G.viewH) * (snap ? 1 : follow(rate, dt));
    G.camY = G.ground - .31f * G.viewH;
    G.camX = G.x - .30f * gfx.aspect * G.viewH;
}

static void update(float dt)
{
    G.time += dt;
    G.stateT += dt;
    bool hold = G.state == ST_TITLE ? autopilot() : G.state == ST_PLAY && G.hold;
    int n = (int)ceilf(dt * 240);
    if (n < 1) n = 1;
    for (int i = 0; i < n; i++) {
        physics(dt / n, hold);
        /* İz, kare hızından bağımsız olsun diye mesafeye göre örneklenir. */
        if (hypotf(G.x - G.trail[1].x, G.y - G.trail[1].y) > .17f) memmove(G.trail + 1, G.trail, sizeof(V2) * (TRAIL - 1));
        G.trail[0] = v2(G.x, G.y + .06f);
    }

    float dist = G.x - G.startX;
    if (G.state == ST_PLAY) {
        G.score += G.vx * dt * .5f * multiplier();
        /* Yavaşlayan turnanın ışığı daha çabuk söner. */
        float slow = 1 + 1.1f * smooth(14, 7, hypotf(G.vx, G.vy));
        G.lightLv -= dt * slow * mixf(1 / 25.f, 1 / 8.5f, smooth(0, 3200, dist));
        if (G.lightLv <= 0) {
            G.lightLv = 0;
            endRun();
        }
    } else if (G.state == ST_OVER) G.lightLv = 0;
    G.gray += ((G.state == ST_OVER ? .75f : 0) - G.gray) * follow(1.2f, dt);

    if ((G.comboT -= dt) <= 0) G.combo = 0;
    G.bellT -= dt;
    G.bannerT = fmaxf(0, G.bannerT - dt);
    G.popup.t = fmaxf(0, G.popup.t - dt);
    G.shake *= 1 - follow(5, dt);
    G.flash *= 1 - follow(5, dt);

    if (G.x > gateX(G.gate)) {
        bool through = G.y < landH(gateX(G.gate)) + 4.6f;
        G.gate++;
        setPhase(G.gate, false);
        if (G.state != ST_OVER) {
            G.lightLv = fminf(1, G.lightLv + (through ? .4f : .15f));
            G.score += through ? 100 * multiplier() : 25;
            if (through && G.state == ST_PLAY) popup("KAPIDAN GEÇTİN", pal.sun);
            G.flash = 1;
            sound(SND_GATE, 0);
            for (int i = 0; i < 60; i++)
                spawn(PT_SPARK, G.x + rndr(-1.6f, 1.6f), landH(G.x) + rndr(0, 4.6f), G.vx * rndr(0, .8f), rndr(-1, 4), rndr(.6f, 1.6f), rndr(.03f, .09f), i % 2 ? pal.sun : pal.accent);
        }
    }

    float target = atan2f(G.vy, G.vx);
    G.ang += (target - G.ang) * follow(12, dt);
    G.dive += ((hold ? 1 : 0) - G.dive) * follow(11, dt);
    float effort = G.vy > 1 ? 1 : .35f;
    G.flap += dt * mixf(2.4f, 9, effort * (1 - G.dive));
    G.wing = mixf(.30f + .62f * sinf(G.flap), .12f, G.dive);

    if (G.combo >= 3 && rnd() < dt * 60)
        spawn(PT_SPARK, G.x - .5f, G.y + rndr(-.2f, .3f), G.vx * .4f, rndr(-1, 2), rndr(.5f, 1), rndr(.02f, .06f), rnd() < .5f ? pal.accent : pal.sun);

    updateCamera(dt, false);
    spawnItems();
    updateItems(dt);
    updateParticles(dt);
    updatePalette(dt);
    snd.wind = clampf((hypotf(G.vx, G.vy) - 6) / 24, 0, 1);
}

/* ------------------------------------------------------------------ */
/* Dünya çizimi                                                       */
/* ------------------------------------------------------------------ */

#define HT_W 2048
static void uploadMountains(void)
{
    static float h[7][HT_W];
    static const float par[6] = {.0007f, .0018f, .004f, .008f, .016f, .030f};
    static const float freq[6] = {1.5f, 1.9f, 2.3f, 2.8f, 2.2f, 1.6f};
    static const float base[6] = {.05f, .045f, .03f, .015f, .0f, -.022f};
    static const float amp[6] = {.24f, .22f, .15f, .11f, .075f, .055f};
    for (int l = 0; l < 6; l++) {
        double off = (double)G.camX * par[l] + l * 13.7;
        for (int i = 0; i < HT_W; i++) {
            /* Doku, ekranın iki yanından %5 taşar. */
            double x = off + ((i + .5) / HT_W - .05) / .9 * gfx.aspect;
            float v;
            if (l < 4) {
                float r = ridge(x * freq[l], l * 101 + 7, 5 - (l > 2));
                v = base[l] + amp[l] * r * r * 1.25f;
            } else v = base[l] + amp[l] * (.65f * noise1(x * freq[l], l * 91) + .35f * noise1(x * freq[l] * 3.1, l * 37));
            if (l == 0) { /* yalnız, karlı bir yanardağ */
                double c = floor(x / 3.4) * 3.4 + 1.25;
                float d = fabsf((float)(x - c));
                float peak = fminf(.415f + .006f * sinf((float)x * 160), .47f * expf(-d * 2.7f));
                v = fmaxf(v, peak);
            }
            if (l >= 4) { /* çam ormanı silueti */
                float f = l == 4 ? 95 : 52, sz = l == 4 ? .013f : .026f, best = 0;
                double fx = x * f;
                for (int k = -1; k <= 1; k++) {
                    int id = (int)floor(fx) + k;
                    float c = id + .5f + .5f * (hashi(id, 5) - .5f);
                    float t = 1 - fabsf((float)(fx - c)) * 1.25f, s = .35f + .65f * hashi(id, 9);
                    if (t > 0) best = fmaxf(best, s * (t + .10f * sinf(t * 22)));
                }
                v += sz * best * smooth(-.012f, .012f, v);
            }
            h[l][i] = v;
        }
    }
    /* Son satır: toprağın örteceği pikseller, gökyüzü orada hiç hesaplanmaz. */
    for (int i = 0; i < HT_W; i++) {
        float x = ((i + .5f) / HT_W - .05f) / .9f * gfx.aspect;
        h[6][i] = view(0, landH(G.camX + x * G.viewH)).y - .012f;
    }
    glBindTexture(GL_TEXTURE_2D, gfx.heights);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, HT_W, 7, GL_RED, GL_FLOAT, h);
}

static float horizon(void) { return clampf(.46f - G.camY * .008f, .40f, .53f); }

static V2 sunPos(void) { return v2(gfx.aspect * .69f, pal.sunY); }

static void drawSky(void)
{
    uploadMountains();
    use(gfx.pSky);
    uTex("hTex", 0, gfx.heights);
    V2 s = sunPos();
    glUniform3f(loc("sun"), s.x, s.y, pal.sunR);
    u1("time", fmodf(G.time, 2000));
    u1("hor", horizon());
    u1("aspect", gfx.aspect);
    u1("px", .8f / gfx.h);
    u1("scroll", G.camX);
    u1("stars", pal.stars);
    u1("aurora", pal.aurora);
    u1("moon", pal.moon);
    u3("cTop", pal.top);
    u3("cMid", pal.mid);
    u3("cHor", pal.hor);
    u3("cSun", pal.sun);
    u3("cFar", pal.far);
    u3("cNear", pal.near);
    u3("cFog", pal.fog);
    glBindVertexArray(gfx.emptyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

static void drawPine(float x, float base, float h, V3 dark, V3 lit, float sway)
{
    quad(view(x - .06f * h * .3f, base - .5f), view(x + .06f * h * .3f, base - .5f), view(x + .02f * h, base + h * .4f), view(x - .02f * h, base + h * .4f), ink(dark, 1));
    for (int i = 0; i < 5; i++) {
        float t = i / 5.f, y0 = base + h * (.14f + t * .70f), y1 = y0 + h * (.34f - t * .12f);
        float w = h * .25f * (1 - t * .78f), s0 = sway * t * t, s1 = sway * (t + .3f) * (t + .3f);
        V2 top = view(x + s1, y1), mid = view(x + s0, y0 + h * .035f);
        Ink d = ink(dark, 1), l = ink(mix3(dark, lit, .30f + .25f * t), 1), dl = ink(mix3(dark, lit, .08f), 1);
        tri(view(x - w + s0, y0 - h * .02f), mid, top, d, d, d);
        tri(mid, view(x + w + s0, y0 - h * .02f), top, dl, l, l);
    }
}

static void drawBlossom(float x, float base, float h, int id, V3 dark, V3 bloomC, float sway)
{
    float lean = (hashi(id, 31) - .5f) * .5f * h;
    V2 a = view(x - .05f * h, base - .4f), b = view(x + .05f * h, base - .4f);
    V2 c = view(x + lean * .4f + .03f * h, base + h * .45f), d = view(x + lean * .4f - .03f * h, base + h * .45f);
    quad(a, b, c, d, ink(dark, 1));
    for (int i = -1; i <= 1; i++) {
        float ex = x + lean + i * h * .28f + sway * .7f, ey = base + h * (.74f - .08f * abs(i));
        quad(d, c, view(ex + .012f * h, ey), view(ex - .012f * h, ey), ink(dark, 1));
    }
    static const struct { float s, dx, dy, m; } L[3] = {{1, 0, 0, .42f}, {.80f, .05f, .05f, .78f}, {.46f, .10f, .10f, 1.12f}};
    for (int l = 0; l < 3; l++)
        for (int i = 0; i < 9; i++) {
            float an = i * 2.4f + hashi(id, 40) * 6, r = h * .30f * sqrtf((i + .3f) / 9) * 1.15f;
            float px = x + lean + cosf(an) * r * 1.35f + sway + L[l].dx * h, py = base + h * .80f + sinf(an) * r * .72f + L[l].dy * h;
            float sz = h * (.13f + .07f * hashi(id * 9 + i, 41)) * L[l].s;
            disc(view(px, py), sz / G.viewH, ink(mul3(mix3(dark, bloomC, l ? .9f : .55f), L[l].m), 1));
        }
}

static void drawStoneLantern(float x, float base, V3 dark, V3 lit)
{
    Ink d = ink(mix3(dark, lit, .12f), 1);
    float s = 1.0f;
#define BOX(x0, y0, x1, y1) quad(view(x + (x0) * s, base + (y0) * s), view(x + (x1) * s, base + (y0) * s), view(x + (x1) * s, base + (y1) * s), view(x + (x0) * s, base + (y1) * s), d)
    BOX(-.22f, -.4f, .22f, .1f);
    BOX(-.09f, .1f, .09f, .62f);
    BOX(-.24f, .60f, .24f, .70f);
    BOX(-.17f, .70f, .17f, 1.02f);
    quad(view(x - .36f, base + 1.0f), view(x + .36f, base + 1.0f), view(x + .08f, base + 1.24f), view(x - .08f, base + 1.24f), d);
    disc(view(x, base + 1.30f), .07f / G.viewH, d);
#undef BOX
    float fl = 1 + .12f * sinf(G.time * 9 + x) + .08f * sinf(G.time * 23 + x);
    quad(view(x - .10f, base + .76f), view(x + .10f, base + .76f), view(x + .10f, base + .97f), view(x - .10f, base + .97f), ink(mul3(hex(0xffc060), 2.2f * fl), 1));
    glow(view(x, base + .87f), 1.5f / G.viewH, light(hex(0xff9a40), .55f * fl));
}

static void drawLantern(V2 p, float s, float seed)
{
    float fl = 1 + .1f * sinf(G.time * 7 + seed * 3);
    glow(p, .95f * s, light(hex(0xff8a30), .62f * fl));
    sprite(p, .20f * s, .25f * s, ink(mul3(hex(0xf0602a), 1.25f), 1), 2, 0);
    sprite(v2(p.x, p.y - .02f * s), .135f * s, .20f * s, ink(mul3(hex(0xffa040), 1.8f * fl), 1), 2, 0);
    sprite(v2(p.x, p.y - .05f * s), .06f * s, .11f * s, ink(mul3(hex(0xffe6a0), 2.4f * fl), 1), 2, 0);
    Ink cap = ink(hex(0x3a1420), 1);
    for (int k = -1; k <= 1; k += 2)
        quad(v2(p.x - .09f * s, p.y + (k * .23f - .025f) * s), v2(p.x + .09f * s, p.y + (k * .23f - .025f) * s),
             v2(p.x + .09f * s, p.y + (k * .23f + .025f) * s), v2(p.x - .09f * s, p.y + (k * .23f + .025f) * s), cap);
    float tw = .03f * sinf(G.time * 3 + seed) * s;
    tri(v2(p.x - .015f * s, p.y - .25f * s), v2(p.x + .015f * s, p.y - .25f * s), v2(p.x + tw, p.y - .48f * s), ink(hex(0xff5040), 1), ink(hex(0xff5040), 1), ink(hex(0xffa060), 1));
}

static void drawGate(float gx)
{
    float b = landH(gx);
    V3 red = mix3(mul3(hex(0xe8402c), .85f), pal.ground, .18f), shade = mix3(mul3(red, .45f), pal.ground, .3f), cap = mix3(pal.ground, pal.near, .4f);
    for (int s = -1; s <= 1; s += 2) {
        float x = gx + s * 1.75f;
        quad(view(x - .20f + s * .12f, b - 2.5f), view(x + .02f + s * .12f, b - 2.5f), view(x + .02f, b + 4.8f), view(x - .17f, b + 4.8f), ink(shade, 1));
        quad(view(x + .02f + s * .12f, b - 2.5f), view(x + .20f + s * .12f, b - 2.5f), view(x + .17f, b + 4.8f), view(x + .02f, b + 4.8f), ink(red, 1));
    }
    quad(view(gx - 2.2f, b + 3.75f), view(gx + 2.2f, b + 3.75f), view(gx + 2.2f, b + 4.05f), view(gx - 2.2f, b + 4.05f), ink(red, 1));
    quad(view(gx - .18f, b + 4.0f), view(gx + .18f, b + 4.0f), view(gx + .18f, b + 4.8f), view(gx - .18f, b + 4.8f), ink(shade, 1));
    for (int i = 0; i < 16; i++) { /* uçları kalkık üst kirişler */
        float t0 = i / 8.f - 1, t1 = (i + 1) / 8.f - 1;
        float x0 = gx + t0 * 2.9f, x1 = gx + t1 * 2.9f, y0 = b + 4.75f + .38f * t0 * t0, y1 = b + 4.75f + .38f * t1 * t1;
        quad(view(x0, y0), view(x1, y1), view(x1, y1 + .26f), view(x0, y0 + .26f), ink(red, 1));
        quad(view(x0, y0 + .26f), view(x1, y1 + .26f), view(x1, y1 + .46f), view(x0, y0 + .46f), ink(cap, 1));
    }
    for (int s = -1; s <= 1; s += 2) {
        float x = gx + s * 1.0f + .05f * sinf(G.time * 1.4f + s), y = b + 3.3f;
        quad(view(gx + s - .012f, b + 3.75f), view(gx + s + .012f, b + 3.75f), view(x + .012f, y + .2f), view(x - .012f, y + .2f), ink(cap, 1));
        drawLantern(view(x, y), 1.15f / G.viewH, gx + s);
    }
    glow(view(gx, b + 2.1f), 3.4f / G.viewH, light(mix3(pal.sun, pal.accent, .4f), .28f + .06f * sinf(G.time * 2)));
}

static void drawFlora(void)
{
    float right = G.camX + gfx.aspect * G.viewH;
    for (int row = 0; row < 2; row++) {
        float cell = row ? 2.9f : 1.7f;
        V3 dark = mix3(mix3(pal.ground, pal.near, .5f), pal.fog, row ? .05f : .30f);
        V3 lit = mix3(pal.hi, pal.sun, .3f);
        for (int i = (int)floorf((G.camX - 4) / cell); i * cell < right + 4; i++) {
            float r = hashi(i, 3 + row), grove = noise1(i * cell * .06, 77 + row);
            if (r > .30f + .55f * grove) continue;
            float x = (i + hashi(i, 5 + row) * .8f) * cell, gd = fabsf(fmodf(x + 6, GATE_GAP) - 6);
            if (x > 100 && gd < 5) continue;
            float base = landH(x) - (row ? .05f : .1f), s = .7f + .6f * hashi(i, 6 + row);
            float sway = .10f * sinf(G.time * 1.2f + x * .5f) + .05f * sinf(G.time * 2.9f + x);
            float kind = hashi((int)floorf(x / 34), 12) + .25f * (hashi(i, 13) - .5f);
            if (row && hashi(i, 14) < .10f) drawStoneLantern(x, landH(x), dark, lit);
            else if (kind < .55f) drawPine(x, base, (row ? 2.6f : 2.1f) * s, dark, lit, sway);
            else drawBlossom(x, base, (row ? 2.3f : 1.9f) * s, i, dark, mix3(pal.accent, pal.fog, row ? .0f : .35f), sway);
        }
    }
    int g = G.gate > 0 ? G.gate - 1 : 0;
    for (int i = g; i < g + 2; i++)
        if (gateX(i) > G.camX - 5 && gateX(i) < right + 5) drawGate(gateX(i));

    Ink root = ink(mix3(pal.ground, pal.hi, .30f), 1);
    float step = .085f;
    for (int i = (int)floorf(G.camX / step); i * step < right; i++) {
        float x = i * step + .05f * hashi(i, 21), y = landH(x), tuft = noise1(x * .9, 23);
        float h = (.10f + .30f * tuft * tuft) * (.6f + .8f * hashi(i, 22));
        float d = x - G.x, near = expf(-d * d * .5f) * expf(-fmaxf(0, G.y - y) * .6f);
        float bend = h * (.35f * sinf(G.time * 2.1f + x * .8f) + .2f) + near * .5f * h * 2;
        Ink tip = ink(mix3(pal.hi, pal.sun, .35f * hashi(i, 24)), 1);
        tri(view(x - .025f, y - .05f), view(x + .025f, y - .05f), view(x + bend, y + h * (1 - .4f * near)), root, root, tip);
    }
}

static void drawLand(void)
{
    enum { N = 420 };
    float w = gfx.aspect * G.viewH, bottom = G.camY - .2f, wrap = floorf(G.camX / 512) * 512;
    nVerts = 0;
    for (int i = 0; i < N; i++) {
        float x[2] = {G.camX + w * i / N, G.camX + w * (i + 1) / N};
        Vert q[4];
        for (int k = 0; k < 4; k++) {
            float px = x[k == 1 || k == 2], h = landH(px), y = k < 2 ? fminf(bottom, h) : h;
            V2 p = view(px, y);
            q[k] = (Vert){p.x, p.y, px - wrap, y, h - y, slopeAt(px), 0, 0, 0, 0};
        }
        static const int ix[6] = {0, 1, 2, 0, 2, 3};
        for (int k = 0; k < 6; k++) verts[nVerts++] = q[ix[k]];
    }
    uploadVerts();
    use(gfx.pLand);
    u1("aspect", gfx.aspect);
    u3("ground", pal.ground);
    u3("hi", pal.hi);
    u3("cSun", pal.sun);
    u3("cFog", pal.fog);
    u2("glowPos", G.x - wrap, G.y);
    u3("glow", mul3(mix3(hex(0xffc27a), pal.sun, .4f), .40f * G.lightLv + .5f * G.flash));
    glDrawArrays(GL_TRIANGLES, 0, nVerts);
    nVerts = 0;
}

static void drawItems(void)
{
    for (int i = 0; i < COUNT(G.items); i++) {
        Item *it = &G.items[i];
        if (!it->type || it->taken > 0) continue;
        V2 p = view(it->x, it->y + .10f * sinf(G.time * 2 + it->seed));
        if (p.x < -.3f || p.x > gfx.aspect + .3f) continue;
        float s = 1 / G.viewH;
        if (it->type == IT_LANTERN) {
            drawLantern(p, s, it->seed);
        } else {
            glow(p, 2.6f * s, light(hex(0x7a2cff), .28f));
            sprite(p, 1.7f * s, 1.7f * s, ink(mul3(hex(0xa050ff), 1.3f), 1), 6, it->seed);
            float bl = fabsf(sinf(G.time * .9f + it->seed)) < .06f ? .15f : 1;
            for (int k = -1; k <= 1; k += 2)
                sprite(v2(p.x + (k * .17f - .1f) * s, p.y + .06f * s), .075f * s, .05f * s * bl, ink(mul3(hex(0xffd0ff), 2.4f), 1), 2, 0);
        }
    }
}

static void drawTrail(void)
{
    V3 a = mix3(hex(0xffd9a0), pal.sun, .5f), b = pal.accent;
    float power = .15f + .5f * G.lightLv + .06f * (G.combo > 6 ? 6 : G.combo);
    for (int layer = 0; layer < 2; layer++)
        for (int i = 0; i < TRAIL - 2; i++) {
            V2 p = G.trail[i], q = G.trail[i + 1], r = G.trail[i + 2];
            float t0 = i / (TRAIL - 2.f), t1 = (i + 1) / (TRAIL - 2.f);
            V2 o = G.trail[i ? i - 1 : 0], d0 = v2(o.x - q.x, o.y - q.y), d1 = v2(p.x - r.x, p.y - r.y);
            float l0 = hypotf(d0.x, d0.y) + 1e-5f, l1 = hypotf(d1.x, d1.y) + 1e-5f;
            float w0 = (layer ? .07f : .30f) * (1 - t0), w1 = (layer ? .07f : .30f) * (1 - t1);
            float wav0 = .10f * t0 * sinf(t0 * 14 - G.time * 8), wav1 = .10f * t1 * sinf(t1 * 14 - G.time * 8);
            V2 n0 = v2(-d0.y / l0, d0.x / l0), n1 = v2(-d1.y / l1, d1.x / l1);
            float k = layer ? 1.3f : .42f;
            ribbon(view(p.x + n0.x * (wav0 - w0), p.y + n0.y * (wav0 - w0)), view(p.x + n0.x * (wav0 + w0), p.y + n0.y * (wav0 + w0)),
                   view(q.x + n1.x * (wav1 - w1), q.y + n1.y * (wav1 - w1)), view(q.x + n1.x * (wav1 + w1), q.y + n1.y * (wav1 + w1)),
                   light(mix3(a, b, t0), power * k * (1 - t0) * (1 - t0)), light(mix3(a, b, t1), power * k * (1 - t1) * (1 - t1)), .1f);
        }
}

static V2 craneAt(float x, float y)
{
    float c = cosf(G.ang), s = sinf(G.ang), k = 1.22f;
    return view(G.x + (x * c - y * s) * k, G.y + .12f + (x * s + y * c) * k);
}

static void facet(V2 a, V2 b, V2 c, float shade, V3 tint)
{
    float k = shade * shade * (.40f + .48f * G.lightLv + .3f * G.flash);
    V3 paper = mix3(hex(0xfff6ea), pal.sun, .22f);
    V3 col = mul3((V3){paper.r * tint.r, paper.g * tint.g, paper.b * tint.b}, k);
    Ink i = ink(col, 1);
    tri(craneAt(a.x, a.y), craneAt(b.x, b.y), craneAt(c.x, c.y), i, i, i);
}

static void drawWing(float off, float shade)
{
    float w = G.wing, sweep = G.dive;
    V2 tip = v2(-.22f - .78f * sweep + off, mixf(1.18f * w + .1f, .34f, sweep) + off * .3f);
    V2 r0 = v2(-.30f + off, .04f), r1 = v2(.29f + off, .06f), mid = v2(.02f + off, .09f);
    V2 e0 = v2(mixf(r0.x, tip.x, .72f), mixf(r0.y, tip.y, .72f)), e1 = v2(mixf(mid.x, tip.x, .72f), mixf(mid.y, tip.y, .72f));
    V2 e2 = v2(mixf(r1.x, tip.x, .72f), mixf(r1.y, tip.y, .72f));
    V3 white = {1, 1, 1}, black = {.10f, .09f, .15f};
    facet(r0, mid, e1, shade * .70f, white);
    facet(r0, e1, e0, shade * .74f, white);
    facet(mid, r1, e2, shade * 1.0f, white);
    facet(mid, e2, e1, shade * .95f, white);
    facet(e0, e1, tip, shade * .8f, black);
    facet(e1, e2, tip, shade * 1.3f, black);
}

static void drawCrane(void)
{
    V3 white = {1, 1, 1}, red = {.95f, .10f, .10f}, black = {.10f, .09f, .15f};
    glow(view(G.x, G.y + .1f), 2.6f / G.viewH, light(mix3(hex(0xffc890), pal.sun, .4f), (.05f + .17f * G.lightLv + .25f * G.flash)));
    drawWing(.13f, .62f);
    facet(v2(-.30f, .02f), v2(-.14f, .12f), v2(-.98f, .34f), .86f, white);
    facet(v2(-.30f, .02f), v2(-.12f, -.08f), v2(-.98f, .34f), .62f, white);
    facet(v2(.30f, -.02f), v2(.14f, .12f), v2(.76f, .50f), 1.02f, white);
    facet(v2(.30f, -.02f), v2(.42f, .10f), v2(.76f, .50f), .74f, white);
    facet(v2(.69f, .42f), v2(.76f, .53f), v2(.86f, .44f), 1.1f, red);
    facet(v2(.80f, .49f), v2(.80f, .40f), v2(1.08f, .36f), 1.6f, black);
    facet(v2(-.34f, .03f), v2(.0f, .15f), v2(.0f, -.22f), .72f, white);
    facet(v2(.36f, .03f), v2(.0f, .15f), v2(.0f, -.22f), .92f, white);
    drawWing(0, 1);
}

static void drawParticles(void)
{
    for (int i = 0; i < COUNT(G.parts); i++) {
        Particle *p = &G.parts[i];
        if (p->life <= 0) continue;
        V2 c = view(p->x, p->y);
        if (c.x < -.1f || c.x > gfx.aspect + .1f) continue;
        float t = p->life / p->max, s = p->size / G.viewH;
        if (p->type == PT_SPARK) {
            glow(c, s * 5 * (.4f + .6f * t), light(p->col, .8f * t));
            disc(c, s * t, light(mix3(p->col, (V3){1, 1, 1}, .5f), 2.2f * t));
        } else if (p->type == PT_FLY) {
            float k = sinf(t * PI) * (.4f + .6f * sinf(G.time * 3 + p->seed) * sinf(G.time * 3 + p->seed));
            glow(c, s * 8, light(p->col, .5f * k));
            disc(c, s, light(p->col, 2.6f * k));
        } else if (p->type == PT_DUST) {
            glow(c, s * (2.2f - t), ink(mix3(p->col, pal.fog, .4f), .30f * t));
        } else {
            float a = G.time * 2.3f + p->seed, f = .35f + .65f * fabsf(sinf(a * 1.3f)), ca = cosf(a), sa = sinf(a), al = fminf(1, fminf(t * 5, (1 - t) * 6));
            V2 u = v2(ca * s, sa * s), v = v2(-sa * s * .55f * f, ca * s * .55f * f);
            Ink l = ink(mul3(p->col, 1.15f), al), d = ink(mul3(p->col, .75f), al);
            tri(v2(c.x - u.x, c.y - u.y), v2(c.x + v.x, c.y + v.y), v2(c.x + u.x, c.y + u.y), l, l, l);
            tri(v2(c.x - u.x, c.y - u.y), v2(c.x - v.x, c.y - v.y), v2(c.x + u.x, c.y + u.y), d, d, d);
        }
    }
}

/* Kameraya çok yakın, odak dışı sazlar: derinlik hissi. */
static void drawForeground(void)
{
    float sc = 1.55f, cam = G.camX * .1f * sc, cell = .085f;
    V3 c = mul3(pal.ground, .30f);
    for (int i = (int)floorf(cam / cell) - 4; i * cell < cam + gfx.aspect + .4f; i++) {
        float clump = noise1(i * cell * .55, 55);
        if (clump < .56f) continue;
        float x = i * cell + .06f * hashi(i, 56) - cam, h = (.08f + .55f * (clump - .56f)) * (.5f + .8f * hashi(i, 57));
        float w = .011f + .010f * hashi(i, 58), lean = (hashi(i, 59) - .45f) * .12f + .012f * sinf(G.time * 1.4f + i);
        V2 prev = v2(x, -.02f);
        for (int k = 1; k <= 5; k++) {
            float t = k / 5.f, w0 = w * (1.05f - (t - .2f)), w1 = w * (1.05f - t);
            V2 p = v2(x + lean * t * t, -.02f + h * t);
            ribbon(v2(prev.x - w0, prev.y), v2(prev.x + w0, prev.y), v2(p.x - w1, p.y), v2(p.x + w1, p.y), ink(c, .93f), ink(c, .93f), .15f);
            prev = p;
        }
    }
}

/* ------------------------------------------------------------------ */
/* Arayüz                                                             */
/* ------------------------------------------------------------------ */

static void hairline(float cx, float y, float half, V3 c, float a)
{
    float h = .0011f;
    Ink m = ink(c, a), z = {0, 0, 0, 0};
    tri(v2(cx - half, y), v2(cx, y - h), v2(cx, y + h), z, m, m);
    tri(v2(cx + half, y), v2(cx, y - h), v2(cx, y + h), z, m, m);
}

static void bar(float x0, float x1, float y, float r, Ink a, Ink b)
{
    if (x1 <= x0) return;
    V2 p = v2(x0, y - r), q = v2(x1, y - r), s = v2(x1, y + r), t = v2(x0, y + r);
    tri(p, q, s, a, b, b);
    tri(p, s, t, a, b, a);
}

static void drawUi(void)
{
    char s[96];
    float A = gfx.aspect, cx = A / 2;
    float fit = fminf(1, A / 1.25f); /* dar pencerelerde küçült */
    V3 white = {1, .97f, .93f}, soft = mix3(white, pal.fog, .35f), shadow = mul3(pal.top, .25f);

    if (G.state == ST_TITLE) {
        float a = smooth(.2f, 1.6f, G.stateT), y = .66f;
        glow(v2(cx, y + .05f), .75f * fit, ink(shadow, .38f * a));
        text(cx, y, .125f * fit, "TURNA", white, a, .5f, .34f, 5.5f);
        hairline(cx, y - .045f, .30f * fit, white, .7f * a);
        text(cx, y - .092f, .0185f * fit, "KAĞITTAN BİR IŞIK YOLCULUĞU", soft, a, .5f, .42f, 4);
        float pulse = .55f + .45f * sinf(G.stateT * 2.4f);
        text(cx, .20f, .024f * fit, "BAŞLAMAK İÇİN BOŞLUK", white, a * (.45f + .55f * pulse), .5f, .5f, 3.4f);
        text(cx, .145f, .0155f * fit, "BASILI TUT: DAL    BIRAK: SÜZÜL", soft, a * .9f, .5f, .5f, 3);
        if (G.best) {
            snprintf(s, sizeof s, "EN İYİ  %d", G.best);
            text(cx, .93f, .018f * fit, s, soft, a * .9f, .5f, .5f, 3);
        }
        return;
    }

    float hud = G.state == ST_PLAY ? smooth(0, .8f, G.stateT) : 1 - smooth(0, .6f, G.stateT);
    snprintf(s, sizeof s, "%d", (int)G.score);
    text(.045f, .915f, .040f * fit, s, white, hud, 0, .42f, 2.4f);
    snprintf(s, sizeof s, "%d M", (int)(G.x - G.startX));
    text(.046f, .878f, .0165f * fit, s, soft, .9f * hud, 0, .55f, 2.6f);
    if (G.combo > 0) {
        snprintf(s, sizeof s, "x%d", multiplier());
        text(A - .045f, .915f, .040f * fit, s, mix3(pal.sun, white, .3f), hud, 1, .5f, 2);
        bar(A - .045f - .09f * clampf(G.comboT / 7, 0, 1), A - .045f, .893f, .0016f, ink(pal.sun, 0), ink(pal.sun, hud));
    }

    float half = .20f * fit, y = .935f, lv = G.lightLv, low = smooth(.32f, .1f, lv);
    V3 fire = mix3(hex(0xffb552), hex(0xff4a3a), low);
    float x1 = cx - half + 2 * half * lv, pulse = 1 + low * .5f * sinf(G.time * 11);
    bar(cx - half - .004f, cx + half + .004f, y, .0052f, ink(shadow, .45f * hud), ink(shadow, .45f * hud));
    bar(cx - half, x1, y, .0030f, ink(mul3(fire, .7f), hud), ink(mul3(mix3(fire, white, .4f), pulse), hud));
    glow(v2(x1, y), .050f * pulse, light(fire, .65f * hud));
    disc(v2(x1, y), .0075f, ink(mix3(fire, white, .75f), hud));

    if (G.popup.t > 0 && G.state == ST_PLAY) {
        float t = 1.6f - G.popup.t, a = smooth(0, .15f, t) * smooth(0, .5f, G.popup.t);
        text(cx, .79f + .02f * t, .027f * fit * (1 + .25f * expf(-t * 9)), G.popup.s, mix3(G.popup.col, white, .45f), a, .5f, .5f, 3.2f);
    }
    if (G.bannerT > 0 && G.state == ST_PLAY) {
        float a = smooth(5, 4.0f, G.bannerT) * smooth(0, 1.2f, G.bannerT);
        text(cx, .675f, .046f * fit, PALETTES[G.gate % COUNT(PALETTES)].name, white, a, .5f, .36f, 6);
        hairline(cx, .650f, .34f * fit * a, white, .8f * a);
    }
    if (G.state == ST_PLAY && G.x - G.startX < 150 && G.stateT < 11) {
        float a = smooth(.6f, 1.4f, G.stateT) * (1 - smooth(9.5f, 11, G.stateT));
        text(cx, .125f, .0205f * fit, "YOKUŞ AŞAĞI BASILI TUT, YUKARI BIRAK", white, a, .5f, .5f, 3);
    }

    if (G.state == ST_OVER) {
        float a = smooth(.7f, 1.9f, G.stateT);
        glow(v2(cx, .56f), .95f * fit, ink(shadow, .62f * a));
        text(cx, .725f, .046f * fit, "IŞIĞIN SÖNDÜ", white, a, .5f, .36f, 5);
        hairline(cx, .690f, .32f * fit, white, .7f * a);
        snprintf(s, sizeof s, "%d", (int)(G.score * smooth(.9f, 2.4f, G.stateT)));
        text(cx, .545f, .092f * fit, s, mix3(pal.sun, white, .5f), a, .5f, .36f, 2.6f);
        if (G.newBest) text(cx, .492f, .021f * fit, "YENİ REKOR", hex(0xffb552), a * (.7f + .3f * sinf(G.time * 5)), .5f, .55f, 4);
        else {
            snprintf(s, sizeof s, "EN İYİ  %d", G.best);
            text(cx, .492f, .019f * fit, s, soft, a, .5f, .5f, 3);
        }
        snprintf(s, sizeof s, "%d M     %d FENER     %d KAPI", (int)(G.x - G.startX), G.lanterns, G.gate);
        text(cx, .435f, .0185f * fit, s, soft, a, .5f, .5f, 3);
        text(cx, .20f, .022f * fit, "YENİDEN UÇMAK İÇİN BOŞLUK", white, smooth(1.4f, 2.2f, G.stateT) * (.72f + .28f * sinf(G.stateT * 2.4f)), .5f, .5f, 3.2f);
    }
    if (G.paused) {
        bar(0, A, .5f, .5f, ink(shadow, .55f), ink(shadow, .55f));
        text(cx, .53f, .060f * fit, "DURAKLATILDI", white, 1, .5f, .36f, 5);
        hairline(cx, .495f, .32f * fit, white, .7f);
        text(cx, .44f, .0175f * fit, "BOŞLUK: DEVAM    R: YENİDEN    M: SES    Q: ÇIK", soft, 1, .5f, .5f, 3);
    }
}

/* ------------------------------------------------------------------ */
/* Kare                                                               */
/* ------------------------------------------------------------------ */

static void fullscreenPass(const Target *t)
{
    glBindFramebuffer(GL_FRAMEBUFFER, t ? t->fbo : 0);
    glViewport(0, 0, t ? t->w : gfx.w, t ? t->h : gfx.h);
    glBindVertexArray(gfx.emptyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

static void render(void)
{
    float cx = G.camX, cy = G.camY;
    G.camX += G.shake * .16f * sinf(G.time * 71);
    G.camY += G.shake * .16f * sinf(G.time * 83 + 1);

    glBindFramebuffer(GL_FRAMEBUFFER, gfx.msFbo);
    glViewport(0, 0, gfx.w, gfx.h);
    glDisable(GL_BLEND);
    drawSky();
    drawFlora();
    flush(G.time);
    drawLand();
    drawTrail();
    drawItems();
    drawCrane();
    drawParticles();
    drawForeground();
    flush(G.time);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, gfx.msFbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, gfx.scene.fbo);
    glBlitFramebuffer(0, 0, gfx.w, gfx.h, 0, 0, gfx.w, gfx.h, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    use(gfx.pDown);
    for (int i = 0; i < BLOOM; i++) {
        const Target *s = i ? &gfx.bloom[i - 1] : &gfx.scene;
        uTex("src", 0, s->tex);
        u2("texel", 1.f / s->w, 1.f / s->h);
        u1("first", i == 0);
        fullscreenPass(&gfx.bloom[i]);
    }
    V2 sun = sunPos();
    use(gfx.pRays);
    uTex("src", 0, gfx.bloom[1].tex);
    u2("sunUv", sun.x / gfx.aspect, sun.y + horizon());
    u1("aspect", gfx.aspect);
    fullscreenPass(&gfx.rays);

    use(gfx.pUp);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    for (int i = BLOOM - 1; i > 0; i--) {
        uTex("src", 0, gfx.bloom[i].tex);
        u2("texel", 1.f / gfx.bloom[i].w, 1.f / gfx.bloom[i].h);
        fullscreenPass(&gfx.bloom[i - 1]);
    }
    glDisable(GL_BLEND);

    use(gfx.pPost);
    uTex("src", 0, gfx.scene.tex);
    uTex("bloom", 1, gfx.bloom[0].tex);
    uTex("rays", 2, gfx.rays.tex);
    u1("time", G.time);
    u1("aspect", gfx.aspect);
    u1("gray", G.gray);
    u1("dark", G.state == ST_PLAY ? smooth(.35f, 0, G.lightLv) : G.gray * .6f);
    u1("rush", smooth(16, 30, hypotf(G.vx, G.vy)));
    fullscreenPass(NULL);

    drawUi();
    /* Arayüz doğrudan ekrana gider: doğrusal renkleri sRGB'ye çevir. */
    for (int i = 0; i < nVerts; i++) {
        float a = verts[i].a > .001f ? verts[i].a : 1, *c = &verts[i].r;
        for (int k = 0; k < 3; k++) c[k] = powf(fmaxf(c[k] / a, 0), 1 / 2.2f) * a;
    }
    flush(G.time);
    G.camX = cx;
    G.camY = cy;
}

static void initGraphics(void)
{
    gfx.pSky = makeProgram(VS_FULL, FS_SKY);
    gfx.pBatch = makeProgram(VS_BATCH, FS_BATCH);
    gfx.pLand = makeProgram(VS_LAND, FS_LAND);
    gfx.pDown = makeProgram(VS_FULL, FS_DOWN);
    gfx.pUp = makeProgram(VS_FULL, FS_UP);
    gfx.pRays = makeProgram(VS_FULL, FS_RAYS);
    gfx.pPost = makeProgram(VS_FULL, FS_POST);
    glGenVertexArrays(1, &gfx.emptyVao);
    glGenVertexArrays(1, &gfx.vao);
    glGenBuffers(1, &gfx.vbo);
    glBindVertexArray(gfx.vao);
    glBindBuffer(GL_ARRAY_BUFFER, gfx.vbo);
    static const int size[4] = {2, 2, 4, 2}, off[4] = {0, 2, 4, 8};
    for (int i = 0; i < 4; i++) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, size[i], GL_FLOAT, GL_FALSE, sizeof(Vert), (void *)(off[i] * sizeof(float)));
    }
    glGenTextures(1, &gfx.heights);
    glBindTexture(GL_TEXTURE_2D, gfx.heights);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, HT_W, 7, 0, GL_RED, GL_FLOAT, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    bakeFont();
}

static void press(void)
{
    if (G.paused) G.paused = false;
    else if (G.state == ST_TITLE) resetRun(ST_PLAY);
    else if (G.state == ST_OVER && G.stateT > 1.4f) resetRun(ST_PLAY);
    G.hold = true;
}


int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    SDL_SetAppMetadata("Turna", "1.0", "turna");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL başlatılamadı: %s", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_Window *win = SDL_CreateWindow("Turna", 1280, 720, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    SDL_GLContext ctx = win ? SDL_GL_CreateContext(win) : NULL;
    if (!ctx) {
        SDL_Log("OpenGL 3.3 penceresi açılamadı: %s", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    initGraphics();
    int w, h;
    SDL_GetWindowSizeInPixels(win, &w, &h);
    resizeTargets(w, h);

    char *dir = SDL_GetPrefPath("turna", "turna");
    if (dir) {
        snprintf(G.prefs, sizeof G.prefs, "%srekor.txt", dir);
        SDL_free(dir);
        FILE *f = fopen(G.prefs, "r");
        if (f) {
            if (fscanf(f, "%d", &G.best) != 1) G.best = 0;
            fclose(f);
        }
    }
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) initAudio();
    rngState ^= (uint32_t)SDL_GetPerformanceCounter() | 1;
    if (!rngState) rngState = 1;
    resetRun(ST_TITLE);
    updateCamera(0, true);

    uint64_t last = SDL_GetTicksNS();
    for (bool run = true; run;) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) run = false;
            else if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
                G.hold = false;
                if (G.state == ST_PLAY) G.paused = true;
            } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) press();
            else if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT) G.hold = false;
            else if (e.type == SDL_EVENT_KEY_UP && (e.key.key == SDLK_SPACE || e.key.key == SDLK_DOWN)) G.hold = false;
            else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                switch (e.key.key) {
                case SDLK_SPACE:
                case SDLK_DOWN: press(); break;
                case SDLK_ESCAPE:
                    if (G.state == ST_TITLE) run = false;
                    else if (G.state == ST_OVER) resetRun(ST_TITLE);
                    else G.paused = !G.paused;
                    break;
                case SDLK_P: if (G.state == ST_PLAY) G.paused = !G.paused; break;
                case SDLK_Q: if (G.paused) run = false; break;
                case SDLK_R: if (G.state != ST_TITLE) resetRun(ST_PLAY); break;
                case SDLK_M: snd.mute = !snd.mute; break;
                case SDLK_F: SDL_SetWindowFullscreen(win, !(SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN)); break;
                }
            }
        }
        uint64_t now = SDL_GetTicksNS();
        float dt = clampf((now - last) / 1e9f, 0, .05f);
        last = now;
        SDL_GetWindowSizeInPixels(win, &w, &h);
        resizeTargets(w, h);
        if (!G.paused) update(dt);
        render();
        SDL_GL_SwapWindow(win);
        if (SDL_GetWindowFlags(win) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)) SDL_Delay(30);
    }
    if (snd.stream) SDL_DestroyAudioStream(snd.stream);
    SDL_GL_DestroyContext(ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
