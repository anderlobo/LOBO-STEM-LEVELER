#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"

class StemLevelerLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float minSliderPos, float maxSliderPos,
                           const juce::Slider::SliderStyle, juce::Slider&) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int width, int height) override;
};

// Flechas de deshacer y rehacer, dibujadas (no dependen de ninguna fuente)
class HistoryButton : public juce::Button
{
public:
    explicit HistoryButton (bool pointsRight) : juce::Button ({}), right (pointsRight) {}
    void paintButton (juce::Graphics&, bool over, bool down) override;

private:
    bool right;
};

// Las dos ondas con la misma escala, zoom, y la linea de ganancia que se puede corregir a mano:
//   clic = saltar ahi  |  arrastrar en la onda = marcar una parte exacta
//   arrastrar la linea = subir o bajar lo marcado (o la frase entera)  |  arrastrar un borde = ajustarlo
//   arrastrar un punto de arriba = fade de ese lado
class WaveView : public juce::Component, public juce::SettableTooltipClient, private juce::ScrollBar::Listener
{
public:
    struct Range { double start = 0.0, end = 0.0; bool valid() const { return end > start; } };

    explicit WaveView (StemLevelerAudioProcessor&);
    void setView (const StemLevelerAudioProcessor::View&);
    void setDropHover (bool b) { if (hover != b) { hover = b; repaint(); } }
    void refreshPlayhead();
    void editsChanged();

    Range getSelection() const { return selection; }
    void clearSelection() { select ({}); }
    bool selectionDb (float& db) const;   // false si la parte marcada mezcla varias correcciones
    void setSelectionDb (float db);       // valor exacto para lo marcado
    void zoom (double factor, double aroundSeconds);
    void zoomCentre (double factor) { zoom (factor, viewStart + viewLength * 0.5); }
    void zoomAll();
    std::function<void()> onChange;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    juce::Rectangle<int> lane (int index) const;
    float xOf (double seconds) const;
    double timeAt (float x) const;
    float lineYAt (double seconds) const; // altura de la linea de ganancia
    juce::Point<float> fadeHandle (const leveler::Edit&, bool in) const;

private:
    enum class Drag { none, pending, select, line, edge, fade };
    struct Fade { bool found = false, isIn = false; leveler::Edit edit; };
    struct Edge { bool found = false, isStart = false, ofSelection = false; Range range; double other = 0.0; };

    void scrollBarMoved (juce::ScrollBar*, double) override;
    void showRange (double start, double length);
    void select (Range);
    bool hasAudio() const { return view.source != nullptr && view.leveled != nullptr; }
    double duration() const { return view.source != nullptr ? view.source->seconds() : 1.0; }
    float requestedDb (double seconds) const;
    bool nearLine (juce::Point<float>) const;
    Edge edgeNear (juce::Point<float>) const;
    Fade fadeNear (juce::Point<float>) const;
    Range rangeForLine (double seconds) const;
    float gainScale() const { return static_cast<float> (lane (1).getHeight()) * 0.47f / 34.0f; }
    void paintLane (juce::Graphics&, int index, const juce::AudioBuffer<float>&, const std::vector<float>&,
                    juce::Colour, const juce::String&, bool active);
    void paintGain (juce::Graphics&);

    StemLevelerAudioProcessor& proc;
    StemLevelerAudioProcessor::View view;
    juce::ScrollBar scroll { false };
    double viewStart = 0.0, viewLength = 1.0;

    leveler::Edits shown;       // lo que se dibuja: lo guardado, o el borrador mientras se arrastra
    leveler::Edits beforeDrag;
    Range selection, target;
    Edge edge;
    Fade fade;
    Drag drag = Drag::none;
    double anchor = 0.0;
    float dragDb = 0.0f, lastY = 0.0f;
    bool moved = false;

    bool hover = false, lastOriginal = false;
    int lastX = -1;
};

// Ayudas al pasar el mouse. Se apagan desde el boton "!"
class HelpWindow : public juce::TooltipWindow
{
public:
    explicit HelpWindow (juce::Component* parent) : juce::TooltipWindow (parent, 500) {}
    // Sin exigir que este proceso este en primer plano: FL puede abrir plugins en un proceso aparte
    juce::String getTipFor (juce::Component& c) override
    {
        if (! on || juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()) return {};
        if (auto* client = dynamic_cast<juce::TooltipClient*> (&c)) return client->getTooltip();
        return {};
    }
    void setOn (bool b) { on = b; if (! on) hideTip(); }

private:
    bool on = true;
};

// Desde aqui se arrastra el WAV nivelado a la playlist
class DragPad : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit DragPad (StemLevelerAudioProcessor& p) : proc (p) { setMouseCursor (juce::MouseCursor::DraggingHandCursor); }
    void setReady (bool b) { if (ready != b) { ready = b; repaint(); } }
    bool isDragging() const { return dragging; }
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

private:
    StemLevelerAudioProcessor& proc;
    bool ready = false, dragging = false;
};

class InfoOverlay : public juce::Component
{
public:
    InfoOverlay();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent& e) override { if (! box().contains (e.getPosition())) setVisible (false); }

    juce::ToggleButton help;

private:
    juce::Rectangle<int> box() const { return getLocalBounds().withSizeKeepingCentre (430, 250); }
    juce::TextButton close { "Cerrar" };
};

class StemLevelerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                        public juce::FileDragAndDropTarget,
                                        public juce::TooltipClient,
                                        private juce::Timer
{
public:
    explicit StemLevelerAudioProcessorEditor (StemLevelerAudioProcessor&);
    ~StemLevelerAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { waves.setDropHover (true); }
    void fileDragExit (const juce::StringArray&) override { waves.setDropHover (false); }
    juce::String getTooltip() override; // partes dibujadas: tarjetas, etiqueta y lecturas
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    void timerCallback() override;
    void refresh();
    void setMode (int);
    void togglePlay();
    void refreshSelection();
    void chooseFile();
    void saveToFolder();

    StemLevelerAudioProcessor& proc;
    StemLevelerLookAndFeel lnf;
    StemLevelerAudioProcessor::View view;
    juce::String signature; // lo que hay pintado; solo se repinta si cambia

    WaveView waves { proc };
    DragPad dragPad { proc };
    InfoOverlay info;
    HelpWindow helpWindow { this };

    juce::TextButton autoBtn { "Auto" }, peakBtn { "Peak" }, rmsBtn { "RMS" };
    juce::TextButton playBtn, originalBtn { "Original" }, leveledBtn { "Nivelado" };
    juce::TextButton loadBtn { "Cargar audio" }, saveBtn { "Guardar WAV" }, restoreBtn { "Restaurar" }, infoBtn { "!" };

    // Barra de correccion
    HistoryButton undoBtn { false }, redoBtn { true };
    juce::TextButton clearBtn { "Quitar correcciones" }, zoomOutBtn { "-" }, zoomInBtn { "+" }, zoomAllBtn { "Ver todo" };
    juce::Label dbBox, rangeText;

    static constexpr int kCards = 5;
    juce::Slider sliders[kCards];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachments[kCards];
    juce::Rectangle<int> cards[kCards], stats[3], badge, controls, statusArea;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StemLevelerAudioProcessorEditor)
};
