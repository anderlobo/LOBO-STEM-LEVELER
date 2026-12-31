#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

// Punto medio en UTF-8 explicito: escrito directo en un literal aparece como dos caracteres raros
static juce::String dotSep() { return juce::String::fromUTF8 ("  \xc2\xb7  "); }

namespace Palette
{
    const juce::Colour bgOuter      { 0xff060607 };
    const juce::Colour bgChassis    { 0xff0c0c0e };
    const juce::Colour bgPanel      { 0xff111114 };
    const juce::Colour bgWell       { 0xff080809 };
    const juce::Colour borderDark   { 0xff242429 };
    const juce::Colour highlightTop { 0x12ffffff };
    const juce::Colour cyanDark     { 0xff0891b2 };
    const juce::Colour cyanLight    { 0xff22d3ee };
    const juce::Colour amber        { 0xfff59e0b };
    const juce::Colour emerald      { 0xff10b981 };
    const juce::Colour redClip      { 0xffef4444 };
    const juce::Colour textMain     { 0xfff4f4f5 };
    const juce::Colour textMuted    { 0xffa1a1aa };
}

void StemLevelerLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                               float sliderPos, float, float,
                                               const juce::Slider::SliderStyle, juce::Slider& slider)
{
    const float trackY = static_cast<float> (y) + static_cast<float> (height) * 0.5f - 2.0f;
    const float trackW = static_cast<float> (width);
    const juce::Rectangle<float> track (static_cast<float> (x), trackY, trackW, 4.0f);

    g.setColour (Palette::bgOuter);
    g.fillRoundedRectangle (track, 2.0f);

    const bool isAmber = (slider.getName() == "maxRange" || slider.getName() == "trim");
    const juce::Colour fillCol = isAmber ? Palette::amber : Palette::cyanDark;

    const float fillW = juce::jlimit (0.0f, trackW, sliderPos - static_cast<float> (x));
    g.setColour (fillCol);
    g.fillRoundedRectangle (static_cast<float> (x), trackY, fillW, 4.0f, 2.0f);

    g.setColour (Palette::textMain);
    g.fillEllipse (sliderPos - 6.0f, trackY - 4.0f, 12.0f, 12.0f);
    g.setColour (fillCol);
    g.drawEllipse (sliderPos - 6.0f, trackY - 4.0f, 12.0f, 12.0f, 1.5f);
}

