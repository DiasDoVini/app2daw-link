#include "PluginEditor.h"

using namespace a2d;

//==============================================================================
Knob::Knob (juce::AudioProcessorValueTreeState& s, const juce::String& paramId, const char* captionKey, juce::Colour colour)
    : key (captionKey)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 74, 18);
    slider.setColour (juce::Slider::rotarySliderFillColourId, colour);
    slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.setColour (juce::Slider::textBoxBackgroundColourId, Colours::bg.withAlpha (0.5f));
    slider.setRotaryParameters (juce::degreesToRadians (225.0f), juce::degreesToRadians (495.0f), true);
    addAndMakeVisible (slider);

    label.setText (tr (key), juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setFont (juce::FontOptions (12.5f));
    label.setColour (juce::Label::textColourId, Colours::textDim);
    addAndMakeVisible (label);

    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (s, paramId, slider);

    // nicer value text
    if (auto* p = s.getParameter (paramId))
    {
        const auto unit = p->getLabel();
        slider.textFromValueFunction = [unit] (double v)
        {
            if (unit == "Hz")
                return v >= 1000.0 ? juce::String (v / 1000.0, v >= 10000.0 ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz";
            if (unit == "dB")
                return (v > 0.05 ? "+" : "") + juce::String (v, 1) + " dB";
            if (unit == "ms")
                return juce::String (v, v < 10.0 ? 1 : 0) + " ms";
            if (unit == ":1")
                return juce::String (v, 1) + ":1";
            return juce::String (v, 2);
        };
        slider.updateText();
    }
}

void Knob::retranslate()
{
    label.setText (tr (key), juce::dontSendNotification);
}

void Switch::retranslate()
{
    setButtonText (tr (key));
}

void Knob::resized()
{
    auto r = getLocalBounds();
    label.setBounds (r.removeFromTop (16));
    slider.setBounds (r);
}

Switch::Switch (juce::AudioProcessorValueTreeState& s, const juce::String& paramId, const char* textKey)
    : key (textKey)
{
    setButtonText (tr (key));
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (s, paramId, *this);
}

//==============================================================================
void EqCurve::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Colours::bg.withAlpha (0.6f));
    g.fillRoundedRectangle (r, 6.0f);

    const float minF = 20.0f, maxF = 20000.0f, rangeDb = 18.0f;
    auto xOf = [&] (float f) { return r.getX() + r.getWidth() * std::log (f / minF) / std::log (maxF / minF); };
    auto yOf = [&] (float db) { return r.getCentreY() - (db / rangeDb) * (r.getHeight() * 0.45f); };

    g.setFont (juce::FontOptions (10.5f));
    for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        const float x = xOf (f);
        g.setColour (Colours::panelEdge);
        g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
        g.setColour (Colours::textDim.withAlpha (0.7f));
        g.drawText (f >= 1000.0f ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f),
                    juce::Rectangle<float> (x + 2, r.getBottom() - 14, 30, 12), juce::Justification::left);
    }
    for (float db : { -12.0f, -6.0f, 0.0f, 6.0f, 12.0f })
    {
        g.setColour (db == 0.0f ? Colours::textDim.withAlpha (0.5f) : Colours::panelEdge);
        g.drawHorizontalLine ((int) yOf (db), r.getX(), r.getRight());
    }

    juce::Path curve;
    const int steps = juce::jmax (64, (int) r.getWidth() / 2);
    for (int i = 0; i <= steps; ++i)
    {
        const float f = minF * std::pow (maxF / minF, (float) i / (float) steps);
        const float y = juce::jlimit (r.getY(), r.getBottom(), yOf (fx.eqResponseDb (f)));
        if (i == 0) curve.startNewSubPath (r.getX(), y);
        else        curve.lineTo (xOf (f), y);
    }

    juce::Path fill (curve);
    fill.lineTo (r.getRight(), yOf (0.0f));
    fill.lineTo (r.getX(), yOf (0.0f));
    fill.closeSubPath();
    g.setColour (Colours::accent.withAlpha (0.12f));
    g.fillPath (fill);
    g.setColour (Colours::accent);
    g.strokePath (curve, juce::PathStrokeType (2.0f));
}

