// DiscordEcho: معالج صوت المايك داخل تطبيق (مثل ديسكورد)
//   - تحسين استجابة كتم المايك وتجنب التعليق عند تنقل الرومات.

#include <AudioToolbox/AudioToolbox.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "fishhook.h"

#define MAX_RATE 48000
#define MAX_BUFS 2
#define LINE_LEN (MAX_RATE * 4)
#define MUSIC_TMP 8192
#define NCTX (MAX_BUFS + 1)
#define SONG_CTX MAX_BUFS

// ---------- إعدادات تتغير من القائمة ----------
static volatile int   g_level = 50;
static volatile int   g_boost = 100;
static volatile int   g_range = 60;
static volatile int   g_cave  = 1;
static volatile int   g_repeat = 1;
static volatile int   g_cave_amt = 100;
static volatile int   g_rep_amt = 100;
static volatile int   g_tap_speed = 100;
static volatile int   g_tap_fb = 60;
static volatile int   g_tap_scatter = 100;
static volatile int   g_damp = 40;
static volatile int   g_mod = 50;
static volatile int   g_eq_lo_f = 200;
static volatile int   g_eq_hi_f = 3500;
static volatile int   g_eq_lo = 100;
static volatile int   g_eq_mid = 100;
static volatile int   g_eq_hi = 100;
static volatile int   g_mode = 0;
static volatile int   g_song_echo = 1;
static volatile int   g_song_private = 0;
static volatile int   g_monitor = 0;
static volatile int   g_mon_vol = 100;
static volatile int   g_gain  = 100;
static volatile int   g_pitch = 0;
static volatile int   g_robot = 0;
static volatile int   g_voice_mute = 0;
static volatile int   g_mic_mute_fast = 0; // زر الكتم السريع الجديد
static volatile float g_peak  = 0.0f;
static volatile int   g_sil_on = 0;     // صدى فضي (كريتف)
static volatile int   g_sil_level = 100; // شدة الصدى الفضي 0..100

static volatile int   g_selfmon = 0;
static volatile int   g_selfmon_vol = 100;
static volatile unsigned g_render_count = 0;

static int clampi(int v, int a, int b) { return v < a ? a : (v > b ? b : v); }

void DiscordEcho_SetLevel(int v)  { g_level = clampi(v, 0, 100); }
void DiscordEcho_SetEchoBoost(int v) { g_boost = clampi(v, 100, 400); }
void DiscordEcho_SetRange(int v)  { g_range = clampi(v, 0, 100); }
void DiscordEcho_SetCave(int on)  { g_cave = on ? 1 : 0; }
void DiscordEcho_SetRepeat(int on){ g_repeat = on ? 1 : 0; }
void DiscordEcho_SetCaveAmount(int v) { g_cave_amt = clampi(v, 0, 100); }
void DiscordEcho_SetRepeatAmount(int v) { g_rep_amt = clampi(v, 0, 100); }
void DiscordEcho_SetTapSpeed(int v) { g_tap_speed = clampi(v, 50, 300); }
void DiscordEcho_SetTapFeedback(int v) { g_tap_fb = clampi(v, 0, 100); }
void DiscordEcho_SetTapScatter(int v) { g_tap_scatter = clampi(v, 0, 100); }
void DiscordEcho_SetDamp(int v)   { g_damp = clampi(v, 0, 100); }
void DiscordEcho_SetMod(int v)    { g_mod = clampi(v, 0, 100); }
void DiscordEcho_SetEqLoFreq(int v) { g_eq_lo_f = clampi(v, 60, 800); }
void DiscordEcho_SetEqHiFreq(int v) { g_eq_hi_f = clampi(v, 1500, 9000); }
void DiscordEcho_SetEqLo(int v)   { g_eq_lo = clampi(v, 0, 200); }
void DiscordEcho_SetEqMid(int v)  { g_eq_mid = clampi(v, 0, 200); }
void DiscordEcho_SetEqHi(int v)   { g_eq_hi = clampi(v, 0, 200); }
void DiscordEcho_SetMode(int v)   { g_mode = clampi(v, 0, 6); }
void DiscordEcho_SetSongEcho(int on) { g_song_echo = on ? 1 : 0; }
void DiscordEcho_SetSongPrivate(int on) { g_song_private = on ? 1 : 0; }
void DiscordEcho_SetMonitor(int on) { g_monitor = on ? 1 : 0; }
void DiscordEcho_SetMonitorVolume(int v) { g_mon_vol = clampi(v, 0, 200); }
void DiscordEcho_SetGain(int v)   { g_gain = clampi(v, 100, 1600); }
void DiscordEcho_SetPitch(int v)  { g_pitch = clampi(v, -12, 12); }
void DiscordEcho_SetRobot(int on) { g_robot = on ? 1 : 0; }
void DiscordEcho_SetVoiceMute(int on) { g_voice_mute = on ? 1 : 0; }
void DiscordEcho_SetMicMuteFast(int on) { g_mic_mute_fast = on ? 1 : 0; }
void DiscordEcho_SetSilver(int on) { g_sil_on = on ? 1 : 0; }
void DiscordEcho_SetSilverLevel(int v) { g_sil_level = clampi(v, 0, 100); }

// إعدادات الصدى الفضي الكاملة (مستقلة عن الكهف)
enum { SV_RANGE, SV_CAVEAMT, SV_DAMP, SV_MOD, SV_REPAMT, SV_SPEED, SV_FB, SV_SCAT, SV_TAPS, SV_PRE,
       SV_EQ0, SV_EQ1, SV_EQ2, SV_EQ3, SV_EQ4, SV_EQ5, SV_EQ6, SV_OUT, SV_BOOST, SV_COUNT };
// الموازن بالـ dB (من -12 إلى +12، والعادي 0). SV_OUT = مستوى الموازن من 0 إلى -24 dB.
static volatile int g_sv[SV_COUNT] = { 50, 100, 55, 50, 100, 100, 80, 100, 8, 0,
                                       0, 0, 0, 0, 0, 0, 0, 0, 100 };
static const int kSvMin[SV_COUNT] = { 0, 0, 0, 0, 0, 35, 0, 0, 1, 0, -12, -12, -12, -12, -12, -12, -12, -24, 100 };
static const int kSvMax[SV_COUNT] = { 100, 100, 100, 100, 300, 250, 100, 100, 8, 300, 12, 12, 12, 12, 12, 12, 12, 0, 400 };
void DiscordEcho_SetSilverParam(int idx, int v) {
    if (idx < 0 || idx >= SV_COUNT) return;
    g_sv[idx] = clampi(v, kSvMin[idx], kSvMax[idx]);
}
float DiscordEcho_GetPeak(void)   { return g_peak; }
void DiscordEcho_SetSelfMonitor(int on) { g_selfmon = on ? 1 : 0; }
void DiscordEcho_SetSelfMonitorVolume(int v) { g_selfmon_vol = clampi(v, 0, 200); }
unsigned DiscordEcho_RenderCount(void) { return g_render_count; }

