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
    const juce::Colour edit       { 0xffec4899 };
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
    juce::String exactTime (double s) // minutos:segundos.milesimas
    {
        const int ms = juce::roundToInt (s * 1000.0);
        return juce::String (ms / 60000) + ":" + juce::String (ms / 1000 % 60).paddedLeft ('0', 2) + "." + juce::String (ms % 1000).paddedLeft ('0', 3);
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
void HistoryButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Palette::bgWell.brighter (down ? 0.25f : over && isEnabled() ? 0.12f : 0.0f));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (juce::Colour (0xff8a8f98).withAlpha (isEnabled() ? 1.0f : 0.35f));
    g.drawRoundedRectangle (r, 5.0f, 1.0f);

    // Flecha curva hacia la izquierda; la de rehacer es su espejo
    juce::Path p, head;
    p.startNewSubPath (-6.0f, -2.0f);
    p.lineTo (1.5f, -2.0f);
    p.cubicTo (8.0f, -2.0f, 8.0f, 6.0f, 1.5f, 6.0f);
    p.lineTo (-2.0f, 6.0f);
    head.addTriangle (-9.5f, -2.0f, -4.5f, -6.0f, -4.5f, 2.0f);
    const auto t = juce::AffineTransform::scale (right ? -1.0f : 1.0f, 1.0f).translated (r.getCentreX(), r.getCentreY() - 1.0f);
    g.setColour (Palette::textMain.withAlpha (isEnabled() ? 1.0f : 0.3f));
    g.strokePath (p, juce::PathStrokeType (1.8f), t);
    g.fillPath (head, t);
}

//==============================================================================
WaveView::WaveView (StemLevelerAudioProcessor& p) : proc (p)
{
    addChildComponent (scroll);
    scroll.setAutoHide (false);
    scroll.setColour (juce::ScrollBar::thumbColourId, Palette::textMuted.withAlpha (0.6f));
    scroll.setWantsKeyboardFocus (false);
    scroll.addListener (this);
}

void WaveView::setView (const StemLevelerAudioProcessor::View& v)
{
    const bool newAudio = v.source != view.source;
    view = v;
    if (newAudio)
    {
        drag = Drag::none;
        shown = proc.getEdits();
        select ({});
        zoomAll();
    }
    if (drag == Drag::none) shown = proc.getEdits();
    repaint();
}

void WaveView::editsChanged()
{
    drag = Drag::none;
    shown = proc.getEdits();
    repaint();
    if (onChange) onChange();
}

void WaveView::select (Range r)
{
    selection = r;
    repaint();
    if (onChange) onChange();
}

//==============================================================================
// Geometria
juce::Rectangle<int> WaveView::lane (int index) const
{
    auto r = getLocalBounds().reduced (10, 8);
    r.removeFromBottom (8); // sitio de la barra de desplazamiento
    const int h = (r.getHeight() - 6) / 2;
    return index == 0 ? r.removeFromTop (h) : r.removeFromBottom (h);
}

float WaveView::xOf (double s) const
{
    const auto r = lane (0);
    return static_cast<float> (r.getX() + (s - viewStart) / viewLength * r.getWidth());
}

double WaveView::timeAt (float x) const
{
    const auto r = lane (0);
    return juce::jlimit (0.0, duration(), viewStart + (static_cast<double> (x) - r.getX()) / juce::jmax (1, r.getWidth()) * viewLength);
}

void WaveView::resized()
{
    auto r = getLocalBounds().reduced (10, 4);
    scroll.setBounds (r.removeFromBottom (8));
}

void WaveView::showRange (double start, double length)
{
    const double d = duration();
    viewLength = juce::jlimit (juce::jmin (d, 0.05), d, length);
    viewStart = juce::jlimit (0.0, d - viewLength, start);
    scroll.setRangeLimits (0.0, d, juce::dontSendNotification);
    scroll.setCurrentRange (viewStart, viewLength, juce::dontSendNotification);
    scroll.setVisible (viewLength < d * 0.999);
    lastX = -1;
    repaint();
}

void WaveView::zoomAll() { showRange (0.0, duration()); }

