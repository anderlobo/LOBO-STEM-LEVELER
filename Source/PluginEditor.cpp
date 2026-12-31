#include "PluginEditor.h"
#include <cmath>

namespace Palette
{
    const juce::Colour bgOuter    { 0xff060607 };
    const juce::Colour bgChassis  { 0xff0c0c0e };
    const juce::Colour bgPanel    { 0xff111114 };
    const juce::Colour bgWell     { 0xff080809 };
    const juce::Colour border     { 0xff242429 };
    const juce::Colour cyanDark   { 0xff0891b2 };
    const juce::Colour cyanLight  { 0xff22d3ee };
    const juce::Colour amber      { 0xfff59e0b };
    const juce::Colour emerald    { 0xff10b981 };
    const juce::Colour red        { 0xffef4444 };
    const juce::Colour textMain   { 0xfff4f4f5 };
    const juce::Colour textMuted  { 0xffa1a1aa };
    const juce::Colour waveGrey   { 0xff94a3b8 };
}

namespace
{
    // Los acentos van con codigos UTF-8 explicitos: asi salen bien con cualquier compilador
    juce::String utf (const char* s) { return juce::String::fromUTF8 (s); }
    juce::String dotSep() { return utf ("  \xc2\xb7  "); }
    juce::Font font (float size, bool bold = false)
    {
        auto o = juce::FontOptions (size);
        return juce::Font (bold ? o.withStyle ("Bold") : o);
    }
    juce::String dbText (float db)
    {
        if (db <= -115.0f) return "-inf";
        return juce::String (db > 0.04f ? "+" : "") + juce::String (db, 1);
    }
    juce::String timeText (double s)
    {
        const int t = static_cast<int> (s);
        return juce::String (t / 60) + ":" + juce::String (t % 60).paddedLeft ('0', 2);
    }
    void panel (juce::Graphics& g, juce::Rectangle<int> r, juce::Colour fill = Palette::bgPanel)
    {
        g.setColour (fill);
        g.fillRoundedRectangle (r.toFloat(), 9.0f);
        g.setColour (Palette::border);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 9.0f, 1.0f);
    }
    // En el mismo orden que los ajustes
    const char* const kCardHelp[] = {
        "Volumen al que queda cada frase. En Auto lo decide el tipo de stem; para moverlo elige Peak o RMS.",
        "Largo de los tramos que se nivelan. M\xc3\xa1s bajo: tramos cortos, todo m\xc3\xa1s parejo. M\xc3\xa1s alto: tramos largos, m\xc3\xa1s natural.",
        "Lo que suena por debajo de este nivel se trata como silencio. S\xc3\xba""belo si la grabaci\xc3\xb3n tiene ruido de fondo.",
        "Lo m\xc3\xa1ximo que puede subir o bajar una frase. Si las partes muy flojas no llegan, s\xc3\xba""belo.",
        "Sube o baja todo el resultado por igual. El pico nunca pasa de -1 dBFS."
    };
    const char* const kParamIds[] = { "targetDb", "smoothMs", "floorDb", "maxRangeDb", "trimDb" };
}

void StemLevelerLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                               float pos, float, float, const juce::Slider::SliderStyle, juce::Slider& s)
{
    const float cy = static_cast<float> (y) + static_cast<float> (height) * 0.5f;
    const auto col = s.getName() == "amber" ? Palette::amber : Palette::cyanDark;
    g.setColour (juce::Colour (0xff1c1c20));
    g.fillRoundedRectangle (static_cast<float> (x), cy - 2.0f, static_cast<float> (width), 4.0f, 2.0f);
    g.setColour (col);
    g.fillRoundedRectangle (static_cast<float> (x), cy - 2.0f, juce::jmax (0.0f, pos - static_cast<float> (x)), 4.0f, 2.0f);
    g.setColour (Palette::textMain);
    g.fillEllipse (pos - 6.0f, cy - 6.0f, 12.0f, 12.0f);
    g.setColour (col);
    g.drawEllipse (pos - 6.0f, cy - 6.0f, 12.0f, 12.0f, 1.5f);
}