// ---------- تعريفات هياكل البيانات الأساسية ----------
#define RV_COMBS    8
#define RV_APS      4
#define RV_COMB_MAX 16384
#define RV_AP_MAX   2048

typedef struct {
    float comb[RV_COMBS][RV_COMB_MAX];
    float damp[RV_COMBS];
    unsigned cpos[RV_COMBS];
    float lph[RV_COMBS];
    int inited;
    float ap[RV_APS][RV_AP_MAX];
    unsigned apos[RV_APS];
} Reverb;

typedef struct {
    float line[LINE_LEN];
    size_t pos;
    float tape;
    float eq_lo, eq_lp2;
    Reverb rv;
} EchoCtx;

static EchoCtx g_ctx[NCTX];
static int g_cleared[NCTX];
#define SIL_SONG MAX_BUFS            // خانة إضافية: الأغنية تمر على الصدى الفضي بحالة مستقلة
#define NSIL (MAX_BUFS + 1)
static EchoCtx g_sctx[NSIL];
static int g_sil_cleared[NSIL];
#define SPD_LEN 262144
static float g_spd[NSIL][SPD_LEN];    // تأخير مسبق للصدى الفضي
static unsigned g_spd_w[NSIL];
#define LP_LEN 131072
static float g_lpb[NSIL][LP_LEN];     // حلقة التكرار المنتظم (تكرارات واضحة طول الذيل)
static unsigned g_lpw[NSIL];
typedef struct { unsigned dcur, dnext, hold, rs; float xf; } TapHop;
static TapHop g_th[NSIL][8];         // أزمنة التكرارات تتبدّل عشوائياً (التبعثر)
static float g_lplp[NSIL][2];
static float g_seq[NSIL][6];          // حالة موازن الـ7 نطاقات

// ---------- التكرار العشوائي للصدى الفضي (8 خطوط تنخلط ببعض) ----------
typedef struct {
    unsigned d[8], old[8];      // التأخير الحالي والسابق
    float fade[8], gain[8], ogain[8], lp[8];
    unsigned hold[8], w, seed;
} SilverFdn;
static SilverFdn g_fdn[NSIL];
#define FDN_SEG (LINE_LEN / 8)

static float fdn_rand(SilverFdn *f) {           // من 0 إلى 1
    unsigned x = f->seed ? f->seed : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    f->seed = x;
    return (float)(x >> 8) * (1.0f / 16777216.0f);
}

// طول الذيل بالثواني من شريط "مدى الصدى": من ثانية إلى 45 ثانية (اسمياً)
static float silver_t60(void) {
    float t = (float)g_sv[SV_RANGE] / 100.0f;
    return 1.0f + 44.0f * t * t;
}

// الإرسال للصدى = الشدة × المضخّم (المضخّم شريط مستقل)
static float silver_send(void) {
    return ((float)g_sil_level / 100.0f) * ((float)g_sv[SV_BOOST] / 100.0f);
}

#define FDN_NORM 1.0f
static float silver_fdn(int idx, EchoCtx *c, float in, float fs, int ch) {
    SilverFdn *f = &g_fdn[idx];
    float frate = fs / (float)ch;
    float damp = 0.05f + 0.0085f * (float)g_sv[SV_DAMP];
    float step = 1.0f / (0.05f * fs);            // انتقال ناعم 50ms (بدون تغيير النبرة)
    int taps = g_sv[SV_TAPS];
    float sc = (float)g_sv[SV_SCAT] / 100.0f;
    float speed = 100.0f / (float)g_sv[SV_SPEED];   // سرعة أعلى = تأخيرات أقصر
    unsigned p = f->w % FDN_SEG;
    float v[8], sum = 0.0f, out = 0.0f, gsq = 0.0f;

    for (int k = 0; k < 8; k++) {
        // كل خط يقفز لتأخير عشوائي جديد بوقت مختلف، طول ما الذيل شغال
        if (f->hold[k] == 0 || f->d[k] == 0) {
            static const float kT[8] = {0.085f, 0.170f, 0.265f, 0.365f, 0.475f, 0.595f, 0.725f, 0.865f};
                    float base = (kT[k] * sc + 0.11f * (float)(k + 1) * (1.0f - sc)) * speed;
            float sec = base * (1.0f + sc * 0.7f * (fdn_rand(f) - 0.5f));
            float maxs = (float)(FDN_SEG / ch - 2) / frate;
            if (sec > maxs) sec = maxs;
            if (sec < 0.006f) sec = 0.006f;
            f->old[k] = f->d[k];
            f->ogain[k] = f->gain[k];
            f->d[k] = (unsigned)(sec * frate) * (unsigned)ch;
            f->gain[k] = powf(10.0f, -3.0f * sec / silver_t60());
            f->fade[k] = f->old[k] ? 0.0f : 1.0f;
            float hs = 1.4f - 1.1f * (float)g_sv[SV_FB] / 100.0f;   // أكثر = تكرارات أكثر تبدّلاً
            f->hold[k] = (unsigned)(hs * (0.5f + fdn_rand(f)) * fs);
        }
        f->hold[k]--;

        const float *line = c->line + k * FDN_SEG;
        float s = line[(p + FDN_SEG - f->d[k]) % FDN_SEG];
        float g = f->gain[k];
        if (f->fade[k] < 1.0f) {
            float x = f->fade[k];
            s = x * s + (1.0f - x) * line[(p + FDN_SEG - f->old[k]) % FDN_SEG];
            g = x * g + (1.0f - x) * f->ogain[k];
            f->fade[k] += step;
        }
        f->lp[k] += 0.4f * (s - f->lp[k]);       // تغميق خفيف للحدة فقط
        v[k] = (s + 0.08f * damp * (f->lp[k] - s)) * g;
        sum += v[k];
        if (k < taps) out += (k & 1) ? -s : s;
        gsq += g * g;
    }
    // تطبيع: لو الصوت مستمر (أغنية/كلام طويل) الذيل الطويل يتراكم ويصير "دمار".
    // نقسم على تراكم الحلقة (1/(1-g²)) فيبقى مستوى الصدى ثابت مهما كان المدى.
    float gm2 = gsq * 0.125f;
    if (gm2 > 0.9995f) gm2 = 0.9995f;
    out *= sqrtf(1.0f - gm2) * FDN_NORM;

    for (int k = 0; k < 8; k++)                  // خلط كل الخطوط ببعض
        c->line[k * FDN_SEG + p] = ((k & 2) ? -in : in) + v[k] - 0.25f * sum;
    f->w = (f->w + 1u) % FDN_SEG;
    return out;
}