void WaveView::zoom (double factor, double around)
{
    if (! hasAudio()) return;
    const double pos = (around - viewStart) / viewLength;
    const double length = juce::jlimit (juce::jmin (duration(), 0.05), duration(), viewLength / factor);
    showRange (around - pos * length, length);
}

void WaveView::scrollBarMoved (juce::ScrollBar*, double start) { showRange (start, viewLength); }

void WaveView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (! hasAudio() || drag != Drag::none) return;
    const bool sideways = e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY);
    const double d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
    if (sideways) showRange (viewStart - d * viewLength * 0.6, viewLength);
    else          zoom (std::pow (2.0, d * 2.5), timeAt (e.position.x));
}

void WaveView::refreshPlayhead()
{
    if (view.source != nullptr)
    {
        const double t = proc.getPosition();
        // Con zoom, la vista pasa pagina siguiendo la escucha (salvo si estas editando)
        if (proc.isPlaying() && drag == Drag::none && viewLength < duration() * 0.999
            && (t > viewStart + viewLength || t < viewStart))
            showRange (t, viewLength);

        const int x = juce::roundToInt (xOf (t));
        if (x != lastX)
        {
            repaint (lastX - 2, 0, 5, getHeight());
            repaint (x - 2, 0, 5, getHeight());
            lastX = x;
        }
    }
    if (lastOriginal != proc.isListeningOriginal())
    {
        lastOriginal = proc.isListeningOriginal();
        repaint();
    }
}

//==============================================================================
// Correccion a mano
float WaveView::requestedDb (double t) const
{
    const auto& r = view.leveled->result;
    if (r.autoDb.empty()) return 0.0f;
    const auto i = static_cast<size_t> (juce::jlimit (0.0, static_cast<double> (r.autoDb.size() - 1), t / r.hopSeconds));
    return r.autoDb[i] + leveler::editAt (shown, t);
}

float WaveView::lineYAt (double t) const
{
    const auto r = lane (1);
    return juce::jlimit (static_cast<float> (r.getY() + 2), static_cast<float> (r.getBottom() - 2),
                         static_cast<float> (r.getCentreY()) - requestedDb (t) * gainScale());
}

bool WaveView::nearLine (juce::Point<float> p) const
{
    if (! hasAudio() || ! lane (1).toFloat().expanded (0.0f, 4.0f).contains (p)) return false;
    float best = 1.0e9f;
    for (float dx = -2.0f; dx <= 2.0f; dx += 1.0f) best = juce::jmin (best, std::abs (p.y - lineYAt (timeAt (p.x + dx))));
    return best <= 6.0f;
}

WaveView::Edge WaveView::edgeNear (juce::Point<float> p) const
{
    Edge best;
    float dist = 5.0f;
    const auto test = [&] (Range r, bool sel)
    {
        for (const bool start : { true, false })
        {
            const float d = std::abs (p.x - xOf (start ? r.start : r.end));
            if (d < dist)
            {
                dist = d;
                best = { true, start, sel, r, start ? r.end : r.start };
            }
        }
    };
    if (! hasAudio() || p.y < static_cast<float> (lane (0).getY()) || p.y > static_cast<float> (lane (1).getBottom())) return best;
    if (selection.valid()) test (selection, true);
    if (p.y >= static_cast<float> (lane (1).getY()))
        for (const auto& e : shown) test ({ e.start, e.end }, false);
    return best;
}

juce::Point<float> WaveView::fadeHandle (const leveler::Edit& e, bool in) const
{
    const float a = xOf (e.start) + 7.0f, b = xOf (e.end) - 7.0f;
    const float x = xOf (in ? e.start + e.fadeIn : e.end - e.fadeOut);
    return { juce::jlimit (a, juce::jmax (a, b), x), static_cast<float> (lane (1).getY()) + 8.0f };
}

WaveView::Fade WaveView::fadeNear (juce::Point<float> p) const
{
    Fade best;
    float dist = 8.0f;
    if (! hasAudio()) return best;
    for (const auto& e : shown)
    {
        if (xOf (e.end) - xOf (e.start) < 28.0f) continue; // muy estrecha: primero acercar
        // Si los dos puntos coinciden se toma el del fade mas largo, que es el que se puede mover
        for (const bool in : { e.fadeIn >= e.fadeOut, e.fadeIn < e.fadeOut })
        {
            const float d = p.getDistanceFrom (fadeHandle (e, in));
            if (d < dist) { dist = d; best = { true, in, e }; }
        }
    }
    return best;
}