static juce::TextLayout helpLayout (const juce::String& text)
{
    juce::AttributedString a;
    a.setJustification (juce::Justification::topLeft);
    a.append (text, font (13.0f), Palette::textMain);
    juce::TextLayout t;
    t.createLayout (a, 290.0f);
    return t;
}

juce::Rectangle<int> StemLevelerLookAndFeel::getTooltipBounds (const juce::String& text, juce::Point<int> mouse, juce::Rectangle<int> parent)
{
    const auto t = helpLayout (text);
    const int w = juce::roundToInt (std::ceil (t.getWidth())) + 22, h = juce::roundToInt (std::ceil (t.getHeight())) + 16;
    const int x = mouse.x > parent.getCentreX() ? mouse.x - w - 10 : mouse.x + 14;
    const int y = mouse.y > parent.getCentreY() ? mouse.y - h - 10 : mouse.y + 18;
    return juce::Rectangle<int> (x, y, w, h).constrainedWithin (parent.reduced (6));
}

void StemLevelerLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h)
{
    const auto r = juce::Rectangle<int> (w, h).toFloat();
    g.fillAll (Palette::bgPanel);
    g.setColour (Palette::cyanDark);
    g.drawRect (r, 1.0f);
    helpLayout (text).draw (g, r.reduced (11.0f, 8.0f));
}

//==============================================================================
juce::Rectangle<int> WaveView::lane (int index) const
{
    auto r = getLocalBounds().reduced (10, 8);
    const int h = (r.getHeight() - 6) / 2;
    return index == 0 ? r.removeFromTop (h) : r.removeFromBottom (h);
}

int WaveView::playheadX() const
{
    if (view.source == nullptr) return -1;
    const auto r = lane (0);
    return r.getX() + juce::roundToInt (juce::jlimit (0.0, 1.0, proc.getPosition() / view.source->seconds()) * (r.getWidth() - 1));
}

void WaveView::refreshPlayhead()
{
    const int x = playheadX();
    if (x != lastX)
    {
        repaint (lastX - 2, 0, 5, getHeight());
        repaint (x - 2, 0, 5, getHeight());
        lastX = x;
    }
    if (lastOriginal != proc.isListeningOriginal())
    {
        lastOriginal = proc.isListeningOriginal();
        repaint();
    }
}

void WaveView::jumpTo (const juce::MouseEvent& e)
{
    if (view.source == nullptr) return;
    const auto r = lane (0);
    const double t = juce::jlimit (0.0, 0.999, static_cast<double> (e.x - r.getX()) / juce::jmax (1, r.getWidth()));
    proc.seek (t * view.source->seconds());
    refreshPlayhead();
}

void WaveView::paintLane (juce::Graphics& g, juce::Rectangle<int> r, const std::vector<float>& wave,
                          juce::Colour col, const juce::String& name, bool active)
{
    const float mid = static_cast<float> (r.getCentreY());
    const float half = static_cast<float> (r.getHeight()) * 0.48f;
    const auto clip = g.getClipBounds();
    const auto bins = static_cast<int> (wave.size());

    g.setColour (col.withAlpha (active ? 0.95f : 0.45f));
    for (int x = juce::jmax (0, clip.getX() - r.getX()); x < juce::jmin (r.getWidth(), clip.getRight() - r.getX()); ++x)
    {
        const int a = x * bins / r.getWidth(), b = juce::jmax (a + 1, (x + 1) * bins / r.getWidth());
        float p = 0.0f;
        for (int k = a; k < juce::jmin (b, bins); ++k) p = juce::jmax (p, wave[static_cast<size_t> (k)]);
        const float h = juce::jmax (0.5f, juce::jmin (1.0f, p) * half);
        g.fillRect (static_cast<float> (r.getX() + x), mid - h, 1.0f, h * 2.0f);
    }

    g.setFont (font (11.0f, true));
    const int w = 74;
    g.setColour (Palette::bgWell.withAlpha (0.8f));
    g.fillRoundedRectangle (juce::Rectangle<int> (r.getX(), r.getY(), w, 17).toFloat(), 4.0f);
    g.setColour (active ? col : Palette::textMuted);
    g.drawText (name, r.getX(), r.getY(), w, 17, juce::Justification::centred);
}

