#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace a2d
{

namespace Colours
{
    const juce::Colour bg        { 0xff15171c };
    const juce::Colour panel     { 0xff1e2128 };
    const juce::Colour panelEdge { 0xff2b2f38 };
    const juce::Colour text      { 0xffe6e8ee };
    const juce::Colour textDim   { 0xff8b919e };
    const juce::Colour accent    { 0xff3ad0b5 };   // teal
    const juce::Colour accent2   { 0xffff9f43 };   // orange
    const juce::Colour danger    { 0xffff5e62 };
    const juce::Colour track     { 0xff2c313b };
}

class A2DLookAndFeel : public juce::LookAndFeel_V4
{
public:
    A2DLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;

    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;

    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;

    juce::Font getLabelFont (juce::Label&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
};

} // namespace a2d
