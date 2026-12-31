#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <algorithm>

StemLevelerAudioProcessor::StemLevelerAudioProcessor()
#ifndef JucePlugin_PreferredChannelConfigurations
    : AudioProcessor (BusesProperties()
                      .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                      .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
#else
    : apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
#endif
{
    for (auto& v : histOrigPeak) v.store (0.0f);
    for (auto& v : histProcPeak) v.store (0.0f);
    for (auto& v : histGainDb)   v.store (0.0f);
}

juce::AudioProcessorValueTreeState::ParameterLayout StemLevelerAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "mode", 1 }, "Modo",
        juce::StringArray { "Auto", "Peak", "RMS" }, 0));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "targetDb", 1 }, "Objetivo (dBFS)",
        juce::NormalisableRange<float> (-30.0f, -1.0f, 0.5f), -6.0f));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "smoothMs", 1 }, "Suavizado (ms)",
        juce::NormalisableRange<float> (60.0f, 800.0f, 1.0f), 220.0f));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "floorDb", 1 }, "Umbral Silencio (dBFS)",
        juce::NormalisableRange<float> (-65.0f, -28.0f, 1.0f), -50.0f));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "maxRangeDb", 1 }, "Rango Maximo (dB)",
        juce::NormalisableRange<float> (3.0f, 24.0f, 1.0f), 15.0f));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "trimDb", 1 }, "Trim Manual (dB)",
        juce::NormalisableRange<float> (-18.0f, 18.0f, 0.1f), 0.0f));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "bypassAb", 1 }, "Original (A/B)", false));

    return { params.begin(), params.end() };
}

float StemLevelerAudioProcessor::ampToDb (float amp)
{
    return 20.0f * std::log10 (std::max (amp, 1.0e-6f));
}

float StemLevelerAudioProcessor::dbToAmp (float db)
{
    return std::pow (10.0f, db / 20.0f);
}

const juce::String StemLevelerAudioProcessor::getName() const { return JucePlugin_Name; }
bool StemLevelerAudioProcessor::acceptsMidi() const { return false; }
bool StemLevelerAudioProcessor::producesMidi() const { return false; }
bool StemLevelerAudioProcessor::isMidiEffect() const { return false; }
double StemLevelerAudioProcessor::getTailLengthSeconds() const { return static_cast<double> (kLookaheadMs) * 0.001; }
int StemLevelerAudioProcessor::getNumPrograms() { return 1; }
int StemLevelerAudioProcessor::getCurrentProgram() { return 0; }
void StemLevelerAudioProcessor::setCurrentProgram (int) {}
const juce::String StemLevelerAudioProcessor::getProgramName (int) { return {}; }
void StemLevelerAudioProcessor::changeProgramName (int, const juce::String&) {}

void StemLevelerAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    lookaheadSamples = juce::jmax (1, juce::roundToInt (currentSampleRate * (static_cast<double> (kLookaheadMs) * 0.001)));
    setLatencySamples (lookaheadSamples);

    const int channels = juce::jmax (2, getTotalNumInputChannels());
    delayBuffer.setSize (channels, lookaheadSamples + samplesPerBlock + 64);
    delayBuffer.clear();
    delayWritePos = 0;

    hopSamples = juce::jmax (1, juce::roundToInt (currentSampleRate * 0.01));
    hopCounter = 0;
    hopPeakAccum = 0.0f;
    hopSqAccum = 0.0;
    hopCount = 0;

    envPeakRing.fill (0.0f);
    envRmsRing.fill (0.0f);
    envWriteIdx = 0;

    heldGainDb = 0.0f;
    silenceHoldSamples = 0;
    smoothedGainDb = 0.0f;
    bypassCrossfade = (*apvts.getRawParameterValue ("bypassAb") > 0.5f) ? 1.0f : 0.0f;

    histHopSamples = juce::jmax (64, juce::roundToInt (currentSampleRate * 0.025));
    histHopCounter = 0;
    histOrigAcc = 0.0f;
    histProcAcc = 0.0f;
    histGainAcc = 0.0f;

    constexpr double twoPi = 6.283185307179586;
    alphaLow = static_cast<float> (1.0 - std::exp (-twoPi * 160.0 / currentSampleRate));
    alphaMid = static_cast<float> (1.0 - std::exp (-twoPi * 3800.0 / currentSampleRate));

    resetMeters();
}

