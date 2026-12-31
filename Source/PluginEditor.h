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

// Las dos ondas, una encima de otra, con la misma escala. Clic para saltar a ese punto
class WaveView : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit WaveView (StemLevelerAudioProcessor& p) : proc (p) {}
    void setView (const StemLevelerAudioProcessor::View& v) { view = v; repaint(); }
    void setDropHover (bool b) { if (hover != b) { hover = b; repaint(); } }
    void refreshPlayhead();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override { jumpTo (e); }
    void mouseDrag (const juce::MouseEvent& e) override { jumpTo (e); }

private:
    void jumpTo (const juce::MouseEvent&);
    void paintLane (juce::Graphics&, juce::Rectangle<int>, const std::vector<float>&, juce::Colour, const juce::String&, bool active);
    juce::Rectangle<int> lane (int index) const;
    int playheadX() const;

    StemLevelerAudioProcessor& proc;
    StemLevelerAudioProcessor::View view;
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

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { waves.setDropHover (true); }
    void fileDragExit (const juce::StringArray&) override { waves.setDropHover (false); }
    juce::String getTooltip() override; // partes dibujadas: tarjetas, etiqueta y lecturas
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    void timerCallback() override;
    void refresh();
    void setMode (int);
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

    static constexpr int kCards = 5;
    juce::Slider sliders[kCards];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachments[kCards];
    juce::Rectangle<int> cards[kCards], stats[3], badge, controls, statusArea;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StemLevelerAudioProcessorEditor)
};
