#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <vector>

class StemLevelerAudioProcessor : public juce::AudioProcessor
{
public:
    static constexpr int kHistorySize = 240;
    static constexpr int kLookaheadMs = 500;
    static constexpr int kPitchWinLen = 512;          // ventana de tono, sobre señal reducida a ~11 kHz
    static constexpr float kCeilingDb = -1.0f;        // la ganancia nunca lleva el pico por encima de esto
    static constexpr float kPeakMarginDb = 2.2f;      // de la media de picos al pico tipico de la frase
    static constexpr float kAutoPeakTargetDb = -6.0f; // objetivo de Auto para voz (Peak)
    static constexpr float kAutoRmsTargetDb = -18.0f; // objetivo de Auto para el resto (RMS)

    StemLevelerAudioProcessor();
    ~StemLevelerAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

   #ifndef JucePlugin_PreferredChannelConfigurations
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
   #endif

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    void restoreAutoFactoryDefaults(); // valores de fabrica + vuelve a analizar el stem
    void resetMeters();                // solo medidores: no toca el audio ni la deteccion
    void requestReanalysis();

    // Objetivo que se esta usando de verdad (en Auto depende del tipo de stem)
    float getEffectiveTargetDb() const;

    juce::AudioProcessorValueTreeState apvts;

    std::atomic<int> detectedCategory { 0 }; // 0=Analizando, 1=Voz, 2=Bateria, 3=Bajo, 4=Synth
    std::atomic<int> activeEffectiveMode { 0 }; // 0=Peak, 1=RMS

    std::atomic<float> liveOutPeakDb { -70.0f };
    std::atomic<float> liveOutRmsDb { -70.0f };
    std::atomic<float> liveGainRideDb { 0.0f };

    std::atomic<float> origPeakDb { -120.0f };
    std::atomic<float> origRmsDb { -120.0f };
    std::atomic<float> procPeakDb { -120.0f };
    std::atomic<float> procRmsDb { -120.0f };
    std::atomic<float> minGainAppliedDb { 0.0f };
    std::atomic<float> maxGainAppliedDb { 0.0f };

    std::array<std::atomic<float>, kHistorySize> histOrigPeak;
    std::array<std::atomic<float>, kHistorySize> histProcPeak;
    std::array<std::atomic<float>, kHistorySize> histGainDb;
    std::atomic<int> histWriteIdx { 0 };

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    void processInternal (juce::AudioBuffer<float>&, bool hostBypassed);

    // --- Parametros (punteros cacheados: nada de busquedas por texto en el hilo de audio)
    std::atomic<float>* pMode = nullptr;
    std::atomic<float>* pTarget = nullptr;
    std::atomic<float>* pSmooth = nullptr;
    std::atomic<float>* pFloor = nullptr;
    std::atomic<float>* pRange = nullptr;
    std::atomic<float>* pTrim = nullptr;
    std::atomic<float>* pBypassAb = nullptr;

    double currentSampleRate = 44100.0;

    // --- Tiempos, en tramos de 2.5 ms. El lookahead (500 ms) se reparte entre ver venir la frase,
    //     suavizar el movimiento de la ganancia y llegar a tiempo al techo
    static constexpr int kLookHops = 200;
    static constexpr int kLevelRadius = 10;   // nivel local: +-25 ms
    static constexpr int kGlideRadius = 50;   // movimiento de la ganancia: +-125 ms
    static constexpr int kCeilRadius = 16;    // techo: +-40 ms
    static constexpr int kFutureHops = kLookHops - 2 - kLevelRadius - kGlideRadius - kCeilRadius;
    static constexpr int kMaxPastHops = 1000; // memoria maxima: 2.5 s
    static constexpr int kRing = 2048;        // potencia de 2
    int hopSamples = 110;
    int lookaheadSamples = 22000;
    juce::AudioBuffer<float> delayBuffer;
    int delayWritePos = 0;

    // --- Medicion por tramos (2.5 ms)
    int hopPos = 0;
    int hopIdx = 0; // tramos completados, modulo kRing
    float hopPeak = 0.0f;
    double hopSq = 0.0;
    std::array<float, kRing> ringPeak {};
    std::array<double, kRing> ringSq {};
    std::array<float, kRing> ringLocalPeak {}; // pico local (lineal); 0 = no cuenta para medir
    std::array<float, kRing> ringLocalSq {};   // energia local
    std::array<float, kRing> ringWanted {};    // ganancia que pide la frase
    std::array<float, kRing> ringWeight {};    // cuanto manda cada tramo: la voz si, los huecos casi nada
    std::array<float, kRing> ringRide {};      // ganancia ya suavizada
    std::array<float, kRing> ringCeil {};      // recorte de ganancia por el techo

    // --- Ganancia
    std::array<float, kMaxPastHops + kFutureHops + 1> levelWindow {};
    std::array<float, 2 * kGlideRadius + 1> glideWindow {};
    int pastHops = 0;
    float wantedDb = 0.0f;
    float refLevelDb = -120.0f;
    bool wasPlaying = false;
    float smoothedGainDb = 0.0f;
    float gainNow = 1.0f;
    float gainStep = 0.0f;
    float bypassCrossfade = 0.0f; // 0 = procesado, 1 = original

    struct Settings { bool usePeak; float target, smoothMs, floorDb, range, trim; };
    void finishHop (const Settings&);
    void updateLevelWindow (float smoothMs);

    // --- Medidores
    std::atomic<bool> meterResetPending { false };
    void clearMeterState();
    void clearMeterDisplay();

    int histHopSamples = 1102;
    int histHopCounter = 0;
    float histOrigAcc = 0.0f;
    float histProcAcc = 0.0f;

    int statBlockSamples = 1764;
    int statBlockPos = 0;
    double statBlockOrig = 0.0;
    double statBlockProc = 0.0;
    float statsOrigPeak = 0.0f;
    float statsProcPeak = 0.0f;
    double statsOrigSqSum = 0.0;
    double statsProcSqSum = 0.0;
    int64_t statsBlocks = 0;
    float statsMinGain = 0.0f;
    float statsMaxGain = 0.0f;
    bool hasGainStats = false;

    // --- Deteccion del tipo de stem: analiza, decide una vez y queda fijada
    static constexpr int kFramesToLock = 300; // 3 s de audio activo
    std::atomic<bool> reanalysisPending { false };
    void clearDetector();
    void detectorPush (float mono);
    void detectorFrame();
    int classifyStem() const;

    float alphaLow = 0.02f, alphaMid = 0.4f;
    float lpLowState = 0.0f, lpMidState = 0.0f;
    int detFrameSamples = 441;
    int detPos = 0;
    double detSqLow = 0.0, detSqMid = 0.0, detSqHigh = 0.0, detSqAll = 0.0;
    int detActive = 0, detLowFrames = 0, detMidFrames = 0, detHighFrames = 0;
    int detRises = 0, detFalls = 0, detFlat = 0, detSharp = 0;
    int detFrameCount = 0;
    std::array<float, 4> detDbHist { -120.0f, -120.0f, -120.0f, -120.0f };
    int detPitchChecks = 0, detPitchHits = 0;
    int decimFactor = 4, decimCount = 0;
    float decimAcc = 0.0f;
    std::array<float, kPitchWinLen> pitchRing {};
    int pitchWrite = 0;
    int pitchFilled = 0;

    static float ampToDb (float amp);
    static float dbToAmp (float db);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StemLevelerAudioProcessor)
};