void WaveView::paint (juce::Graphics& g)
{
    panel (g, getLocalBounds(), Palette::bgWell);

    if (view.source == nullptr || view.leveled == nullptr)
    {
        auto r = getLocalBounds().reduced (16);
        g.setColour (hover ? Palette::cyanLight : Palette::border.brighter (0.3f));
        juce::Path box, dashed;
        box.addRoundedRectangle (r.toFloat(), 10.0f);
        const float dash[] = { 7.0f, 6.0f };
        juce::PathStrokeType (1.5f).createDashedStroke (dashed, box, dash, 2);
        g.fillPath (dashed);
        const bool loading = proc.isBusy();
        g.setColour (Palette::textMain);
        g.setFont (font (20.0f, true));
        g.drawText (loading ? utf ("Analizando y nivelando...") : utf ("Suelta aqu\xc3\xad tu stem"),
                    r.withTrimmedBottom (r.getHeight() / 2).translated (0, 6), juce::Justification::centredBottom);
        g.setColour (Palette::textMuted);
        g.setFont (font (13.0f));
        g.drawText (loading ? juce::String() : utf ("Desde el navegador de FL Studio o una carpeta de Windows (WAV, AIFF, FLAC, OGG, MP3)"),
                    r.withTrimmedTop (r.getHeight() / 2).translated (0, 14), juce::Justification::centredTop);
        return;
    }

    const bool original = proc.isListeningOriginal();
    paintLane (g, lane (0), view.source->wave, Palette::waveGrey, "ORIGINAL", original);
    const auto low = lane (1);
    paintLane (g, low, view.leveled->wave, Palette::cyanLight, "NIVELADO", ! original);

    // Curva de ganancia: 0 dB en el centro
    const auto& gain = view.leveled->result.gainDb;
    if (gain.size() > 1)
    {
        juce::Path path;
        const float scale = static_cast<float> (low.getHeight()) * 0.42f / 24.0f;
        for (int x = 0; x < low.getWidth(); ++x)
        {
            const auto i = static_cast<size_t> (static_cast<double> (x) / low.getWidth() * static_cast<double> (gain.size() - 1));
            const float y = static_cast<float> (low.getCentreY()) - juce::jlimit (-24.0f, 24.0f, gain[i]) * scale;
            if (x == 0) path.startNewSubPath (static_cast<float> (low.getX()), y);
            else        path.lineTo (static_cast<float> (low.getX() + x), y);
        }
        g.setColour (Palette::bgOuter.withAlpha (0.8f));
        g.strokePath (path, juce::PathStrokeType (3.5f));
        g.setColour (Palette::amber);
        g.strokePath (path, juce::PathStrokeType (1.6f));
        g.setFont (font (10.5f));
        g.drawText ("Ganancia", low.getRight() - 66, low.getY(), 62, 15, juce::Justification::right);
    }

    g.setColour (Palette::textMain);
    g.fillRect (playheadX(), 6, 1, getHeight() - 12);

    if (hover)
    {
        g.setColour (Palette::bgOuter.withAlpha (0.75f));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 9.0f);
        g.setColour (Palette::cyanLight);
        g.setFont (font (20.0f, true));
        g.drawText (utf ("Suelta para reemplazar el stem"), getLocalBounds(), juce::Justification::centred);
    }
}

//==============================================================================
void DragPad::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const auto col = ready ? Palette::amber : Palette::border.brighter (0.2f);
    g.setColour (ready ? col.withAlpha (isMouseOver() ? 0.30f : 0.16f) : Palette::bgPanel);
    g.fillRoundedRectangle (r, 9.0f);
    g.setColour (col);
    g.drawRoundedRectangle (r, 9.0f, 1.5f);

    auto t = getLocalBounds().reduced (12, 6);
    g.setColour (ready ? Palette::textMain : Palette::textMuted);
    g.setFont (font (14.0f, true));
    g.drawFittedText (utf ("ARRASTRA A LA PLAYLIST"), t.removeFromTop (t.getHeight() / 2), juce::Justification::centredBottom, 1);
    g.setColour (Palette::textMuted);
    g.setFont (font (11.0f));
    g.drawFittedText (ready ? utf ("WAV nivelado, listo") : (proc.isBusy() ? utf ("Nivelando...") : utf ("Carga un stem primero")),
                      t, juce::Justification::centredTop, 1);
}

