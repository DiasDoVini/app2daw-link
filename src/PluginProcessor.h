#pragma once

#include "capture/CaptureController.h"
#include "capture/CaptureReader.h"
#include "dsp/FxChain.h"
#include "i18n/Tr.h"

#include <juce_audio_processors/juce_audio_processors.h>

class App2DAWProcessor : public juce::AudioProcessor
{
public:
    App2DAWProcessor();
    ~App2DAWProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    // A live source: never let the host consider the tail finished and suspend us.
    double getTailLengthSeconds() const override { return std::numeric_limits<double>::infinity(); }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==============================================================================
    void setCaptureTarget (const a2d::CaptureTarget& t);
    a2d::CaptureTarget getCaptureTarget() const { return controller.getTarget(); }

    void setLanguage (a2d::i18n::Lang l);

    a2d::CaptureController& getController() noexcept { return controller; }
    a2d::CaptureReader& getReader() noexcept { return reader; }
    a2d::FxChain& getFx() noexcept { return fx; }

    juce::AudioProcessorValueTreeState apvts;

    // Peak meters (linear) for the UI.
    std::atomic<float> meterInL { 0 }, meterInR { 0 }, meterOutL { 0 }, meterOutR { 0 };

    bool isStandalone() const noexcept { return wrapperType == wrapperType_Standalone; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    a2d::FxParams readFxParams() const;

    a2d::CaptureController controller;
    a2d::CaptureReader reader;
    a2d::FxChain fx;

    juce::AudioBuffer<float> captureBuffer;
    juce::SmoothedValue<float> inGainSmoothed;

    // cached raw parameter pointers (audio-thread safe reads)
    std::atomic<float>* pBypass = nullptr;
    std::atomic<float>* pSilence = nullptr;
    std::atomic<float>* pMixInput = nullptr;
    std::atomic<float>* pLatency = nullptr;
    std::atomic<float>* pInGain = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (App2DAWProcessor)
};
