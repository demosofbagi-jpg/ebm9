#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace ebm;

static int noteToVoice (int n)
{
    switch (n)
    {
        case 35: case 36: return 0;                  // kick
        case 38: case 40: return 1;                  // snare
        case 39: return 2;                           // clap
        case 42: case 44: return 3;                  // closed hat
        case 46: return 4;                           // open hat
        case 69: case 70: case 82: return 5;         // shaker
        case 41: case 43: case 45: case 47: case 48: case 50: return 6;   // toms
        case 56: return 7;                           // cowbell
        case 75: case 76: case 77: return 8;         // zap
        default: return -1;
    }
}

EBM9Processor::EBM9Processor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    for (const auto& d : paramDefs()) { raw.push_back (apvts.getRawParameterValue (d.id)); uiKnown.push_back (d.def); }
    // until the panel is opened, bank A holds the Classic electro pattern
    const char* pat[NV] = { "X.....X...X.....", "....X.......X...", "............X...", "x.X.x.X.x.X.x...", "..............x.", "................", "................", "x..x..x...x.x...", "...........X...." };
    for (int i = 0; i < NV; ++i) for (int k = 0; k < 16; ++k) model.B[0][i][k] = pat[i][k] == 'X' ? 2 : pat[i][k] == 'x' ? 1 : 0;
    audioModel = model;
    startTimerHz (10);
}

EBM9Processor::~EBM9Processor() { stopTimer(); delete retired; }

bool EBM9Processor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

static int idxOf (const juce::String& id)
{
    const auto& d = paramDefs(); for (size_t i = 0; i < d.size(); ++i) if (d[i].id == id) return (int) i; return -1;
}

void EBM9Processor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    if (sampleRate != preparedRate) { delete engine.exchangeReverb (nullptr); }
    // build an up-to-date snapshot so the first reverb matches the current settings
    Snapshot s; s.S.rtype = (int) raw[(size_t) idxOf ("rtype")]->load(); s.S.rdecay = raw[(size_t) idxOf ("rdecay")]->load();
    engine.setSnapshot (s);
    engine.prepare (sampleRate, std::max (samplesPerBlock, 4096));
    monoTmp.assign ((size_t) std::max (samplesPerBlock, 4096), 0.f);
    preparedRate = sampleRate;
    setLatencySamples (engine.latencySamples());   // Live compensates, so hits land exactly on the grid
}

void EBM9Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(); buffer.clear();
    if (buffer.getNumChannels() < 1 || n == 0) return;

    // ---- snapshot: parameters + pattern model
    Snapshot s = engine.snapshot();
    const auto& defs = paramDefs();
    for (size_t i = 0; i < defs.size(); ++i)
    {
        const auto& d = defs[i]; const float v = raw[i]->load();
        if (d.voice >= 0)
        {
            auto& p = s.P[d.voice]; const auto& k = d.key;
            if (k == "t") p.t = v; else if (k == "d") p.d = v; else if (k == "tone") p.tone = v; else if (k == "drv") p.drv = v; else if (k == "l") p.l = v;
            else if (k == "pan") p.pan = v; else if (k == "rv") p.rv = v; else if (k == "ec") p.ec = v; else if (k == "ch") p.ch = v;
            continue;
        }
        auto& S = s.S; const auto& k = d.key;
        if (k == "sw") S.sw = v; else if (k == "hum") S.hum = v; else if (k == "acc") S.acc = v; else if (k == "vol") S.vol = v;
        else if (k == "warm") S.warm = v; else if (k == "age") S.age = v; else if (k == "wow") S.wow = v; else if (k == "hiss") S.hiss = v;
        else if (k == "crk") S.crk = v; else if (k == "surf") S.surf = v; else if (k == "bits") S.bits = v; else if (k == "drive") S.drive = v;
        else if (k == "smash") S.smash = v; else if (k == "pump") S.pump = v; else if (k == "width") S.width = v; else if (k == "rtype") S.rtype = (int) std::lround (v);
        else if (k == "rdecay") S.rdecay = v; else if (k == "rhp") S.rhp = v; else if (k == "rlp") S.rlp = v; else if (k == "space") S.space = v;
        else if (k == "modOn") S.modOn = v > .5f; else if (k == "mtype") S.mtype = (int) std::lround (v); else if (k == "prate") S.prate = (int) std::lround (v);
        else if (k == "mdepth") S.mdepth = v; else if (k == "mfb") S.mfb = v; else if (k == "mmix") S.mmix = v;
        else if (k == "echoOn") S.echoOn = v > .5f; else if (k == "estyle") S.estyle = (int) std::lround (v); else if (k == "ediv") S.ediv = (int) std::lround (v);
        else if (k == "echo") S.echo = v; else if (k == "efb") S.efb = v; else if (k == "etone") S.etone = v; else if (k == "filter") S.filter = v;
    }
    { const juce::SpinLock::ScopedTryLockType lock (modelLock); if (lock.isLocked()) audioModel = model; }
    std::memcpy (s.B, audioModel.B, sizeof (s.B)); s.S.pat = audioModel.pat; s.S.chain = audioModel.chain; s.S.bpm = audioModel.bpm;
    s.fill = audioModel.fill; s.drop = audioModel.drop;
    for (int i = 0; i < NV; ++i) { s.P[i].m = audioModel.m[i]; s.P[i].so = audioModel.so[i]; }
    engine.setSnapshot (s);

    // ---- transport: follow the host when it plays, otherwise the panel's Start/Stop
    TransportInfo t;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) t.hostBpm = *b;
            if (auto q = pos->getPpqPosition()) { t.hostPpq = *q; t.hostPlaying = pos->getIsPlaying(); }
        }
    hostPlaying.store (t.hostPlaying); t.internalPlay = internalPlay.load() && ! t.hostPlaying;

    // ---- auditions from the panel, MIDI notes from the host
    { int a1, s1, a2, s2; auditionFifo.prepareToRead (auditionFifo.getNumReady(), a1, s1, a2, s2);
      for (int i = 0; i < s1; ++i) engine.trigger (auditionBuf[(size_t) (a1 + i)], 1.f, 0);
      for (int i = 0; i < s2; ++i) engine.trigger (auditionBuf[(size_t) (a2 + i)], 1.f, 0);
      auditionFifo.finishedRead (s1 + s2); }
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (m.isNoteOn()) { const int v = noteToVoice (m.getNoteNumber()); if (v >= 0) engine.trigger (v, m.getFloatVelocity(), meta.samplePosition); }
    }

    float* L = buffer.getWritePointer (0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    if (R) engine.process (L, R, n, t);
    else { if ((int) monoTmp.size() < n) return; engine.process (L, monoTmp.data(), n, t); for (int i = 0; i < n; ++i) L[i] = .5f * (L[i] + monoTmp[(size_t) i]); }
}