//==============================================================================
void StereoMeter::update()
{
    auto toNorm = [] (float lin)
    {
        const float db = juce::Decibels::gainToDecibels (lin, -60.0f);
        return juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f); // -60..+6 dB
    };
    const float l = toNorm (left.load()), r = toNorm (right.load());
    shownL = juce::jmax (l, shownL - 0.03f);
    shownR = juce::jmax (r, shownR - 0.03f);
    repaint();
}

void StereoMeter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (name, r.removeFromLeft (34.0f), juce::Justification::centredLeft);

    auto bar = [&] (juce::Rectangle<float> b, float v)
    {
        g.setColour (Colours::track);
        g.fillRoundedRectangle (b, 2.0f);
        const float zeroDb = 60.0f / 66.0f;
        auto filled = b.withWidth (b.getWidth() * v);
        g.setColour (v > zeroDb ? Colours::danger : v > 0.8f ? Colours::accent2 : Colours::accent);
        g.fillRoundedRectangle (filled, 2.0f);
        g.setColour (Colours::text.withAlpha (0.4f));
        g.drawVerticalLine ((int) (b.getX() + b.getWidth() * zeroDb), b.getY(), b.getBottom());
    };
    const float h = (r.getHeight() - 3.0f) / 2.0f;
    bar (r.removeFromTop (h), shownL);
    r.removeFromTop (3.0f);
    bar (r.removeFromTop (h), shownR);
}

//==============================================================================
App2DAWEditor::App2DAWEditor (App2DAWProcessor& p)
    : AudioProcessorEditor (p), proc (p),
      silenceSwitch (p.apvts, "silence", "Mute original"),
      mixInputSwitch (p.apvts, "mixInput", "Mix track input"),
      bypassSwitch (p.apvts, "bypass", "Bypass effects"),
      latencyKnob (p.apvts, "latency", "Buffer", Colours::accent2),
      inGainKnob (p.apvts, "inGain", "Input gain", Colours::accent2),
      eqSwitch (p.apvts, "eqOn", "EQUALIZER"),
      eqCurve (p.getFx()),
      hpf (p.apvts, "hpfFreq", "Low cut"),
      lowF (p.apvts, "lowFreq", "Low Hz"), lowG (p.apvts, "lowGain", "Low"),
      lmF (p.apvts, "lmFreq", "Low-mid Hz"), lmG (p.apvts, "lmGain", "Low-mid"), lmQ (p.apvts, "lmQ", "Q"),
      hmF (p.apvts, "hmFreq", "High-mid Hz"), hmG (p.apvts, "hmGain", "High-mid"), hmQ (p.apvts, "hmQ", "Q"),
      highF (p.apvts, "highFreq", "High Hz"), highG (p.apvts, "highGain", "High"),
      compSwitch (p.apvts, "compOn", "COMPRESSOR"),
      verbSwitch (p.apvts, "verbOn", "AMBIENCE"),
      limSwitch (p.apvts, "limOn", "Limiter"),
      cThresh (p.apvts, "compThresh", "Threshold"), cRatio (p.apvts, "compRatio", "Ratio"),
      cAttack (p.apvts, "compAttack", "Attack"), cRelease (p.apvts, "compRelease", "Release"),
      cMakeup (p.apvts, "compMakeup", "Makeup"),
      vSize (p.apvts, "verbSize", "Size"), vDamp (p.apvts, "verbDamp", "Damp"),
      vWidth (p.apvts, "verbWidth", "Width"), vMix (p.apvts, "verbMix", "Mix"),
      width (p.apvts, "width", "Stereo"), boost (p.apvts, "boost", "Boost", Colours::accent2),
      outGain (p.apvts, "outGain", "Output"),
      inMeter (p.meterInL, p.meterInR, "APP"),
      outMeter (p.meterOutL, p.meterOutR, "OUT")
{
    setLookAndFeel (&lnf);

    sourceBox.onChange = [this] { sourceChosen(); };
    addAndMakeVisible (sourceBox);

    refreshButton.onClick = [this] { refreshSources(); };
    addAndMakeVisible (refreshButton);


    for (auto* c : std::initializer_list<juce::Component*> {
             &silenceSwitch, &mixInputSwitch, &bypassSwitch, &latencyKnob, &inGainKnob,
             &eqSwitch, &eqCurve, &hpf, &lowF, &lowG, &lmF, &lmG, &lmQ, &hmF, &hmG, &hmQ, &highF, &highG,
             &compSwitch, &verbSwitch, &limSwitch, &cThresh, &cRatio, &cAttack, &cRelease, &cMakeup,
             &vSize, &vDamp, &vWidth, &vMix, &width, &boost, &outGain, &inMeter, &outMeter })
        addAndMakeVisible (c);

    statusLabel.setFont (juce::FontOptions (13.5f));
    statusLabel.setColour (juce::Label::textColourId, Colours::text);
    addAndMakeVisible (statusLabel);
    statsLabel.setFont (juce::FontOptions (11.5f));
    statsLabel.setColour (juce::Label::textColourId, Colours::textDim);
    addAndMakeVisible (statsLabel);
    grLabel.setFont (juce::FontOptions (11.5f));
    grLabel.setColour (juce::Label::textColourId, Colours::accent2);
    grLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (grLabel);

    langBox.addItem ("English", 1);
    langBox.addItem (juce::String (juce::CharPointer_UTF8 ("Portugu\xc3\xaas (Brasil)")), 2);
    langBox.setSelectedId (i18n::getLanguage() == i18n::Lang::ptBR ? 2 : 1, juce::dontSendNotification);
    langBox.onChange = [this]
    {
        proc.setLanguage (langBox.getSelectedId() == 2 ? i18n::Lang::ptBR : i18n::Lang::en);
        retranslate();
    };
    addAndMakeVisible (langBox);

    retranslate();
    setSize (1000, 640);
    startTimerHz (30);
}

