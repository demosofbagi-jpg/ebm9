// EBM-9 Rhythm Composer — native sound engine (no JUCE dependency).
// A sample-accurate port of the browser engine: 9 synthesized voices, group saturation,
// time-aligned parallel smash, motion unit, convolution reverb, stereo echo, tape/vinyl, master chain.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <random>
#include <vector>

namespace ebm
{
constexpr int NV = 9;          // bd sd cp ch oh sh tm cb zp
constexpr int MAX_HITS = 192;

struct VoiceParams { float t = 0, d = 1, tone = 1, drv = 0, l = .7f, pan = 0, rv = .5f, ec = 0, ch = 1; bool m = false, so = false; };

struct MasterParams
{
    float bpm = 128, sw = 54, hum = .15f, acc = .8f;
    float warm = 0, age = 0, wow = 0, hiss = 0, crk = 0, surf = 0, space = .1f, drive = 20, bits = 16;
    float smash = 0, pump = 0, width = 1, filter = 0;
    int rtype = 0; float rdecay = 1, rhp = .45f, rlp = .75f;
    bool modOn = false; int mtype = 0, prate = 2; float mdepth = .5f, mfb = .3f, mmix = .5f;
    bool echoOn = false; int estyle = 0, ediv = 2; float echo = .35f, efb = .4f, etone = .6f;
    float vol = .9f; int pat = 0; bool chain = false;
};

struct Snapshot
{
    MasterParams S;
    VoiceParams P[NV];
    uint8_t B[4][NV][16] {};
    bool fill = false, drop = false;
    Snapshot();
};

struct TransportInfo { bool hostPlaying = false; double hostBpm = 120, hostPpq = 0; bool internalPlay = false; };

//============================================================================== small DSP blocks
struct Biquad
{
    enum Type { LP, HP, BP, LS, AP };
    Type type = LP; double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; double z1 = 0, z2 = 0;
    // WebAudio semantics: LP/HP Q in dB, BP/AP Q linear, lowshelf uses gain (dB) with S = 1
    void set (Type t, double f, double q, double gainDb, double sr);
    inline float proc (float x) { double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return (float) y; }
    void reset() { z1 = z2 = 0; }
};

struct Delay
{
    std::vector<float> buf; int w = 0;
    void init (int n) { buf.assign ((size_t) std::max (4, n), 0.f); w = 0; }
    inline void write (float x) { buf[(size_t) w] = x; if (++w >= (int) buf.size()) w = 0; }
    inline float read (double d) const  // d in samples (>= 1)
    {
        const int n = (int) buf.size(); double r = w - d; while (r < 0) r += n;
        int i = (int) r; double fr = r - i; int j = i + 1; if (j >= n) j = 0;
        return (float) (buf[(size_t) i] * (1 - fr) + buf[(size_t) j] * fr);
    }
};

// 2x oversampled waveshaper (curve function chosen by mode)
struct Shaper2x
{
    Biquad u[4], d[4]; int order = 4;   // Butterworth anti-imaging / anti-aliasing at the 2x rate (order 4 or 8)
    void init (double sr, int ord = 8);
    template <class F> inline float proc (float x, F&& curve)
    {
        const int n = order / 2; float a = 2.f * x, b = 0.f;
        for (int i = 0; i < n; ++i) a = u[i].proc (a);
        for (int i = 0; i < n; ++i) b = u[i].proc (b);
        float ya = curve (a), yb = curve (b);
        for (int i = 0; i < n; ++i) ya = d[i].proc (ya);
        for (int i = 0; i < n; ++i) yb = d[i].proc (yb);
        return yb;
    }
};

// WebAudio-style DynamicsCompressor: 6 ms look-ahead, soft knee, automatic makeup gain
struct Compressor
{
    // static curve = Chromium DynamicsCompressorKernel (exponential knee, then constant ratio), makeup = (1/fullRangeGain)^0.6
    float thrDb = -24, kneeDb = 30, ratio = 12, linThr = 0, kneeThr = 0, kneeThrDb = 0, ykneeDb = 0, slope = 1, K = 1;
    // dynamics: Chromium kernel (instant peak detector, asin/sin gain warp, adaptive polynomial release), 32-frame divisions
    float makeup = 1, attackFrames = 1, satReleaseFrames = 1, kA = 0, kB = 0, kC = 0, kD = 0, kE = 0;
    float detAvg = 1, gain = 1, maxAttDiff = -1, envRate = 1, scaledDesired = 1; int div = 0, dly = 0, w = 0;
    std::vector<float> dl[2];
    void setup (double sr, float t, float r, float k, float att, float rel);
    float kneeCurve (float x) const { return x < linThr ? x : linThr + (1 - std::exp (-K * (x - linThr))) / K; }
    float saturate (float x) const
    {
        if (x < kneeThr) return kneeCurve (x);
        const float xdb = 20 * std::log10 (x); return std::pow (10.f, (ykneeDb + slope * (xdb - kneeThrDb)) / 20);
    }
    float slopeAt (float x, float k) const;
    inline void proc (float& L, float& R)
    {
        if (div == 0) divisionUpdate();
        if (++div >= 32) div = 0;
        const float in = std::max (std::fabs (L), std::fabs (R));
        if (ratio > 1.0001f)
        {
            const float att = in <= .0001f ? 1.f : saturate (in) / in;
            const float attDb = std::max (2.f, -20.f * std::log10 (att));
            const float satRate = std::pow (10.f, (attDb / satReleaseFrames) / 20.f) - 1.f;
            const float rate = att > detAvg ? satRate : 1.f;
            detAvg += (att - detAvg) * rate; detAvg = std::min (1.f, detAvg); if (! std::isfinite (detAvg)) detAvg = 1;
            if (envRate < 1) gain += (scaledDesired - gain) * envRate; else { gain *= envRate; gain = std::min (1.f, gain); }
        }
        const float g = (ratio > 1.0001f ? std::sin (1.57079633f * gain) : 1.f) * makeup;
        float oL = dl[0][(size_t) w], oR = dl[1][(size_t) w]; dl[0][(size_t) w] = L; dl[1][(size_t) w] = R; if (++w >= dly) w = 0;
        L = oL * g; R = oR * g;
    }
    void divisionUpdate();
};

//============================================================================== convolution reverb
// uniformly-partitioned stereo FFT convolution stage (overlap-save, block B, FFT 2B, stereo packed in one complex FFT)
class ConvStage
{
public:
    void init (int blockSize, const std::vector<float>* ir, int offset, int length, float scale);
    void push (float inL, float inR, float& outL, float& outR);   // latency = B samples
    bool empty() const { return parts == 0; }
private:
    int B = 0, N = 0, NB = 0, parts = 0, pos = 0, head = 0, bits = 0;
    std::vector<float> hRe[2], hIm[2], xRe[2], xIm[2], prevL, prevR, curL, curR, outL, outR, re, im, aLr, aLi, aRr, aRi, wr, wi;
    std::vector<int> rev;
    void fft (bool inverse);
    void block();
};

class ConvReverb
{
public:
    static constexpr int HEAD_B = 256, TAIL_B = 4096, SPLIT = TAIL_B - HEAD_B;   // tail starts where its latency is covered by the head
    ConvReverb (double sr, int type, float decay, unsigned seed);
    void proc (float inL, float inR, float& outL, float& outR)
    {
        float hl, hr, tl = 0, tr = 0; headS.push (inL, inR, hl, hr); if (! tailS.empty()) tailS.push (inL, inR, tl, tr);
        outL = hl + tl; outR = hr + tr;
    }
    int type; float decay;
private:
    ConvStage headS, tailS;
};

//============================================================================== engine
class Engine
{
public:
    Engine();
    ~Engine();
    void prepare (double sampleRate, int maxBlock);
    void setSnapshot (const Snapshot& s) { snap = s; }
    const Snapshot& snapshot() const { return snap; }
    void process (float* L, float* R, int n, const TransportInfo& t);
    void trigger (int voice, float vel, int sampleOffset = 0);   // MIDI / audition (audio thread, before process())

