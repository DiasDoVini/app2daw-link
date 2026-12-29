#include "PluginProcessor.h"
#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;

namespace
{
    std::unique_ptr<juce::AudioParameterFloat> floatParam (const char* id, const char* name, float lo, float hi,
                                                           float def, float skewCentre = 0.0f, const char* unit = "")
    {
        juce::NormalisableRange<float> range (lo, hi);
        if (skewCentre > 0.0f) range.setSkewForCentre (skewCentre);
        return std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, range, def,
                                                            juce::AudioParameterFloatAttributes().withLabel (unit));
    }

    std::unique_ptr<juce::AudioParameterBool> boolParam (const char* id, const char* name, bool def)
    {
        return std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def);
    }
}

APVTS::ParameterLayout App2DAWProcessor::createLayout()
{
    APVTS::ParameterLayout l;

    // Source / routing
    l.add (boolParam ("bypass", "Bypass", false));
    l.add (boolParam ("silence", "Mute original", true));
    l.add (boolParam ("mixInput", "Mix track input", false));
    l.add (floatParam ("latency", "Buffer", 10.0f, 250.0f, 40.0f, 50.0f, "ms"));
    l.add (floatParam ("inGain", "Input gain", -24.0f, 24.0f, 0.0f, 0.0f, "dB"));

    // EQ
    l.add (boolParam ("eqOn", "EQ", true));
    l.add (floatParam ("hpfFreq", "Low cut (HPF)", 20.0f, 1000.0f, 20.0f, 120.0f, "Hz"));
    l.add (floatParam ("lowFreq", "Low freq", 20.0f, 1000.0f, 100.0f, 150.0f, "Hz"));
    l.add (floatParam ("lowGain", "Low", -18.0f, 18.0f, 0.0f, 0.0f, "dB"));
    l.add (floatParam ("lmFreq", "Low-mid freq", 80.0f, 5000.0f, 400.0f, 600.0f, "Hz"));
    l.add (floatParam ("lmGain", "Low-mid", -18.0f, 18.0f, 0.0f, 0.0f, "dB"));
    l.add (floatParam ("lmQ", "Low-mid Q", 0.2f, 8.0f, 1.0f, 1.2f));
    l.add (floatParam ("hmFreq", "High-mid freq", 500.0f, 16000.0f, 3000.0f, 3000.0f, "Hz"));
    l.add (floatParam ("hmGain", "High-mid", -18.0f, 18.0f, 0.0f, 0.0f, "dB"));
    l.add (floatParam ("hmQ", "High-mid Q", 0.2f, 8.0f, 1.0f, 1.2f));
    l.add (floatParam ("highFreq", "High freq", 1000.0f, 20000.0f, 10000.0f, 6000.0f, "Hz"));
    l.add (floatParam ("highGain", "High", -18.0f, 18.0f, 0.0f, 0.0f, "dB"));

    // Compressor
    l.add (boolParam ("compOn", "Compressor", false));
    l.add (floatParam ("compThresh", "Threshold", -60.0f, 0.0f, -18.0f, 0.0f, "dB"));
    l.add (floatParam ("compRatio", "Ratio", 1.0f, 20.0f, 3.0f, 4.0f, ":1"));
    l.add (floatParam ("compAttack", "Attack", 0.1f, 200.0f, 10.0f, 15.0f, "ms"));
    l.add (floatParam ("compRelease", "Release", 10.0f, 1000.0f, 120.0f, 150.0f, "ms"));
    l.add (floatParam ("compMakeup", "Makeup", 0.0f, 24.0f, 0.0f, 0.0f, "dB"));

    // Ambience
    l.add (boolParam ("verbOn", "Ambience", false));
    l.add (floatParam ("verbSize", "Size", 0.0f, 1.0f, 0.5f));
    l.add (floatParam ("verbDamp", "Damping", 0.0f, 1.0f, 0.5f));
    l.add (floatParam ("verbWidth", "Reverb width", 0.0f, 1.0f, 1.0f));
    l.add (floatParam ("verbMix", "Mix", 0.0f, 1.0f, 0.25f));

    // Output
    l.add (floatParam ("width", "Stereo width", 0.0f, 2.0f, 1.0f));
    l.add (floatParam ("boost", "Boost", 0.0f, 18.0f, 0.0f, 0.0f, "dB"));
    l.add (boolParam ("limOn", "Limiter", true));
    l.add (floatParam ("outGain", "Output", -24.0f, 6.0f, 0.0f, 0.0f, "dB"));

    return l;
}

App2DAWProcessor::App2DAWProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "A2D", createLayout())
{
    pBypass   = apvts.getRawParameterValue ("bypass");
    pSilence  = apvts.getRawParameterValue ("silence");
    pMixInput = apvts.getRawParameterValue ("mixInput");
    pLatency  = apvts.getRawParameterValue ("latency");
    pInGain   = apvts.getRawParameterValue ("inGain");

    controller.bindSilenceParameter (pSilence);
}

App2DAWProcessor::~App2DAWProcessor() = default;

bool App2DAWProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo())
        return false;
    const auto in = layouts.getMainInputChannelSet();
    return in.isDisabled() || in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
}

void App2DAWProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    controller.setSampleRate (sampleRate);
    reader.prepare (sampleRate);
    fx.prepare (sampleRate, samplesPerBlock);
    captureBuffer.setSize (2, samplesPerBlock, false, true, false);
    inGainSmoothed.reset (sampleRate, 0.05);
    inGainSmoothed.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (pInGain->load()));
}