App2DAWEditor::~App2DAWEditor()
{
    setLookAndFeel (nullptr);
}

void App2DAWEditor::retranslate()
{
    sourceBox.setTextWhenNothingSelected (tr ("Choose an application..."));
    sourceBox.setTooltip (tr ("Application whose audio will be captured (includes child processes, e.g. browser tabs)."));
    refreshButton.setButtonText (tr ("Refresh"));
    langBox.setTooltip (tr ("Language"));

    silenceSwitch.setTooltip (tr ("Lowers the app to -100 dB in the Windows mixer (you only hear the processed version) "
                                  "and compensates the gain in here. The original volume is restored when turned off or closed."));
    mixInputSwitch.setTooltip (tr ("Adds the audio arriving on the track to the captured audio. Off: app only."));
    latencyKnob.slider.setTooltip (tr ("Capture buffer headroom. Lower = less delay; higher = more stable."));

    for (auto* c : std::initializer_list<juce::Component*> {
             &silenceSwitch, &mixInputSwitch, &bypassSwitch, &latencyKnob, &inGainKnob,
             &eqSwitch, &hpf, &lowF, &lowG, &lmF, &lmG, &lmQ, &hmF, &hmG, &hmQ, &highF, &highG,
             &compSwitch, &verbSwitch, &limSwitch, &cThresh, &cRatio, &cAttack, &cRelease, &cMakeup,
             &vSize, &vDamp, &vWidth, &vMix, &width, &boost, &outGain })
    {
        if (auto* k = dynamic_cast<Knob*> (c)) k->retranslate();
        else if (auto* sw = dynamic_cast<Switch*> (c)) sw->retranslate();
    }
    refreshSources();
    repaint();
}