WaveView::Range WaveView::rangeForLine (double t) const
{
    if (selection.valid() && t >= selection.start && t <= selection.end) return selection;
    for (const auto& e : shown)
        if (t >= e.start && t <= e.end) return { e.start, e.end };

    // Sin nada marcado: la frase automatica bajo el mouse (o la mas cercana)
    Range best;
    double dist = 1.0e9;
    for (const auto& s : view.leveled->result.spans)
    {
        const double d = t < s.start ? s.start - t : (t > s.end ? t - s.end : 0.0);
        if (d < dist && s.end - s.start >= leveler::kMinEdit) { dist = d; best = { s.start, s.end }; }
    }
    return best;
}

bool WaveView::selectionDb (float& db) const
{
    const auto r = selection;
    db = 0.0f;
    if (const auto* whole = leveler::findEdit (shown, r.start, r.end))
    {
        db = whole->db;
        return true;
    }
    double covered = 0.0;
    bool first = true;
    for (const auto& e : shown)
    {
        const double a = juce::jmax (e.start, r.start), b = juce::jmin (e.end, r.end);
        if (b - a < 1.0e-6) continue;
        if (! first && std::abs (e.db - db) > 0.001f) return false;
        if ((e.fadeIn > 0.0 && r.start < e.start + e.fadeIn) || (e.fadeOut > 0.0 && r.end > e.end - e.fadeOut)) return false;
        db = e.db;
        first = false;
        covered += b - a;
    }
    return first || covered > (r.end - r.start) - 1.0e-4;
}

void WaveView::setSelectionDb (float db)
{
    if (! selection.valid()) return;
    proc.setEdits (leveler::setRange (proc.getEdits(), selection.start, selection.end, db));
    editsChanged();
}

void WaveView::mouseMove (const juce::MouseEvent& e)
{
    if (! hasAudio())               setMouseCursor (juce::MouseCursor::NormalCursor);
    else if (fadeNear (e.position).found) setMouseCursor (juce::MouseCursor::PointingHandCursor);
    else if (nearLine (e.position)) setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    else if (edgeNear (e.position).found) setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    else                            setMouseCursor (juce::MouseCursor::IBeamCursor);
}

void WaveView::mouseDown (const juce::MouseEvent& e)
{
    drag = Drag::none;
    moved = false;
    if (! hasAudio() || ! e.mods.isLeftButtonDown()) return;

    beforeDrag = proc.getEdits();
    shown = beforeDrag;
    anchor = timeAt (e.position.x);
    lastY = e.position.y;
    dragDb = 0.0f;

    fade = fadeNear (e.position);
    if (fade.found)
    {
        drag = Drag::fade;
        select ({ fade.edit.start, fade.edit.end });
        return;
    }
    if (nearLine (e.position))
    {
        target = rangeForLine (anchor);
        if (target.valid())
        {
            drag = Drag::line;
            select (target);
            return;
        }
    }
    edge = edgeNear (e.position);
    drag = edge.found ? Drag::edge : Drag::pending;
}