juce::AudioProcessorEditor* EBM9Processor::createEditor() { return new EBM9Editor (*this); }

//============================================================================== state
void EBM9Processor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree root ("EBM9"); root.appendChild (apvts.copyState(), nullptr);
    root.setProperty ("ui", juce::JSON::toString (uiState, true), nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary (*xml, dest);
}

void EBM9Processor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size); if (! xml) return;
    const auto root = juce::ValueTree::fromXml (*xml); if (! root.isValid()) return;
    const auto params = root.getChildWithName (apvts.state.getType()); if (params.isValid()) apvts.replaceState (params);
    for (size_t i = 0; i < raw.size(); ++i) uiKnown[i] = raw[i]->load();
    const auto ui = juce::JSON::parse (root.getProperty ("ui").toString());
    if (ui.isObject()) { uiState = ui; applyUiState (ui); }
    ++stateVer;
}

//============================================================================== UI bridge
void EBM9Processor::setParamFromUi (size_t i, float v)
{
    if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (paramDefs()[i].id)))
    {
        const float norm = p->convertTo0to1 (v);
        if (std::abs (p->getValue() - norm) > 1e-6f) { p->beginChangeGesture(); p->setValueNotifyingHost (norm); p->endChangeGesture(); }
    }
}

void EBM9Processor::applyUiState (const juce::var& st)
{
    const auto S = st["S"], P = st["P"], B = st["B"];
    const auto& defs = paramDefs();
    for (size_t i = 0; i < defs.size(); ++i)
    {
        const auto& d = defs[i]; juce::var v;
        if (d.voice < 0) { if (S.isObject()) v = S[juce::Identifier (d.key)]; }
        else if (P.isArray() && d.voice < P.size()) v = P[d.voice][juce::Identifier (d.key)];
        if (v.isVoid() || v.isUndefined()) continue;
        const float f = (float) (double) v;
        if (std::abs (f - uiKnown[i]) > 1e-4f) { uiKnown[i] = f; setParamFromUi (i, f); }   // only values the user changed on the panel
    }
    Model m;
    { const juce::SpinLock::ScopedLockType lock (modelLock); m = model; }
    if (B.isArray())
        for (int b = 0; b < 4 && b < B.size(); ++b)
            for (int i = 0; i < NV && i < B[b].size(); ++i)
                for (int k = 0; k < 16 && k < B[b][i].size(); ++k) m.B[b][i][k] = (uint8_t) juce::jlimit (0, 2, (int) B[b][i][k]);
    if (S.isObject())
    {
        if (S.hasProperty ("pat")) m.pat = juce::jlimit (0, 3, (int) S["pat"]);
        if (S.hasProperty ("chain")) m.chain = (bool) S["chain"];
        if (S.hasProperty ("bpm")) m.bpm = juce::jlimit (60.f, 190.f, (float) (double) S["bpm"]);
    }
    if (P.isArray()) for (int i = 0; i < NV && i < P.size(); ++i) { m.m[i] = (bool) P[i]["m"]; m.so[i] = (bool) P[i]["so"]; }
    { const juce::SpinLock::ScopedLockType lock (modelLock); model = m; }
}

