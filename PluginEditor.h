#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"

class EBM9Editor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit EBM9Editor (EBM9Processor&);
    ~EBM9Editor() override;
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff16171a)); }

private:
    EBM9Processor& proc;
    std::unique_ptr<juce::WebBrowserComponent> web;
    bool pageReady = false; int sentVersion = -1;
    void timerCallback() override;
    void sendLoad();
    std::optional<juce::WebBrowserComponent::Resource> getResource (const juce::String& url);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EBM9Editor)
};