static void silver_clear(int i) {
    memset(&g_sctx[i], 0, sizeof(g_sctx[i]));
    memset(&g_fdn[i], 0, sizeof(g_fdn[i]));
    memset(g_spd[i], 0, sizeof(g_spd[i]));
    g_spd_w[i] = 0;
    memset(g_lpb[i], 0, sizeof(g_lpb[i]));
    g_lpw[i] = 0;
    memset(g_th[i], 0, sizeof(g_th[i]));
    g_lplp[i][0] = g_lplp[i][1] = 0.0f;
    memset(g_seq[i], 0, sizeof(g_seq[i]));
    g_sil_cleared[i] = 1;
}

static void clear_ctx(int idx) { memset(&g_ctx[idx], 0, sizeof(g_ctx[idx])); }

#define PS_WIN 2048
#define PS_BUF 4096
typedef struct {
    float buf[PS_BUF];
    unsigned w;
    float d;
} PitchShifter;

static PitchShifter g_ps[MAX_BUFS];
static int g_ps_on[MAX_BUFS];
static float g_win[1025];
static float g_robot_phase;
static float g_stail = 0.0f;

// الواجهة تطلب التصفير فقط، والتنفيذ داخل خيط الصوت (بدون تعارض بين الخيوط)
static volatile int g_reset_req = 0;
void DiscordEcho_ResetAll(void) { g_reset_req = 1; }

static void reset_all_now(void) {
    for (int i = 0; i < NCTX; i++) {
        clear_ctx(i);
        g_cleared[i] = 1;
    }
    silver_clear(SIL_SONG);
    for (int i = 0; i < MAX_BUFS; i++) {
        silver_clear(i);
        memset(&g_ps[i], 0, sizeof(g_ps[i]));
        g_ps_on[i] = 0;
    }
    g_robot_phase = 0.0f;
    g_stail = 0.0f;
}

static float soft_limit(float y) {
    float a = y < 0 ? -y : y;
    if (a <= 0.6f) return y;
    float s = 0.6f + 0.4f * tanhf((a - 0.6f) / 0.4f);
    return y < 0 ? -s : s;
}

static const int kCombBase[RV_COMBS] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
static const int kApBase[RV_APS] = {556, 441, 341, 225};

typedef struct {
    int kind;
    int rep, cave, tape;
    size_t tapD[8];
    float tapG[8];
    float fbk;
    float rep_gain;
    size_t dD;
    float d_fb, d_gain;
    int clen[RV_COMBS], alen[RV_APS];
    float cave_fb, damp, cave_wet;
    float mod_depth;
    float lfo_inc[RV_COMBS];
    float eq_a1, eq_a2, eq_gl, eq_gm, eq_gh;
    float wet_gain;
} EchoParams;

static float rv_process(Reverb *rv, float x, const EchoParams *P) {
    float in = x * 0.015f;
    float acc = 0.0f;
    if (!rv->inited) {
        for (int c = 0; c < RV_COMBS; c++) rv->lph[c] = 0.8f * (float)c;
        rv->inited = 1;
    }
    for (int c = 0; c < RV_COMBS; c++) {
        unsigned w = rv->cpos[c] & (RV_COMB_MAX - 1);
        float dly = (float)P->clen[c];
        if (P->mod_depth > 0.0f) {
            rv->lph[c] += P->lfo_inc[c];
            if (rv->lph[c] > 6.2831853f) rv->lph[c] -= 6.2831853f;
            dly += P->mod_depth * sinf(rv->lph[c]);
        }
        float rpos = (float)w - dly;
        if (rpos < 0.0f) rpos += (float)RV_COMB_MAX;
        unsigned i0 = (unsigned)rpos;
        float fr = rpos - (float)i0;
        float a = rv->comb[c][i0 & (RV_COMB_MAX - 1)];
        float b = rv->comb[c][(i0 + 1u) & (RV_COMB_MAX - 1)];
        float out = a + fr * (b - a);
        rv->damp[c] = out * (1.0f - P->damp) + rv->damp[c] * P->damp;
        rv->comb[c][w] = in + rv->damp[c] * P->cave_fb;
        rv->cpos[c] = (w + 1u) & (RV_COMB_MAX - 1);
        acc += out;
    }
    for (int a = 0; a < RV_APS; a++) {
        unsigned p = rv->apos[a];
        if (p >= (unsigned)P->alen[a]) p = 0;
        float b = rv->ap[a][p];
        float out = b - acc;
        rv->ap[a][p] = acc + b * 0.5f;
        if (++p >= (unsigned)P->alen[a]) p = 0;
        rv->apos[a] = p;
        acc = out;
    }
    return acc;
}