void StemLevelerAudioProcessor::releaseResources()
{
    delayBuffer.setSize (0, 0);
}

#ifndef JucePlugin_PreferredChannelConfigurations
bool StemLevelerAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
        && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    if (layouts.getMainInputChannelSet() != juce::AudioChannelSet::mono()
        && layouts.getMainInputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    return true;
}
#endif

void StemLevelerAudioProcessor::resetMeters()
{
    statsOrigPeak = 0.0f;
    statsOrigSqSum = 0.0;
    statsOrigActiveCount = 0;

    statsProcPeak = 0.0f;
    statsProcSqSum = 0.0;
    statsProcActiveCount = 0;

    statsMinGain = 0.0f;
    statsMaxGain = 0.0f;
    hasGainStats = false;

    origPeakDb.store (-120.0f);
    origRmsDb.store (-120.0f);
    procPeakDb.store (-120.0f);
    procRmsDb.store (-120.0f);
    minGainAppliedDb.store (0.0f);
    maxGainAppliedDb.store (0.0f);

    lpLowState = 0.0f;
    lpMidState = 0.0f;
    detLowEnergy = 0.0;
    detMidEnergy = 0.0;
    detHighEnergy = 0.0;
    detHopCounter = 0;
    detHopSq = 0.0f;
    detHopLowSq = 0.0f;
    detHopMidSq = 0.0f;
    detHopHighSq = 0.0f;
    detActiveFrames = 0;
    detSustainedFrames = 0;
    detCurrentRun = 0;
    detImpulseCount = 0;
    detPrevRmsDb = -120.0f;
    detPostSpikeCountdown = 0;
    detSpikePeakDb = -120.0f;
    detPostMinDb = 0.0f;
    autoRing.fill (0.0f);
    autoRingWrite = 0;
    autoRingFilled = false;
    detVoicedHits = 0;
    detVoicedChecks = 0;
    detTotalHopsAnalyzed = 0;
    detectedCategory.store (0);

    for (auto& v : histOrigPeak) v.store (0.0f);
    for (auto& v : histProcPeak) v.store (0.0f);
    for (auto& v : histGainDb)   v.store (0.0f);
    histWriteIdx.store (0);
}

void StemLevelerAudioProcessor::restoreAutoFactoryDefaults()
{
    const int cat = detectedCategory.load();
    const float recTarget = (cat == 1 || cat == 0) ? -6.0f : -18.0f;
    const float recSmooth = (cat == 1) ? 180.0f : (cat == 2) ? 350.0f : (cat == 3) ? 280.0f : 300.0f;

    auto setNorm = [this] (const char* id, float val)
    {
        if (auto* p = apvts.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (val));
    };

    setNorm ("mode", 0.0f);
    setNorm ("targetDb", recTarget);
    setNorm ("smoothMs", recSmooth);
    setNorm ("floorDb", -50.0f);
    setNorm ("maxRangeDb", 15.0f);
    setNorm ("trimDb", 0.0f);
}