StemLevelerAudioProcessorEditor::StemLevelerAudioProcessorEditor (StemLevelerAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    setLookAndFeel (&customLnf);
    setResizable (true, true);
    setResizeLimits (760, 560, 1400, 1000);
    setSize (960, 680);

    auto setupBtn = [this] (juce::TextButton& b)
    {
        addAndMakeVisible (b);
        b.setColour (juce::TextButton::buttonColourId, Palette::bgWell);
        b.setColour (juce::TextButton::textColourOffId, Palette::textMuted);
    };

    setupBtn (autoBtn);
    setupBtn (peakBtn);
    setupBtn (rmsBtn);
    setupBtn (origAbBtn);
    setupBtn (procAbBtn);
    setupBtn (restoreBtn);
    setupBtn (resetMetersBtn);
    setupBtn (infoBtn);

    addChildComponent (closeInfoBtn);
    closeInfoBtn.setColour (juce::TextButton::buttonColourId, Palette::bgPanel);
    closeInfoBtn.setColour (juce::TextButton::textColourOffId, Palette::textMain);

    autoBtn.onClick = [this]
    {
        if (auto* param = audioProcessor.apvts.getParameter ("mode"))
            param->setValueNotifyingHost (param->convertTo0to1 (0.0f));
        updateButtonStyles();
    };
    peakBtn.onClick = [this]
    {
        if (auto* param = audioProcessor.apvts.getParameter ("mode"))
            param->setValueNotifyingHost (param->convertTo0to1 (1.0f));
        updateButtonStyles();
    };
    rmsBtn.onClick = [this]
    {
        if (auto* param = audioProcessor.apvts.getParameter ("mode"))
            param->setValueNotifyingHost (param->convertTo0to1 (2.0f));
        updateButtonStyles();
    };

    origAbBtn.onClick = [this]
    {
        if (auto* param = audioProcessor.apvts.getParameter ("bypassAb"))
            param->setValueNotifyingHost (1.0f);
        updateButtonStyles();
    };
    procAbBtn.onClick = [this]
    {
        if (auto* param = audioProcessor.apvts.getParameter ("bypassAb"))
            param->setValueNotifyingHost (0.0f);
        updateButtonStyles();
    };

    restoreBtn.onClick = [this]
    {
        audioProcessor.restoreAutoFactoryDefaults();
        updateButtonStyles();
    };
    resetMetersBtn.onClick = [this]
    {
        audioProcessor.resetMeters();
    };
    infoBtn.onClick = [this]
    {
        showInfoOverlay = !showInfoOverlay;
        closeInfoBtn.setVisible (showInfoOverlay);
        repaint();
    };
    closeInfoBtn.onClick = [this]
    {
        showInfoOverlay = false;
        closeInfoBtn.setVisible (false);
        repaint();
    };

    auto setupSlider = [this] (juce::Slider& s, const juce::String& name)
    {
        s.setName (name);
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setScrollWheelEnabled (true);
        addAndMakeVisible (s);
    };

    setupSlider (targetSlider, "target");
    setupSlider (smoothSlider, "smooth");
    setupSlider (floorSlider, "floor");
    setupSlider (maxRangeSlider, "maxRange");
    setupSlider (trimSlider, "trim");

    targetAtt   = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (audioProcessor.apvts, "targetDb", targetSlider);
    smoothAtt   = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (audioProcessor.apvts, "smoothMs", smoothSlider);
    floorAtt    = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (audioProcessor.apvts, "floorDb", floorSlider);
    maxRangeAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (audioProcessor.apvts, "maxRangeDb", maxRangeSlider);
    trimAtt     = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (audioProcessor.apvts, "trimDb", trimSlider);

    updateButtonStyles();
    startTimerHz (30);
}

StemLevelerAudioProcessorEditor::~StemLevelerAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void StemLevelerAudioProcessorEditor::updateButtonStyles()
{
    const int modeVal = static_cast<int> (std::lround (audioProcessor.apvts.getRawParameterValue ("mode")->load()));
    const bool bypass = (audioProcessor.apvts.getRawParameterValue ("bypassAb")->load() > 0.5f);

    auto styleToggle = [] (juce::TextButton& b, bool active, juce::Colour activeBg, juce::Colour activeTxt)
    {
        b.setColour (juce::TextButton::buttonColourId, active ? activeBg : Palette::bgWell);
        b.setColour (juce::TextButton::textColourOffId, active ? activeTxt : Palette::textMuted);
    };

    // En Auto el objetivo lo pone el tipo de stem; el slider actua en Peak y RMS
    targetSlider.setEnabled (modeVal != 0);
    targetSlider.setAlpha (modeVal != 0 ? 1.0f : 0.35f);

    styleToggle (autoBtn,   modeVal == 0, juce::Colour (0xff064e3b), Palette::emerald);
    styleToggle (peakBtn,   modeVal == 1, juce::Colour (0xff164e63), Palette::cyanLight);
    styleToggle (rmsBtn,    modeVal == 2, juce::Colour (0xff164e63), Palette::cyanLight);
    styleToggle (origAbBtn, bypass,       juce::Colour (0xff3f3f46), Palette::textMain);
    styleToggle (procAbBtn, !bypass,      juce::Colour (0xff164e63), Palette::cyanLight);
    styleToggle (infoBtn,   showInfoOverlay, juce::Colour (0xff27272a), Palette::amber);
}

juce::String StemLevelerAudioProcessorEditor::formatDb (float db) const
{
    if (db <= -115.0f) return "-inf";
    return juce::String (db > 0.0f ? "+" : "") + juce::String (db, 1);
}