void DragPad::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || ! ready || e.getDistanceFromDragStart() < 5)
        return;

    const auto f = proc.exportLeveled();
    if (f == juce::File())
        return;

    dragging = true;
    juce::Component::SafePointer<DragPad> safe (this);
    const bool started = juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this, [safe]
    {
        if (safe != nullptr) safe->dragging = false;
    });
    if (! started) dragging = false;
}

//==============================================================================
InfoOverlay::InfoOverlay()
{
    addAndMakeVisible (close);
    close.setColour (juce::TextButton::buttonColourId, Palette::bgPanel);
    close.onClick = [this] { setVisible (false); };
    addAndMakeVisible (help);
    help.setButtonText (utf ("Mostrar ayudas al pasar el mouse"));
    help.setColour (juce::ToggleButton::textColourId, Palette::textMain);
    help.setColour (juce::ToggleButton::tickColourId, Palette::cyanLight);
    help.setColour (juce::ToggleButton::tickDisabledColourId, Palette::textMuted);
}

void InfoOverlay::resized()
{
    const auto b = box();
    close.setBounds (b.getRight() - 98, b.getBottom() - 44, 80, 28);
    help.setBounds (b.getX() + 16, b.getBottom() - 44, 290, 28);
}

void InfoOverlay::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xd0000000));
    panel (g, box(), Palette::bgChassis);
    auto r = box().reduced (22, 18);
    g.setColour (Palette::textMain);
    g.setFont (font (16.0f, true));
    g.drawText ("LOBO STEM LEVELER", r.removeFromTop (22), juce::Justification::left);
    g.setColour (Palette::textMuted);
    g.setFont (font (12.5f));
    g.drawFittedText (utf ("Nivela stems completos frase por frase. Tu archivo original nunca se modifica. "
                           "Los WAV nivelados se guardan en Documentos, carpeta LOBO STEM LEVELER: no la borres si los usas en un proyecto."),
                      r.removeFromTop (66), juce::Justification::topLeft, 4);
    r.removeFromTop (10);
    g.setColour (Palette::textMain);
    g.setFont (font (14.0f, true));
    g.drawText ("Creado por Anderson El Lobo Alvarez", r.removeFromTop (22), juce::Justification::left);
    g.setColour (Palette::cyanLight);
    g.setFont (font (12.0f, true));
    g.drawText ("LM Studio" + dotSep() + "Todos los derechos reservados.", r.removeFromTop (20), juce::Justification::left);
}