void WaveView::mouseDrag (const juce::MouseEvent& e)
{
    if (drag == Drag::none) return;
    if (! moved && e.getDistanceFromDragStart() < 3) return;
    moved = true;
    const double t = timeAt (e.position.x);

    if (drag == Drag::pending) drag = Drag::select;

    if (drag == Drag::select)
    {
        const double a = juce::jmin (anchor, t), b = juce::jmax (anchor, t);
        select (b - a >= leveler::kMinEdit ? Range { a, b } : Range());
    }
    else if (drag == Drag::edge)
    {
        const double d = duration();
        Range r = edge.range;
        if (edge.isStart) r.start = juce::jlimit (0.0, juce::jmax (0.0, edge.other - leveler::kMinEdit), t);
        else              r.end   = juce::jlimit (juce::jmin (d, edge.other + leveler::kMinEdit), d, t);

        // Si lo marcado es justo una correccion, se mueve el borde de la correccion
        if (const auto* hit = leveler::findEdit (beforeDrag, edge.range.start, edge.range.end))
        {
            auto moving = *hit; // con sus fades
            moving.start = r.start;
            moving.end = r.end;
            shown = leveler::placeEdit (leveler::clearRange (beforeDrag, edge.range.start, edge.range.end), moving);
        }
        select (r);
    }
    else if (drag == Drag::fade)
    {
        // El punto sigue al mouse. Un lado nunca invade el fade del otro
        auto x = fade.edit;
        const double length = x.end - x.start;
        const double grab = timeAt (e.mouseDownPosition.x) - timeAt (fadeHandle (fade.edit, fade.isIn).x);
        const double raw = fade.isIn ? t - grab - x.start : x.end - (t - grab);
        double size = juce::jlimit (0.0, length - (fade.isIn ? x.fadeOut : x.fadeIn), raw);
        if (xOf (x.start + size) - xOf (x.start) < 7.5f) size = 0.0; // pegado al borde: recto
        if (xOf (x.start + length - (fade.isIn ? x.fadeOut : x.fadeIn)) - xOf (x.start + size) < 7.5f)
            size = length - (fade.isIn ? x.fadeOut : x.fadeIn);      // pegado al otro lado: completo
        if (fade.isIn)
        {
            x.fadeIn = size;
            x.from = size > 0.0 ? leveler::neighbourDb (beforeDrag, fade.edit, true) : 0.0f;
        }
        else
        {
            x.fadeOut = size;
            x.to = size > 0.0 ? leveler::neighbourDb (beforeDrag, fade.edit, false) : 0.0f;
        }
        shown = leveler::placeEdit (beforeDrag, x);
        repaint();
        if (onChange) onChange();
    }
    else if (drag == Drag::line)
    {
        // Sigue al mouse; con Mayus va 10 veces mas fino
        dragDb += (lastY - e.position.y) / gainScale() * (e.mods.isShiftDown() ? 0.1f : 1.0f);
        lastY = e.position.y;
        const float d = std::round (dragDb * 10.0f) / 10.0f;
        shown = leveler::shiftRange (beforeDrag, target.start, target.end, d);
        repaint();
        if (onChange) onChange();
    }
}

void WaveView::mouseUp (const juce::MouseEvent& e)
{
    const auto was = drag;
    drag = Drag::none;
    if (was == Drag::none) return;

    if (! moved)
    {
        if (was == Drag::pending) // un clic: saltar ahi y quitar la marca
        {
            proc.seek (juce::jmin (timeAt (e.position.x), duration() * 0.9999));
            select ({});
            refreshPlayhead();
        }
        return;
    }
    if (was == Drag::line || was == Drag::edge || was == Drag::fade)
    {
        proc.setEdits (shown); // todo el arrastre es un solo paso de deshacer
        editsChanged();
    }
}

void WaveView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! hasAudio() || ! nearLine (e.position)) return;
    const double t = timeAt (e.position.x);
    for (const auto& x : proc.getEdits())
        if (t >= x.start && t <= x.end)
        {
            proc.setEdits (leveler::clearRange (proc.getEdits(), x.start, x.end));
            editsChanged();
            return;
        }
}