static void echo_params(EchoParams *P, float rate, UInt32 chans) {
    memset(P, 0, sizeof(*P));
    int lvl = g_level, mode = g_mode;
    float r = (float)g_range / 100.0f;
    float ch = (float)chans;
    float rs = rate / 44100.0f;

    P->rep = g_repeat;
    P->cave = g_cave;
    P->wet_gain = ((float)lvl / 100.0f) * ((float)g_boost / 100.0f);

    float size = 1.4f + 2.4f * r;
    float fb = 0.84f + 0.152f * powf(r, 0.6f);
    float cwet = 3.0f * (float)g_cave_amt / 100.0f;
    P->kind = 0;
    if (mode == 1 || mode == 2) {
        P->kind = 1;
        P->tape = (mode == 2);
    } else if (mode >= 3) {
        static const float kSize[7] = {0, 0, 0, 0.45f, 1.2f, 2.4f, 3.2f};
        static const float kFb[7]   = {0, 0, 0, 0.76f, 0.90f, 0.955f, 0.975f};
        static const float kWet[7]  = {0, 0, 0, 2.2f, 2.8f, 3.0f, 3.0f};
        P->kind = 2;
        size = kSize[mode] * (0.8f + 0.4f * r);
        fb = kFb[mode] + (r - 0.6f) * 0.04f;
        cwet = kWet[mode];
    }
    if (fb > 0.994f) fb = 0.994f;
    P->cave_fb = fb;
    P->cave_wet = cwet;

    float dampc = 0.05f + 0.0085f * (float)g_damp;
    P->damp = dampc;
    for (int c = 0; c < RV_COMBS; c++) {
        int L = (int)((float)kCombBase[c] * rs * size) * (int)chans;
        if (L < 8) L = 8;
        if (L > RV_COMB_MAX - 160) L = RV_COMB_MAX - 160;
        P->clen[c] = L;
    }
    for (int a = 0; a < RV_APS; a++) {
        int L = (int)((float)kApBase[a] * rs) * (int)chans;
        P->alen[a] = L < 1 ? 1 : (L >= RV_AP_MAX ? RV_AP_MAX - 1 : L);
    }
    P->mod_depth = (float)g_mod / 100.0f * 24.0f * ch;
    for (int c = 0; c < RV_COMBS; c++) {
        float hz = 0.35f + 0.17f * (float)c;
        P->lfo_inc[c] = 6.2831853f * hz / (rate * ch);
    }

    static const float kTapT[8] = {0.020f, 0.062f, 0.0925f, 0.1305f, 0.160f, 0.178f, 0.3044f, 0.3715f};
    static const float kTapG[8] = {0.55f, 0.50f, 0.50f, 0.70f, 0.60f, 0.50f, 0.55f, 0.45f};
    float sc = (float)g_tap_scatter / 100.0f;
    float tscale = ((float)g_tap_speed / 100.0f) * (0.8f + 0.8f * r);
    for (int k = 0; k < 8; k++) {
        float reg = 0.0465f * (float)(k + 1);
        float t = (kTapT[k] * sc + reg * (1.0f - sc)) * tscale;
        size_t d = (size_t)(t * rate) * chans;
        if (d < 1) d = 1;
        if (d >= LINE_LEN) d = LINE_LEN - 1;
        P->tapD[k] = d;
        P->tapG[k] = kTapG[k];
    }
    float tf = (float)g_tap_fb / 100.0f;
    float fbk = 0.25f + 0.70f * tf + 0.03f * r;
    if (fbk > 0.98f) fbk = 0.98f;
    P->fbk = fbk;
    P->rep_gain = 1.2f * 0.45f * (float)g_rep_amt / 100.0f;

    {
        float t = 0.30f * ((float)g_tap_speed / 100.0f) * (0.7f + 0.6f * r);
        size_t d = (size_t)(t * rate) * chans;
        if (d < 1) d = 1;
        if (d >= LINE_LEN) d = LINE_LEN - 1;
        P->dD = d;
        P->d_fb = 0.25f + 0.65f * tf;
        P->d_gain = 1.0f;
    }

    float fs = rate * ch;
    float flo = (float)g_eq_lo_f, fhi = (float)g_eq_hi_f;
    if (fhi < flo * 1.5f) fhi = flo * 1.5f;
    P->eq_a1 = 1.0f - expf(-6.2831853f * flo / fs);
    P->eq_a2 = 1.0f - expf(-6.2831853f * fhi / fs);
    P->eq_gl = (float)g_eq_lo / 100.0f;
    P->eq_gm = (float)g_eq_mid / 100.0f;
    P->eq_gh = (float)g_eq_hi / 100.0f;
}

// صدى فضي (كريتف): محرك مستقل: تكرار عشوائي + كهف + تأخير مسبق + موازن 7 نطاقات
typedef struct {
    size_t pre;        // التأخير المسبق بالعينات
    float fs;          // معدل العينات × القنوات
    int ch;
    float eq_a[6];     // معاملات فواصل النطاقات
    float eq_g[7];     // كسب كل نطاق
    float outg;        // مستوى الموازن
} SilverX;

static void silver_params(EchoParams *P, SilverX *X, float rate, UInt32 chans) {
    memset(P, 0, sizeof(*P));
    float ch = (float)chans, rs = rate / 44100.0f;
    float r = (float)g_sv[SV_RANGE] / 100.0f;
    P->kind = 0;
    P->rep = g_sv[SV_REPAMT] > 0;
    P->cave = g_sv[SV_CAVEAMT] > 0;
    P->wet_gain = 1.0f;   // الخرج ثابت: الشدة تتحكم بالإرسال فقط، فالذيل ما يتغير

    float size = 1.4f + 2.4f * r;
    P->cave_wet = 0.6f * (float)g_sv[SV_CAVEAMT] / 100.0f;
    P->damp = 0.05f + 0.0085f * (float)g_sv[SV_DAMP];
    for (int c = 0; c < RV_COMBS; c++) {
        int L = (int)((float)kCombBase[c] * rs * size) * (int)chans;
        if (L < 8) L = 8;
        if (L > RV_COMB_MAX - 160) L = RV_COMB_MAX - 160;
        P->clen[c] = L;
    }
    float mean = 0.0f;
    for (int c = 0; c < RV_COMBS; c++) mean += (float)P->clen[c] / (float)RV_COMBS;
    P->cave_fb = powf(10.0f, -3.0f * mean / (rate * ch) / silver_t60());
    for (int a = 0; a < RV_APS; a++) {
        int L = (int)((float)kApBase[a] * rs) * (int)chans;
        P->alen[a] = L < 1 ? 1 : (L >= RV_AP_MAX ? RV_AP_MAX - 1 : L);
    }
    P->mod_depth = (float)g_sv[SV_MOD] / 100.0f * 8.0f * ch;
    for (int c = 0; c < RV_COMBS; c++) {
        float hz = 0.35f + 0.17f * (float)c;
        P->lfo_inc[c] = 6.2831853f * hz / (rate * ch);
    }
    P->rep_gain = 2.4f * 0.45f * (float)g_sv[SV_REPAMT] / 100.0f;

    X->fs = rate * ch;
    X->ch = (int)chans;
    X->pre = (size_t)((float)g_sv[SV_PRE] * 0.001f * rate) * chans;
    if (X->pre > SPD_LEN - 1) X->pre = SPD_LEN - 1;
    static const float kEdge[6] = { 177.0f, 354.0f, 707.0f, 1414.0f, 2828.0f, 5657.0f };
    float fs = rate * ch;
    for (int i = 0; i < 6; i++) {
        float f = kEdge[i];
        if (f > fs * 0.45f) f = fs * 0.45f;
        X->eq_a[i] = 1.0f - expf(-6.2831853f * f / fs);
    }
    for (int i = 0; i < 7; i++) X->eq_g[i] = powf(10.0f, (float)g_sv[SV_EQ0 + i] / 20.0f);
    X->outg = powf(10.0f, (float)g_sv[SV_OUT] / 20.0f);
}

