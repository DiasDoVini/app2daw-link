// Renders the plugin editor offscreen to a PNG (layout check without a host).
#include "PluginProcessor.h"
#include "PluginEditor.h"

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juce;
    const juce::File out (argc > 1 ? juce::String (argv[1]) : juce::String ("ui_snapshot.png"));

    App2DAWProcessor p;
    p.prepareToPlay (48000.0, 480);
    p.apvts.getParameter ("lowGain")->setValueNotifyingHost (p.apvts.getParameterRange ("lowGain").convertTo0to1 (4.0f));
    p.apvts.getParameter ("hmGain")->setValueNotifyingHost (p.apvts.getParameterRange ("hmGain").convertTo0to1 (-3.0f));
    p.apvts.getParameter ("compOn")->setValueNotifyingHost (1.0f);

    // run one block so the EQ display has coefficients
    juce::AudioBuffer<float> buf (2, 480);
    juce::MidiBuffer midi;
    p.processBlock (buf, midi);

    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    juce::Thread::sleep (600); // let the capture thread report status

    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    out.deleteFile();
    juce::FileOutputStream os (out);
    juce::PNGImageFormat().writeImageToStream (img, os);
    std::printf ("wrote %s (%dx%d)\n", out.getFullPathName().toRawUTF8(), img.getWidth(), img.getHeight());
    return 0;
}
