#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <vector>

class StemLevelerAudioProcessor : public juce::AudioProcessor
{
public:
    static constexpr int kHistorySize = 240;
    static constexpr int kLookaheadMs = 80;
    static constexpr int kAutoWinLen = 1024;

    StemLevelerAudioProcessor();
    ~StemLevelerAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

   #ifndef JucePlugin_PreferredChannelConfigurations
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
   #endif

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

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

    void restoreAutoFactoryDefaults();
    void resetMeters();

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
    double currentSampleRate = 44100.0;
    int lookaheadSamples = 3528;

    juce::AudioBuffer<float> delayBuffer;
    int delayWritePos = 0;

    // Sliding envelope state (10ms hop frames)
    int hopSamples = 441;
    int hopCounter = 0;
    float hopPeakAccum = 0.0f;
    double hopSqAccum = 0.0;
    int hopCount = 0;

    static constexpr int kEnvRingSize = 128;
    std::array<float, kEnvRingSize> envPeakRing {};
    std::array<float, kEnvRingSize> envRmsRing {};
    int envWriteIdx = 0;

    float heldGainDb = 0.0f;
    int silenceHoldSamples = 0;
    float smoothedGainDb = 0.0f;
    float bypassCrossfade = 0.0f; // 0 = processed, 1 = original

    // Visual & metering accumulators
    int histHopSamples = 1102;
    int histHopCounter = 0;
    float histOrigAcc = 0.0f;
    float histProcAcc = 0.0f;
    float histGainAcc = 0.0f;

    float statsOrigPeak = 0.0f;
    double statsOrigSqSum = 0.0;
    int64_t statsOrigActiveCount = 0;

    float statsProcPeak = 0.0f;
    double statsProcSqSum = 0.0;
    int64_t statsProcActiveCount = 0;

    float statsMinGain = 0.0f;
    float statsMaxGain = 0.0f;
    bool hasGainStats = false;

    // Real-time stem auto-detection state (zero allocations in audio thread)
    float alphaLow = 0.02f;
    float alphaMid = 0.4f;
    float lpLowState = 0.0f;
    float lpMidState = 0.0f;

    double detLowEnergy = 0.0;
    double detMidEnergy = 0.0;
    double detHighEnergy = 0.0;
    int detHopCounter = 0;
    float detHopSq = 0.0f;
    float detHopLowSq = 0.0f;
    float detHopHighSq = 0.0f;
    float detHopMidSq = 0.0f;

    int detActiveFrames = 0;
    int detSustainedFrames = 0;
    int detCurrentRun = 0;
    int detImpulseCount = 0;
    float detPrevRmsDb = -120.0f;
    int detPostSpikeCountdown = 0;
    float detSpikePeakDb = -120.0f;
    float detPostMinDb = 0.0f;

    std::array<float, kAutoWinLen> autoRing {};
    int autoRingWrite = 0;
    bool autoRingFilled = false;
    int detVoicedHits = 0;
    int detVoicedChecks = 0;
    int detTotalHopsAnalyzed = 0;

    void evaluateStemCategory();
    static float ampToDb (float amp);
    static float dbToAmp (float db);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StemLevelerAudioProcessor)
};
