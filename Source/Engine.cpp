#include "Engine.h"
#include <algorithm>
#include <cstring>

namespace ebm
{
static constexpr double PI = 3.14159265358979323846;
static const float VL[NV]   = { .95f, .7f, .65f, .45f, .38f, .3f, .6f, .32f, .4f };
static const float VPAN[NV] = { 0, 0, .06f, .22f, -.18f, .35f, -.28f, .32f, -.3f };
static const float VRS[NV]  = { .08f, .8f, .9f, .5f, .8f, .6f, .6f, .6f, .8f };
static const float VES[NV]  = { 0, .35f, .45f, .15f, .2f, .25f, .3f, .4f, .6f };
static const float RATES[7] = { 16, 8, 4, 2, 1, .5f, .25f };
static const float RINGHZ[7] = { 30, 55, 110, 220, 440, 660, 880 };
static const float EDIV[8] = { .25f, 1.f / 3, .5f, .75f, 2.f / 3, 1, 1.5f, 2 };
struct EStyle { float lp, hp, sat, wob, fb; int pp, bits; };
static const EStyle ESTY[6] = { { 3200, 220, .6f, .0012f, 1, 0, 16 }, { 1700, 380, .8f, .0018f, 1.12f, 0, 16 }, { 6500, 150, .2f, 0, 1, 1, 16 },
                                { 5000, 120, .4f, .0004f, .18f, 0, 16 }, { 16000, 40, 0, 0, 1, 0, 16 }, { 2600, 450, .5f, .0008f, .95f, 0, 7 } };
struct RevType { float t, pd, lp0, dr, att, hp; int ner; float er[5][2]; bool spring; };
static const RevType REV[6] = {
    { .9f, .004f, .55f, 1.6f, 0, 160, 5, { { 7, .6f }, { 11, .45f }, { 17, .4f }, { 23, .3f }, { 31, .25f } }, false },
    { 2.4f, 0, .85f, .45f, .002f, 200, 0, {}, false },
    { 3.4f, .028f, .5f, 1.2f, .06f, 140, 4, { { 12, .3f }, { 19, .25f }, { 29, .2f }, { 41, .15f } }, false },
    { 2.2f, .006f, .45f, .8f, 0, 320, 0, {}, true },
    { 1.5f, .012f, .5f, 1.1f, .01f, 150, 4, { { 9, .4f }, { 15, .35f }, { 24, .28f }, { 33, .22f } }, false },
    { 6.f, .04f, .35f, .6f, .25f, 120, 0, {}, false } };

Snapshot::Snapshot()
{
    for (int i = 0; i < NV; ++i) { P[i].l = VL[i]; P[i].pan = VPAN[i]; P[i].rv = VRS[i]; P[i].ec = VES[i]; }
}

//============================================================================== Biquad (WebAudio formulas)
void Biquad::set (Type t, double f, double q, double gainDb, double sr)
{
    type = t; const double nyq = sr * .5; double fn = f / nyq;
    if (fn >= 1) { if (t == LP || t == AP) { b0 = 1; b1 = b2 = a1 = a2 = 0; return; } if (t == HP || t == BP) { b0 = b1 = b2 = a1 = a2 = 0; return; } fn = .9999; }
    if (fn <= 0) { if (t == HP || t == AP) { b0 = 1; b1 = b2 = a1 = a2 = 0; return; } b0 = b1 = b2 = a1 = a2 = 0; return; }
    const double w0 = PI * fn, cs = std::cos (w0), sn = std::sin (w0);
    double B0, B1, B2, A0, A1, A2;
    if (t == LP || t == HP)
    {
        const double alpha = sn / (2 * std::pow (10.0, q / 20.0));
        if (t == LP) { B0 = (1 - cs) / 2; B1 = 1 - cs; B2 = (1 - cs) / 2; }
        else { B0 = (1 + cs) / 2; B1 = -(1 + cs); B2 = (1 + cs) / 2; }
        A0 = 1 + alpha; A1 = -2 * cs; A2 = 1 - alpha;
    }
    else if (t == BP || t == AP)
    {
        const double alpha = sn / (2 * std::max (q, 1e-4));
        if (t == BP) { B0 = alpha; B1 = 0; B2 = -alpha; }
        else { B0 = 1 - alpha; B1 = -2 * cs; B2 = 1 + alpha; }
        A0 = 1 + alpha; A1 = -2 * cs; A2 = 1 - alpha;
    }
    else // lowshelf, S = 1
    {
        const double A = std::pow (10.0, gainDb / 40.0), alS = sn / 2 * std::sqrt ((A + 1 / A) * (1.0 - 1) + 2), sA = 2 * std::sqrt (A) * alS;
        B0 = A * ((A + 1) - (A - 1) * cs + sA); B1 = 2 * A * ((A - 1) - (A + 1) * cs); B2 = A * ((A + 1) - (A - 1) * cs - sA);
        A0 = (A + 1) + (A - 1) * cs + sA; A1 = -2 * ((A - 1) + (A + 1) * cs); A2 = (A + 1) + (A - 1) * cs - sA;
    }
    b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
}

void Shaper2x::init (double sr, int ord)
{
    order = ord; const double s2 = sr * 2, fc = std::min (sr * .45, 20000.0);
    static const double q8[4] = { -5.852, -4.418, -0.915, 8.175 }, q4[2] = { -5.332, 2.323 };   // Q in dB (Butterworth 8th / 4th order)
    for (int i = 0; i < 4; ++i) { const double q = ord == 8 ? q8[i] : q4[std::min (i, 1)]; u[i].set (Biquad::LP, fc, q, 0, s2); d[i].set (Biquad::LP, fc, q, 0, s2); u[i].reset(); d[i].reset(); }
}

//============================================================================== Compressor
float Compressor::slopeAt (float x, float k) const
{
    if (x < linThr) return 1;
    auto kc = [&] (float v) { return v < linThr ? v : linThr + (1 - std::exp (-k * (v - linThr))) / k; };
    const float x2 = x * 1.001f, xdb = 20 * std::log10 (x), x2db = 20 * std::log10 (x2), ydb = 20 * std::log10 (kc (x)), y2db = 20 * std::log10 (kc (x2));
    return (y2db - ydb) / (x2db - xdb);
}
void Compressor::divisionUpdate()
{
    const float desired = std::clamp (detAvg, 1e-6f, 1.f); scaledDesired = std::asin (desired) / 1.57079633f;
    const bool releasing = scaledDesired > gain; float diff = 20.f * std::log10 (gain / std::max (scaledDesired, 1e-9f));
    if (releasing)
    {
        maxAttDiff = -1; if (! std::isfinite (diff)) diff = -1;
        float x = std::clamp (diff, -12.f, 0.f); x = .25f * (x + 12);
        const float x2 = x * x, x3 = x2 * x, x4 = x2 * x2, rf = kA + kB * x + kC * x2 + kD * x3 + kE * x4;
        envRate = std::pow (10.f, (5.f / std::max (rf, 1.f)) / 20.f);
    }
    else
    {
        if (! std::isfinite (diff)) diff = 1;
        if (maxAttDiff == -1 || maxAttDiff < diff) maxAttDiff = diff;
        const float eff = std::max (.5f, maxAttDiff); envRate = 1 - std::pow (.25f / eff, 1.f / attackFrames);
    }
}
void Compressor::setup (double sr, float t, float r, float k, float att, float rel)
{
    thrDb = t; kneeDb = k; ratio = r; linThr = std::pow (10.f, t / 20); slope = 1 / r;
    float minK = .1f, maxK = 10000, kk = 5; const float x = std::pow (10.f, (t + k) / 20);
    for (int i = 0; i < 15; ++i) { if (slopeAt (x, kk) < slope) maxK = kk; else minK = kk; kk = std::sqrt (minK * maxK); }
    K = kk; kneeThrDb = t + k; kneeThr = std::pow (10.f, kneeThrDb / 20); ykneeDb = 20 * std::log10 (kneeCurve (kneeThr));
    attackFrames = (float) (std::max (.001f, att) * sr); satReleaseFrames = (float) (.0025 * sr);
    { const float rf = (float) (sr * rel), y1 = rf * .09f, y2 = rf * .16f, y3 = rf * .42f, y4 = rf * .98f;
      kA = .9999999999999998f * y1 + 1.8432219684323923e-16f * y2 - 1.9373394351676423e-16f * y3 + 8.824516011816245e-18f * y4;
      kB = -1.5788320352845888f * y1 + 2.3305837032074286f * y2 - .9141194204840429f * y3 + .1623677525612032f * y4;
      kC = .5334142869106424f * y1 - 1.272736789213631f * y2 + .9258856042207512f * y3 - .18656310191776226f * y4;
      kD = .08783463138207234f * y1 - .1694162967925622f * y2 + .08588057951595272f * y3 - .00429891410546283f * y4;
      kE = -.042416883008123074f * y1 + .1115693827987602f * y2 - .09764676325265872f * y3 + .028494263462021576f * y4; }
    detAvg = 1; gain = 1; maxAttDiff = -1; envRate = 1; scaledDesired = 1; div = 0;
    dly = std::max (1, (int) (0.006 * sr)); dl[0].assign ((size_t) dly, 0.f); dl[1].assign ((size_t) dly, 0.f); w = 0;
    makeup = ratio <= 1.0001f ? 1.f : std::pow (1.f / saturate (1.f), .6f);
}

//============================================================================== Convolution reverb (same IR generator as the browser)
ConvReverb::ConvReverb (double sr, int t, float dk, unsigned seed) : type (t), decay (dk)
{
    std::mt19937 g (seed); std::uniform_real_distribution<float> u (-1.f, 1.f);
    const RevType& T = REV[std::clamp (t, 0, 5)];
    const double len = std::min (9.0, (double) T.t * dk); const int pd = (int) std::lround (sr * T.pd), n = pd + (int) std::lround (sr * len);
    std::vector<float> ir[2]; double pw = 0;
    for (int ch = 0; ch < 2; ++ch)
    {
        auto& d = ir[ch]; d.assign ((size_t) n, 0.f); double y = 0;
        for (int i = pd; i < n; ++i)
        {
            const double tt = (i - pd) / sr, env = std::exp (-6.9 * tt / len) * (T.att > 0 ? std::min (1.0, tt / T.att) : 1.0);
            const double k = std::max (.03, std::min (1.0, T.lp0 * std::exp (-tt * T.dr)));
            y += k * (u (g) - y); d[(size_t) i] = (float) (y * env * (T.spring ? .45 : 1));
        }
        for (int e = 0; e < T.ner; ++e) { const int k = pd + (int) std::lround (sr * T.er[e][0] / 1000 * (ch ? 1.07 : 1)); if (k < n) d[(size_t) k] += T.er[e][1] * (u (g) < 0 ? -1.f : 1.f); }
        if (T.spring)
        {
            const double iv = .029 + ch * .0023; const int cl = (int) std::lround (sr * .013);
            for (double t0 = 0; t0 < len; t0 += iv)
            {
                const double a = .9 * std::exp (-6.9 * t0 / len); const int s0 = pd + (int) std::lround (sr * t0); double ph = 0;
                for (int j = 0; j < cl && s0 + j < n; ++j) { const double f = 2800 * std::pow (350.0 / 2800, (double) j / cl); ph += 2 * PI * f / sr; d[(size_t) (s0 + j)] += (float) (a * std::sin (ph) * std::sin (PI * j / cl)); }
            }
        }
        for (float v : d) pw += (double) v * v;
    }
    // Chromium ConvolverNode normalisation
    double power = std::sqrt (pw / (2.0 * std::max (1, n))); power = std::max (power, 0.000125);
    const float scale = (float) (1.0 / power * std::pow (10.0, -58.0 * .05) * (44100.0 / sr));
    headS.init (HEAD_B, ir, 0, std::min (n, SPLIT), scale);
    if (n > SPLIT) tailS.init (TAIL_B, ir, SPLIT, n - SPLIT, scale);
}

void ConvStage::init (int blockSize, const std::vector<float>* ir, int offset, int length, float scale)
{
    B = blockSize; N = 2 * B; NB = B + 1; bits = 0; while ((1 << bits) < N) ++bits;
    rev.resize ((size_t) N); for (int i = 0; i < N; ++i) { int r = 0; for (int b = 0, x = i; b < bits; ++b, x >>= 1) r = (r << 1) | (x & 1); rev[(size_t) i] = r; }
    wr.resize ((size_t) N / 2); wi.resize ((size_t) N / 2); for (int i = 0; i < N / 2; ++i) { wr[(size_t) i] = (float) std::cos (2 * PI * i / N); wi[(size_t) i] = (float) -std::sin (2 * PI * i / N); }
    re.assign ((size_t) N, 0.f); im.assign ((size_t) N, 0.f); aLr.assign ((size_t) NB, 0.f); aLi = aLr; aRr = aLr; aRi = aLr;
    parts = length > 0 ? (length + B - 1) / B : 0;
    for (int ch = 0; ch < 2; ++ch)
    {
        hRe[ch].assign ((size_t) std::max (1, parts) * NB, 0.f); hIm[ch] = hRe[ch]; xRe[ch] = hRe[ch]; xIm[ch] = hRe[ch];
        for (int p = 0; p < parts; ++p)
        {
            std::fill (re.begin(), re.end(), 0.f); std::fill (im.begin(), im.end(), 0.f);
            for (int i = 0; i < B; ++i) { const int s = p * B + i; if (s < length) re[(size_t) i] = ir[ch][(size_t) (offset + s)] * scale; }
            fft (false);
            for (int k = 0; k < NB; ++k) { hRe[ch][(size_t) (p * NB + k)] = re[(size_t) k]; hIm[ch][(size_t) (p * NB + k)] = im[(size_t) k]; }
        }
    }
    prevL.assign ((size_t) B, 0.f); prevR = prevL; curL = prevL; curR = prevL; outL = prevL; outR = prevL; pos = 0; head = 0;
}

void ConvStage::fft (bool inverse)
{
    for (int i = 0; i < N; ++i) { const int j = rev[(size_t) i]; if (i < j) { std::swap (re[(size_t) i], re[(size_t) j]); std::swap (im[(size_t) i], im[(size_t) j]); } }
    for (int len = 2; len <= N; len <<= 1)
    {
        const int half = len >> 1, step = N / len;
        for (int i = 0; i < N; i += len)
            for (int j = 0; j < half; ++j)
            {
                const float cr = wr[(size_t) (j * step)], ci = inverse ? -wi[(size_t) (j * step)] : wi[(size_t) (j * step)];
                const size_t a = (size_t) (i + j), b = (size_t) (i + j + half);
                const float vr = re[b] * cr - im[b] * ci, vi = re[b] * ci + im[b] * cr;
                re[b] = re[a] - vr; im[b] = im[a] - vi; re[a] += vr; im[a] += vi;
            }
    }
}

void ConvStage::push (float inL, float inR, float& oL, float& oR)
{
    if (! parts) { oL = oR = 0; return; }
    curL[(size_t) pos] = inL; curR[(size_t) pos] = inR; oL = outL[(size_t) pos]; oR = outR[(size_t) pos];
    if (++pos == B) { block(); pos = 0; }
}

void ConvStage::block()
{
    for (int i = 0; i < B; ++i) { re[(size_t) i] = prevL[(size_t) i]; im[(size_t) i] = prevR[(size_t) i]; re[(size_t) (i + B)] = curL[(size_t) i]; im[(size_t) (i + B)] = curR[(size_t) i]; }
    std::copy (curL.begin(), curL.end(), prevL.begin()); std::copy (curR.begin(), curR.end(), prevR.begin());
    fft (false);
    head = (head + 1) % parts;
    float* XLr = &xRe[0][(size_t) head * NB]; float* XLi = &xIm[0][(size_t) head * NB]; float* XRr = &xRe[1][(size_t) head * NB]; float* XRi = &xIm[1][(size_t) head * NB];
    for (int k = 0; k < NB; ++k)
    {
        const int m = (N - k) & (N - 1); const float a = re[(size_t) k], b = im[(size_t) k], c = re[(size_t) m], d = im[(size_t) m];
        XLr[k] = (a + c) * .5f; XLi[k] = (b - d) * .5f; XRr[k] = (b + d) * .5f; XRi[k] = -(a - c) * .5f;
    }
    std::fill (aLr.begin(), aLr.end(), 0.f); std::fill (aLi.begin(), aLi.end(), 0.f); std::fill (aRr.begin(), aRr.end(), 0.f); std::fill (aRi.begin(), aRi.end(), 0.f);
    float *yLr = aLr.data(), *yLi = aLi.data(), *yRr = aRr.data(), *yRi = aRi.data();
    for (int p = 0; p < parts; ++p)
    {
        const int slot = (head - p + parts) % parts;
        const float *xl = &xRe[0][(size_t) slot * NB], *xli = &xIm[0][(size_t) slot * NB], *xr = &xRe[1][(size_t) slot * NB], *xri = &xIm[1][(size_t) slot * NB];
        const float *hl = &hRe[0][(size_t) p * NB], *hli = &hIm[0][(size_t) p * NB], *hr = &hRe[1][(size_t) p * NB], *hri = &hIm[1][(size_t) p * NB];
        for (int k = 0; k < NB; ++k)
        {
            yLr[k] += xl[k] * hl[k] - xli[k] * hli[k]; yLi[k] += xl[k] * hli[k] + xli[k] * hl[k];
            yRr[k] += xr[k] * hr[k] - xri[k] * hri[k]; yRi[k] += xr[k] * hri[k] + xri[k] * hr[k];
        }
    }
    for (int k = 0; k < NB; ++k) { re[(size_t) k] = yLr[k] - yRi[k]; im[(size_t) k] = yLi[k] + yRr[k]; }
    for (int k = NB; k < N; ++k) { const int m = N - k; re[(size_t) k] = yLr[m] + yRi[m]; im[(size_t) k] = -yLi[m] + yRr[m]; }
    fft (true);
    const float inv = 1.f / N;
    for (int i = 0; i < B; ++i) { outL[(size_t) i] = re[(size_t) (i + B)] * inv; outR[(size_t) i] = im[(size_t) (i + B)] * inv; }
}

//============================================================================== Engine
Engine::Engine() {}
Engine::~Engine() { delete reverb.exchange (nullptr); }

void Engine::prepare (double sampleRate, int maxBlock)
{
    sr = sampleRate; maxN = std::max (32, maxBlock);
    for (auto& v : vbuf) v.assign ((size_t) maxN, 0.f);
    for (int g = 0; g < 3; ++g) { gL[g].assign ((size_t) maxN, 0.f); gR[g].assign ((size_t) maxN, 0.f); }
    rvL.assign ((size_t) maxN, 0.f); rvR.assign ((size_t) maxN, 0.f); ecL.assign ((size_t) maxN, 0.f); ecR.assign ((size_t) maxN, 0.f);
    for (auto& v : vc) { v.sh.init (sr, 4); v.lastTone = -1; }
    for (int g = 0; g < 3; ++g) for (int c = 0; c < 2; ++c) grpS[g][c].init (sr, 8);
    alignD = std::max (1, (int) (0.006 * sr)); alignL.init (alignD + 2); alignR.init (alignD + 2);
    smash.setup (sr, -45, 20, 0, .002f, .09f); glue.setup (sr, -14, 3, 6, .005f, .12f); lim.setup (sr, -2, 20, 2, .001f, .05f);
    for (int c = 0; c < 2; ++c)
    {
        phFbD[c].init (256); flD[c].init ((int) (.06 * sr)); viD[c].init ((int) (.06 * sr)); wowD[c].init ((int) (.12 * sr));
        static const float base[4] = { 200, 520, 1100, 2400 };
        for (int i = 0; i < 4; ++i) { ap[c][i].set (Biquad::AP, base[i], .7, 0, sr); ap[c][i].reset(); }
    }
    chX.init ((int) (.12 * sr)); chY.init ((int) (.12 * sr));
    eL.d.init ((int) (3.2 * sr)); eR.d.init ((int) (3.2 * sr));
    for (auto& b : bed)
    {
        b.hh.set (Biquad::HP, 1800, 1, 0, sr); b.hl.set (Biquad::LP, 12000, 1, 0, sr); b.sb.set (Biquad::BP, 2200, .5, 0, sr);
        b.rl.set (Biquad::LP, 45, 1, 0, sr); b.chp.set (Biquad::HP, 350, 1, 0, sr);
    }
    for (auto& h : hits) h.active = false;
    kSm30 = (float) std::exp (-1.0 / (.03 * sr)); kSm20 = (float) std::exp (-1.0 / (.02 * sr));
    first = true; now = 0; internalPpq = 0; pumpG = 1; pumpEvents.clear(); pumpEvents.reserve (512);
    if (! reverb.load()) delete reverb.exchange (new ConvReverb (sr, snap.S.rtype, snap.S.rdecay, 7));
}

bool Engine::playable (int i) const
{
    bool any = false; for (auto& p : snap.P) any = any || p.so;
    return any ? (snap.P[i].so && ! snap.P[i].m) : ! snap.P[i].m;
}

int Engine::bankAt (int64_t bar) const
{
    if (! snap.S.chain) return std::clamp (snap.S.pat, 0, 3);
    int l[4], n = 0;
    for (int b = 0; b < 4; ++b) { bool has = false; for (int i = 0; i < NV && ! has; ++i) for (int s = 0; s < 16; ++s) if (snap.B[b][i][s]) { has = true; break; } if (has) l[n++] = b; }
    if (! n) return std::clamp (snap.S.pat, 0, 3);
    return l[bar % n];
}

void Engine::trigger (int voice, float vel, int off) { if (voice >= 0 && voice < NV) startHit (voice, now + std::max (0, off), std::clamp (vel, .05f, 1.f)); }

void Engine::startHit (int voice, int64_t at, float vel)
{
    int slot = -1; float oldest = -1;
    for (int i = 0; i < MAX_HITS; ++i) { if (! hits[(size_t) i].active) { slot = i; break; } const float age = (float) (now - hits[(size_t) i].start); if (age > oldest) { oldest = age; slot = i; } }
    Hit& h = hits[(size_t) slot]; h = Hit(); h.active = true; h.voice = voice; h.start = at; h.vel = vel; h.nf = rnd01(); h.nn = rnd();
    const VoiceParams& p = snap.P[voice]; const float k = std::pow (2.f, p.t / 12.f); h.k = k; h.d = p.d; const float v = vel;
    auto eg = [] (Ramp& r, float pk, float dec) { r.set (0, 1e-4f); r.exr (.002f, pk); r.exr (std::max (dec, .0021f), 1e-4f); };
    switch (voice)
    {
        case 0: { const float f = 48 * k, d = .5f * p.d; h.r[0].set (0, 6 * f); h.r[0].exr (.025f, 1.4f * f); h.r[0].exr (.14f, f); eg (h.r[1], v, d); eg (h.r[2], .3f * v, .009f);
                  h.f1.set (Biquad::HP, 2500, 1, 0, sr); h.stopOsc = d + .02f; h.stopNoise = .012f; h.end = h.stopOsc + .02f; break; }
        case 1: { const float d = p.d; h.r[0].set (0, 180 * k * 1.15f); h.r[0].exr (.03f, 180 * k); h.r[1].set (0, 330 * k * 1.15f); h.r[1].exr (.03f, 330 * k);
                  eg (h.r[2], .55f * v, .11f * d); eg (h.r[3], .35f * v, .11f * d); eg (h.r[4], .8f * v, .22f * d); h.f1.set (Biquad::HP, 1600 * k, 1, 0, sr);
                  h.stopOsc = .15f * d; h.stopNoise = .3f * d; h.end = std::max (h.stopOsc, h.stopNoise) + .03f; break; }
        case 2: { const float d = p.d, pk = 2.4f * v; h.f1.set (Biquad::BP, 1150 * k, 1.1, 0, sr); Ramp& r = h.r[0]; r.set (0, 1e-4f);
                  for (int i = 0; i < 3; ++i) { const float u = i * .011f; r.set (u, pk); r.exr (u + .009f, .08f * pk); }
                  r.set (.033f, pk); r.exr (.033f + .25f * d, 1e-4f); h.stopNoise = .3f * d + .06f; h.end = std::max (h.stopNoise, .033f + .25f * d) + .03f; break; }
        case 3: case 4:
        {
            if (voice == 3 && lastOh >= 0 && hits[(size_t) lastOh].active && hits[(size_t) lastOh].voice == 4)
            { Hit& o = hits[(size_t) lastOh]; const float rel = (float) ((at - o.start) / sr); if (rel >= 0 && rel < o.chokeAt) o.chokeAt = rel; }
            const float dec = voice == 3 ? .055f * p.d : .42f * p.d; static const float rr[6] = { 2, 3, 4.16f, 5.43f, 6.79f, 8.21f };
            for (int i = 0; i < 6; ++i) h.fr[i] = 40 * rr[i] * k;
            h.f1.set (Biquad::BP, 10000, .7, 0, sr); h.f2.set (Biquad::HP, 7000, 1, 0, sr); eg (h.r[0], 1.8f * v, dec);
            h.stopOsc = dec + .05f; h.end = h.stopOsc + .02f; if (voice == 4) lastOh = slot; break;
        }
        case 5: { const float d = .09f * p.d; h.f1.set (Biquad::BP, 6500 * k, 1.2, 0, sr); h.r[0].set (0, 1e-4f); h.r[0].exr (.018f, 1.8f * v); h.r[0].exr (.018f + d, 1e-4f);
                  h.stopNoise = d + .03f; h.end = .018f + d + .05f; break; }
        case 6: { const float f = 105 * k, d = .32f * p.d; h.r[0].set (0, 1.6f * f); h.r[0].exr (.07f, f); eg (h.r[1], v, d); h.stopOsc = d + .02f; h.end = h.stopOsc + .01f; break; }
        case 7: { const float d = std::max (.03f, .3f * p.d); h.fr[0] = 540 * k; h.fr[1] = 800 * k; h.f1.set (Biquad::BP, 1000 * k, 1.4, 0, sr);
                  h.r[0].set (0, 1e-4f); h.r[0].exr (.002f, v); h.r[0].exr (.02f, .35f * v); h.r[0].exr (d, 1e-4f); h.stopOsc = d + .05f; h.end = h.stopOsc + .02f; break; }
        case 8: { const float d = .16f * p.d; h.r[0].set (0, 2600 * k); h.r[0].exr (.9f * d, 70 * k); eg (h.r[1], .8f * v, d); h.stopOsc = d + .02f; h.end = h.stopOsc + .01f; break; }
        default: break;
    }
}

static inline float blep (double t, double dt)
{
    if (t < dt) { t /= dt; return (float) (t + t - t * t - 1); }
    if (t > 1 - dt) { t = (t - 1) / dt; return (float) (t * t + t + t + 1); }
    return 0;
}
static inline float sq (double& ph, double inc)
{
    float v = ph < .5 ? 1.f : -1.f; v += blep (ph, inc); double p2 = ph + .5; if (p2 >= 1) p2 -= 1; v -= blep (p2, inc);
    ph += inc; if (ph >= 1) ph -= 1; return v * .94f;
}

float Engine::renderHit (Hit& h, float t)
{
    const double isr = 1.0 / sr;
    auto noise = [&] () { const float cur = h.nn; h.nn = rnd(); return cur * (1 - h.nf) + h.nn * h.nf; };
    switch (h.voice)
    {
        case 0: { float o = 0; if (t < h.stopOsc) { o = (float) std::sin (2 * PI * h.ph[0]) * h.r[1].at (t); h.ph[0] += h.r[0].at (t) * isr; if (h.ph[0] >= 1) h.ph[0] -= 1; }
                  float nz = t < h.stopNoise ? noise() : 0.f; return o + h.f1.proc (nz) * h.r[2].at (t); }
        case 1: { float o = 0;
                  if (t < h.stopOsc) for (int j = 0; j < 2; ++j) { const float tri = 4.f * (float) std::fabs (h.ph[j] - .5) - 1.f; o += tri * h.r[2 + j].at (t); h.ph[j] += h.r[j].at (t) * isr; if (h.ph[j] >= 1) h.ph[j] -= 1; }
                  float nz = t < h.stopNoise ? noise() : 0.f; return o + h.f1.proc (nz) * h.r[4].at (t); }
        case 2: { float nz = t < h.stopNoise ? noise() : 0.f; return h.f1.proc (nz) * h.r[0].at (t); }
        case 3: case 4:
        {
            float m = 0; if (t < h.stopOsc) for (int i = 0; i < 6; ++i) m += sq (h.ph[i], h.fr[i] * isr);
            float y = h.f2.proc (h.f1.proc (m * .22f)) * h.r[0].at (t);
            if (h.voice == 4 && t >= h.chokeAt) y *= std::exp (-(t - h.chokeAt) / .006f);
            return y;
        }
        case 5: { float nz = t < h.stopNoise ? noise() : 0.f; return h.f1.proc (nz) * h.r[0].at (t); }
        case 6: { if (t >= h.stopOsc) return 0; float o = (float) std::sin (2 * PI * h.ph[0]) * h.r[1].at (t); h.ph[0] += h.r[0].at (t) * isr; if (h.ph[0] >= 1) h.ph[0] -= 1; return o; }
        case 7: { float m = 0; if (t < h.stopOsc) { m = sq (h.ph[0], h.fr[0] * isr) + sq (h.ph[1], h.fr[1] * isr); } return h.f1.proc (m * .5f) * h.r[0].at (t); }
        case 8: { if (t >= h.stopOsc) return 0; float o = (float) std::sin (2 * PI * h.ph[0]) * h.r[1].at (t); h.ph[0] += h.r[0].at (t) * isr; if (h.ph[0] >= 1) h.ph[0] -= 1; return o; }
        default: return 0;
    }
}

void Engine::playStep (int s, int64_t at, int bank, double bpm)
{
    const MasterParams& S = snap.S; const double sd = 60.0 / bpm / 4; const float lo = 1 - .45f * S.acc; const bool fill = snap.fill, drop = snap.drop;
    auto hit = [&] (int i) {
        int x = snap.B[bank][i][s];
        if (fill) { if (i == 1) x = s >= 8 ? 2 : 1; else if (i == 6) x = s >= 12 ? 2 : 0; else if (i == 0) x = s == 0 ? 2 : 0; else if (i == 2) x = 0; }
        if (drop && (i == 0 || i == 1 || i == 2 || i == 6)) x = 0;
        return x;
    };
    if (S.pump > 0 && hit (0) && playable (0)) { pumpEvents.push_back ({ at, (float) sd }); }
    for (int i = 0; i < NV; ++i)
    {
        const int x = hit (i); if (! x || ! playable (i)) continue;
        if (! fill && rnd01() > snap.P[i].ch) continue;
        int64_t tt = at + (int64_t) std::llround ((S.hum > 0 ? rnd() * S.hum * .012 : 0) * sr); if (tt < now) tt = now;
        float vel = (x == 2 ? 1.f : lo) * (1 - S.hum * .25f * rnd01()); if (fill && i == 1) vel *= .35f + .65f * s / 15.f;
        startHit (i, tt, std::max (.05f, vel));
    }
}

void Engine::updateControls (double bpm)
{
    const MasterParams& S = snap.S; const float w = S.warm;
    sOut.t = 1.12f * S.vol * S.vol;
    sRev.t = 1.6f * (float) std::sin (S.space * PI / 2); sDry.t = S.space < .5f ? 1.f : (float) std::cos ((S.space - .5f) * PI);
    sSmW.t = S.smash * 3; sEcho.t = S.echo * 1.1f; sGate.t = S.echoOn ? 1.f : 0.f;
    sMWet.t = S.modOn ? (float) std::sin (S.mmix * PI / 2) : 0.f; sMDry.t = S.modOn ? (float) std::cos (S.mmix * PI / 2) : 1.f;
    sTapePre.t = 1 + w * 1.5f; sTapePost.t = 1 / (1 + w * .9f); sBump.t = w * 3.5f;
    const float f = S.filter; sFlp.t = f < 0 ? 20000.f * std::pow (160.f / 20000.f, -f) : 20000.f; sFhp.t = f > 0 ? 20.f * std::pow (4000.f / 20.f, f) : 10.f;
    sAlp.t = 18000.f * std::pow (2800.f / 18000.f, S.age); sAhp.t = 20 + S.age * 70; sWidth.t = S.width;
    sRvLP.t = 1000.f * std::pow (20.f, S.rlp); sRvHP.t = 20.f * std::pow (60.f, S.rhp);
    sEchoT.t = (float) std::min (2.9, EDIV[std::clamp (S.ediv, 0, 7)] * 60.0 / bpm);
    for (int i = 0; i < NV; ++i)
    {
        auto& v = vc[i]; const auto& p = snap.P[i];
        if (std::fabs (p.tone - v.lastTone) > 1e-4f) { v.lp.set (Biquad::LP, 700.0 * std::pow (20000.0 / 700.0, (double) p.tone), .5, 0, sr); v.lastTone = p.tone; }
        const float x = (std::clamp (p.pan, -1.f, 1.f) + 1) * .5f; v.pL = (float) std::cos (x * PI / 2); v.pR = (float) std::sin (x * PI / 2); v.rv = p.rv; v.ec = p.ec;
    }
    if (first)
    {
        for (Sm* s : { &sOut, &sRev, &sDry, &sSmW, &sEcho, &sGate, &sMDry, &sMWet, &sTapePre, &sTapePost, &sFlp, &sFhp, &sAlp, &sAhp, &sWidth, &sRvLP, &sRvHP, &sEchoT, &sBump }) s->c = s->t;
        for (int i = 0; i < NV; ++i) vc[i].g = snap.P[i].l;
        first = false;
    }
}

void Engine::process (float* L, float* R, int n, const TransportInfo& tr)
{
    if (n > maxN)   // hosts may exceed the prepared block size: process in chunks with an advancing song position
    {
        for (int o = 0; o < n; o += maxN)
        {
            TransportInfo t2 = tr; t2.hostPpq = tr.hostPpq + o * (tr.hostBpm / 60.0) / sr;
            process (L + o, R + o, std::min (maxN, n - o), t2);
        }
        return;
    }
    const MasterParams& S = snap.S;
    const bool playing = tr.hostPlaying || tr.internalPlay; const double bpm = tr.hostPlaying ? std::clamp (tr.hostBpm, 20.0, 400.0) : (double) S.bpm;
    uiBpm.store ((float) bpm); uiRunning.store (playing);
    updateControls (bpm);

    // ---- sequencer (sample accurate, host synced)
    if (playing)
    {
        const double ppq0 = tr.hostPlaying ? tr.hostPpq : internalPpq, pps = bpm / 60.0 / sr, ppq1 = ppq0 + n * pps;
        const double stepLen = .25, swing = (2 * S.sw / 100.0 - 1) * stepLen;
        const int64_t k0 = (int64_t) std::floor (ppq0 / stepLen) - 1, k1 = (int64_t) std::ceil (ppq1 / stepLen);
        for (int64_t k = std::max<int64_t> (0, k0); k <= k1; ++k)
        {
            const int s = (int) (k % 16); const double ev = k * stepLen + (s % 2 ? swing : 0);
            if (ev >= ppq0 && ev < ppq1)
            {
                const int64_t at = now + (int64_t) std::floor ((ev - ppq0) / pps); const int bank = bankAt (k / 16);
                playStep (s, at, bank, bpm); uiStep.store (s); uiBank.store (bank);
            }
        }
        if (! tr.hostPlaying) internalPpq = ppq1;
    }
    else { internalPpq = 0; uiStep.store (-1); }

    // ---- voices
    for (auto& v : vbuf) std::fill (v.begin(), v.begin() + n, 0.f);
    for (auto& h : hits)
    {
        if (! h.active) continue;
        const int i0 = (int) std::max<int64_t> (0, h.start - now); if (i0 >= n) continue;
        float* out = vbuf[h.voice].data();
        for (int i = i0; i < n; ++i)
        {
            const float t = (float) ((now + i - h.start) / sr);
            if (t > h.end) { h.active = false; break; }
            out[i] += renderHit (h, t);
        }
    }
    for (int g = 0; g < 3; ++g) { std::fill (gL[g].begin(), gL[g].begin() + n, 0.f); std::fill (gR[g].begin(), gR[g].begin() + n, 0.f); }
    std::fill (rvL.begin(), rvL.begin() + n, 0.f); std::fill (rvR.begin(), rvR.begin() + n, 0.f); std::fill (ecL.begin(), ecL.begin() + n, 0.f); std::fill (ecR.begin(), ecR.begin() + n, 0.f);
    for (int vi = 0; vi < NV; ++vi)
    {
        auto& v = vc[vi]; const auto& p = snap.P[vi]; const int grp = vi == 0 ? 0 : vi <= 2 ? 1 : 2; const float* x = vbuf[vi].data(); const float k8 = 1 + p.drv * 8;
        for (int i = 0; i < n; ++i)
        {
            v.g = p.l + (v.g - p.l) * kSm20;
            float y = v.lp.proc (x[i] * v.g);
            if (p.drv > 0) y = v.sh.proc (y, [k8] (float a) { return satCurve (a, k8); });
            const float l = y * v.pL, r = y * v.pR;
            gL[grp][(size_t) i] += l; gR[grp][(size_t) i] += r;
            rvL[(size_t) i] += l * v.rv; rvR[(size_t) i] += r * v.rv; ecL[(size_t) i] += l * v.ec; ecR[(size_t) i] += r * v.ec;
        }
    }

    // ---- master, per sample
    ConvReverb* rv = reverb.load();
    const float kDrive = 1 + S.drive * .25f; const bool drvOn = S.drive > 0, tapeOn = S.warm > 0; const float w = S.warm; const int bits = (int) std::lround (S.bits);
    const EStyle& es = ESTY[std::clamp (S.estyle, 0, 5)]; const float efb = std::min (.92f, S.efb * .85f * es.fb);
    const float eSelf = es.pp ? 0 : efb, eX = es.pp ? std::sqrt (efb) : 0, eCen = es.pp ? 0.f : 1.f, eRo = es.pp ? 1.f : 0.f;
    const int mt = std::clamp (S.mtype, 0, 6); const float d = S.mdepth, lf = (float) (bpm / 60.0 / RATES[std::clamp (S.prate, 0, 6)]);
    const float phFbG = mt == 0 ? S.mfb * .7f : 0.f, flFbG = mt == 1 ? std::min (.92f, S.mfb * .92f) : 0.f;
    const double sdSec = 60.0 / bpm / 4;
    static const float phBase[4] = { 200, 520, 1100, 2400 };
    const float bedTgt = playing ? 1.f : 0.f, kBedUp = (float) std::exp (-1.0 / (.05 * sr)), kBedDn = (float) std::exp (-1.0 / (.15 * sr));
    const float crkRate = (float) (28.0 / sr);

    for (int i = 0; i < n; ++i)
    {
        const int64_t abs = now + i;
        if ((ctl++ & 31) == 0)
        {
            const float kc = (float) std::exp (-32.0 / (.03 * sr));
            for (Sm* s : { &sFlp, &sFhp, &sAlp, &sAhp, &sRvLP, &sRvHP, &sBump }) s->step (kc);
            for (int c = 0; c < 2; ++c)
            {
                flp[c].set (Biquad::LP, sFlp.c, .9, 0, sr); fhp[c].set (Biquad::HP, sFhp.c, .9, 0, sr); alp[c].set (Biquad::LP, sAlp.c, .6, 0, sr); ahp[c].set (Biquad::HP, sAhp.c, .6, 0, sr);
                rvLP[c].set (Biquad::LP, sRvLP.c, .5, 0, sr); rvHP[c].set (Biquad::HP, sRvHP.c, .6, 0, sr); bump[c].set (Biquad::LS, 100, 0, sBump.c, sr);
                eL.hp.set (Biquad::HP, es.hp, .5, 0, sr); eL.lp.set (Biquad::LP, std::min (18000.f, es.lp * (.35f + S.etone * 1.3f)), .5, 0, sr); eR.hp.set (Biquad::HP, es.hp, .5, 0, sr); eR.lp.set (Biquad::LP, std::min (18000.f, es.lp * (.35f + S.etone * 1.3f)), .5, 0, sr);
            }
            if (mt == 0 && S.modOn)
            {
                const float lv = (float) std::sin (2 * PI * lfoPh);
                for (int c = 0; c < 2; ++c) for (int a = 0; a < 4; ++a) { const double fz0 = ap[c][a].z1, fz1 = ap[c][a].z2; ap[c][a].set (Biquad::AP, std::max (10.f, phBase[a] + lv * phBase[a] * .75f * d), .7, 0, sr); ap[c][a].z1 = fz0; ap[c][a].z2 = fz1; }
            }
        }
        // pump
        for (auto& pe : pumpEvents) if (pe.first == abs) { pumpG = 1 - .92f * S.pump; pumpAt = abs + (int64_t) (.005 * sr); pumpTau = (float) (pe.second * .55); }
        if (pumpAt >= 0 && abs >= pumpAt) pumpG = 1 + (pumpG - 1) * (float) std::exp (-1.0 / (pumpTau * sr));

        float busL = 0, busR = 0, smL = 0, smR = 0; const float pre = sTapePre.step (kSm30), post = sTapePost.step (kSm30);
        for (int g = 0; g < 3; ++g)
        {
            float a = gL[g][(size_t) i], b = gR[g][(size_t) i]; if (g == 2) { a *= pumpG; b *= pumpG; }
            if (drvOn || tapeOn)
            {
                auto cv = [=] (float x) { if (drvOn) x = satCurve (x, kDrive); return tapeOn ? tapeCurve (x * pre, w) * post : x * pre * post; };
                a = grpS[g][0].proc (a, cv); b = grpS[g][1].proc (b, cv);
            }
            else { a *= pre * post; b *= pre * post; }
            busL += a; busR += b; if (g) { smL += a; smR += b; }
        }
        // align with smash look-ahead, bit crush
        alignL.write (busL); alignR.write (busR); float mL = alignL.read (alignD), mR = alignR.read (alignD);
        if (bits < 16) { mL = bitsCurve (mL, bits); mR = bitsCurve (mR, bits); }
        smash.proc (smL, smR); const float smw = sSmW.step (kSm30); mL += smL * smw; mR += smR * smw;

        // motion unit
        const float mDry = sMDry.step (kSm30), mWet = sMWet.step (kSm30); float wL = 0, wR = 0;
        const float lfo = (float) std::sin (2 * PI * lfoPh), lfo2 = (float) std::sin (2 * PI * lfo2Ph);
        if (mWet > 1e-5f)
        {
            switch (mt)
            {
                case 0: { float ins[2] = { mL, mR }, outs[2]; for (int c = 0; c < 2; ++c) { float y = ins[c] + phFbD[c].read (128); for (int a = 0; a < 4; ++a) y = ap[c][a].proc (y); phFbD[c].write (y * phFbG); outs[c] = y; } wL = outs[0]; wR = outs[1]; break; }
                case 1: { const double dt = std::max (128.0, (.003 + lfo * d * .0025) * sr); float yL = flD[0].read (dt), yR = flD[1].read (dt); flD[0].write (mL + yL * flFbG); flD[1].write (mR + yR * flFbG); wL = yL; wR = yR; break; }
                case 2: { const float m = .5f * (mL + mR); wL = chX.read ((.018 + lfo * d * .006) * sr); wR = chY.read ((.023 + lfo2 * d * .006) * sr); chX.write (m); chY.write (m); break; }
                case 3: { const float g = (1 - d * .5f) + lfo * d * .5f; wL = mL * g; wR = mR * g; break; }
                case 4: { const float pn = std::clamp (lfo * d, -1.f, 1.f);
                          if (pn <= 0) { const float x = (pn + 1) * (float) (PI / 2); wL = mL + mR * std::cos (x); wR = mR * std::sin (x); }
                          else { const float x = pn * (float) (PI / 2); wL = mL * std::cos (x); wR = mR + mL * std::sin (x); } break; }
                case 5: { const double dt = (.006 + lfo * d * .004) * sr; wL = viD[0].read (dt); wR = viD[1].read (dt); viD[0].write (mL); viD[1].write (mR); break; }
                case 6: { const float g = (1 - d) + (float) std::sin (2 * PI * ringPh) * d; wL = mL * g; wR = mR * g; break; }
                default: break;
            }
        }
        float xL = mL * mDry + wL * mWet, xR = mR * mDry + wR * mWet;
        lfoPh += lf / sr; if (lfoPh >= 1) lfoPh -= 1; lfo2Ph += lf * 1.13 / sr; if (lfo2Ph >= 1) lfo2Ph -= 1; ringPh += RINGHZ[std::clamp (S.prate, 0, 6)] / sr; if (ringPh >= 1) ringPh -= 1;

        // tape bump + wow/flutter
        xL = bump[0].proc (xL); xR = bump[1].proc (xR);
        const double wowT = (.015 + S.wow * (.0022 * std::sin (2 * PI * wowPh1) + .00028 * std::sin (2 * PI * wowPh2))) * sr;
        wowD[0].write (xL); wowD[1].write (xR); xL = wowD[0].read (wowT); xR = wowD[1].read (wowT);
        wowPh1 += .55 / sr; if (wowPh1 >= 1) wowPh1 -= 1; wowPh2 += 6.5 / sr; if (wowPh2 >= 1) wowPh2 -= 1;

        // returns: reverb + echo
        float rL = 0, rR = 0;
        if (rv) { rv->proc (rvL[(size_t) i], rvR[(size_t) i], rL, rR); rL = rvLP[0].proc (rvHP[0].proc (rL)); rR = rvLP[1].proc (rvHP[1].proc (rR)); }
        const float rg = sRev.step (kSm30); rL *= rg; rR *= rg;
        {
            const float gate = sGate.step (kSm30), et = sEchoT.step (kSm30), eg = sEcho.step (kSm30);
            const float xin = gate * .5f * (ecL[(size_t) i] + ecR[(size_t) i]);
            const double dt = std::max (2.0, (et + es.wob * std::sin (2 * PI * eWobPh)) * sr); eWobPh += .7 / sr; if (eWobPh >= 1) eWobPh -= 1;
            auto chain = [&] (EchoSide& e, float in) { float y = e.lp.proc (e.hp.proc (in)); if (es.sat > 0) y = tapeCurve (y, es.sat); if (es.bits < 16) y = bitsCurve (y, es.bits); return y; };
            const float oL = chain (eL, eL.d.read (dt)), oR = chain (eR, eR.d.read (dt));
            eL.d.write (xin + eSelf * oL + eX * oR); eR.d.write (eX * oL);
            rL += oL * eg; rR += (eCen * oL + eRo * oR) * eg;
        }
        const float dry = sDry.step (kSm30); xL = xL * dry + rL; xR = xR * dry + rR;
        // master filter + age
        xL = ahp[0].proc (alp[0].proc (fhp[0].proc (flp[0].proc (xL)))); xR = ahp[1].proc (alp[1].proc (fhp[1].proc (flp[1].proc (xR))));
        // width
        const float wd = sWidth.step (kSm30), a = (1 + wd) / 2, b = (1 - wd) / 2; const float yL = a * xL + b * xR, yR = a * xR + b * xL; xL = yL; xR = yR;
        glue.proc (xL, xR); lim.proc (xL, xR);
        xL = safeClip (xL); xR = safeClip (xR);
        // beds (hiss / vinyl) join before the output gain
        bedsG = bedTgt + (bedsG - bedTgt) * (bedTgt > bedsG ? kBedUp : kBedDn);
        if (bedsG > 1e-4f && (S.hiss > 0 || S.surf > 0 || S.crk > 0))
        {
            float o[2];
            for (int c = 0; c < 2; ++c)
            {
                auto& bd = bed[c]; float s = 0;
                if (S.hiss > 0) s += bd.hl.proc (bd.hh.proc (rnd())) * S.hiss * .05f;
                if (S.surf > 0)
                {
                    const float wn = rnd(); bd.b0 = .99765f * bd.b0 + wn * .099f; bd.b1 = .963f * bd.b1 + wn * .2965f; bd.b2 = .57f * bd.b2 + wn * 1.0526f; const float pk = (bd.b0 + bd.b1 + bd.b2 + wn * .1848f) * .12f;
                    const float wn2 = rnd(); bd.r0 = .99765f * bd.r0 + wn2 * .099f; bd.r1 = .963f * bd.r1 + wn2 * .2965f; bd.r2 = .57f * bd.r2 + wn2 * 1.0526f; const float pk2 = (bd.r0 + bd.r1 + bd.r2 + wn2 * .1848f) * .12f;
                    s += bd.sb.proc (pk) * S.surf * .22f + bd.rl.proc (pk2) * S.surf * .5f;
                }
                float cs = 0;
                if (S.crk > 0)
                {
                    if (rnd01() < crkRate)
                        for (auto& ck : bd.clicks) if (ck.left <= 0) { const bool big = rnd01() < .06f; const float r = rnd01(); ck.a = (big ? .9f : .25f) * r * r * (rnd() < 0 ? -1.f : 1.f); ck.len = big ? 60 + (int) (rnd01() * 120) : 8 + (int) (rnd01() * 30); ck.left = ck.len; ck.j = 0; break; }
                    for (auto& ck : bd.clicks) if (ck.left > 0) { cs += ck.a * std::exp (-ck.j / (ck.len / 4.f)) * (ck.j % 2 ? -.6f : 1.f); ++ck.j; --ck.left; }
                    s += bd.chp.proc (cs) * S.crk * .5f;
                }
                o[c] = s * bedsG;
            }
            xL += o[0]; xR += o[1];
        }
        const float og = sOut.step (kSm30);
        L[i] = xL * og; R[i] = xR * og;
    }
    // drop consumed pump events
    pumpEvents.erase (std::remove_if (pumpEvents.begin(), pumpEvents.end(), [&] (auto& e) { return e.first < now + n; }), pumpEvents.end());
    (void) sdSec;
    now += n;
}
} // namespace ebm