static float silver_run(int idx, float in, const EchoParams *P, const SilverX *X) {
    EchoCtx *c = &g_sctx[idx];
    // تأخير مسبق
    unsigned w = g_spd_w[idx];
    g_spd[idx][w & (SPD_LEN - 1)] = in;
    float y = X->pre ? g_spd[idx][(w - (unsigned)X->pre) & (SPD_LEN - 1)] : in;
    g_spd_w[idx] = w + 1;

    float wet = 0.0f;
    if (P->rep) {
        // حلقة Multi-Tap: عدة تكرارات بأزمنة غير منتظمة (نسب غير متناسبة) مع ارتداد،
        // فتتبعثر وتتوالد تكرارات جديدة بدون إيقاع ثابت، وتستمر لين نهاية الذيل.
        {
            static const float kRb[8] = {1.00f, 1.37f, 1.91f, 2.43f, 3.11f, 3.67f, 4.29f, 4.93f};
            float rate = X->fs / (float)X->ch;
            float L = 0.045f * 100.0f / (float)g_sv[SV_SPEED];   // سرعة أعلى = تكرارات أسرع
            if (L < 0.012f) L = 0.012f;
            if (L > 0.14f) L = 0.14f;
            float sc2 = (float)g_sv[SV_SCAT] / 100.0f;
            int nt2 = g_sv[SV_TAPS]; if (nt2 < 1) nt2 = 1; if (nt2 > 8) nt2 = 8;
            unsigned lw = g_lpw[idx];
            float direct = 0.0f, tp[8], dbk[2] = {0.0f, 0.0f}, wsum = 0.0f, tsum = 0.0f, wfb = 0.0f, avgd = 0.0f;
            for (int k = 0; k < nt2; k++) {
                float r = (float)(k + 1) * (1.0f - sc2) + kRb[k] * sc2;
                unsigned chn = (unsigned)X->ch;
                unsigned db = (unsigned)(L * r * rate) * chn;
                if (db >= LP_LEN / 2) db = (LP_LEN / 2 - chn) / chn * chn;
                if (db < chn) db = chn;
                if (k < 2) dbk[k] = (float)db;
                TapHop *h = &g_th[idx][k];
                if (h->rs == 0) h->rs = 2463534242u + 7919u * (unsigned)(idx * 8 + k + 1);
                if (h->dcur == 0) { h->dcur = h->dnext = db; }
                if (sc2 < 0.001f) {                      // بدون تبعثر: أزمنة ثابتة
                    h->dcur = h->dnext = db; h->xf = 0.0f; h->hold = 0;
                } else {
                    if (h->xf > 0.0f) {
                        h->xf += 1.0f / (0.03f * X->fs);
                        if (h->xf >= 1.0f) { h->dcur = h->dnext; h->xf = 0.0f; }
                    } else if (h->hold == 0) {
                        h->rs ^= h->rs << 13; h->rs ^= h->rs >> 17; h->rs ^= h->rs << 5;
                        float u1 = (float)(h->rs & 0xFFFF) / 65535.0f;
                        h->rs ^= h->rs << 13; h->rs ^= h->rs >> 17; h->rs ^= h->rs << 5;
                        float u2 = (float)(h->rs & 0xFFFF) / 65535.0f;
                        float dn = (float)db * (1.0f + sc2 * 0.9f * (2.0f * u1 - 1.0f));
                        unsigned dd = ((unsigned)dn / chn) * chn;
                        if (dd < chn) dd = chn;
                        if (dd >= LP_LEN / 2) dd = (LP_LEN / 2 - chn) / chn * chn;
                        h->dnext = dd; h->xf = 1e-6f;
                        h->hold = (unsigned)((0.18f + 0.5f * u2) * X->fs);
                    }
                    if (h->hold) h->hold--;
                }
                float xf = h->xf;
                float wk = 1.0f / (1.0f + 0.18f * (float)k);
                float a0 = g_lpb[idx][(lw - h->dcur) & (LP_LEN - 1)];
                float a1 = xf > 0.0f ? g_lpb[idx][(lw - h->dnext) & (LP_LEN - 1)] : 0.0f;
                tp[k] = ((1.0f - xf) * a0 + xf * a1) * wk;
                unsigned b0 = (unsigned)X->pre + h->dcur, b1 = (unsigned)X->pre + h->dnext;
                float s0 = b0 < SPD_LEN ? g_spd[idx][(w - b0) & (SPD_LEN - 1)] : 0.0f;
                float s1 = (xf > 0.0f && b1 < SPD_LEN) ? g_spd[idx][(w - b1) & (SPD_LEN - 1)] : 0.0f;
                direct += wk * ((1.0f - xf) * s0 + xf * s1);   // تكرار مباشر: واضح وبدون قص
                wsum += wk; tsum += tp[k]; avgd += wk * L * r;
            }
            avgd = L * (0.6f * ((float)(1) * (1.0f - sc2) + kRb[0] * sc2) + 0.4f * ((float)(2) * (1.0f - sc2) + kRb[1] * sc2));
            float g = powf(10.0f, -3.0f * avgd / silver_t60());
            if (g > 0.97f) g = 0.97f;
            // الارتداد من تكرارين فقط: التكرارات تبقى منفصلة وواضحة (ما تتحول لضباب) وتدوم لين النهاية
            // الارتداد بأزمنة ثابتة (ما تتبدّل) عشان السلسلة ما تنقطع؛ التبعثر يطلع من التكرارات المباشرة
            unsigned fd1 = nt2 > 1 ? (unsigned)dbk[1] : (unsigned)dbk[0];
            float raw0 = g_lpb[idx][(lw - (unsigned)dbk[0]) & (LP_LEN - 1)];
            float raw1 = g_lpb[idx][(lw - fd1) & (LP_LEN - 1)];
            float fbk = g * (0.85f * raw0 + 0.15f * raw1);
            int ci = (int)(lw % (unsigned)X->ch); if (ci > 1) ci = 1;
            float la = 1.0f - expf(-6.2831853f * 4500.0f / rate);
            float lin = powf(1.0f - g * g, 0.12f);
            g_lplp[idx][ci] += la * ((y * lin + fbk) - g_lplp[idx][ci]);
            g_lpb[idx][lw & (LP_LEN - 1)] = g_lplp[idx][ci];
            g_lpw[idx] = lw + 1;
            wfb = tsum / wsum;
            wet += (direct * 0.9f / wsum * 1.6f + wfb * 3.2f) * P->rep_gain;
        }
        wet += silver_fdn(idx, c, y, X->fs, X->ch) * P->rep_gain * 0.05f;
    }
    if (P->cave) wet += rv_process(&c->rv, y, P) * P->cave_wet;

    // موازن 7 نطاقات (125 250 500 1k 2k 4k 8k)
    float *st = g_seq[idx], lp[6], out = 0.0f, prev = 0.0f;
    for (int i = 0; i < 6; i++) {
        st[i] += X->eq_a[i] * (wet - st[i]);
        lp[i] = st[i];
        out += (lp[i] - prev) * X->eq_g[i];
        prev = lp[i];
    }
    out += (wet - prev) * X->eq_g[6];
    return out * X->outg;
}