    // reverb is built off the audio thread and handed over atomically
    ConvReverb* exchangeReverb (ConvReverb* r) { return reverb.exchange (r); }
    bool reverbMatches (int type, float decay) const { auto* r = reverb.load(); return r && r->type == type && std::fabs (r->decay - decay) < 1e-3f; }
    double sampleRate() const { return sr; }
    // fixed processing latency of the dry path (smash-aligned look-ahead, glue + limiter look-ahead, wow/flutter base delay) — reported to the host for delay compensation
    int latencySamples() const { return alignD + glue.dly + lim.dly + (int) std::lround (.015 * sr); }

    std::atomic<int> uiStep { -1 }, uiBank { 0 }; std::atomic<bool> uiRunning { false }; std::atomic<float> uiBpm { 128 };

private:
    struct Ramp
    {
        float t[12], v[12]; uint8_t ex[12]; int n = 0, k = 0;
        void clear() { n = 0; k = 0; }
        void set (float tt, float vv) { t[n] = tt; v[n] = vv; ex[n] = 0; ++n; }
        void exr (float tt, float vv) { t[n] = tt; v[n] = vv; ex[n] = 1; ++n; }
        inline float at (float tt)
        {
            while (k + 1 < n && t[k + 1] <= tt) ++k;
            if (k + 1 < n && ex[k + 1]) { float a = (tt - t[k]) / (t[k + 1] - t[k]); return v[k] * std::pow (v[k + 1] / v[k], a); }
            return v[k];
        }
    };
    struct Hit
    {
        bool active = false; int voice = 0; int64_t start = 0; float end = 0; float vel = 1, dec = 0, stopOsc = 0, stopNoise = 0;
        double ph[6] {}; float fr[6] {}; Ramp r[5]; Biquad f1, f2; float chokeAt = 1e9f; float k = 1, d = 1;
        float nf = 0, nn = 0;   // noise read at a fractional start offset, as AudioBufferSourceNode does
    };

