#include "PluginEditor.h"
#include "BinaryData.h"

static const char* mimeFor (const juce::String& f)
{
    if (f.endsWithIgnoreCase (".html")) return "text/html";
    if (f.endsWithIgnoreCase (".js")) return "text/javascript";
    if (f.endsWithIgnoreCase (".css")) return "text/css";
    if (f.endsWithIgnoreCase (".ttf")) return "font/ttf";
    if (f.endsWithIgnoreCase (".woff2")) return "font/woff2";
    return "application/octet-stream";
}

EBM9Editor::EBM9Editor (EBM9Processor& p) : AudioProcessorEditor (p), proc (p)
{
    using Opts = juce::WebBrowserComponent::Options;
    web = std::make_unique<juce::WebBrowserComponent> (Opts {}
        .withNativeIntegrationEnabled()
        .withKeepPageLoadedWhenBrowserIsHidden()
        .withResourceProvider ([this] (const juce::String& url) { return getResource (url); })
        .withEventListener ("ebm", [this] (juce::var msg)
        {
            if (msg["type"].toString() == "ready") { pageReady = true; sendLoad(); return; }
            proc.handleUiMessage (msg);
        }));
    addAndMakeVisible (*web);
    web->goToURL (juce::WebBrowserComponent::getResourceProviderRoot());
    setResizable (true, true);
    setResizeLimits (760, 600, 2400, 2000);
    setSize (1120, 920);
    startTimerHz (30);
}

EBM9Editor::~EBM9Editor() { stopTimer(); }

void EBM9Editor::resized() { if (web) web->setBounds (getLocalBounds()); }

std::optional<juce::WebBrowserComponent::Resource> EBM9Editor::getResource (const juce::String& url)
{
    const auto file = (url == "/" || url.isEmpty()) ? juce::String ("index.html") : url.fromLastOccurrenceOf ("/", false, false).upToFirstOccurrenceOf ("?", false, false);
    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
    {
        if (file != BinaryData::originalFilenames[i]) continue;
        int size = 0; const char* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
        if (data == nullptr) break;
        std::vector<std::byte> bytes ((size_t) size); std::memcpy (bytes.data(), data, (size_t) size);
        return juce::WebBrowserComponent::Resource { std::move (bytes), mimeFor (file) };
    }
    return std::nullopt;
}

void EBM9Editor::sendLoad()
{
    if (! web) return;
    auto* o = new juce::DynamicObject();
    o->setProperty ("state", proc.stateForUi());
    o->setProperty ("host", juce::var (proc.hostPlaying.load()));
    web->emitEventIfBrowserIsVisible ("load", juce::var (o));
    sentVersion = proc.stateVersion();
}

void EBM9Editor::timerCallback()
{
    if (! web || ! pageReady) return;
    if (proc.stateVersion() != sentVersion) sendLoad();
    auto* o = new juce::DynamicObject();
    o->setProperty ("s", proc.engine.uiStep.load());
    o->setProperty ("b", proc.engine.uiBank.load());
    o->setProperty ("run", proc.engine.uiRunning.load());
    o->setProperty ("bpm", (double) proc.engine.uiBpm.load());
    o->setProperty ("host", proc.hostPlaying.load());
    o->setProperty ("play", proc.internalPlay.load());
    web->emitEventIfBrowserIsVisible ("pos", juce::var (o));
    const auto changes = proc.collectAutomationChanges();
    if (! changes.isVoid()) web->emitEventIfBrowserIsVisible ("auto", changes);
}
