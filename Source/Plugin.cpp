#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <BinaryData.h>
#include "Analyzer.h"

// Ajustes globales del plugin: carpeta de las fotos, ajuste en dB y plantilla.
static std::unique_ptr<juce::PropertiesFile> openSettings()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "SpectrumChart";
    o.folderName = "NivelAudio";
    o.filenameSuffix = "settings";
    o.osxLibrarySubFolder = "Application Support";
    return std::make_unique<juce::PropertiesFile> (o);
}

class SpectrumProcessor : public juce::AudioProcessor
{
public:
    SpectrumProcessor()
        : AudioProcessor (BusesProperties().withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                                           .withOutput ("Output", juce::AudioChannelSet::stereo(), true)) {}

    void prepareToPlay (double sr, int) override { analyzer.prepare (sr); }
    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        const auto in = l.getMainInputChannelSet();
        return in == l.getMainOutputChannelSet()
            && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
    }

    // Solo escucha: el audio pasa sin tocarse.
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        analyzer.process (buffer.getArrayOfReadPointers(), getTotalNumInputChannels(), buffer.getNumSamples());
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Spectrum Chart"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    Analyzer analyzer;
};

class SpectrumEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SpectrumEditor (SpectrumProcessor& p)
        : AudioProcessorEditor (p), processor (p), settings (openSettings()), web (makeOptions())
    {
        addAndMakeVisible (web);
        setResizable (true, true);
        setResizeLimits (900, 600, 2600, 1400);
        setSize (1280, 720);
        web.goToURL (juce::WebBrowserComponent::getResourceProviderRoot());
        startTimerHz (10);
    }

    void resized() override { web.setBounds (getLocalBounds()); }

