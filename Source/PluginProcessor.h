#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "Engine.h"
#include "Params.h"

class EBM9Processor : public juce::AudioProcessor, private juce::Timer
{
public:
    EBM9Processor();
    ~EBM9Processor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "EBM-9"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //============================================================================== UI bridge (message thread)
    void handleUiMessage (const juce::var& msg);
    juce::var stateForUi();                       // { S, P, B } or void when nothing saved yet
    juce::var collectAutomationChanges();         // params changed by the host since the UI last saw them
    int stateVersion() const { return stateVer.load(); }

    juce::AudioProcessorValueTreeState apvts;
    ebm::Engine engine;
    std::atomic<bool> internalPlay { false }, hostPlaying { false };

private:
    struct Model { uint8_t B[4][ebm::NV][16] {}; int pat = 0; bool chain = false; bool m[ebm::NV] {}, so[ebm::NV] {}; float bpm = 128; bool fill = false, drop = false; };
    Model model, audioModel; juce::SpinLock modelLock;
    juce::var uiState;                            // last full UI state (persisted with the project)
    std::vector<std::atomic<float>*> raw;         // parameter values, same order as paramDefs()
    std::vector<float> uiKnown;                   // what the UI last reported / was told, per parameter
    std::atomic<int> stateVer { 0 };

    // audition requests from the UI -> audio thread
    juce::AbstractFifo auditionFifo { 64 }; std::array<int, 64> auditionBuf {};

    std::vector<float> monoTmp;
    ebm::ConvReverb* retired = nullptr; int retiredTicks = 0; double preparedRate = 0;
    void timerCallback() override;
    void applyUiState (const juce::var& st);
    void setParamFromUi (size_t index, float value);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EBM9Processor)
};