void App2DAWEditor::refreshSources()
{
    apps = AudioSessions::listApps();
    const auto target = proc.getCaptureTarget();

    sourceBox.clear (juce::dontSendNotification);
    sourceBox.addItem (tr ("None"), 1);
    sourceBox.addItem (tr ("Whole system (except this program)"), 2);

    int selectedId = target.kind == CaptureTarget::Kind::none ? 1
                   : target.kind == CaptureTarget::Kind::systemExceptHost ? 2 : 0;

    bool playingHeading = false, otherHeading = false;
    for (size_t i = 0; i < apps.size(); ++i)
    {
        const auto& a = apps[i];
        if (a.isActive && ! playingHeading)        { sourceBox.addSectionHeading (tr ("Playing now")); playingHeading = true; }
        else if (! a.isActive && ! otherHeading)   { sourceBox.addSectionHeading (tr ("Open programs")); otherHeading = true; }

        juce::String text (a.displayName.c_str());
        const juce::String exe (a.exeName.c_str());
        if (! text.equalsIgnoreCase (exe)) text << "  (" << exe << ")";
        if (a.isActive) text = juce::String (juce::CharPointer_UTF8 ("\xe2\x97\x8f ")) + text; // ●
        sourceBox.addItem (text, 100 + (int) i);
        if (target.kind == CaptureTarget::Kind::app && exe.equalsIgnoreCase (target.exeName))
            selectedId = 100 + (int) i;
    }

    if (target.kind == CaptureTarget::Kind::app && selectedId == 0)
    {
        sourceBox.addItem (target.displayName + "  " + tr ("(not running)"), 99);
        selectedId = 99;
    }
    sourceBox.setSelectedId (selectedId, juce::dontSendNotification);
}

void App2DAWEditor::sourceChosen()
{
    const int id = sourceBox.getSelectedId();
    CaptureTarget t;
    if (id == 1)        t.kind = CaptureTarget::Kind::none;
    else if (id == 2) { t.kind = CaptureTarget::Kind::systemExceptHost; t.displayName = tr ("System"); }
    else if (id >= 100 && id - 100 < (int) apps.size())
    {
        const auto& a = apps[(size_t) (id - 100)];
        t.kind = CaptureTarget::Kind::app;
        t.exeName = juce::String (a.exeName.c_str());
        t.displayName = juce::String (a.displayName.c_str());
    }
    else return; // "not running" placeholder: keep current target

    proc.setCaptureTarget (t);
}

void App2DAWEditor::timerCallback()
{
    inMeter.update();
    outMeter.update();
    eqCurve.repaint();

    auto& ctl = proc.getController();
    statusLabel.setText (ctl.getStatusText(), juce::dontSendNotification);
    const auto st = ctl.getStatus();
    statusLabel.setColour (juce::Label::textColourId,
                           st == CaptureController::Status::capturing ? Colours::accent
                         : st == CaptureController::Status::error ? Colours::danger : Colours::accent2);

    auto& rd = proc.getReader();
    juce::String stats;
    stats << "buffer " << juce::String (rd.fillMs.load(), 1) << " ms   " << tr ("drift") << " " << juce::String (rd.ratioPpm.load(), 0)
          << " ppm   " << tr ("dropouts") << " " << (int) rd.underruns.load();
    if (ctl.getCompensationGain() > 1.5f) stats << "   " << tr ("original muted");
    if (rd.guardTrips.load() > 0) stats << "   " << tr ("peak protection") << ": " << (int) rd.guardTrips.load();
    statsLabel.setText (stats, juce::dontSendNotification);

    const float gr = proc.getFx().gainReductionDb.load();
    const float lr = proc.getFx().limiterReductionDb.load();
    grLabel.setText ("GR " + juce::String (gr, 1) + " dB   Lim " + juce::String (lr, 1) + " dB", juce::dontSendNotification);

    // keep the list fresh (apps open/close) unless the user is choosing
    if (--refreshCountdown <= 0 && ! sourceBox.isPopupActive())
    {
        refreshCountdown = 30 * 3;
        refreshSources();
    }
}

void App2DAWEditor::paint (juce::Graphics& g)
{
    g.fillAll (Colours::bg);

    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText ("App2DAW", 20, 12, 110, 30, juce::Justification::centredLeft);
    g.setColour (Colours::accent);
    g.drawText ("Link", 116, 12, 60, 30, juce::Justification::centredLeft);
    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (proc.isStandalone() ? tr ("standalone") : tr ("plugin"), 172, 19, 100, 20, juce::Justification::centredLeft);

    for (auto r : { sourcePanel, eqPanel, compPanel, verbPanel, outPanel })
    {
        g.setColour (Colours::panel);
        g.fillRoundedRectangle (r.toFloat(), 8.0f);
        g.setColour (Colours::panelEdge);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 8.0f, 1.0f);
    }

    g.setColour (Colours::textDim);
    g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
    g.drawText (tr ("SOURCE"), sourcePanel.getX() + 14, sourcePanel.getY() + 8, 100, 18, juce::Justification::centredLeft);
    g.drawText (tr ("OUTPUT"), outPanel.getX() + 14, outPanel.getY() + 8, 100, 18, juce::Justification::centredLeft);
}

