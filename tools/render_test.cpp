// Offline render test for the native engine (not part of the plugin build).
#include "../Source/Engine.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <chrono>
using namespace ebm;
static void wav (const char* fn, const std::vector<float>& L, const std::vector<float>& R, int sr)
{
    FILE* f = fopen (fn, "wb"); int n = (int) L.size(); int bytes = n * 4;
    auto w32 = [&] (int v) { fwrite (&v, 4, 1, f); }; auto w16 = [&] (short v) { fwrite (&v, 2, 1, f); };
    fwrite ("RIFF", 1, 4, f); w32 (36 + bytes); fwrite ("WAVEfmt ", 1, 8, f); w32 (16); w16 (1); w16 (2); w32 (sr); w32 (sr * 4); w16 (4); w16 (16); fwrite ("data", 1, 4, f); w32 (bytes);
    for (int i = 0; i < n; ++i) { for (float x : { L[(size_t) i], R[(size_t) i] }) { x = std::fmax (-1.f, std::fmin (1.f, x)); w16 ((short) (x * 32767)); } }
    fclose (f);
}
int main (int argc, char** argv)
{
    const int sr = 44100, blk = 256; Engine e; Snapshot s;
    const char* pat[NV] = { "X.....X...X.....", "....X.......X...", "............X...", "x.X.x.X.x.X.x...", "..............x.", "................", "................", "x..x..x...x.x...", "...........X...." };
    for (int i = 0; i < NV; ++i) for (int k = 0; k < 16; ++k) s.B[0][i][k] = pat[i][k] == 'X' ? 2 : pat[i][k] == 'x' ? 1 : 0;
    s.S.hum = 0; s.S.sw = 54;
    std::string mode = argc > 1 ? argv[1] : "default";
    if (mode == "hats") for (int i = 0; i < NV; ++i) if (i != 3 && i != 4) for (int k = 0; k < 16; ++k) s.B[0][i][k] = 0;
    if (mode.rfind ("only", 0) == 0) { const int keep = mode[4] - '0'; for (int i = 0; i < NV; ++i) for (int k = 0; k < 16; ++k) s.B[0][i][k] = i == keep ? (k % 4 == 0 ? 2 : 0) : 0; s.S.drive = 0; }
    if (mode.find ("_dry") != std::string::npos) s.S.space = 0;
    if (mode.find ("drive0") != std::string::npos) s.S.drive = 0;
    if (mode.rfind ("nohats", 0) == 0) for (int i : { 3, 4 }) for (int k = 0; k < 16; ++k) s.B[0][i][k] = 0;
    if (mode == "heavy") { s.S.smash = .85f; s.S.pump = .4f; s.S.drive = 45; s.S.warm = .7f; s.S.space = .3f; s.S.echoOn = true; s.S.modOn = true; s.S.mtype = 1; s.S.hiss = .3f; s.S.crk = .4f; s.S.surf = .3f; s.S.wow = .3f; s.S.age = .4f; s.S.rtype = 2; }
    if (mode == "worst") { s.S.smash = .85f; s.S.pump = .4f; s.S.drive = 45; s.S.warm = .7f; s.S.space = .5f; s.S.echoOn = true; s.S.modOn = true; s.S.mtype = 0; s.S.hiss = .3f; s.S.crk = .4f; s.S.surf = .3f; s.S.wow = .3f; s.S.rtype = 5; s.S.rdecay = 2; for (auto& p : s.P) p.drv = .5f; }
    if (mode == "worst_room") { s.S.smash = .85f; s.S.pump = .4f; s.S.drive = 45; s.S.warm = .7f; s.S.space = .5f; s.S.echoOn = true; s.S.modOn = true; s.S.hiss = .3f; s.S.crk = .4f; s.S.surf = .3f; s.S.wow = .3f; s.S.rtype = 0; for (auto& p : s.P) p.drv = .5f; }
    if (mode == "worst_nodrv") { s.S.smash = .85f; s.S.pump = .4f; s.S.drive = 0; s.S.warm = 0; s.S.space = .5f; s.S.echoOn = true; s.S.modOn = true; s.S.rtype = 5; s.S.rdecay = 2; }
    if (mode.rfind ("verb", 0) == 0) { for (int i = 0; i < NV; ++i) for (int k = 0; k < 16; ++k) s.B[0][i][k] = (i == 1 && k == 4) ? 2 : 0; s.S.space = .7f; s.S.rtype = mode[4] - '0'; s.S.drive = 0; }
    if (mode == "plain") { s.S.drive = 0; s.S.space = 0; }
    e.setSnapshot (s); e.prepare (sr, blk);
    const double bars = 4, secs = bars * 4 * 60.0 / s.S.bpm; const int N = (int) (secs * sr);
    std::vector<float> L ((size_t) N), R ((size_t) N); TransportInfo t; t.internalPlay = true;
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < N; i += blk) { const int n = std::min (blk, N - i); e.process (&L[(size_t) i], &R[(size_t) i], n, t); }
    const double el = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    printf ("CPU: %.1f%% of one core (%.3f s for %.2f s of audio)\n", 100 * el / secs, el, secs);
    double ms = 0, pk = 0; for (int i = 0; i < N; ++i) { ms += L[(size_t) i] * L[(size_t) i]; pk = std::fmax (pk, std::fabs (L[(size_t) i])); }
    printf ("%s: RMS %.1f dBFS, peak %.1f dBFS, %d samples\n", mode.c_str(), 10 * std::log10 (ms / N + 1e-12), 20 * std::log10 (pk + 1e-12), N);
    wav ((std::string ("/tmp/native_") + mode + ".wav").c_str(), L, R, sr);
}