void StemLevelerAudioProcessor::evaluateStemCategory()
{
    const double totalEnergy = detLowEnergy + detMidEnergy + detHighEnergy;
    if (totalEnergy <= 1.0e-12 || detActiveFrames < 8)
        return;

    const double lowRatio  = detLowEnergy / totalEnergy;
    const double midRatio  = detMidEnergy / totalEnergy;
    const double highRatio = detHighEnergy / totalEnergy;

    const double impulseRatio  = static_cast<double> (detImpulseCount) / static_cast<double> (detActiveFrames);
    const double sustainRatio  = static_cast<double> (detSustainedFrames) / static_cast<double> (detActiveFrames);
    const double voicedFraction = detVoicedChecks > 0
        ? static_cast<double> (detVoicedHits) / static_cast<double> (detVoicedChecks)
        : 0.0;

    int cat = 4; // Instrumento / Synth
    if (lowRatio > 0.55 && midRatio < 0.42)
    {
        cat = 3; // Bajo / Sub
    }
    else if ((impulseRatio >= 0.035 && voicedFraction < 0.25)
             || (sustainRatio < 0.38 && voicedFraction < 0.22)
             || (lowRatio + highRatio > 0.58 && voicedFraction < 0.30))
    {
        cat = 2; // Bateria / Percusion
    }
    else if ((midRatio >= 0.48 && lowRatio < 0.28 && voicedFraction >= 0.28)
             || (midRatio >= 0.55 && impulseRatio < 0.05 && sustainRatio >= 0.35))
    {
        cat = 1; // Voz / Lead Dinamico
    }

    detectedCategory.store (cat);
}

void StemLevelerAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int totalNumInputChannels  = getTotalNumInputChannels();
    const int totalNumOutputChannels = getTotalNumOutputChannels();
    const int numSamples = buffer.getNumSamples();

    for (int i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, numSamples);

    if (numSamples == 0 || delayBuffer.getNumSamples() == 0)
        return;

    const int modeParam   = static_cast<int> (std::lround (apvts.getRawParameterValue ("mode")->load()));
    const float targetDb  = apvts.getRawParameterValue ("targetDb")->load();
    const float smoothMs  = apvts.getRawParameterValue ("smoothMs")->load();
    const float floorDb   = apvts.getRawParameterValue ("floorDb")->load();
    const float maxRange  = apvts.getRawParameterValue ("maxRangeDb")->load();
    const float trimDb    = apvts.getRawParameterValue ("trimDb")->load();
    const bool bypassAb   = (apvts.getRawParameterValue ("bypassAb")->load() > 0.5f);

    const int cat = detectedCategory.load();
    const bool usePeak = (modeParam == 1) || (modeParam == 0 && (cat == 1 || cat == 0));
    activeEffectiveMode.store (usePeak ? 0 : 1);

    const int delayLen = delayBuffer.getNumSamples();
    const int numCh = juce::jmin (totalNumOutputChannels, delayBuffer.getNumChannels());

    const int peakFramesWindow = juce::jlimit (2, kEnvRingSize - 1, juce::roundToInt ((smoothMs * 0.25f) / 10.0f));
    const int rmsFramesWindow  = juce::jlimit (3, kEnvRingSize - 1, juce::roundToInt ((smoothMs * 0.40f) / 10.0f));
    const float smoothTimeSec  = juce::jmax (0.015f, smoothMs * 0.0005f);
    const float envCoeff       = std::exp (-1.0f / static_cast<float> (smoothTimeSec * currentSampleRate));
    const float bypassCoeff    = std::exp (-1.0f / static_cast<float> (0.004 * currentSampleRate));
    const float targetBypass   = bypassAb ? 1.0f : 0.0f;
    const float floorAmp       = dbToAmp (floorDb);
    const float autoFloorAmp   = dbToAmp (-50.0f);
    const int maxHoldSamples   = juce::roundToInt (1.2 * currentSampleRate);

    float blockOutPeak = 0.0f;
    double blockOutSq  = 0.0;
    float blockLastGainDb = smoothedGainDb;

    for (int i = 0; i < numSamples; ++i)
    {
        float inPeak = 0.0f;
        double inSqSum = 0.0;
        float monoIn = 0.0f;

        const int activeInCh = juce::jmax (1, juce::jmin (totalNumInputChannels, numCh));
        for (int c = 0; c < numCh; ++c)
        {
            const int srcCh = juce::jmin (c, activeInCh - 1);
            const float s = buffer.getSample (srcCh, i);
            delayBuffer.setSample (c, delayWritePos, s);
            const float a = std::abs (s);
            if (a > inPeak) inPeak = a;
            inSqSum += static_cast<double> (s) * static_cast<double> (s);
            monoIn += s;
        }
        monoIn /= static_cast<float> (numCh);
        const double inSqMean = inSqSum / static_cast<double> (numCh);

        // 1) Feed 10ms lookahead envelope ring from un-delayed input
        if (inPeak > hopPeakAccum) hopPeakAccum = inPeak;
        hopSqAccum += inSqMean;
        hopCount++;
        hopCounter++;

        if (hopCounter >= hopSamples)
        {
            envPeakRing[envWriteIdx] = hopPeakAccum;
            envRmsRing[envWriteIdx]  = static_cast<float> (std::sqrt (hopSqAccum / static_cast<double> (juce::jmax (1, hopCount))));
            envWriteIdx = (envWriteIdx + 1) % kEnvRingSize;

            hopCounter = 0;
            hopPeakAccum = 0.0f;
            hopSqAccum = 0.0;
            hopCount = 0;
        }

        // 2) Compute lookahead measured level over recent ring window
        float measuredDb = -120.0f;
        float activityDb = ampToDb (envPeakRing[(envWriteIdx - 1 + kEnvRingSize) % kEnvRingSize]);

        if (usePeak)
        {
            float localMax = 0.0f;
            for (int k = 0; k < peakFramesWindow; ++k)
            {
                const int idx = (envWriteIdx - 1 - k + kEnvRingSize) % kEnvRingSize;
                if (envPeakRing[idx] > localMax) localMax = envPeakRing[idx];
            }
            measuredDb = ampToDb (localMax);
        }
        else
        {
            double sqSum = 0.0;
            for (int k = 0; k < rmsFramesWindow; ++k)
            {
                const int idx = (envWriteIdx - 1 - k + kEnvRingSize) % kEnvRingSize;
                const double r = static_cast<double> (envRmsRing[idx]);
                sqSum += r * r;
            }
            measuredDb = ampToDb (static_cast<float> (std::sqrt (sqSum / static_cast<double> (rmsFramesWindow))));
            activityDb = measuredDb;
        }

        float desiredGainDb = 0.0f;
        if (activityDb >= floorDb)
        {
            desiredGainDb = juce::jlimit (-maxRange, maxRange, targetDb - measuredDb);
            heldGainDb = desiredGainDb;
            silenceHoldSamples = 0;
        }
        else
        {
            silenceHoldSamples++;
            if (silenceHoldSamples <= maxHoldSamples)
            {
                desiredGainDb = heldGainDb;
            }
            else
            {
                const float decayCoeff = std::exp (-1.0f / static_cast<float> (0.4 * currentSampleRate));
                heldGainDb *= decayCoeff;
                desiredGainDb = heldGainDb;
            }
        }

        smoothedGainDb = smoothedGainDb * envCoeff + desiredGainDb * (1.0f - envCoeff);
        const float rideGainDb = juce::jlimit (-maxRange, maxRange, smoothedGainDb);
        const float totalGainDb = juce::jlimit (-36.0f, 24.0f, rideGainDb + trimDb);
        const float gainLin = dbToAmp (totalGainDb);
        blockLastGainDb = rideGainDb;

        bypassCrossfade = bypassCrossfade * bypassCoeff + targetBypass * (1.0f - bypassCoeff);

        // 3) Read delayed audio sample (aligned with PDC latency) and apply transparent gain
        const int readPos = (delayWritePos - lookaheadSamples + delayLen) % delayLen;
        float delayedOrigPeak = 0.0f;
        float delayedProcPeak = 0.0f;
        double delayedOrigSq = 0.0;
        double delayedProcSq = 0.0;

        for (int c = 0; c < numCh; ++c)
        {
            const float dry = delayBuffer.getSample (c, readPos);
            const float wet = dry * gainLin;
            const float out = wet * (1.0f - bypassCrossfade) + dry * bypassCrossfade;
            buffer.setSample (c, i, out);

            const float aDry = std::abs (dry);
            const float aWet = std::abs (wet);
            const float aOut = std::abs (out);
            if (aDry > delayedOrigPeak) delayedOrigPeak = aDry;
            if (aWet > delayedProcPeak) delayedProcPeak = aWet;
            if (aOut > blockOutPeak)    blockOutPeak = aOut;
            delayedOrigSq += static_cast<double> (dry) * static_cast<double> (dry);
            delayedProcSq += static_cast<double> (wet) * static_cast<double> (wet);
            blockOutSq += static_cast<double> (out) * static_cast<double> (out);
        }

        if (delayedOrigPeak > statsOrigPeak) statsOrigPeak = delayedOrigPeak;
        if (delayedProcPeak > statsProcPeak) statsProcPeak = delayedProcPeak;

        const double origMeanSq = delayedOrigSq / static_cast<double> (numCh);
        const double procMeanSq = delayedProcSq / static_cast<double> (numCh);
        if (origMeanSq >= static_cast<double> (floorAmp) * static_cast<double> (floorAmp))
        {
            statsOrigSqSum += origMeanSq;
            statsOrigActiveCount++;
        }
        if (procMeanSq >= static_cast<double> (floorAmp) * static_cast<double> (floorAmp))
        {
            statsProcSqSum += procMeanSq;
            statsProcActiveCount++;
        }

        if (!hasGainStats)
        {
            statsMinGain = rideGainDb;
            statsMaxGain = rideGainDb;
            hasGainStats = true;
        }
        else
        {
            if (rideGainDb < statsMinGain) statsMinGain = rideGainDb;
            if (rideGainDb > statsMaxGain) statsMaxGain = rideGainDb;
        }

        // 4) Feed visual waveform & gain-curve ring
        if (delayedOrigPeak > histOrigAcc) histOrigAcc = delayedOrigPeak;
        if (delayedProcPeak > histProcAcc) histProcAcc = delayedProcPeak;
        histGainAcc = rideGainDb;
        histHopCounter++;

        if (histHopCounter >= histHopSamples)
        {
            const int wi = histWriteIdx.load (std::memory_order_relaxed);
            histOrigPeak[wi].store (histOrigAcc, std::memory_order_relaxed);
            histProcPeak[wi].store (histProcAcc, std::memory_order_relaxed);
            histGainDb[wi].store (histGainAcc, std::memory_order_relaxed);
            histWriteIdx.store ((wi + 1) % kHistorySize, std::memory_order_release);

            histHopCounter = 0;
            histOrigAcc = 0.0f;
            histProcAcc = 0.0f;
        }

        // 5) Real-time stem auto-detection (spectral bands + impulse decay + pitch periodicity)
        lpLowState += alphaLow * (monoIn - lpLowState);
        lpMidState += alphaMid * (monoIn - lpMidState);
        const float low  = lpLowState;
        const float mid  = lpMidState - lpLowState;
        const float high = monoIn - lpMidState;

        detHopSq     += monoIn * monoIn;
        detHopLowSq  += low * low;
        detHopMidSq  += mid * mid;
        detHopHighSq += high * high;

        autoRing[autoRingWrite] = monoIn;
        autoRingWrite = (autoRingWrite + 1) % kAutoWinLen;
        if (autoRingWrite == 0) autoRingFilled = true;

        detHopCounter++;
        if (detHopCounter >= hopSamples)
        {
            const float invN = 1.0f / static_cast<float> (hopSamples);
            const float hopRms = std::sqrt (detHopSq * invN);
            const bool isActive = hopRms >= autoFloorAmp;

            if (isActive)
            {
                detLowEnergy  += static_cast<double> (detHopLowSq);
                detMidEnergy  += static_cast<double> (detHopMidSq);
                detHighEnergy += static_cast<double> (detHopHighSq);

                detActiveFrames++;
                detCurrentRun++;

                const float curDb = ampToDb (hopRms);
                if (detActiveFrames > 1 && curDb - detPrevRmsDb > 8.0f)
                {
                    detSpikePeakDb = curDb;
                    detPostMinDb = curDb;
                    detPostSpikeCountdown = 6;
                }
                else if (detPostSpikeCountdown > 0)
                {
                    if (curDb < detPostMinDb) detPostMinDb = curDb;
                    detPostSpikeCountdown--;
                    if (detPostSpikeCountdown == 0 && (detSpikePeakDb - detPostMinDb > 10.0f))
                        detImpulseCount++;
                }
                detPrevRmsDb = curDb;

                // Check pitch periodicity periodically on mid-dominant active frames
                if (autoRingFilled && (detTotalHopsAnalyzed % 5 == 0)
                    && detHopMidSq > detHopLowSq * 1.3f && detHopMidSq > detHopHighSq * 1.1f)
                {
                    std::array<float, kAutoWinLen> win {};
                    float mean = 0.0f;
                    for (int k = 0; k < kAutoWinLen; ++k)
                    {
                        const float v = autoRing[(autoRingWrite + k) % kAutoWinLen];
                        win[k] = v;
                        mean += v;
                    }
                    mean /= static_cast<float> (kAutoWinLen);
                    float energy = 0.0f;
                    for (int k = 0; k < kAutoWinLen; ++k)
                    {
                        win[k] -= mean;
                        energy += win[k] * win[k];
                    }
                    if (energy > 1.0e-7f)
                    {
                        const int lagMin = juce::jmax (4, static_cast<int> (currentSampleRate / 520.0));
                        const int lagMax = juce::jmin (kAutoWinLen / 2, juce::jmax (lagMin + 4, static_cast<int> (currentSampleRate / 75.0)));
                        const int lagStep = currentSampleRate >= 40000.0 ? 2 : 1;
                        float bestCorr = 0.0f;
                        for (int lag = lagMin; lag <= lagMax; lag += lagStep)
                        {
                            float num = 0.0f, e1 = 0.0f, e2 = 0.0f;
                            const int limit = kAutoWinLen - lag;
                            for (int k = 0; k < limit; ++k)
                            {
                                const float a = win[k];
                                const float b = win[k + lag];
                                num += a * b;
                                e1 += a * a;
                                e2 += b * b;
                            }
                            const float denom = std::sqrt (e1 * e2);
                            if (denom > 1.0e-8f)
                                bestCorr = std::max (bestCorr, num / denom);
                        }
                        if (bestCorr >= 0.52f) detVoicedHits++;
                        detVoicedChecks++;
                    }
                }
            }
            else
            {
                if (detCurrentRun >= 8) detSustainedFrames += detCurrentRun;
                detCurrentRun = 0;
                detPostSpikeCountdown = 0;
            }

            detTotalHopsAnalyzed++;
            if (detActiveFrames >= 25 && (detTotalHopsAnalyzed % 25 == 0))
                evaluateStemCategory();

            detHopCounter = 0;
            detHopSq = 0.0f;
            detHopLowSq = 0.0f;
            detHopMidSq = 0.0f;
            detHopHighSq = 0.0f;
        }

        delayWritePos = (delayWritePos + 1) % delayLen;
    }

    const float blockRms = static_cast<float> (std::sqrt (blockOutSq / static_cast<double> (juce::jmax (1, numSamples * numCh))));
    liveOutPeakDb.store (ampToDb (blockOutPeak));
    liveOutRmsDb.store (ampToDb (blockRms));
    liveGainRideDb.store (bypassAb ? 0.0f : blockLastGainDb);

    origPeakDb.store (ampToDb (statsOrigPeak));
    procPeakDb.store (ampToDb (statsProcPeak));
    origRmsDb.store (statsOrigActiveCount > 0 ? ampToDb (static_cast<float> (std::sqrt (statsOrigSqSum / static_cast<double> (statsOrigActiveCount)))) : -120.0f);
    procRmsDb.store (statsProcActiveCount > 0 ? ampToDb (static_cast<float> (std::sqrt (statsProcSqSum / static_cast<double> (statsProcActiveCount)))) : -120.0f);
    minGainAppliedDb.store (statsMinGain);
    maxGainAppliedDb.store (statsMaxGain);
}

bool StemLevelerAudioProcessor::hasEditor() const { return true; }

juce::AudioProcessorEditor* StemLevelerAudioProcessor::createEditor()
{
    return new StemLevelerAudioProcessorEditor (*this);
}

void StemLevelerAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void StemLevelerAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xmlState));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new StemLevelerAudioProcessor();
}
