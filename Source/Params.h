// EBM-9 parameter table. Master ids match the UI's S keys; voice ids are "v<index>_<key>" matching P[index][key].
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Engine.h"

namespace ebm
{
enum class PKind { Float, Int, Bool, Choice };

struct ParamDef
{
    juce::String id, name; float min, max, def; PKind kind; juce::StringArray choices;
    int voice = -1;            // -1 master, otherwise voice index
    juce::String key;          // UI key (S[key] or P[voice][key])
};

inline const juce::StringArray& voiceNames() { static juce::StringArray n { "Bass Drum", "Snare", "Clap", "Closed Hat", "Open Hat", "Shaker", "Low Tom", "Cowbell", "Zap" }; return n; }

inline const std::vector<ParamDef>& paramDefs()
{
    static const std::vector<ParamDef> defs = [] {
        std::vector<ParamDef> d;
        auto f = [&] (const char* id, const char* name, float mn, float mx, float df) { d.push_back ({ id, name, mn, mx, df, PKind::Float, {}, -1, id }); };
        auto i = [&] (const char* id, const char* name, float mn, float mx, float df) { d.push_back ({ id, name, mn, mx, df, PKind::Int, {}, -1, id }); };
        auto b = [&] (const char* id, const char* name, bool df) { d.push_back ({ id, name, 0, 1, df ? 1.f : 0.f, PKind::Bool, {}, -1, id }); };
        auto c = [&] (const char* id, const char* name, juce::StringArray ch, int df) { d.push_back ({ id, name, 0, (float) ch.size() - 1, (float) df, PKind::Choice, ch, -1, id }); };
        i ("sw", "Swing", 50, 75, 54);            f ("hum", "Humanize", 0, 1, .15f);    f ("acc", "Accent", 0, 1, .8f);       f ("vol", "Master Volume", 0, 1, .9f);
        f ("warm", "Tape Warmth", 0, 1, 0);       f ("age", "Tape Age", 0, 1, 0);       f ("wow", "Wow & Flutter", 0, 1, 0);  f ("hiss", "Tape Hiss", 0, 1, 0);
        f ("crk", "Vinyl Crackle", 0, 1, 0);      f ("surf", "Vinyl Surface", 0, 1, 0); i ("bits", "Bit Depth", 4, 16, 16);
        i ("drive", "Master Drive", 0, 100, 20);  f ("smash", "Smash", 0, 1, 0);        f ("pump", "Kick Pump", 0, 1, 0);     f ("width", "Stereo Width", 0, 1.6f, 1);
        c ("rtype", "Reverb Type", { "Room", "Plate", "Hall", "Spring", "Chamber", "Ambient" }, 0);
        f ("rdecay", "Reverb Decay", .4f, 2, 1);  f ("rhp", "Reverb Lo Cut", 0, 1, .45f); f ("rlp", "Reverb Hi Cut", 0, 1, .75f); f ("space", "Reverb Mix", 0, 1, .1f);
        b ("modOn", "Motion On", false);
        c ("mtype", "Motion Type", { "Phaser", "Flanger", "Chorus", "Tremolo", "Auto-pan", "Vibrato", "Ring Mod" }, 0);
        c ("prate", "Motion Rate", { "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16" }, 2);
        f ("mdepth", "Motion Depth", 0, 1, .5f);  f ("mfb", "Motion Feedback", 0, 1, .3f); f ("mmix", "Motion Mix", 0, 1, .5f);
        b ("echoOn", "Echo On", false);
        c ("estyle", "Echo Style", { "Tape", "Dub", "Ping-pong", "Slapback", "Digital", "Lo-fi" }, 0);
        c ("ediv", "Echo Time", { "1/16", "1/8T", "1/8", "1/8D", "1/4T", "1/4", "1/4D", "1/2" }, 2);
        f ("echo", "Echo Mix", 0, 1, .35f);       f ("efb", "Echo Repeats", 0, 1, .4f); f ("etone", "Echo Tone", 0, 1, .6f);
        f ("filter", "Filter Ribbon", -1, 1, 0);

        const Snapshot defaults;
        for (int v = 0; v < NV; ++v)
        {
            const auto vn = voiceNames()[v]; const auto& p = defaults.P[v];
            auto add = [&] (const char* key, const char* nm, float mn, float mx, float df, PKind k)
            { d.push_back ({ "v" + juce::String (v) + "_" + key, vn + " " + nm, mn, mx, df, k, {}, v, key }); };
            add ("t", "Tune", -12, 12, 0, PKind::Int);     add ("d", "Decay", .25f, 2.5f, 1, PKind::Float); add ("tone", "Tone", 0, 1, 1, PKind::Float);
            add ("drv", "Drive", 0, 1, 0, PKind::Float);    add ("l", "Level", 0, 1, p.l, PKind::Float);     add ("pan", "Pan", -1, 1, p.pan, PKind::Float);
            add ("rv", "Reverb Send", 0, 1, p.rv, PKind::Float); add ("ec", "Echo Send", 0, 1, p.ec, PKind::Float); add ("ch", "Chance", 0, 1, 1, PKind::Float);
        }
        return d;
    }();
    return defs;
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& p : paramDefs())
    {
        const juce::ParameterID pid { p.id, 1 };
        switch (p.kind)
        {
            case PKind::Float:  layout.add (std::make_unique<juce::AudioParameterFloat> (pid, p.name, juce::NormalisableRange<float> (p.min, p.max, 0.f), p.def)); break;
            case PKind::Int:    layout.add (std::make_unique<juce::AudioParameterInt> (pid, p.name, (int) p.min, (int) p.max, (int) p.def)); break;
            case PKind::Bool:   layout.add (std::make_unique<juce::AudioParameterBool> (pid, p.name, p.def > .5f)); break;
            case PKind::Choice: layout.add (std::make_unique<juce::AudioParameterChoice> (pid, p.name, p.choices, (int) p.def)); break;
        }
    }
    return layout;
}
} // namespace ebm