    double sr = 44100; int maxN = 512; int64_t now = 0; double internalPpq = 0;
    Snapshot snap;
    std::mt19937 rng { 1234 }; std::uniform_real_distribution<float> uni { -1.f, 1.f };
    inline float rnd() { return uni (rng); }
    inline float rnd01() { return .5f * (uni (rng) + 1.f); }

    std::array<Hit, MAX_HITS> hits; int lastOh = -1;
    std::vector<float> vbuf[NV];
    struct VoiceChain { Biquad lp; Shaper2x sh; float g = .7f, pL = .707f, pR = .707f, rv = 0, ec = 0; float lastTone = -1; } vc[NV];

    // groups
    std::vector<float> gL[3], gR[3];
    Shaper2x grpS[3][2];
    std::vector<float> rvL, rvR, ecL, ecR;
    float pumpG = 1, pumpTau = .1f; int64_t pumpAt = -1;
    std::vector<std::pair<int64_t, float>> pumpEvents;

    Delay alignL, alignR; int alignD = 0;
    Compressor smash, glue, lim;
    // motion
    double lfoPh = 0, lfo2Ph = 0, ringPh = 0;
    Biquad ap[2][4]; Delay phFbD[2]; Delay flD[2], chX, chY, viD[2];
    // tape/wow
    Biquad bump[2]; Delay wowD[2]; double wowPh1 = 0, wowPh2 = 0;
    // master filters
    Biquad flp[2], fhp[2], alp[2], ahp[2];
    // reverb + echo
    std::atomic<ConvReverb*> reverb { nullptr };
    Biquad rvHP[2], rvLP[2];
    struct EchoSide { Delay d; Biquad hp, lp; } eL, eR; double eWobPh = 0;
    // beds
    struct Bed { Biquad hh, hl, sb, rl, chp; float b0 = 0, b1 = 0, b2 = 0, r0 = 0, r1 = 0, r2 = 0; struct Click { int left = 0, len = 0, j = 0; float a = 0; } clicks[8]; } bed[2];
    float bedsG = 0;
    // smoothed controls
    struct Sm { float c = 0, t = 0; inline float step (float k) { c = t + (c - t) * k; return c; } };
    Sm sOut, sRev, sDry, sSmW, sEcho, sGate, sMDry, sMWet, sTapePre, sTapePost, sFlp, sFhp, sAlp, sAhp, sWidth, sRvLP, sRvHP, sEchoT, sBump;
    float kSm30 = 0, kSm20 = 0; bool first = true;
    int ctl = 0;

    void startHit (int voice, int64_t at, float vel);
    float renderHit (Hit& h, float t);
    void playStep (int s, int64_t at, int bank, double bpm);
    bool playable (int i) const;
    int bankAt (int64_t bar) const;
    void updateControls (double bpm);
};

// curves shared with the browser version
inline float satCurve (float x, float k) { x = std::fmax (-1.f, std::fmin (1.f, x)); return std::tanh (k * x) / std::tanh (k); }
inline float tapeCurve (float x, float w)
{
    x = std::fmax (-1.f, std::fmin (1.f, x)); float k = 1 + w * 2.5f, b = .25f * w, top = std::tanh (k + b) - std::tanh (b);
    return (std::tanh (k * x + b) - std::tanh (b)) / top;
}
inline float bitsCurve (float x, int bits) { x = std::fmax (-1.f, std::fmin (1.f, x)); float q = std::pow (2.f, (float) bits - 1); return std::round (x * q) / q; }
inline float safeClip (float s)  // unity below about -2 dBFS, soft knee above, never above 0 dBFS
{
    float a = std::fmax (-2.f, std::fmin (2.f, s)), m = std::fabs (a); const float T = .79f;
    float y = m <= T ? m : T + (1 - T) * std::tanh ((m - T) / (1 - T)); return a < 0 ? -y : y;
}
} // namespace ebm
