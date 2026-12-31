#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <memory>
#include <vector>
#include "LevelerEngine.h"

// Se suelta un audio, se nivela entero en segundo plano y se arrastra el resultado al DAW.
// El audio que pasa por la pista del mixer no se toca: sale igual que entra.
class StemLevelerAudioProcessor : public juce::AudioProcessor,
                                  private juce::Thread,
                                  private juce::Timer
{
public:
    static constexpr int kWaveBins = 4000;
    static constexpr double kMaxMinutes = 15.0;

    struct Source
    {
        juce::File file;
        juce::AudioBuffer<float> audio;
        double sampleRate = 44100.0;
        int bits = 24;
        juce::StringPairArray metadata;
        int category = 0;
        std::vector<float> wave; // picos para dibujar

        double seconds() const { return audio.getNumSamples() / sampleRate; }
    };

    struct Leveled
    {
        leveler::Result result;
        std::vector<float> wave;
    };

    using SourcePtr  = std::shared_ptr<const Source>;
    using LeveledPtr = std::shared_ptr<const Leveled>;

    StemLevelerAudioProcessor();
    ~StemLevelerAudioProcessor() override;

    //==========================================================================
    // Para la ventana (hilo de mensajes)
    void loadFile (const juce::File&);
    static bool canLoad (const juce::File&);

    struct View { SourcePtr source; LeveledPtr leveled; juce::String error; int revision = 0; };
    View getView() const;
    int getRevision() const { return revision.load(); }

    bool isBusy() const { return busy.load(); }
    bool isReady() const; // hay resultado y corresponde a los ajustes actuales

    leveler::Settings getSettings() const; // ajustes y correcciones

    // Correcciones a mano sobre el stem cargado
    leveler::Edits getEdits() const;
    void setEdits (const leveler::Edits&); // un paso de deshacer
    void undo();
    void redo();
    bool canUndo() const;
    bool canRedo() const;
    void restoreDefaults();

    // Escribe el WAV nivelado (una vez por resultado) y devuelve el archivo; vacio si falla
    juce::File exportLeveled();
    static juce::File getExportFolder();

    // Ayudas del mouse: preferencia del usuario, comun a todas las ventanas y proyectos
    static bool loadHelpEnabled();
    static void saveHelpEnabled (bool);

    void setPlaying (bool);
    bool isPlaying() const { return playing.load(); }
    void seek (double seconds);
    double getPosition() const { return positionSeconds.load(); }
    void setListenOriginal (bool b) { listenOriginal.store (b); }
    bool isListeningOriginal() const { return listenOriginal.load(); }

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    //==========================================================================
    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    // Sin fin: asi el DAW no duerme el plugin mientras se escucha la prueba sin audio de entrada
    double getTailLengthSeconds() const override { return std::numeric_limits<double>::infinity(); }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

private:
    void run() override;
    void timerCallback() override;
    void doLoad (const juce::File&);
    void doLevel();
    void setError (const juce::String&);
    void publish (SourcePtr, LeveledPtr);
    static juce::String editsToText (const leveler::Edits&);
    static leveler::Edits editsFromText (const juce::String&);
    void loadFile (const juce::File&, const leveler::Edits&);

    std::atomic<float>* pMode = nullptr;
    std::atomic<float>* pTarget = nullptr;
    std::atomic<float>* pSmooth = nullptr;
    std::atomic<float>* pFloor = nullptr;
    std::atomic<float>* pRange = nullptr;
    std::atomic<float>* pTrim = nullptr;

    juce::AudioFormatManager formats; // solo lo usa el hilo de trabajo

    // Pedidos al hilo de trabajo
    juce::CriticalSection requestLock;
    juce::File requestedFile;
    leveler::Edits requestedEdits;
    std::atomic<bool> loadRequested { false }, levelRequested { false }, busy { false };
    leveler::Settings lastSeen;

    // Datos publicados
    juce::CriticalSection dataLock;
    SourcePtr source;
    LeveledPtr leveled;
    juce::String error;
    leveler::Edits edits; // siempre las del stem publicado
    std::vector<leveler::Edits> undoStack, redoStack;
    juce::File wantedFile; // lo que se guarda con el proyecto, aunque aun este cargando
    std::atomic<int> revision { 0 };
    juce::File exported;
    LeveledPtr exportedFrom;

    // Escucha de prueba. El hilo de audio solo lee estos punteros con playLock tomado
    juce::SpinLock playLock;
    SourcePtr playSource;
    LeveledPtr playLeveled, playPrevious; // al renivelar mientras suena se cruza del anterior al nuevo
    float swapFade = 0.0f;                // 1 = anterior, 0 = nuevo
    std::atomic<bool> playing { false }, listenOriginal { false };
    std::atomic<double> positionSeconds { 0.0 }, seekSeconds { -1.0 };
    double hostRate = 44100.0;
    double readPos = 0.0;
    float playFade = 0.0f, originalFade = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StemLevelerAudioProcessor)
};