a2d::FxParams App2DAWProcessor::readFxParams() const
{
    auto v = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    a2d::FxParams p;
    p.eqOn = v ("eqOn") > 0.5f;
    p.hpfFreq = v ("hpfFreq");
    p.lowFreq = v ("lowFreq");   p.lowGain = v ("lowGain");
    p.lmFreq = v ("lmFreq");     p.lmGain = v ("lmGain");   p.lmQ = v ("lmQ");
    p.hmFreq = v ("hmFreq");     p.hmGain = v ("hmGain");   p.hmQ = v ("hmQ");
    p.highFreq = v ("highFreq"); p.highGain = v ("highGain");
    p.compOn = v ("compOn") > 0.5f;
    p.compThresh = v ("compThresh"); p.compRatio = v ("compRatio");
    p.compAttack = v ("compAttack"); p.compRelease = v ("compRelease"); p.compMakeup = v ("compMakeup");
    p.verbOn = v ("verbOn") > 0.5f;
    p.verbSize = v ("verbSize"); p.verbDamp = v ("verbDamp"); p.verbWidth = v ("verbWidth"); p.verbMix = v ("verbMix");
    p.width = v ("width");
    p.boost = v ("boost");
    p.limOn = v ("limOn") > 0.5f;
    p.outGain = v ("outGain");
    return p;
}

static float peakOf (const float* x, int n)
{
    float m = 0.0f;
    for (int i = 0; i < n; ++i) m = juce::jmax (m, std::abs (x[i]));
    return m;
}

void App2DAWProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int numIn = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();
    if (n == 0 || numOut < 2) return;

    // Mono input -> duplicate to both channels.
    if (numIn == 1)
        buffer.copyFrom (1, 0, buffer, 0, 0, n);

    if (captureBuffer.getNumSamples() < n)
        captureBuffer.setSize (2, n, false, false, true); // only if the host broke its promise

    // ---- pull captured app audio (always, so the buffer keeps flowing) ----
    reader.setTargetLatencyMs (pLatency->load());
    reader.read (controller.getCapture(), controller.getFlushRequest(), controller.getCompensationGain(),
                 captureBuffer.getWritePointer (0), captureBuffer.getWritePointer (1), n);

    inGainSmoothed.setTargetValue (juce::Decibels::decibelsToGain (pInGain->load()));
    {
        auto* cl = captureBuffer.getWritePointer (0);
        auto* cr = captureBuffer.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float g = inGainSmoothed.getNextValue();
            cl[i] *= g;
            cr[i] *= g;
        }
        meterInL = juce::jmax (peakOf (cl, n), meterInL.load() * 0.8f);
        meterInR = juce::jmax (peakOf (cr, n), meterInR.load() * 0.8f);
    }

    const bool mixInput = pMixInput->load() > 0.5f && numIn > 0;
    for (int ch = 0; ch < 2; ++ch)
    {
        if (mixInput)
            buffer.addFrom (ch, 0, captureBuffer, ch, 0, n);
        else
            buffer.copyFrom (ch, 0, captureBuffer, ch, 0, n);
    }
    for (int ch = 2; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, n);

    if (pBypass->load() < 0.5f)
        fx.process (buffer, readFxParams());

    meterOutL = juce::jmax (peakOf (buffer.getReadPointer (0), n), meterOutL.load() * 0.8f);
    meterOutR = juce::jmax (peakOf (buffer.getReadPointer (1), n), meterOutR.load() * 0.8f);
}

//==============================================================================
void App2DAWProcessor::setCaptureTarget (const a2d::CaptureTarget& t)
{
    controller.setTarget (t);
}

void App2DAWProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    auto t = controller.getTarget();
    juce::ValueTree src ("Source");
    src.setProperty ("kind", (int) t.kind, nullptr);
    src.setProperty ("exe", t.exeName, nullptr);
    src.setProperty ("name", t.displayName, nullptr);
    state.setProperty ("uiLanguage", a2d::i18n::langCode (a2d::i18n::getLanguage()), nullptr);
    state.removeChild (state.getChildWithName ("Source"), nullptr);
    state.appendChild (src, nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void App2DAWProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr) return;

    auto state = juce::ValueTree::fromXml (*xml);
    if (! state.hasType (apvts.state.getType())) return;

    if (auto src = state.getChildWithName ("Source"); src.isValid())
    {
        a2d::CaptureTarget t;
        t.kind = (a2d::CaptureTarget::Kind) juce::jlimit (0, 2, (int) src.getProperty ("kind", 0));
        t.exeName = src.getProperty ("exe").toString();
        t.displayName = src.getProperty ("name").toString();
        controller.setTarget (t);
        state.removeChild (src, nullptr);
    }
    // Language is stored in the plugin state; projects saved before it existed keep the default (English).
    a2d::i18n::setLanguage (a2d::i18n::langFromCode (state.getProperty ("uiLanguage", "en").toString()));
    apvts.replaceState (state);
}

void App2DAWProcessor::setLanguage (a2d::i18n::Lang l)
{
    a2d::i18n::setLanguage (l);
}

juce::AudioProcessorEditor* App2DAWProcessor::createEditor()
{
    return new App2DAWEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new App2DAWProcessor();
}