private:
    static juce::String resourceText (const char* data, int size) { return juce::String::fromUTF8 (data, size); }

    juce::WebBrowserComponent::Options makeOptions()
    {
        using Web = juce::WebBrowserComponent;

        return Web::Options{}
            .withBackend (Web::Options::Backend::webview2)
            .withWinWebView2Options (Web::Options::WinWebView2{}
                .withUserDataFolder (juce::File::getSpecialLocation (juce::File::tempDirectory)
                                         .getChildFile ("NivelSpectrumChart")))
            .withNativeIntegrationEnabled()
            .withUserScript (resourceText (BinaryData::html2canvas_min_js, BinaryData::html2canvas_min_jsSize))
            .withUserScript (resourceText (BinaryData::bridge_js, BinaryData::bridge_jsSize))
            .withResourceProvider ([] (const juce::String& path) -> std::optional<Web::Resource>
            {
                if (path != "/" && path != "/index.html") return std::nullopt;
                auto* d = reinterpret_cast<const std::byte*> (BinaryData::spectrum_chart_html);
                return Web::Resource { { d, d + BinaryData::spectrum_chart_htmlSize }, "text/html" };
            })
            .withEventListener ("ready",    [this] (const juce::var&)   { sendInit(); })
            .withEventListener ("freqs",    [this] (const juce::var& v) { setFrequencies (v); })
            .withEventListener ("freeze",   [this] (const juce::var& v) { processor.analyzer.setFrozen ((bool) v); lastSent.clear(); })
            .withEventListener ("reset",    [this] (const juce::var&)   { processor.analyzer.reset(); })
            .withEventListener ("offset",   [this] (const juce::var& v) { settings->setValue ("offset", (double) v); lastSent.clear(); })
            .withEventListener ("stem",     [this] (const juce::var& v) { settings->setValue ("stem", (bool) v); settings->saveIfNeeded(); lastSent.clear(); })
            .withEventListener ("template", [this] (const juce::var& v) { settings->setValue ("template", juce::JSON::toString (v)); settings->saveIfNeeded(); })
            .withEventListener ("folder",   [this] (const juce::var&)   { chooseFolder ({}, {}); })
            .withEventListener ("png",      [this] (const juce::var& v) { savePng (v); });
    }

    void sendInit()
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("template", juce::JSON::parse (settings->getValue ("template")));
        o->setProperty ("offset", settings->getDoubleValue ("offset", 0.0));
        o->setProperty ("stem", settings->getBoolValue ("stem", false));
        o->setProperty ("frozen", processor.analyzer.isFrozen());
        web.emitEventIfBrowserIsVisible ("init", juce::var (o));
        lastSent.clear();
        ready = true;
    }

    void setFrequencies (const juce::var& v)
    {
        if (auto* a = v.getArray())
            for (int i = 0; i < juce::jmin (a->size(), Analyzer::numBands); ++i)
                processor.analyzer.setFrequency (i, (float) (double) a->getReference (i));
    }

    void timerCallback() override
    {
        if (! ready) return;

        const float offset = (float) settings->getDoubleValue ("offset", 0.0);
        const bool stem = settings->getBoolValue ("stem", false);
        juce::Array<juce::var> values;
        for (int i = 0; i < Analyzer::numBands; ++i)
        {
            const float db = processor.analyzer.getPeakDb (i);
            const float hz = processor.analyzer.getFrequency (i);
            values.add (db <= Analyzer::silence ? -200 : Analyzer::toDisplayDb (db + offset
                           + (stem ? Analyzer::stemCompensationDb (hz) : 0.0f), hz));
        }

        const auto text = juce::JSON::toString (juce::var (values), true);
        if (text == lastSent) return;   // sin cambios no se redibuja
        lastSent = text;
        web.emitEventIfBrowserIsVisible ("levels", juce::var (values));
    }

    void status (const juce::String& text) { web.emitEventIfBrowserIsVisible ("status", text); }

    void chooseFolder (const juce::String& name, const juce::MemoryBlock& png)
    {
        chooser = std::make_unique<juce::FileChooser> ("Carpeta para las fotos",
            juce::File::getSpecialLocation (juce::File::userPicturesDirectory));

        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [this, name, png] (const juce::FileChooser& fc)
            {
                const auto dir = fc.getResult();
                if (dir == juce::File()) { if (png.getSize() > 0) status ("Foto no guardada: no elegiste carpeta."); return; }
                settings->setValue ("folder", dir.getFullPathName());
                settings->saveIfNeeded();
                if (png.getSize() > 0) write (dir, name, png);
                else status (juce::String::fromUTF8 ("Carpeta de fotos: ") + dir.getFullPathName());
            });
    }

    void savePng (const juce::var& v)
    {
        const auto url = v["data"].toString();
        juce::MemoryOutputStream out;
        if (! juce::Base64::convertFromBase64 (out, url.fromFirstOccurrenceOf (",", false, false)) || out.getDataSize() == 0)
        {
            status ("No se pudo crear la imagen.");
            return;
        }

        auto name = juce::File::createLegalFileName (v["name"].toString()).trim();
        if (name.isEmpty() || name == ".png") name = "spectrum_chart.png";

        const juce::File dir (settings->getValue ("folder"));
        if (settings->getValue ("folder").isNotEmpty() && dir.isDirectory())
            write (dir, name, out.getMemoryBlock());
        else
            chooseFolder (name, out.getMemoryBlock());
    }

    void write (const juce::File& dir, const juce::String& name, const juce::MemoryBlock& png)
    {
        const auto file = dir.getChildFile (name).getNonexistentSibling();   // no sobrescribe
        status (file.replaceWithData (png.getData(), png.getSize())
                    ? juce::String::fromUTF8 ("Foto guardada: ") + file.getFullPathName()
                    : juce::String ("No se pudo escribir en esa carpeta."));
    }

    SpectrumProcessor& processor;
    std::unique_ptr<juce::PropertiesFile> settings;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String lastSent;
    bool ready = false;
    juce::WebBrowserComponent web;
};

juce::AudioProcessorEditor* SpectrumProcessor::createEditor() { return new SpectrumEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SpectrumProcessor(); }