void App2DAWEditor::resized()
{
    auto area = getLocalBounds().reduced (14);

    auto header = area.removeFromTop (40);
    langBox.setBounds (header.removeFromRight (130).reduced (0, 8));
    header.removeFromRight (10);
    outMeter.setBounds (header.removeFromRight (230).reduced (0, 10));
    header.removeFromRight (16);
    inMeter.setBounds (header.removeFromRight (230).reduced (0, 10));
    area.removeFromTop (6);

    // ---- source -------------------------------------------------------------
    sourcePanel = area.removeFromTop (118);
    {
        auto r = sourcePanel.reduced (14, 8);
        auto knobs = r.removeFromRight (170);
        latencyKnob.setBounds (knobs.removeFromLeft (85));
        inGainKnob.setBounds (knobs);
        r.removeFromRight (10);

        r.removeFromTop (20);
        auto row1 = r.removeFromTop (32);
        sourceBox.setBounds (row1.removeFromLeft (400));
        row1.removeFromLeft (8);
        refreshButton.setBounds (row1.removeFromLeft (90));
        row1.removeFromLeft (12);
        statusLabel.setBounds (row1);

        r.removeFromTop (8);
        auto row2 = r.removeFromTop (26);
        silenceSwitch.setBounds (row2.removeFromLeft (180));
        mixInputSwitch.setBounds (row2.removeFromLeft (210));
        bypassSwitch.setBounds (row2.removeFromLeft (160));
        statsLabel.setBounds (row2);
    }
    area.removeFromTop (10);

    // ---- EQ -----------------------------------------------------------------
    eqPanel = area.removeFromTop (262);
    {
        auto r = eqPanel.reduced (14, 8);
        eqSwitch.setBounds (r.removeFromTop (24).removeFromLeft (200));
        r.removeFromTop (4);
        eqCurve.setBounds (r.removeFromTop (124));
        r.removeFromTop (6);
        Knob* ks[] = { &hpf, &lowF, &lowG, &lmF, &lmG, &lmQ, &hmF, &hmG, &hmQ, &highF, &highG };
        const int w = r.getWidth() / 11;
        for (auto* k : ks) k->setBounds (r.removeFromLeft (w));
    }
    area.removeFromTop (10);

    // ---- bottom row -----------------------------------------------------------
    auto bottom = area;
    compPanel = bottom.removeFromLeft (420);
    bottom.removeFromLeft (10);
    verbPanel = bottom.removeFromLeft (330);
    bottom.removeFromLeft (10);
    outPanel = bottom;

    auto layoutKnobs = [] (juce::Rectangle<int> r, std::initializer_list<Knob*> ks)
    {
        const int w = r.getWidth() / (int) ks.size();
        for (auto* k : ks) k->setBounds (r.removeFromLeft (w));
    };

    {
        auto r = compPanel.reduced (14, 8);
        auto top = r.removeFromTop (24);
        compSwitch.setBounds (top.removeFromLeft (180));
        grLabel.setBounds (top);
        r.removeFromTop (8);
        layoutKnobs (r.removeFromTop (96), { &cThresh, &cRatio, &cAttack, &cRelease, &cMakeup });
    }
    {
        auto r = verbPanel.reduced (14, 8);
        verbSwitch.setBounds (r.removeFromTop (24).removeFromLeft (180));
        r.removeFromTop (8);
        layoutKnobs (r.removeFromTop (96), { &vSize, &vDamp, &vWidth, &vMix });
    }
    {
        auto r = outPanel.reduced (14, 8);
        limSwitch.setBounds (r.removeFromTop (24).removeFromRight (110));
        r.removeFromTop (8);
        layoutKnobs (r.removeFromTop (96), { &width, &boost, &outGain });
    }
}