//==============================================================================
StemLevelerAudioProcessorEditor::StemLevelerAudioProcessorEditor (StemLevelerAudioProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (waves);
    addAndMakeVisible (dragPad);

    for (auto* b : { &autoBtn, &peakBtn, &rmsBtn, &playBtn, &originalBtn, &leveledBtn, &loadBtn, &saveBtn, &restoreBtn, &infoBtn })
    {
        addAndMakeVisible (b);
        b->setColour (juce::TextButton::buttonColourId, Palette::bgWell);
        b->setColour (juce::TextButton::textColourOffId, Palette::textMuted);
    }

    autoBtn.onClick = [this] { setMode (0); };
    peakBtn.onClick = [this] { setMode (1); };
    rmsBtn.onClick  = [this] { setMode (2); };
    playBtn.onClick = [this] { proc.setPlaying (! proc.isPlaying()); refresh(); };
    originalBtn.onClick = [this] { proc.setListenOriginal (true); refresh(); };
    leveledBtn.onClick  = [this] { proc.setListenOriginal (false); refresh(); };
    loadBtn.onClick = [this] { chooseFile(); };
    saveBtn.onClick = [this] { saveToFolder(); };
    restoreBtn.onClick = [this] { proc.restoreDefaults(); };
    infoBtn.onClick = [this] { info.setVisible (true); info.toFront (false); };

    for (int i = 0; i < kCards; ++i)
    {
        auto& s = sliders[i];
        s.setName (i >= 3 ? "amber" : "cyan");
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        addAndMakeVisible (s);
        attachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, kParamIds[i], s);
    }

    addChildComponent (info);
    const bool helpOn = StemLevelerAudioProcessor::loadHelpEnabled();
    info.help.setToggleState (helpOn, juce::dontSendNotification);
    helpWindow.setOn (helpOn);
    info.help.onClick = [this]
    {
        const bool on = info.help.getToggleState();
        StemLevelerAudioProcessor::saveHelpEnabled (on);
        helpWindow.setOn (on);
    };

    waves.setTooltip (utf ("Arriba el original, abajo el nivelado. La l\xc3\xadnea naranja es la ganancia: en el centro no cambia nada, arriba sube y abajo baja. Haz clic para saltar a ese punto, o suelta aqu\xc3\xad otro audio."));
    dragPad.setTooltip (utf ("Arrastra este recuadro a la playlist para poner el WAV nivelado. Tu archivo original no se toca."));
    loadBtn.setTooltip (utf ("Busca un audio en tu computadora. Tambi\xc3\xa9n puedes soltarlo directamente en la ventana."));
    restoreBtn.setTooltip (utf ("Vuelve a poner todos los ajustes de f\xc3\xa1""brica. No quita el audio cargado."));
    infoBtn.setTooltip (utf ("Cr\xc3\xa9""ditos, y activar o desactivar estas ayudas."));
    playBtn.setTooltip (utf ("Escucha el audio aqu\xc3\xad, antes de llevarlo a la playlist. No suena al exportar la canci\xc3\xb3n."));
    originalBtn.setTooltip (utf ("Escucha el audio como lo cargaste. Puedes cambiar mientras suena."));
    leveledBtn.setTooltip (utf ("Escucha el resultado nivelado. Puedes cambiar mientras suena."));
    saveBtn.setTooltip (utf ("Guarda el WAV nivelado en Documentos, carpeta LOBO STEM LEVELER, y la abre."));
    autoBtn.setTooltip (utf ("Detecta el tipo de stem y elige el nivel: voz a -6 dB de pico, lo dem\xc3\xa1s a -18 dB RMS."));
    peakBtn.setTooltip (utf ("Nivela seg\xc3\xban los picos de cada frase. Va bien en voces. T\xc3\xba eliges el objetivo."));
    rmsBtn.setTooltip (utf ("Nivela seg\xc3\xban la energ\xc3\xad""a media, m\xc3\xa1s cercana al volumen que se oye. T\xc3\xba eliges el objetivo."));
    for (int i = 0; i < kCards; ++i)
        sliders[i].setTooltip (utf (kCardHelp[i]) + utf (" Doble clic: valor de f\xc3\xa1""brica."));
    setResizable (true, true);
    setResizeLimits (820, 600, 1500, 1050);
    setSize (960, 680);
    refresh();
    startTimerHz (30);
}

StemLevelerAudioProcessorEditor::~StemLevelerAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void StemLevelerAudioProcessorEditor::setMode (int mode)
{
    const auto set = [this] (const char* id, float v)
    {
        if (auto* p = proc.apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (v));
            p->endChangeGesture();
        }
    };
    if (mode == proc.getSettings().mode) return;
    set ("mode", static_cast<float> (mode));
    if (mode == 1) set ("targetDb", leveler::kAutoPeakTargetDb); // punto de partida logico de cada modo
    if (mode == 2) set ("targetDb", leveler::kAutoRmsTargetDb);
    refresh();
}

bool StemLevelerAudioProcessorEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    // Si se suelta aqui el propio WAV nivelado por error, no se vuelve a nivelar
    return ! dragPad.isDragging() && files.size() > 0 && StemLevelerAudioProcessor::canLoad (juce::File (files[0]));
}

