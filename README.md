# EBM-9 Rhythm Composer — AU / VST3 plug-in

The EBM-9 drum machine as a real plug-in for Ableton Live (and any Mac DAW): native C++ sound engine,
the same hardware panel, synced to your DAW's tempo and transport, every knob automatable.

## Get the plug-in (no coding tools needed)

1. Sign in at github.com and create a new repository (any name, e.g. `ebm9-plugin`; private is fine).
2. On the empty repository page click **uploading an existing file**.
3. In Finder, open this folder and press **Cmd + Shift + .** so the hidden `.github` folder shows.
   Select everything inside the folder (including `.github`) and drag it into the browser. Click **Commit changes**.
4. Open the **Actions** tab: "Build EBM-9 for Mac" starts by itself and takes about 15–20 minutes.
5. When it shows a green tick, open **Releases** (right-hand side of the repository page) and download **EBM-9-mac.zip**.
6. Unzip it and follow **INSTALL.txt** (one Terminal line, then rescan plug-ins in Live).

If the build shows a red cross, open it, copy the error text and send it to Claude.

## What's inside

| Path | What it is |
|---|---|
| `Source/Engine.*` | Native sound engine — a sample-accurate port of the browser engine (9 voices, group saturation, time-aligned smash, motion unit, two-stage convolution reverb, stereo echo, tape/vinyl, master chain, host-synced sequencer) |
| `Source/PluginProcessor.*` | JUCE plug-in: 114 automatable parameters, host tempo/transport sync, MIDI note triggering, state saved in the Live set |
| `Source/PluginEditor.*` | Embeds the hardware panel (`UI/index.html`) in a native web view and bridges it to the engine |
| `UI/` | Panel + embedded fonts (Archivo, VT323 — SIL Open Font Licence, see `UI/fonts/OFL-*.txt`) |
| `web/electro-break.html` | Browser version (source of the panel) |
| `tools/make_plugin_ui.py` | Regenerates `UI/index.html` from the browser version |
| `tools/render_test.cpp` | Offline engine render / CPU test (`g++ -O2 -std=c++17 tools/render_test.cpp Source/Engine.cpp`) |
| `.github/workflows/build-mac.yml` | Cloud build: universal (Apple Silicon + Intel) AU, VST3 and standalone app, ad-hoc signed, checked with `auval` |

## Building locally (optional)

Requires Xcode command-line tools and CMake 3.22+:

    cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
    cmake --build build --parallel

Built with JUCE 8 (fetched automatically). JUCE's licence applies to distributed builds (free for personal use and small revenue).
