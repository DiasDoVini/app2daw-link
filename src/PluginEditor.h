#pragma once

#include "PluginProcessor.h"
#include "capture/AudioSessions.h"
#include "i18n/Tr.h"
#include "ui/A2DLookAndFeel.h"

#include <juce_audio_processors/juce_audio_processors.h>

// Rotary knob + caption, bound to a parameter.
struct Knob : public juce::Component
{
    Knob (juce::AudioProcessorValueTreeState& s, const juce::String& paramId, const char* captionKey,
          juce::Colour colour = a2d::Colours::accent);

    void resized() override;
    void retranslate();

    const char* key;
    juce::Slider slider;
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

// Section-enable switch bound to a bool parameter.
struct Switch : public juce::ToggleButton
{
    Switch (juce::AudioProcessorValueTreeState& s, const juce::String& paramId, const char* textKey);
    void retranslate();
    const char* key;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attachment;
};

class EqCurve : public juce::Component
{
public:
    explicit EqCurve (a2d::FxChain& f) : fx (f) {}
    void paint (juce::Graphics&) override;

private:
    a2d::FxChain& fx;
};

class StereoMeter : public juce::Component
{
public:
    StereoMeter (std::atomic<float>& l, std::atomic<float>& r, juce::String caption) : left (l), right (r), name (std::move (caption)) {}
    void paint (juce::Graphics&) override;
    void update();

private:
    std::atomic<float>& left;
    std::atomic<float>& right;
    juce::String name;
    float shownL = 0, shownR = 0;
};

class App2DAWEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit App2DAWEditor (App2DAWProcessor&);
    ~App2DAWEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void refreshSources();
    void retranslate();
    void sourceChosen();

    App2DAWProcessor& proc;
    a2d::A2DLookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 500 };

    // source row
    juce::ComboBox sourceBox;
    juce::TextButton refreshButton;
    juce::ComboBox langBox;
    Switch silenceSwitch, mixInputSwitch, bypassSwitch;
    juce::Label statusLabel, statsLabel;
    Knob latencyKnob, inGainKnob;
    std::vector<a2d::AudioApp> apps;
    int refreshCountdown = 0;

    // EQ
    Switch eqSwitch;
    EqCurve eqCurve;
    Knob hpf, lowF, lowG, lmF, lmG, lmQ, hmF, hmG, hmQ, highF, highG;

    // dynamics / ambience / output
    Switch compSwitch, verbSwitch, limSwitch;
    Knob cThresh, cRatio, cAttack, cRelease, cMakeup;
    Knob vSize, vDamp, vWidth, vMix;
    Knob width, boost, outGain;
    juce::Label grLabel;

    StereoMeter inMeter, outMeter;

    juce::Rectangle<int> eqPanel, compPanel, verbPanel, outPanel, sourcePanel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (App2DAWEditor)
};