void EBM9Processor::handleUiMessage (const juce::var& msg)
{
    const auto type = msg["type"].toString();
    if (type == "state")
    {
        auto* o = new juce::DynamicObject(); o->setProperty ("S", msg["S"]); o->setProperty ("P", msg["P"]); o->setProperty ("B", msg["B"]);
        uiState = juce::var (o); applyUiState (uiState);
    }
    else if (type == "play") internalPlay = true;
    else if (type == "stop") internalPlay = false;
    else if (type == "audition") { const int v = juce::jlimit (0, NV - 1, (int) msg["i"]); int a1, s1, a2, s2; auditionFifo.prepareToWrite (1, a1, s1, a2, s2); if (s1) auditionBuf[(size_t) a1] = v; else if (s2) auditionBuf[(size_t) a2] = v; auditionFifo.finishedWrite (s1 + s2); }
    else if (type == "perf") { const juce::SpinLock::ScopedLockType lock (modelLock); model.fill = (bool) msg["fill"]; model.drop = (bool) msg["drop"]; }
}

static juce::var paramVar (const ParamDef& d, float v)
{
    if (d.kind == PKind::Bool) return juce::var (v > .5f);
    if (d.kind == PKind::Int || d.kind == PKind::Choice) return juce::var ((int) std::lround (v));
    return juce::var ((double) v);
}

juce::var EBM9Processor::stateForUi()
{
    // the saved panel state with every parameter replaced by its current (possibly automated) value
    juce::var st = uiState.isObject() ? juce::JSON::parse (juce::JSON::toString (uiState)) : juce::var (new juce::DynamicObject());
    auto* root = st.getDynamicObject();
    if (! st["S"].isObject()) root->setProperty ("S", juce::var (new juce::DynamicObject()));
    if (! st["P"].isArray()) { juce::Array<juce::var> arr; for (int i = 0; i < NV; ++i) arr.add (juce::var (new juce::DynamicObject())); root->setProperty ("P", arr); }
    auto S = st["S"]; auto P = st["P"];
    const auto& defs = paramDefs();
    for (size_t i = 0; i < defs.size(); ++i)
    {
        const auto& d = defs[i]; const float v = raw[i]->load(); uiKnown[i] = v;
        if (d.voice < 0) S.getDynamicObject()->setProperty (juce::Identifier (d.key), paramVar (d, v));
        else if (auto* o = P[d.voice].getDynamicObject()) o->setProperty (juce::Identifier (d.key), paramVar (d, v));
    }
    return st;
}

juce::var EBM9Processor::collectAutomationChanges()
{
    juce::DynamicObject::Ptr S = new juce::DynamicObject(); juce::Array<juce::var> P; for (int i = 0; i < NV; ++i) P.add (juce::var (new juce::DynamicObject()));
    bool any = false; const auto& defs = paramDefs();
    for (size_t i = 0; i < defs.size(); ++i)
    {
        const float v = raw[i]->load(); if (std::abs (v - uiKnown[i]) <= 1e-4f) continue;
        uiKnown[i] = v; any = true; const auto& d = defs[i];
        if (d.voice < 0) S->setProperty (juce::Identifier (d.key), paramVar (d, v));
        else P[d.voice].getDynamicObject()->setProperty (juce::Identifier (d.key), paramVar (d, v));
    }
    if (! any) return {};
    auto* o = new juce::DynamicObject(); o->setProperty ("S", juce::var (S.get())); o->setProperty ("P", P); return juce::var (o);
}

//============================================================================== reverb rebuilds happen here, off the audio thread
void EBM9Processor::timerCallback()
{
    if (retired && ++retiredTicks > 3) { delete retired; retired = nullptr; }
    if (preparedRate <= 0 || retired) return;
    static const int iT = idxOf ("rtype"), iD = idxOf ("rdecay");
    const int type = (int) std::lround (raw[(size_t) iT]->load()); const float decay = std::round (raw[(size_t) iD]->load() * 20.f) / 20.f;
    if (! engine.reverbMatches (type, decay)) { retired = engine.exchangeReverb (new ConvReverb (preparedRate, type, decay, 7)); retiredTicks = 0; }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new EBM9Processor(); }