static float echo_run(EchoCtx *c, float y, const EchoParams *P) {
    float wet = 0.0f;
    if (P->kind == 0) {
        float rin = y;
        if (P->rep) {
            size_t p = c->pos;
            if (p >= LINE_LEN) p = 0;
            float dsum = 0.0f;
            float q[8];
            for (int k = 0; k < 8; k++) {
                size_t i = p >= P->tapD[k] ? p - P->tapD[k] : p + LINE_LEN - P->tapD[k];
                q[k] = c->line[i];
                dsum += q[k] * P->tapG[k];
            }
            c->line[p] = y + P->fbk * (0.38f * q[4] + 0.33f * q[6] + 0.29f * q[7]);
            wet += dsum * P->rep_gain;
            rin = y + 0.3f * dsum;
            if (++p >= LINE_LEN) p = 0;
            c->pos = p;
        }
        if (P->cave) wet += rv_process(&c->rv, rin, P) * P->cave_wet;
    } else if (P->kind == 1) {
        size_t p = c->pos;
        if (p >= LINE_LEN) p = 0;
        size_t i = p >= P->dD ? p - P->dD : p + LINE_LEN - P->dD;
        float d = c->line[i];
        float fbin = d;
        if (P->tape) { c->tape += 0.35f * (d - c->tape); fbin = c->tape; }
        c->line[p] = y + P->d_fb * fbin;
        wet += d * P->d_gain;
        if (++p >= LINE_LEN) p = 0;
        c->pos = p;
    } else {
        wet += rv_process(&c->rv, y, P) * P->cave_wet;
    }
    c->eq_lo  += P->eq_a1 * (wet - c->eq_lo);
    c->eq_lp2 += P->eq_a2 * (wet - c->eq_lp2);
    float lo = c->eq_lo, lp2 = c->eq_lp2;
    return lo * P->eq_gl + (lp2 - lo) * P->eq_gm + (wet - lp2) * P->eq_gh;
}

static float ps_tap(const PitchShifter *ps, float d) {
    int di = (int)d;
    float fr = d - (float)di;
    float a = ps->buf[(ps->w - (unsigned)di) & (PS_BUF - 1)];
    float b = ps->buf[(ps->w - (unsigned)di - 1u) & (PS_BUF - 1)];
    return a + fr * (b - a);
}

static float ps_process(PitchShifter *ps, float x, float ratio) {
    ps->buf[ps->w & (PS_BUF - 1)] = x;
    float d1 = ps->d;
    float d2 = d1 + PS_WIN * 0.5f;
    if (d2 >= PS_WIN) d2 -= PS_WIN;
    float y = g_win[(int)(d1 * (1024.0f / PS_WIN))] * ps_tap(ps, d1)
            + g_win[(int)(d2 * (1024.0f / PS_WIN))] * ps_tap(ps, d2);
    ps->w++;
    ps->d += 1.0f - ratio;
    if (ps->d >= PS_WIN) ps->d -= PS_WIN;
    if (ps->d < 0.0f) ps->d += PS_WIN;
    return y;
}

// ---------- مشغّل الأغنية ----------
typedef struct { float *data; size_t len; } MusicSlot;
static MusicSlot g_mslot[2];
static volatile int    g_mcur = -1;
static volatile int    g_mplaying = 0;
static volatile int    g_mloop = 0;
static volatile int    g_mvol = 100;
static volatile double g_mpos = 0.0;
static volatile double g_mseek = -1.0;
static float g_mtmp[MUSIC_TMP];
static float g_sout[MUSIC_TMP];
static float g_voice[MUSIC_TMP];
static float g_smix[MUSIC_TMP];

int DiscordEcho_MusicLoad(float *samples, size_t count) {
    if (!samples || count < 2) return 0;
    int next = (g_mcur == 0) ? 1 : 0;
    g_mplaying = 0;
    free(g_mslot[next].data);
    g_mslot[next].data = samples;
    g_mslot[next].len = count;
    g_mpos = 0.0;
    g_mseek = -1.0;
    __sync_synchronize();
    g_mcur = next;
    return 1;
}
void DiscordEcho_MusicPlay(int play) { if (g_mcur >= 0) g_mplaying = play ? 1 : 0; }
void DiscordEcho_MusicStop(void) { g_mplaying = 0; g_mseek = 0.0; g_mpos = 0.0; }
void DiscordEcho_MusicSeek(float frac) {
    int cur = g_mcur;
    if (cur < 0) return;
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;
    g_mseek = (double)frac * (double)g_mslot[cur].len;
}
void DiscordEcho_MusicSetVolume(int pct) { g_mvol = clampi(pct, 0, 200); }
void DiscordEcho_MusicSetLoop(int on) { g_mloop = on ? 1 : 0; }
int  DiscordEcho_MusicIsPlaying(void) { return g_mplaying; }
float DiscordEcho_MusicProgress(void) {
    int cur = g_mcur;
    if (cur < 0 || g_mslot[cur].len < 2) return 0.0f;
    double p = g_mpos / (double)g_mslot[cur].len;
    return (float)(p < 0 ? 0 : (p > 1 ? 1 : p));
}
float DiscordEcho_MusicDuration(void) {
    int cur = g_mcur;
    return cur < 0 ? 0.0f : (float)((double)g_mslot[cur].len / 48000.0);
}

static int music_generate(float *out, UInt32 frames, float rate) {
    int cur = g_mcur;
    if (cur < 0 || frames == 0 || frames > MUSIC_TMP) return 0;
    const float *d = g_mslot[cur].data;
    size_t len = g_mslot[cur].len;
    if (!d || len < 2) return 0;
    if (g_mseek >= 0.0) {
        double s = g_mseek;
        if (s > (double)(len - 2)) s = (double)(len - 2);
        g_mpos = s;
        g_mseek = -1.0;
    }
    if (!g_mplaying) return 0;
    if (rate < 8000.0f) rate = 48000.0f;
    double step = 48000.0 / (double)rate;
    double pos = g_mpos;
    float vol = (float)g_mvol / 100.0f;
    int loop = g_mloop;
    int on = 1;
    for (UInt32 i = 0; i < frames; i++) {
        float m = 0.0f;
        if (on) {
            if (pos >= (double)(len - 1)) {
                if (loop) { pos = 0.0; }
                else { on = 0; g_mplaying = 0; pos = 0.0; }
            }
            if (on) {
                size_t i0 = (size_t)pos;
                float fr = (float)(pos - (double)i0);
                m = d[i0] + fr * (d[i0 + 1] - d[i0]);
                pos += step;
            }
        }
        out[i] = m * vol;
    }
    g_mpos = pos;
    return 1;
}

#define MON_LEN (1 << 17)
static float g_mon[MON_LEN];
static volatile unsigned g_mon_w = 0, g_mon_r = 0;
static volatile float g_mon_rate = 48000.0f;
static double g_mon_frac = 0.0;
static int g_mon_primed = 0;

static void mon_write(const float *src, UInt32 frames, float rate, float vol) {
    g_mon_rate = rate;
    unsigned w = g_mon_w;
    for (UInt32 i = 0; i < frames; i++) {
        g_mon[w & (MON_LEN - 1)] = src ? src[i] * vol : 0.0f;
        w++;
    }
    __sync_synchronize();
    g_mon_w = w;
}