//==============================================================================
void WaveView::paintLane (juce::Graphics& g, int index, const juce::AudioBuffer<float>& audio, const std::vector<float>& wave,
                          juce::Colour col, const juce::String& name, bool active)
{
    const auto r = lane (index);
    const float mid = static_cast<float> (r.getCentreY());
    const float half = static_cast<float> (r.getHeight()) * 0.48f;
    const auto clip = g.getClipBounds();
    const int samples = audio.getNumSamples();
    const double perPixel = viewLength * view.source->sampleRate / r.getWidth();
    const double first = viewStart * view.source->sampleRate;
    const double perBin = static_cast<double> (samples) / static_cast<double> (wave.size());

    g.setColour (col.withAlpha (active ? 0.95f : 0.45f));
    for (int x = juce::jmax (0, clip.getX() - r.getX()); x < juce::jmin (r.getWidth(), clip.getRight() - r.getX()); ++x)
    {
        const double a = first + x * perPixel, b = a + perPixel;
        float p = 0.0f;
        if (perPixel > perBin * 1.5) // de lejos bastan los picos ya calculados
        {
            const int last = juce::jmin (static_cast<int> (wave.size()), static_cast<int> (b / perBin) + 1);
            for (int k = static_cast<int> (a / perBin); k < last; ++k) p = juce::jmax (p, wave[static_cast<size_t> (k)]);
        }
        else
        {
            const int from = juce::jlimit (0, samples - 1, static_cast<int> (a));
            p = audio.getMagnitude (from, juce::jlimit (1, samples - from, static_cast<int> (b) - from + 1));
        }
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

void WaveView::paintGain (juce::Graphics& g)
{
    const auto r = lane (1);
    const auto& res = view.leveled->result;
    if (res.autoDb.empty()) return;

    for (const auto& e : shown)
    {
        const float a = juce::jmax (xOf (e.start), static_cast<float> (r.getX())), b = juce::jmin (xOf (e.end), static_cast<float> (r.getRight()));
        if (b <= a) continue;
        g.setColour (Palette::edit.withAlpha (0.16f));
        g.fillRect (a, static_cast<float> (r.getY()), b - a, static_cast<float> (r.getHeight()));
    }

    // Linea: naranja lo automatico, rosa lo corregido. En rojo, lo que el techo de -1 dBFS no deja subir
    juce::Path autoPath, editPath, ceilPath;
    bool wasEdit = false, inCeil = false;
    const bool fresh = shown == res.settings.edits;
    for (int x = 0; x <= r.getWidth(); ++x)
    {
        const float px = static_cast<float> (r.getX() + x);
        const double t = timeAt (px);
        const float y = lineYAt (t);
        const bool isEdit = std::abs (leveler::editAt (shown, t)) > 0.02f;
        auto& path = isEdit ? editPath : autoPath;
        if (x == 0 || isEdit != wasEdit)
        {
            if (x > 0) (wasEdit ? editPath : autoPath).lineTo (px, y);
            path.startNewSubPath (px, y);
        }
        else path.lineTo (px, y);
        wasEdit = isEdit;

        const float real = res.gainDb[static_cast<size_t> (juce::jlimit (0.0, static_cast<double> (res.gainDb.size() - 1), t / res.hopSeconds))];
        const bool cut = fresh && requestedDb (t) - real > 0.5f;
        if (cut)
        {
            const float ry = juce::jlimit (static_cast<float> (r.getY() + 2), static_cast<float> (r.getBottom() - 2),
                                           static_cast<float> (r.getCentreY()) - real * gainScale());
            if (inCeil) ceilPath.lineTo (px, ry);
            else        ceilPath.startNewSubPath (px, ry);
        }
        inCeil = cut;
    }
    g.setColour (Palette::red);
    g.strokePath (ceilPath, juce::PathStrokeType (1.4f));
    for (auto* p : { &autoPath, &editPath })
    {
        g.setColour (Palette::bgOuter.withAlpha (0.8f));
        g.strokePath (*p, juce::PathStrokeType (3.8f));
        g.setColour (p == &autoPath ? Palette::amber : Palette::edit);
        g.strokePath (*p, juce::PathStrokeType (p == &autoPath ? 1.7f : 2.2f));
    }

    // Puntos de fade: uno por lado, arriba de cada correccion
    for (const auto& e : shown)
    {
        if (xOf (e.end) - xOf (e.start) < 28.0f) continue;
        for (const bool in : { true, false })
        {
            const auto c = fadeHandle (e, in);
            const bool active = drag == Drag::fade && fade.isIn == in && fade.edit.start == e.start;
            g.setColour (Palette::bgOuter);
            g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (c));
            g.setColour (active ? juce::Colours::white : Palette::edit);
            g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (c));
        }
    }

    // Marca de seleccion, en las dos ondas
    if (selection.valid())
    {
        const float a = xOf (selection.start), b = xOf (selection.end);
        const float top = static_cast<float> (lane (0).getY()), h = static_cast<float> (r.getBottom()) - top;
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.fillRect (a, top, b - a, h);
        g.setColour (juce::Colours::white.withAlpha (0.75f));
        g.fillRect (a - 0.5f, top, 1.0f, h);
        g.fillRect (b - 0.5f, top, 1.0f, h);
    }

    // Valor exacto mientras se arrastra
    if (drag == Drag::line && selection.valid())
    {
        const double t = juce::jlimit (viewStart, viewStart + viewLength, 0.5 * (selection.start + selection.end));
        float db = 0.0f;
        const auto text = selectionDb (db) ? dbText (db) + " dB" : utf ("varios");
        auto box = juce::Rectangle<float> (92.0f, 22.0f).withCentre ({ xOf (t), lineYAt (t) - 20.0f }).constrainedWithin (r.toFloat());
        g.setColour (Palette::edit);
        g.fillRoundedRectangle (box, 5.0f);
        g.setColour (juce::Colours::white);
        g.setFont (font (13.0f, true));
        g.drawText (text, box, juce::Justification::centred);
    }
    if (drag == Drag::fade && selection.valid())
        if (const auto* e = leveler::findEdit (shown, selection.start, selection.end))
        {
            const double size = fade.isIn ? e->fadeIn : e->fadeOut;
            auto box = juce::Rectangle<float> (104.0f, 22.0f).withCentre ({ fadeHandle (*e, fade.isIn).x, static_cast<float> (r.getBottom()) - 14.0f }).constrainedWithin (r.toFloat());
            g.setColour (Palette::edit);
            g.fillRoundedRectangle (box, 5.0f);
            g.setColour (juce::Colours::white);
            g.setFont (font (13.0f, true));
            g.drawText (size > 0.0 ? "Fade " + juce::String (size, 3) + " s" : juce::String ("Recto"), box, juce::Justification::centred);
        }
}