void StemLevelerAudioProcessorEditor::timerCallback()
{
    const float instPeak = audioProcessor.liveOutPeakDb.load();
    const float instRms  = audioProcessor.liveOutRmsDb.load();

    meterRmsSmooth = instRms > meterRmsSmooth
        ? (meterRmsSmooth * 0.4f + instRms * 0.6f)
        : std::max (-70.0f, meterRmsSmooth - 0.9f);

    meterPeakSmooth = instPeak > meterPeakSmooth
        ? instPeak
        : std::max (-70.0f, meterPeakSmooth - 1.3f);

    if (instPeak >= meterHoldDb)
    {
        meterHoldDb = instPeak;
        meterHoldCounter = 32;
    }
    else if (meterHoldCounter > 0)
    {
        meterHoldCounter--;
    }
    else
    {
        meterHoldDb = std::max (-70.0f, meterHoldDb - 0.9f);
    }

    updateButtonStyles();
    repaint();
}

void StemLevelerAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (14);
    auto header = area.removeFromTop (44);

    infoBtn.setBounds (header.removeFromRight (32).reduced (0, 6));
    header.removeFromRight (8);
    resetMetersBtn.setBounds (header.removeFromRight (118).reduced (0, 6));
    header.removeFromRight (8);
    restoreBtn.setBounds (header.removeFromRight (112).reduced (0, 6));

    area.removeFromTop (10);

    displayBounds = area.removeFromTop (juce::jmax (170, static_cast<int> (area.getHeight() * 0.40f)));
    area.removeFromTop (10);

    meterBounds = area.removeFromTop (62);
    area.removeFromTop (10);

    statsBounds = area.removeFromTop (68);
    auto leftTransport = statsBounds.removeFromLeft (230);
    auto abArea = leftTransport.reduced (10, 14);
    origAbBtn.setBounds (abArea.removeFromLeft (abArea.getWidth() / 2).reduced (2));
    procAbBtn.setBounds (abArea.reduced (2));

    area.removeFromTop (10);
    controlsBounds = area;

    auto ctrlInner = controlsBounds.reduced (14, 12);
    auto modeRow = ctrlInner.removeFromTop (28);
    auto modePill = modeRow.removeFromRight (190);
    autoBtn.setBounds (modePill.removeFromLeft (62).reduced (2));
    peakBtn.setBounds (modePill.removeFromLeft (62).reduced (2));
    rmsBtn.setBounds (modePill.reduced (2));

    ctrlInner.removeFromTop (10);

    const int cols = 5;
    const int gap = 10;
    const int cardW = (ctrlInner.getWidth() - gap * (cols - 1)) / cols;
    juce::Slider* sliders[] = { &targetSlider, &smoothSlider, &floorSlider, &maxRangeSlider, &trimSlider };

    for (int i = 0; i < cols; ++i)
    {
        auto card = juce::Rectangle<int> (ctrlInner.getX() + i * (cardW + gap), ctrlInner.getY(), cardW, ctrlInner.getHeight());
        sliders[i]->setBounds (card.reduced (10, 24).withY (card.getY() + 34).withHeight (26));
    }

    auto modal = getLocalBounds().withSizeKeepingCentre (380, 240);
    closeInfoBtn.setBounds (modal.getRight() - 94, modal.getBottom() - 44, 78, 28);
}

void StemLevelerAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (Palette::bgOuter);

    auto chassis = getLocalBounds().reduced (6).toFloat();
    g.setColour (Palette::bgChassis);
    g.fillRoundedRectangle (chassis, 14.0f);
    g.setColour (Palette::borderDark);
    g.drawRoundedRectangle (chassis, 14.0f, 1.0f);
    g.setColour (Palette::highlightTop);
    g.drawLine (chassis.getX() + 14.0f, chassis.getY() + 1.0f, chassis.getRight() - 14.0f, chassis.getY() + 1.0f, 1.0f);

    // Header
    auto area = getLocalBounds().reduced (14);
    auto header = area.removeFromTop (44);

    g.setColour (Palette::textMain);
    g.setFont (juce::Font (juce::FontOptions (15.0f).withStyle ("Bold")));
    g.drawText ("LOBO STEM LEVELER", header.getX(), header.getY() + 2, 320, 20, juce::Justification::left);

    g.setColour (Palette::textMuted);
    g.setFont (juce::Font (juce::FontOptions (11.0f)));
    g.drawText ("Gain Staging Transparente" + dotSep() + "Peak & RMS (PDC Lookahead)", header.getX(), header.getY() + 22, 340, 16, juce::Justification::left);

    // Detected badge
    const int cat = audioProcessor.detectedCategory.load();
    juce::String catLabel = "Analizando audio...";
    juce::String catRec   = "AUTO";
    if (cat == 1)      { catLabel = "Voz / Lead Dinamico"; catRec = "PEAK -6 dB"; }
    else if (cat == 2) { catLabel = "Bateria / Percusion"; catRec = "RMS -18 dB"; }
    else if (cat == 3) { catLabel = "Bajo / Sub";          catRec = "RMS -18 dB"; }
    else if (cat == 4) { catLabel = "Instrumento / Synth"; catRec = "RMS -18 dB"; }

    auto badgeRect = juce::Rectangle<float> (static_cast<float> (header.getX() + 340), static_cast<float> (header.getY() + 8), 245.0f, 26.0f);
    if (badgeRect.getRight() < static_cast<float> (restoreBtn.getX() - 10))
    {
        g.setColour (Palette::bgWell);
        g.fillRoundedRectangle (badgeRect, 7.0f);
        g.setColour (Palette::borderDark);
        g.drawRoundedRectangle (badgeRect, 7.0f, 1.0f);

        g.setColour (cat == 0 ? Palette::amber : Palette::emerald);
        g.fillEllipse (badgeRect.getX() + 10.0f, badgeRect.getCentreY() - 3.5f, 7.0f, 7.0f);

        g.setColour (Palette::textMain);
        g.setFont (juce::Font (juce::FontOptions (11.0f).withStyle ("Bold")));
        g.drawText (catLabel + dotSep() + catRec, badgeRect.reduced (22, 0).toNearestInt(), juce::Justification::centredLeft);
    }

    auto drawRaisedPanel = [&g] (juce::Rectangle<int> bounds)
    {
        auto f = bounds.toFloat();
        g.setColour (Palette::bgPanel);
        g.fillRoundedRectangle (f, 10.0f);
        g.setColour (Palette::borderDark);
        g.drawRoundedRectangle (f, 10.0f, 1.0f);
        g.setColour (Palette::highlightTop);
        g.drawLine (f.getX() + 10.0f, f.getY() + 1.0f, f.getRight() - 10.0f, f.getY() + 1.0f, 1.0f);
    };

    // 1) Scrolling Waveform & Gain Curve Display
    {
        auto df = displayBounds.toFloat();
        g.setColour (Palette::bgWell);
        g.fillRoundedRectangle (df, 10.0f);
        g.setColour (Palette::borderDark);
        g.drawRoundedRectangle (df, 10.0f, 1.0f);

        auto waveRect = displayBounds.reduced (10, 26).withBottom (displayBounds.getBottom() - 10);
        const float midY = static_cast<float> (waveRect.getCentreY());
        const float ampH = static_cast<float> (waveRect.getHeight()) * 0.44f;

        // Legend bar
        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        g.setColour (Palette::textMuted);
        g.drawText ("Original", displayBounds.getX() + 14, displayBounds.getY() + 5, 70, 16, juce::Justification::left);
        g.setColour (Palette::cyanLight);
        g.drawText ("Nivelado", displayBounds.getX() + 80, displayBounds.getY() + 5, 70, 16, juce::Justification::left);
        g.setColour (Palette::amber);
        g.drawText ("Curva Gain Ride", displayBounds.getX() + 150, displayBounds.getY() + 5, 130, 16, juce::Justification::left);

        const float targetDb  = audioProcessor.getEffectiveTargetDb();
        const float maxRange  = audioProcessor.apvts.getRawParameterValue ("maxRangeDb")->load();
        const bool isPeakMode = (audioProcessor.activeEffectiveMode.load() == 0);
        const bool isBypassed = (audioProcessor.apvts.getRawParameterValue ("bypassAb")->load() > 0.5f);

        g.setColour (juce::Colour (0x12ffffff));
        g.drawHorizontalLine (static_cast<int> (midY), static_cast<float> (waveRect.getX()), static_cast<float> (waveRect.getRight()));

        // Target dashed reference lines
        const float targetAmp = std::pow (10.0f, targetDb / 20.0f);
        const float yTopT = midY - targetAmp * ampH;
        const float yBotT = midY + targetAmp * ampH;
        g.setColour (isPeakMode ? Palette::cyanDark.withAlpha (0.65f) : Palette::emerald.withAlpha (0.50f));
        const float dashLens[] = { 5.0f, 4.0f };
        g.drawDashedLine (juce::Line<float> (static_cast<float> (waveRect.getX()), yTopT, static_cast<float> (waveRect.getRight()), yTopT), dashLens, 2, 1.0f);
        g.drawDashedLine (juce::Line<float> (static_cast<float> (waveRect.getX()), yBotT, static_cast<float> (waveRect.getRight()), yBotT), dashLens, 2, 1.0f);

        const int N = StemLevelerAudioProcessor::kHistorySize;
        const int wIdx = audioProcessor.histWriteIdx.load (std::memory_order_acquire);
        const float stepX = static_cast<float> (waveRect.getWidth()) / static_cast<float> (N);

        juce::Path gainPath;
        for (int k = 0; k < N; ++k)
        {
            const int idx = (wIdx + k) % N;
            const float x = static_cast<float> (waveRect.getX()) + static_cast<float> (k) * stepX;
            const float barW = std::max (1.5f, stepX - 0.5f);

            const float origP = juce::jlimit (0.0f, 1.0f, audioProcessor.histOrigPeak[idx].load (std::memory_order_relaxed));
            const float procP = juce::jlimit (0.0f, 1.0f, audioProcessor.histProcPeak[idx].load (std::memory_order_relaxed));
            const float gDb   = audioProcessor.histGainDb[idx].load (std::memory_order_relaxed);

            g.setColour (isBypassed ? juce::Colour (0xd9e2e8f0) : juce::Colour (0x3894a3b8));
            const float oH = std::max (1.0f, origP * ampH);
            g.fillRect (x, midY - oH, barW, oH * 2.0f);

            if (!isBypassed)
            {
                g.setColour (Palette::cyanDark.withAlpha (0.82f));
                const float pH = std::max (1.0f, procP * ampH);
                g.fillRect (x, midY - pH, barW, pH * 2.0f);
            }

            const float gY = midY - (gDb / std::max (6.0f, maxRange)) * (ampH * 0.85f);
            if (k == 0) gainPath.startNewSubPath (x, gY);
            else        gainPath.lineTo (x, gY);
        }

        g.setColour (Palette::amber);
        g.strokePath (gainPath, juce::PathStrokeType (1.8f));
    }

    // 2) Horizontal Live Output + Gain Ride Meter
    {
        drawRaisedPanel (meterBounds);
        auto inner = meterBounds.reduced (14, 8);
        auto labelRow = inner.removeFromTop (16);

        const float liveGain = audioProcessor.liveGainRideDb.load();
        const bool isBypassed = (audioProcessor.apvts.getRawParameterValue ("bypassAb")->load() > 0.5f);

        g.setFont (juce::Font (juce::FontOptions (11.0f).withStyle ("Bold")));
        g.setColour (Palette::textMain);
        g.drawText ("Salida en Vivo (dBFS):  " + (meterHoldDb <= -65.0f ? "-inf" : juce::String (meterHoldDb, 1) + " dBFS"),
                    labelRow.getX(), labelRow.getY(), 260, 16, juce::Justification::left);

        g.setColour (Palette::amber);
        g.drawText ("Gain Ride:  " + (isBypassed ? juce::String ("BYPASS") : formatDb (liveGain) + " dB"),
                    labelRow.getRight() - 180, labelRow.getY(), 180, 16, juce::Justification::right);

        inner.removeFromTop (4);
        const int splitX = inner.getX() + static_cast<int> (inner.getWidth() * 0.65f);
        auto levelBar = juce::Rectangle<float> (static_cast<float> (inner.getX()), static_cast<float> (inner.getY()),
                                                static_cast<float> (splitX - inner.getX() - 14), 12.0f);
        auto rideBar  = juce::Rectangle<float> (static_cast<float> (splitX), static_cast<float> (inner.getY()),
                                                static_cast<float> (inner.getRight() - splitX), 12.0f);

        auto dbToNorm = [] (float db) { return juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f); };

        g.setColour (Palette::bgOuter);
        g.fillRoundedRectangle (levelBar, 3.0f);

        const float peakW = dbToNorm (meterPeakSmooth) * levelBar.getWidth();
        const float rmsW  = dbToNorm (meterRmsSmooth) * levelBar.getWidth();

        if (peakW > 0.5f)
        {
            g.setColour (Palette::cyanDark.withAlpha (0.35f));
            g.fillRect (levelBar.getX(), levelBar.getY(), peakW, levelBar.getHeight());
        }
        if (rmsW > 0.5f)
        {
            juce::ColourGradient grad (Palette::emerald, levelBar.getX(), 0.0f,
                                       Palette::redClip, levelBar.getRight(), 0.0f, false);
            grad.addColour (0.75, Palette::cyanDark);
            grad.addColour (0.92, Palette::amber);
            g.setGradientFill (grad);
            g.fillRect (levelBar.getX(), levelBar.getY() + 2.0f, rmsW, levelBar.getHeight() - 4.0f);
        }

        if (meterHoldDb > -59.5f)
        {
            const float hx = levelBar.getX() + dbToNorm (meterHoldDb) * levelBar.getWidth();
            g.setColour (meterHoldDb > -0.5f ? Palette::redClip : Palette::textMain);
            g.fillRect (std::min (levelBar.getRight() - 2.0f, hx), levelBar.getY(), 2.0f, levelBar.getHeight());
        }

        const float targetDb = audioProcessor.getEffectiveTargetDb();
        const float tx = levelBar.getX() + dbToNorm (targetDb) * levelBar.getWidth();
        g.setColour (Palette::amber);
        g.drawLine (tx, levelBar.getY() - 2.0f, tx, levelBar.getBottom() + 2.0f, 1.5f);

        g.setColour (Palette::bgOuter);
        g.fillRoundedRectangle (rideBar, 3.0f);
        const float centerX = rideBar.getCentreX();
        g.setColour (juce::Colour (0x33ffffff));
        g.fillRect (centerX - 0.5f, rideBar.getY(), 1.0f, rideBar.getHeight());

        const float maxRange = std::max (3.0f, audioProcessor.apvts.getRawParameterValue ("maxRangeDb")->load());
        const float rideNorm = juce::jlimit (-1.0f, 1.0f, (isBypassed ? 0.0f : liveGain) / maxRange);
        const float rw = std::abs (rideNorm) * (rideBar.getWidth() * 0.5f);
        if (rw > 0.5f)
        {
            g.setColour (liveGain >= 0.0f ? Palette::cyanDark : Palette::amber);
            if (liveGain >= 0.0f) g.fillRect (centerX, rideBar.getY() + 2.0f, rw, rideBar.getHeight() - 4.0f);
            else                  g.fillRect (centerX - rw, rideBar.getY() + 2.0f, rw, rideBar.getHeight() - 4.0f);
        }
    }

    // 3) Transport A/B & Readout Cards
    {
        auto fullStatsRow = juce::Rectangle<int> (getLocalBounds().reduced (14).getX(), statsBounds.getY(),
                                                  getLocalBounds().reduced (14).getWidth(), statsBounds.getHeight());
        auto leftBox = fullStatsRow.removeFromLeft (230);
        drawRaisedPanel (leftBox);

        fullStatsRow.removeFromLeft (10);
        const int cardW = (fullStatsRow.getWidth() - 20) / 3;

        auto c1 = fullStatsRow.removeFromLeft (cardW);
        fullStatsRow.removeFromLeft (10);
        auto c2 = fullStatsRow.removeFromLeft (cardW);
        fullStatsRow.removeFromLeft (10);
        auto c3 = fullStatsRow;

        drawRaisedPanel (c1);
        drawRaisedPanel (c2);
        drawRaisedPanel (c3);

        auto drawStatCard = [&g] (juce::Rectangle<int> r, const juce::String& title, juce::Colour titleCol,
                                  const juce::String& l1, const juce::String& v1, juce::Colour v1Col,
                                  const juce::String& l2, const juce::String& v2, juce::Colour v2Col)
        {
            auto pad = r.reduced (12, 8);
            g.setFont (juce::Font (juce::FontOptions (11.0f).withStyle ("Bold")));
            g.setColour (titleCol);
            g.drawText (title, pad.removeFromTop (16), juce::Justification::left);

            pad.removeFromTop (4);
            auto row1 = pad.removeFromTop (16);
            g.setFont (juce::Font (juce::FontOptions (11.5f)));
            g.setColour (Palette::textMuted);
            g.drawText (l1, row1, juce::Justification::left);
            g.setColour (v1Col);
            g.drawText (v1, row1, juce::Justification::right);

            auto row2 = pad.removeFromTop (16);
            g.setColour (Palette::textMuted);
            g.drawText (l2, row2, juce::Justification::left);
            g.setColour (v2Col);
            g.drawText (v2, row2, juce::Justification::right);
        };

        const float op = audioProcessor.origPeakDb.load();
        const float orms = audioProcessor.origRmsDb.load();
        const float pp = audioProcessor.procPeakDb.load();
        const float prms = audioProcessor.procRmsDb.load();
        const float mnG = audioProcessor.minGainAppliedDb.load();
        const float mxG = audioProcessor.maxGainAppliedDb.load();
        const bool clipping = (pp > -0.1f);

        drawStatCard (c1, "Original (dBFS)", Palette::textMuted,
                      "Peak", formatDb (op), Palette::textMain,
                      "RMS",  formatDb (orms), Palette::textMuted);

        drawStatCard (c2, clipping ? "Nivelado (CLIP)" : "Nivelado (dBFS)",
                      clipping ? Palette::redClip : Palette::cyanLight,
                      "Peak", formatDb (pp), clipping ? Palette::redClip : Palette::cyanLight,
                      "RMS",  formatDb (prms), Palette::emerald);

        drawStatCard (c3, "Gain Ride Aplicado", Palette::amber,
                      "Atenua", formatDb (mnG) + " dB", Palette::amber,
                      "Sube",   formatDb (mxG) + " dB", Palette::textMain);
    }

    // 4) Controls Panel
    {
        drawRaisedPanel (controlsBounds);
        auto ctrlInner = controlsBounds.reduced (14, 12);
        auto topRow = ctrlInner.removeFromTop (28);

        g.setFont (juce::Font (juce::FontOptions (11.5f).withStyle ("Bold")));
        g.setColour (Palette::textMain);
        g.drawText ("PARAMETROS DE NIVELACION", topRow, juce::Justification::centredLeft);

        ctrlInner.removeFromTop (10);

        const float targetDb  = audioProcessor.getEffectiveTargetDb();
        const float smoothMs  = audioProcessor.apvts.getRawParameterValue ("smoothMs")->load();
        const float floorDb   = audioProcessor.apvts.getRawParameterValue ("floorDb")->load();
        const float maxRange  = audioProcessor.apvts.getRawParameterValue ("maxRangeDb")->load();
        const float trimDb    = audioProcessor.apvts.getRawParameterValue ("trimDb")->load();
        const bool isPeakMode = (audioProcessor.activeEffectiveMode.load() == 0);

        struct CardInfo { juce::String name; juce::String val; juce::Colour valCol; juce::String hint; };
        CardInfo cards[5] = {
            { isPeakMode ? "Objetivo (PEAK)" : "Objetivo (RMS)", juce::String (targetDb, 1) + " dBFS", Palette::cyanLight, "Nivel meta" },
            { "Suavizado (Ride)", juce::String (static_cast<int> (smoothMs)) + " ms", Palette::textMain, "Agil <-> Lento" },
            { "Umbral Silencio",  juce::String (static_cast<int> (floorDb)) + " dBFS", Palette::textMain, "Respeta pausas" },
            { "Rango Maximo",     "+/-" + juce::String (static_cast<int> (maxRange)) + " dB", Palette::amber, "Limite boost/cut" },
            { "Trim Manual",      formatDb (trimDb) + " dB", Palette::amber, "Ajuste fino DAW" }
        };

        const int cols = 5;
        const int gap = 10;
        const int cardW = (ctrlInner.getWidth() - gap * (cols - 1)) / cols;

        for (int i = 0; i < cols; ++i)
        {
            auto card = juce::Rectangle<int> (ctrlInner.getX() + i * (cardW + gap), ctrlInner.getY(), cardW, ctrlInner.getHeight());
            auto cf = card.toFloat();
            g.setColour (Palette::bgWell);
            g.fillRoundedRectangle (cf, 8.0f);
            g.setColour (Palette::borderDark);
            g.drawRoundedRectangle (cf, 8.0f, 1.0f);

            auto pad = card.reduced (10, 8);
            auto hRow = pad.removeFromTop (18);
            g.setFont (juce::Font (juce::FontOptions (11.0f).withStyle ("Bold")));
            g.setColour (Palette::textMain);
            g.drawText (cards[i].name, hRow, juce::Justification::left);

            g.setColour (cards[i].valCol);
            g.drawText (cards[i].val, hRow, juce::Justification::right);

            g.setFont (juce::Font (juce::FontOptions (10.0f)));
            g.setColour (Palette::textMuted);
            g.drawText (cards[i].hint, card.getX() + 10, card.getBottom() - 20, card.getWidth() - 20, 14, juce::Justification::left);
        }
    }

    // 5) Credits Overlay Modal
    if (showInfoOverlay)
    {
        g.setColour (juce::Colour (0xbf000000));
        g.fillRect (getLocalBounds());

        auto modal = getLocalBounds().withSizeKeepingCentre (380, 240).toFloat();
        g.setColour (Palette::bgChassis);
        g.fillRoundedRectangle (modal, 14.0f);
        g.setColour (Palette::borderDark);
        g.drawRoundedRectangle (modal, 14.0f, 1.5f);

        auto mPad = modal.toNearestInt().reduced (22, 18);
        g.setFont (juce::Font (juce::FontOptions (15.0f).withStyle ("Bold")));
        g.setColour (Palette::textMain);
        g.drawText ("LOBO STEM LEVELER" + dotSep() + "VST3", mPad.removeFromTop (22), juce::Justification::left);

        g.setFont (juce::Font (juce::FontOptions (11.5f)));
        g.setColour (Palette::textMuted);
        g.drawFittedText ("Nivelador bidireccional transparente en tiempo real con lookahead PDC, sin compresion ni saturacion.",
                          mPad.removeFromTop (44), juce::Justification::topLeft, 3);

        mPad.removeFromTop (10);
        auto creditBox = mPad.removeFromTop (84).toFloat();
        g.setColour (Palette::bgWell);
        g.fillRoundedRectangle (creditBox, 8.0f);
        g.setColour (Palette::borderDark);
        g.drawRoundedRectangle (creditBox, 8.0f, 1.0f);

        auto cPad = creditBox.toNearestInt().reduced (14, 10);
        g.setFont (juce::Font (juce::FontOptions (10.5f)));
        g.setColour (Palette::textMuted);
        g.drawText ("CREDITOS Y LICENCIA", cPad.removeFromTop (16), juce::Justification::left);

        g.setFont (juce::Font (juce::FontOptions (13.5f).withStyle ("Bold")));
        g.setColour (Palette::textMain);
        g.drawText ("Creado por Anderson El Lobo Alvarez", cPad.removeFromTop (20), juce::Justification::left);

        g.setFont (juce::Font (juce::FontOptions (12.0f).withStyle ("Bold")));
        g.setColour (Palette::cyanLight);
        g.drawText ("LM Studio" + dotSep() + "Todos los derechos reservados.", cPad.removeFromTop (18), juce::Justification::left);
    }
}