void DiscordEcho_MonitorRead(float *out, unsigned n, double outRate) {
    double step = (double)g_mon_rate / (outRate > 1000.0 ? outRate : 48000.0);
    unsigned w = g_mon_w, r = g_mon_r;
    unsigned avail = w - r;
    unsigned maxLag = (unsigned)(g_mon_rate * 0.5f);
    if (avail > maxLag) { r = w - (unsigned)(g_mon_rate * 0.08f); avail = w - r; g_mon_frac = 0.0; }
    if (!g_mon_primed) {
        if (avail < (unsigned)(g_mon_rate * 0.03f)) {
            for (unsigned i = 0; i < n; i++) out[i] = 0.0f;
            g_mon_r = r;
            return;
        }
        g_mon_primed = 1;
    }
    for (unsigned i = 0; i < n; i++) {
        if (avail < 3) { out[i] = 0.0f; g_mon_primed = 0; continue; }
        float a = g_mon[r & (MON_LEN - 1)];
        float b = g_mon[(r + 1) & (MON_LEN - 1)];
        out[i] = a + (float)g_mon_frac * (b - a);
        g_mon_frac += step;
        while (g_mon_frac >= 1.0) { g_mon_frac -= 1.0; r++; avail--; if (avail < 3) break; }
    }
    __sync_synchronize();
    g_mon_r = r;
}

static AudioUnit g_unit;
static AudioStreamBasicDescription g_fmt;
static int g_have_fmt;
static int g_song_cleared = 1;

// ---------- صيغة الصوت: تنقرأ خارج خيط الصوت وتنحفظ هنا ----------
#define FMT_SLOTS 8
typedef struct {
    AudioUnit volatile unit;
    AudioStreamBasicDescription fmt;
    volatile unsigned gen;
} FmtSlot;
static FmtSlot g_slots[FMT_SLOTS];
static volatile unsigned g_fmt_gen = 0;
static unsigned g_cur_gen = 0;

static FmtSlot *fmt_find(AudioUnit unit) {
    for (int i = 0; i < FMT_SLOTS; i++)
        if (g_slots[i].unit == unit) return &g_slots[i];
    return NULL;
}

static void fmt_forget(AudioUnit unit) {
    FmtSlot *s = fmt_find(unit);
    if (s) s->unit = NULL;
}

static FmtSlot *fmt_cache(AudioUnit unit) {
    AudioStreamBasicDescription f;
    UInt32 sz = sizeof(f);
    if (AudioUnitGetProperty(unit, kAudioUnitProperty_StreamFormat,
                             kAudioUnitScope_Output, 1, &f, &sz) != noErr) return NULL;
    FmtSlot *s = fmt_find(unit);
    if (!s) s = fmt_find(NULL);
    if (!s) s = &g_slots[0];
    s->unit = NULL;
    __sync_synchronize();
    s->fmt = f;
    s->gen = __sync_add_and_fetch(&g_fmt_gen, 1);
    __sync_synchronize();
    s->unit = unit;
    return s;
}

static OSStatus (*orig_init)(AudioUnit);
static OSStatus (*orig_uninit)(AudioUnit);
static OSStatus (*orig_dispose)(AudioComponentInstance);

static OSStatus my_init(AudioUnit unit) {
    fmt_forget(unit);
    OSStatus st = orig_init(unit);
    if (st == noErr) fmt_cache(unit);
    return st;
}
static OSStatus my_uninit(AudioUnit unit) {
    fmt_forget(unit);
    return orig_uninit(unit);
}
static OSStatus my_dispose(AudioComponentInstance unit) {
    fmt_forget(unit);
    return orig_dispose(unit);
}

static OSStatus (*orig_render)(AudioUnit, AudioUnitRenderActionFlags *,
                               const AudioTimeStamp *, UInt32, UInt32,
                               AudioBufferList *);

static void update_peak(float pk) {
    float prev = g_peak * 0.8f;
    g_peak = pk > prev ? pk : prev;
}

static int echo_enabled(void) {
    return g_level > 0 && (g_mode > 0 || g_cave || g_repeat);
}

static void process_buffer(int idx, AudioBuffer *ab, const float *mus, UInt32 mus_frames, float *voice) {
    // كتم المايك يسكت صوتي أنا وصداه فقط، والأغنية تكمل
    int mic_off = g_mic_mute_fast;
    int sil_on = !mic_off && g_sil_on;
    if (!sil_on && !g_sil_cleared[idx]) silver_clear(idx);
    if (sil_on) g_sil_cleared[idx] = 0;

    int is_float = (g_fmt.mFormatFlags & kAudioFormatFlagIsFloat) != 0;
    UInt32 bits = g_fmt.mBitsPerChannel;
    if (!((is_float && bits == 32) || (!is_float && bits == 16))) {
        if (mic_off) memset(ab->mData, 0, ab->mDataByteSize);
        return;
    }

    UInt32 bytes_per = bits / 8;
    size_t n = ab->mDataByteSize / bytes_per;
    UInt32 chans = ab->mNumberChannels ? ab->mNumberChannels : 1;

    int gn = g_gain;
    int semis = g_pitch;

    int echo_on = !mic_off && echo_enabled();
    int ps_on = !mic_off && (semis != 0) && chans == 1;
    int robot_on = !mic_off && g_robot && chans == 1;
    int mute = mic_off || (g_voice_mute && (mus != NULL || g_mplaying));
    int changed = sil_on || echo_on || ps_on || robot_on || gn != 100 || mus != NULL || mute;

    if (!changed) {
        float pk = 0.0f;
        for (size_t i = 0; i < n; i++) {
            float x = is_float ? ((float *)ab->mData)[i]
                               : ((int16_t *)ab->mData)[i] / 32768.0f;
            if (voice && (i % chans) == 0 && (i / chans) < mus_frames) voice[i / chans] = x;
            float a = x < 0 ? -x : x;
            if (a > pk) pk = a;
        }
        update_peak(pk);
        if (!g_cleared[idx]) { clear_ctx(idx); g_cleared[idx] = 1; }
        g_ps_on[idx] = 0;
        return;
    }

    if (!echo_on) {
        if (!g_cleared[idx]) { clear_ctx(idx); g_cleared[idx] = 1; }
    } else {
        g_cleared[idx] = 0;
    }

    PitchShifter *ps = &g_ps[idx];
    if (ps_on) {
        if (!g_ps_on[idx]) { memset(ps, 0, sizeof(*ps)); g_ps_on[idx] = 1; }
    } else {
        g_ps_on[idx] = 0;
    }

    float rate = (float)g_fmt.mSampleRate;
    if (rate < 8000.0f) rate = 48000.0f;

    float gain = (float)gn / 100.0f;
    float ratio = powf(2.0f, (float)semis / 12.0f);
    float rstep = 6.2831853f * 70.0f / rate;

    EchoParams P;
    if (echo_on) echo_params(&P, rate, chans);
    EchoCtx *ctx = &g_ctx[idx];

    // الشدة تحدد كمية الإرسال، والمضخّم شريط مستقل يضرب الإرسال.
    // الخرج ثابت، فلو نزلت الشدة يبقى الذيل الموجود يتكرر بنفس صوته ويخبو طبيعي.
    EchoParams SP;
    SilverX SX;
    float sil_send = 0.0f;
    if (sil_on) {
        silver_params(&SP, &SX, rate, chans);
        sil_send = silver_send();
    }

    float pk = 0.0f;
    UInt32 ch = 0;
    size_t fi = 0;
    for (size_t i = 0; i < n; i++) {
        float x = is_float ? ((float *)ab->mData)[i]
                           : ((int16_t *)ab->mData)[i] / 32768.0f;
        float y = mute ? 0.0f : x;

        if (ps_on) y = ps_process(ps, y, ratio);

        if (robot_on) {
            y *= 1.4f * sinf(g_robot_phase);
            g_robot_phase += rstep;
            if (g_robot_phase > 6.2831853f) g_robot_phase -= 6.2831853f;
        }

        if (echo_on) y = y + echo_run(ctx, y, &P) * P.wet_gain;
        if (sil_on) y = y + silver_run(idx, y * sil_send, &SP, &SX);

        y = soft_limit(y * gain);
        if (voice && ch == 0 && fi < mus_frames) voice[fi] = y;

        float a = y < 0 ? -y : y;
        if (a > pk) pk = a;

        if (mus && !g_song_private && fi < mus_frames) y = soft_limit(y + mus[fi]);

        if (is_float) ((float *)ab->mData)[i] = y;
        else          ((int16_t *)ab->mData)[i] = (int16_t)(y * 32767.0f);

        if (++ch >= chans) { ch = 0; fi++; }
    }
    update_peak(pk);
}