void WaveView::paint (juce::Graphics& g)
{
    panel (g, getLocalBounds(), Palette::bgWell);

    if (! hasAudio())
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
    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (lane (0).getUnion (lane (1)));
        paintLane (g, 0, view.source->audio, view.source->wave, Palette::waveGrey, "ORIGINAL", original);
        paintLane (g, 1, view.leveled->result.audio, view.leveled->wave, Palette::cyanLight, "NIVELADO", ! original);
        paintGain (g);
        g.setColour (Palette::textMain);
        g.fillRect (juce::roundToInt (xOf (proc.getPosition())), 6, 1, getHeight() - 12);
    }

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
    g.drawFittedText (ready ? utf ("WAV nivelado, listo") : (proc.isBusy() || proc.getView().source != nullptr ? utf ("Nivelando...") : utf ("Carga un stem primero")),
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

    for (auto* b : { &autoBtn, &peakBtn, &rmsBtn, &playBtn, &originalBtn, &leveledBtn, &loadBtn, &saveBtn, &restoreBtn, &infoBtn,
                     &clearBtn, &zoomOutBtn, &zoomInBtn, &zoomAllBtn })
    {
        addAndMakeVisible (b);
        b->setWantsKeyboardFocus (false); // la barra espaciadora es siempre para escuchar
        b->setColour (juce::TextButton::buttonColourId, Palette::bgWell);
        b->setColour (juce::TextButton::textColourOffId, Palette::textMuted);
    }

    autoBtn.onClick = [this] { setMode (0); };
    peakBtn.onClick = [this] { setMode (1); };
    rmsBtn.onClick  = [this] { setMode (2); };
    playBtn.onClick = [this] { togglePlay(); };
    for (auto* b : { &undoBtn, &redoBtn })
    {
        addAndMakeVisible (b);
        b->setWantsKeyboardFocus (false);
    }
    undoBtn.onClick = [this] { proc.undo(); waves.editsChanged(); refresh(); };
    redoBtn.onClick = [this] { proc.redo(); waves.editsChanged(); refresh(); };
    clearBtn.onClick = [this] { proc.setEdits ({}); waves.editsChanged(); refresh(); };
    zoomOutBtn.onClick = [this] { waves.zoomCentre (0.5); };
    zoomInBtn.onClick  = [this] { waves.zoomCentre (2.0); };
    zoomAllBtn.onClick = [this] { waves.zoomAll(); };

    addAndMakeVisible (rangeText);
    rangeText.setFont (font (12.0f));
    rangeText.setColour (juce::Label::textColourId, Palette::textMuted);
    rangeText.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (dbBox);
    dbBox.setFont (font (13.0f, true));
    dbBox.setJustificationType (juce::Justification::centred);
    dbBox.setEditable (true, true, false);
    dbBox.setColour (juce::Label::backgroundColourId, Palette::bgWell);
    dbBox.setColour (juce::Label::outlineColourId, Palette::edit.withAlpha (0.6f));
    dbBox.setColour (juce::Label::textColourId, Palette::textMain);
    dbBox.onEditorShow = [this]
    {
        if (auto* ed = dbBox.getCurrentTextEditor())
        {
            ed->setInputRestrictions (6, "+-0123456789.,");
            ed->selectAll();
        }
    };
    dbBox.onTextChange = [this]
    {
        const auto t = dbBox.getText().replaceCharacter (',', '.').trim();
        if (t.containsAnyOf ("0123456789")) waves.setSelectionDb (t.getFloatValue());
        refreshSelection();
        grabKeyboardFocus();
    };
    waves.onChange = [this] { refreshSelection(); };
    originalBtn.onClick = [this] { proc.setListenOriginal (true); refresh(); };
    leveledBtn.onClick  = [this] { proc.setListenOriginal (false); refresh(); };
    loadBtn.onClick = [this] { chooseFile(); };
    saveBtn.onClick = [this] { saveToFolder(); };
    restoreBtn.onClick = [this] { proc.restoreDefaults(); };
    infoBtn.onClick = [this] { info.setVisible (true); info.toFront (false); };

    for (int i = 0; i < kCards; ++i)
    {
        auto& s = sliders[i];
        s.setWantsKeyboardFocus (false);
        s.setName (i >= 3 ? "amber" : "cyan");
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        addAndMakeVisible (s);
        attachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, kParamIds[i], s);
    }

    setWantsKeyboardFocus (true);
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

    waves.setTooltip (utf ("Arriba el original, abajo el nivelado. Clic: saltar a ese punto. Arrastra sobre la onda para marcar una parte exacta; arrastra la l\xc3\xadnea naranja para subirla o bajarla (con May\xc3\xbas, m\xc3\xa1s fino). Los bordes se ajustan arrastr\xc3\xa1ndolos, y los puntos rosas de arriba hacen el fade de cada lado. Rueda: zoom. May\xc3\xbas + rueda: desplazar."));
    undoBtn.setTooltip (utf ("Deshacer la \xc3\xbaltima correcci\xc3\xb3n (Ctrl+Z)."));
    redoBtn.setTooltip (utf ("Rehacer la correcci\xc3\xb3n deshecha (Ctrl+Y)."));
    clearBtn.setTooltip (utf ("Quita todas las correcciones hechas a mano y deja solo lo autom\xc3\xa1tico. Se puede deshacer."));
    zoomOutBtn.setTooltip (utf ("Alejar."));
    zoomInBtn.setTooltip (utf ("Acercar, para marcar con m\xc3\xa1s precisi\xc3\xb3n."));
    zoomAllBtn.setTooltip (utf ("Ver el audio completo."));
    dbBox.setTooltip (utf ("Correcci\xc3\xb3n de la parte marcada, sumada a lo autom\xc3\xa1tico. Haz clic y escribe el valor exacto en dB; 0 la quita."));
    rangeText.setTooltip (utf ("Inicio y final exactos de la parte marcada (minutos:segundos.mil\xc3\xa9simas)."));
    dragPad.setTooltip (utf ("Arrastra este recuadro a la playlist para poner el WAV nivelado. Tu archivo original no se toca."));
    loadBtn.setTooltip (utf ("Busca un audio en tu computadora. Tambi\xc3\xa9n puedes soltarlo directamente en la ventana."));
    restoreBtn.setTooltip (utf ("Vuelve a poner todos los ajustes de f\xc3\xa1""brica. No quita el audio cargado."));
    infoBtn.setTooltip (utf ("Cr\xc3\xa9""ditos, y activar o desactivar estas ayudas."));
    playBtn.setTooltip (utf ("Escucha el audio aqu\xc3\xad, antes de llevarlo a la playlist. Tambi\xc3\xa9n con la barra espaciadora. No suena al exportar la canci\xc3\xb3n."));
    originalBtn.setTooltip (utf ("Escucha el audio como lo cargaste. Puedes cambiar mientras suena."));
    leveledBtn.setTooltip (utf ("Escucha el resultado nivelado. Puedes cambiar mientras suena."));
    saveBtn.setTooltip (utf ("Guarda el WAV nivelado en Documentos, carpeta LOBO STEM LEVELER, y la abre."));
    autoBtn.setTooltip (utf ("Detecta el tipo de stem y elige el nivel: voz a -6 dB de pico, lo dem\xc3\xa1s a -18 dB RMS."));
    peakBtn.setTooltip (utf ("Nivela seg\xc3\xban los picos de cada frase. Va bien en voces. T\xc3\xba eliges el objetivo."));
    rmsBtn.setTooltip (utf ("Nivela seg\xc3\xban la energ\xc3\xad""a media, m\xc3\xa1s cercana al volumen que se oye. T\xc3\xba eliges el objetivo."));
    for (int i = 0; i < kCards; ++i)
        sliders[i].setTooltip (utf (kCardHelp[i]) + utf (" Doble clic: valor de f\xc3\xa1""brica."));
    setResizable (true, true);
    setResizeLimits (820, 640, 1500, 1050);
    setSize (960, 720);
    refreshSelection();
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