void StemLevelerAudioProcessorEditor::filesDropped (const juce::StringArray& files, int, int)
{
    waves.setDropHover (false);
    if (files.size() > 0) proc.loadFile (juce::File (files[0]));
}

juce::String StemLevelerAudioProcessorEditor::getTooltip()
{
    const auto m = getMouseXYRelative();
    for (int i = 0; i < kCards; ++i)
        if (cards[i].contains (m)) return sliders[i].getTooltip();
    if (stats[0].contains (m)) return utf ("Pico y volumen medio del audio que cargaste.");
    if (stats[1].contains (m)) return utf ("Pico y volumen medio del resultado. El pico nunca pasa de -1 dBFS.");
    if (stats[2].contains (m)) return utf ("Cu\xc3\xa1nto baj\xc3\xb3 y subi\xc3\xb3 la ganancia, y en cu\xc3\xa1ntos tramos se nivel\xc3\xb3 el audio.");
    if (view.source != nullptr && badge.contains (m))
        return utf ("Tipo de stem detectado y nivel que se est\xc3\xa1 usando. Si no acert\xc3\xb3, elige Peak o RMS.");
    return {};
}

void StemLevelerAudioProcessorEditor::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Elige un stem", view.source != nullptr ? view.source->file : juce::File(),
                                                   "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    juce::Component::SafePointer<StemLevelerAudioProcessorEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe] (const juce::FileChooser& c)
                          {
                              if (safe != nullptr && c.getResult().existsAsFile())
                                  safe->proc.loadFile (c.getResult());
                          });
}

void StemLevelerAudioProcessorEditor::saveToFolder()
{
    const auto f = proc.exportLeveled();
    if (f.existsAsFile()) f.revealToUser();
}

void StemLevelerAudioProcessorEditor::timerCallback()
{
    refresh();
    waves.refreshPlayhead();
}

void StemLevelerAudioProcessorEditor::refresh()
{
    const int rev = proc.getRevision();
    if (view.revision != rev || (view.source == nullptr && rev > 0))
    {
        view = proc.getView();
        waves.setView (view);
    }

    const auto s = proc.getSettings();
    const bool ready = proc.isReady(), busy = proc.isBusy(), playing = proc.isPlaying(), orig = proc.isListeningOriginal();
    const auto time = view.source != nullptr ? timeText (proc.getPosition()) : juce::String();

    // Se repinta solo cuando cambia algo visible
    juce::String now;
    now << rev << '|' << s.mode << '|' << s.target << '|' << s.smoothMs << '|' << s.floorDb << '|' << s.range << '|' << s.trim
        << '|' << (ready ? 1 : 0) << (busy ? 1 : 0) << (playing ? 1 : 0) << (orig ? 1 : 0) << '|' << time;
    if (now == signature) return;
    signature = now;

    const auto style = [] (juce::TextButton& b, bool on, juce::Colour bg, juce::Colour text)
    {
        b.setColour (juce::TextButton::buttonColourId, on ? bg : Palette::bgWell);
        b.setColour (juce::TextButton::textColourOffId, on ? text : Palette::textMuted);
    };
    const juce::Colour deepCyan (0xff164e63);
    style (autoBtn, s.mode == 0, juce::Colour (0xff064e3b), Palette::emerald);
    style (peakBtn, s.mode == 1, deepCyan, Palette::cyanLight);
    style (rmsBtn,  s.mode == 2, deepCyan, Palette::cyanLight);
    style (originalBtn, orig, juce::Colour (0xff3f3f46), Palette::textMain);
    style (leveledBtn, ! orig, deepCyan, Palette::cyanLight);
    style (playBtn, playing, juce::Colour (0xff064e3b), Palette::emerald);
    playBtn.setButtonText (playing ? "Pausa" : "Escuchar");
    playBtn.setEnabled (view.leveled != nullptr);
    saveBtn.setEnabled (ready);
    dragPad.setReady (ready);
    dragPad.repaint();
    sliders[0].setEnabled (s.mode != 0); // en Auto el objetivo lo pone el tipo de stem
    sliders[0].setAlpha (s.mode != 0 ? 1.0f : 0.35f);
    if (view.leveled == nullptr) waves.repaint();
    repaint();
}

void StemLevelerAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (14);
    auto header = area.removeFromTop (40);
    infoBtn.setBounds (header.removeFromRight (32).reduced (0, 5));
    header.removeFromRight (8);
    restoreBtn.setBounds (header.removeFromRight (90).reduced (0, 5));
    header.removeFromRight (8);
    loadBtn.setBounds (header.removeFromRight (110).reduced (0, 5));

    badge = { 236, 21, juce::jmin (260, loadBtn.getX() - 250), 26 };
    area.removeFromTop (10);
    controls = area.removeFromBottom (148);
    area.removeFromBottom (10);
    auto statRow = area.removeFromBottom (66);
    area.removeFromBottom (10);
    auto transport = area.removeFromBottom (52);
    area.removeFromBottom (10);
    waves.setBounds (area);

    dragPad.setBounds (transport.removeFromRight (250));
    transport.removeFromRight (10);
    saveBtn.setBounds (transport.removeFromRight (104).reduced (0, 9));
    playBtn.setBounds (transport.removeFromLeft (96).reduced (0, 9));
    transport.removeFromLeft (10);
    originalBtn.setBounds (transport.removeFromLeft (82).reduced (0, 9));
    transport.removeFromLeft (4);
    leveledBtn.setBounds (transport.removeFromLeft (82).reduced (0, 9));
    transport.removeFromLeft (10);
    statusArea = transport;

    const int statW = (statRow.getWidth() - 20) / 3;
    for (auto& r : stats)
    {
        r = statRow.removeFromLeft (statW);
        statRow.removeFromLeft (10);
    }

    auto inner = controls.reduced (12, 10);
    auto top = inner.removeFromTop (28);
    rmsBtn.setBounds (top.removeFromRight (62).reduced (2, 1));
    peakBtn.setBounds (top.removeFromRight (62).reduced (2, 1));
    autoBtn.setBounds (top.removeFromRight (62).reduced (2, 1));
    inner.removeFromTop (8);
    const int cardW = (inner.getWidth() - 10 * (kCards - 1)) / kCards;
    for (int i = 0; i < kCards; ++i)
    {
        cards[i] = inner.removeFromLeft (cardW);
        inner.removeFromLeft (10);
        sliders[i].setBounds (cards[i].reduced (8, 0).removeFromBottom (34));
    }
    info.setBounds (getLocalBounds());
}

void StemLevelerAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (Palette::bgOuter);
    g.setColour (Palette::bgChassis);
    g.fillRoundedRectangle (getLocalBounds().reduced (5).toFloat(), 13.0f);
    g.setColour (Palette::border);
    g.drawRoundedRectangle (getLocalBounds().reduced (5).toFloat(), 13.0f, 1.0f);

    const auto s = proc.getSettings();
    const int cat = view.source != nullptr ? view.source->category : 0;
    const bool peak = leveler::usesPeak (s.mode, cat);

    // Cabecera
    g.setColour (Palette::textMain);
    g.setFont (font (17.0f, true));
    g.drawText ("LOBO STEM LEVELER", 18, 14, 210, 40, juce::Justification::centredLeft);

    if (view.source != nullptr)
    {
        static const char* const names[] = { "Silencio", "Voz", "Bater\xc3\xad""a / Percusi\xc3\xb3n", "Bajo", "Instrumento" };
        const auto text = utf (names[juce::jlimit (0, 4, cat)]) + dotSep() + (peak ? "Peak " : "RMS ")
                        + juce::String (leveler::effectiveTarget (s, cat), 0) + " dB";
        panel (g, badge, Palette::bgWell);
        g.setColour (Palette::emerald);
        g.fillEllipse (static_cast<float> (badge.getX() + 10), static_cast<float> (badge.getCentreY()) - 3.5f, 7.0f, 7.0f);
        g.setColour (Palette::textMain);
        g.setFont (font (12.0f, true));
        g.drawFittedText (text, badge.withTrimmedLeft (24).withTrimmedRight (8), juce::Justification::centredLeft, 1);
    }

    // Estado
    {
        auto r = statusArea;
        g.setFont (font (12.0f, true));
        if (view.error.isNotEmpty())
        {
            g.setColour (Palette::red);
            g.drawFittedText (view.error, r, juce::Justification::centredLeft, 3, 0.8f);
        }
        else if (view.source != nullptr)
        {
            g.setColour (Palette::textMain);
            g.drawFittedText (view.source->file.getFileName(), r.removeFromTop (r.getHeight() / 2), juce::Justification::bottomLeft, 1, 0.8f);
            g.setColour (Palette::textMuted);
            g.setFont (font (11.5f));
            g.drawText (timeText (proc.getPosition()) + " / " + timeText (view.source->seconds())
                            + (proc.isBusy() ? dotSep() + "Nivelando..." : juce::String()),
                        r, juce::Justification::topLeft);
        }
    }

    // Lecturas
    {
        const bool has = view.leveled != nullptr;
        const auto& res = has ? view.leveled->result : leveler::Result();
        const auto card = [&] (int i, const juce::String& title, juce::Colour col, const juce::String& l1, const juce::String& v1,
                               const juce::String& l2, const juce::String& v2)
        {
            panel (g, stats[i]);
            auto r = stats[i].reduced (12, 7);
            g.setFont (font (11.5f, true));
            g.setColour (col);
            g.drawText (title, r.removeFromTop (17), juce::Justification::centredLeft);
            g.setFont (font (12.0f));
            for (int row = 0; row < 2; ++row)
            {
                auto line = r.removeFromTop (17);
                g.setColour (Palette::textMuted);
                g.drawText (row == 0 ? l1 : l2, line, juce::Justification::centredLeft);
                g.setColour (Palette::textMain);
                g.drawText (has ? (row == 0 ? v1 : v2) : juce::String ("--"), line, juce::Justification::centredRight);
            }
        };
        card (0, "Original", Palette::textMuted, "Peak", dbText (res.before.peakDb) + " dBFS", "RMS", dbText (res.before.rmsDb) + " dBFS");
        card (1, "Nivelado", Palette::cyanLight, "Peak", dbText (res.after.peakDb) + " dBFS", "RMS", dbText (res.after.rmsDb) + " dBFS");
        card (2, "Ganancia aplicada", Palette::amber, "Rango", dbText (res.minGainDb) + " a " + dbText (res.maxGainDb) + " dB",
              "Tramos", juce::String (res.phrases));
    }

    // Ajustes
    panel (g, controls);
    g.setColour (Palette::textMain);
    g.setFont (font (12.0f, true));
    g.drawText (utf ("AJUSTES"), controls.reduced (14, 10).removeFromTop (28), juce::Justification::centredLeft);

    const juce::String names[kCards] = { peak ? "Objetivo (Peak)" : "Objetivo (RMS)", "Suavizado", "Umbral silencio", utf ("Rango m\xc3\xa1ximo"), "Trim" };
    const juce::String values[kCards] = {
        juce::String (leveler::effectiveTarget (s, cat), 1) + " dBFS", juce::String (juce::roundToInt (s.smoothMs)) + " ms",
        juce::String (juce::roundToInt (s.floorDb)) + " dBFS", utf ("\xc2\xb1") + juce::String (juce::roundToInt (s.range)) + " dB", dbText (s.trim) + " dB" };
    for (int i = 0; i < kCards; ++i)
    {
        panel (g, cards[i], Palette::bgWell);
        auto r = cards[i].reduced (10, 7);
        g.setColour (Palette::textMuted);
        g.setFont (font (11.5f));
        g.drawText (names[i], r.removeFromTop (15), juce::Justification::centredLeft);
        g.setColour (i >= 3 ? Palette::amber : Palette::textMain);
        g.setFont (font (14.0f, true));
        g.drawText (values[i], r.removeFromTop (19), juce::Justification::centredLeft);
    }
}