static OSStatus my_render(AudioUnit unit, AudioUnitRenderActionFlags *flags,
                          const AudioTimeStamp *ts, UInt32 bus,
                          UInt32 frames, AudioBufferList *io) {
    OSStatus st = orig_render(unit, flags, ts, bus, frames, io);
    if (st != noErr || bus != 1 || io == NULL) return st;

    // نقرأ الصيغة من المخزن. السؤال المباشر يصير مرة وحدة فقط
    // كاحتياط لو الوحدة تهيأت قبل تركيب الاعتراض.
    FmtSlot *slot = fmt_find(unit);
    if (!slot) slot = fmt_cache(unit);
    if (!slot) return st;

    if (!g_have_fmt || g_unit != unit || g_cur_gen != slot->gen) {
        g_fmt = slot->fmt;
        g_unit = unit;
        g_cur_gen = slot->gen;
        g_have_fmt = 1;
        g_reset_req = 1;
    }

    if (g_reset_req) {
        g_reset_req = 0;
        reset_all_now();
    }

    float rate = (float)g_fmt.mSampleRate;
    if (rate < 8000.0f) rate = 48000.0f;

    g_render_count++;

    int mus_on = music_generate(g_mtmp, frames, rate);
    int have_song = 0;
    if (frames <= MUSIC_TMP) {
        int s_echo = echo_enabled() && g_song_echo;
        int sil_song = g_sil_on && g_song_echo;       // الأغنية تمر على الصدى الفضي
        if (!sil_song && !g_sil_cleared[SIL_SONG]) silver_clear(SIL_SONG);
        if (mus_on) g_stail = (sil_song ? silver_t60() : 8.0f) * rate;
        if (!s_echo && !sil_song) g_stail = mus_on ? g_stail : 0.0f;
        if (mus_on || g_stail > 0.0f) {
            if (s_echo) {
                EchoParams SP;
                echo_params(&SP, rate, 1);
                EchoCtx *sc = &g_ctx[SONG_CTX];
                g_song_cleared = 0;
                for (UInt32 i = 0; i < frames; i++) {
                    float s = mus_on ? g_mtmp[i] : 0.0f;
                    g_sout[i] = soft_limit(s + echo_run(sc, s, &SP) * SP.wet_gain);
                }
            } else {
                for (UInt32 i = 0; i < frames; i++) g_sout[i] = mus_on ? g_mtmp[i] : 0.0f;
            }
            if (sil_song) {
                EchoParams SSP;
                SilverX SSX;
                silver_params(&SSP, &SSX, rate, 1);
                float send = silver_send();
                g_sil_cleared[SIL_SONG] = 0;
                for (UInt32 i = 0; i < frames; i++)
                    g_sout[i] = soft_limit(g_sout[i] + silver_run(SIL_SONG, g_sout[i] * send, &SSP, &SSX));
            }
            if (!mus_on) g_stail -= (float)frames;
            have_song = 1;
        } else if (!g_song_cleared) {
            clear_ctx(SONG_CTX);
            g_song_cleared = 1;
        }
    }

    int self_on = g_selfmon && frames <= MUSIC_TMP;
    if (self_on) memset(g_voice, 0, frames * sizeof(float));
    for (UInt32 b = 0; b < io->mNumberBuffers && b < MAX_BUFS; b++) {
        if (io->mBuffers[b].mData)
            process_buffer((int)b, &io->mBuffers[b], (have_song && !g_song_private) ? g_sout : NULL, frames,
                           (b == 0 && self_on) ? g_voice : NULL);
    }

    if (frames <= MUSIC_TMP && (g_monitor || self_on || g_song_private)) {
        float sv = (float)g_mon_vol / 100.0f;
        float vv = (float)g_selfmon_vol / 100.0f;
        int song_mon = (g_monitor || g_song_private) && have_song;
        for (UInt32 i = 0; i < frames; i++) {
            float m = 0.0f;
            if (song_mon) m += g_sout[i] * sv;
            if (self_on)  m += g_voice[i] * vv;
            g_smix[i] = soft_limit(m);
        }
        mon_write(g_smix, frames, rate, 1.0f);
    }
    return st;
}

__attribute__((constructor))
static void init(void) {
    for (int i = 0; i <= 1024; i++) {
        float s = sinf(3.14159265f * (float)i / 1024.0f);
        g_win[i] = s * s;
    }
    struct rebinding r[] = {
        { "AudioUnitRender", (void *)my_render, (void **)&orig_render },
        { "AudioUnitInitialize", (void *)my_init, (void **)&orig_init },
        { "AudioUnitUninitialize", (void *)my_uninit, (void **)&orig_uninit },
        { "AudioComponentInstanceDispose", (void *)my_dispose, (void **)&orig_dispose },
    };
    rebind_symbols(r, sizeof(r) / sizeof(r[0]));
}