void StemLevelerAudioProcessorEditor::togglePlay()
{
    if (view.leveled == nullptr) return;
    proc.setPlaying (! proc.isPlaying());
    refresh();
}

bool StemLevelerAudioProcessorEditor::keyPressed (const juce::KeyPress& k)
{
    const auto ctrl = juce::ModifierKeys::commandModifier;
    if (k.getKeyCode() == juce::KeyPress::spaceKey && ! k.getModifiers().isAnyModifierKeyDown())
    {
        togglePlay();
        return true; // tambien sin audio: que no arranque el play del DAW por sorpresa
    }
    if (k == juce::KeyPress ('z', ctrl, 0)) { undoBtn.triggerClick(); return true; }
    if (k == juce::KeyPress ('y', ctrl, 0) || k == juce::KeyPress ('z', ctrl | juce::ModifierKeys::shiftModifier, 0))
    {
        redoBtn.triggerClick();
        return true;
    }
    if (k.getKeyCode() == juce::KeyPress::deleteKey && waves.getSelection().valid())
    {
        waves.setSelectionDb (0.0f);
        return true;
    }
    return false;
}

void StemLevelerAudioProcessorEditor::refreshSelection()
{
    const auto r = waves.getSelection();
    const bool on = r.valid();
    float db = 0.0f;
    const bool same = on && waves.selectionDb (db);
    if (! dbBox.isBeingEdited())
        dbBox.setText (! on ? juce::String ("--") : (same ? dbText (db) : juce::String ("varios")), juce::dontSendNotification);
    dbBox.setEnabled (on);
    rangeText.setText (on ? "dB   " + exactTime (r.start) + " a " + exactTime (r.end)
                          : utf ("Arrastra sobre la onda para marcar una parte"), juce::dontSendNotification);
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
        << '|' << static_cast<int> (s.edits.size()) << (proc.canUndo() ? 1 : 0) << (proc.canRedo() ? 1 : 0)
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
    undoBtn.setEnabled (proc.canUndo());
    redoBtn.setEnabled (proc.canRedo());
    clearBtn.setEnabled (! s.edits.empty());
    for (auto* b : { &zoomOutBtn, &zoomInBtn, &zoomAllBtn }) b->setEnabled (view.leveled != nullptr);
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
    area.removeFromBottom (8);
    auto tools = area.removeFromBottom (26);
    area.removeFromBottom (6);
    waves.setBounds (area);

    undoBtn.setBounds (tools.removeFromLeft (34));
    tools.removeFromLeft (4);
    redoBtn.setBounds (tools.removeFromLeft (34));
    tools.removeFromLeft (8);
    clearBtn.setBounds (tools.removeFromLeft (140));
    zoomAllBtn.setBounds (tools.removeFromRight (76));
    tools.removeFromRight (4);
    zoomInBtn.setBounds (tools.removeFromRight (30));
    tools.removeFromRight (4);
    zoomOutBtn.setBounds (tools.removeFromRight (30));
    tools.removeFromLeft (14);
    dbBox.setBounds (tools.removeFromLeft (64));
    tools.removeFromLeft (4);
    rangeText.setBounds (tools);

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
