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
    pMode     = apvts.getRawParameterValue ("mode");
    pTarget   = apvts.getRawParameterValue ("targetDb");
    pSmooth   = apvts.getRawParameterValue ("smoothMs");
    pFloor    = apvts.getRawParameterValue ("floorDb");
    pRange    = apvts.getRawParameterValue ("maxRangeDb");
    pTrim     = apvts.getRawParameterValue ("trimDb");
    pBypassAb = apvts.getRawParameterValue ("bypassAb");
    clearMeterDisplay();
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
        juce::NormalisableRange<float> (3.0f, 24.0f, 1.0f), 24.0f));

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
    hopSamples = juce::jmax (1, juce::roundToInt (currentSampleRate * kLookaheadMs * 0.001 / kLookHops));
    lookaheadSamples = hopSamples * kLookHops;
    setLatencySamples (lookaheadSamples);

    const int channels = juce::jmax (2, getTotalNumInputChannels());
    delayBuffer.setSize (channels, lookaheadSamples + juce::jmax (0, samplesPerBlock) + 64);
    delayBuffer.clear();
    delayWritePos = 0;

    hopPos = 0;
    hopIdx = 0;
    hopPeak = 0.0f;
    hopSq = 0.0;
    ringPeak.fill (0.0f);
    ringSq.fill (0.0);
    ringLocalPeak.fill (0.0f);
    ringLocalSq.fill (0.0f);
    ringWanted.fill (0.0f);
    ringWeight.fill (0.0f);
    ringRide.fill (0.0f);
    ringCeil.fill (0.0f);

    for (int k = -kGlideRadius; k <= kGlideRadius; ++k)
        glideWindow[static_cast<size_t> (k + kGlideRadius)]
            = 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * static_cast<float> (k) / static_cast<float> (kGlideRadius + 1));
    pastHops = 0;
    updateLevelWindow (pSmooth->load());

    wantedDb = 0.0f;
    refLevelDb = -120.0f;
    wasPlaying = false;
    smoothedGainDb = 0.0f;
    gainNow = 1.0f;
    gainStep = 0.0f;
    bypassCrossfade = pBypassAb->load() > 0.5f ? 1.0f : 0.0f;

    histHopSamples = juce::jmax (64, juce::roundToInt (currentSampleRate * 0.025));
    statBlockSamples = juce::jmax (1, juce::roundToInt (currentSampleRate * 0.04));

    constexpr double twoPi = 6.283185307179586;
    alphaLow = static_cast<float> (1.0 - std::exp (-twoPi * 160.0 / currentSampleRate));
    alphaMid = static_cast<float> (1.0 - std::exp (-twoPi * 3800.0 / currentSampleRate));
    detFrameSamples = juce::jmax (1, juce::roundToInt (currentSampleRate * 0.01));
    decimFactor = juce::jmax (1, juce::roundToInt (currentSampleRate / 11025.0));

    // Un tipo de stem ya decidido se conserva: asi reproducir y exportar suenan igual
    clearDetector();
    clearMeterState();
    clearMeterDisplay();
}

void StemLevelerAudioProcessor::releaseResources()
{
    delayBuffer.setSize (0, 0);
}

#ifndef JucePlugin_PreferredChannelConfigurations
bool StemLevelerAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in  = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();

    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;

    // Mono->mono, estereo->estereo y mono->estereo (estereo->mono perderia el canal derecho)
    return in == out || in == juce::AudioChannelSet::mono();
}
#endif

//==============================================================================
void StemLevelerAudioProcessor::clearMeterState()
{
    histHopCounter = 0;
    histOrigAcc = 0.0f;
    histProcAcc = 0.0f;
    statBlockPos = 0;
    statBlockOrig = 0.0;
    statBlockProc = 0.0;
    statsOrigPeak = 0.0f;
    statsProcPeak = 0.0f;
    statsOrigSqSum = 0.0;
    statsProcSqSum = 0.0;
    statsBlocks = 0;
    statsMinGain = 0.0f;
    statsMaxGain = 0.0f;
    hasGainStats = false;
}

void StemLevelerAudioProcessor::clearMeterDisplay()
{
    origPeakDb.store (-120.0f);
    origRmsDb.store (-120.0f);
    procPeakDb.store (-120.0f);
    procRmsDb.store (-120.0f);
    minGainAppliedDb.store (0.0f);
    maxGainAppliedDb.store (0.0f);
    for (auto& v : histOrigPeak) v.store (0.0f);
    for (auto& v : histProcPeak) v.store (0.0f);
    for (auto& v : histGainDb)   v.store (0.0f);
}

void StemLevelerAudioProcessor::resetMeters()
{
    // Los acumuladores son del hilo de audio: aqui solo se pide que los borre el
    clearMeterDisplay();
    meterResetPending.store (true);
}

void StemLevelerAudioProcessor::requestReanalysis()
{
    detectedCategory.store (0);
    reanalysisPending.store (true);
}

void StemLevelerAudioProcessor::restoreAutoFactoryDefaults()
{
    for (const char* id : { "mode", "targetDb", "smoothMs", "floorDb", "maxRangeDb", "trimDb" })
    {
        if (auto* p = apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->getDefaultValue());
            p->endChangeGesture();
        }
    }

    requestReanalysis();
}

float StemLevelerAudioProcessor::getEffectiveTargetDb() const
{
    if (std::lround (pMode->load()) != 0)
        return pTarget->load();

    return detectedCategory.load() <= 1 ? kAutoPeakTargetDb : kAutoRmsTargetDb;
}

//==============================================================================
// Deteccion del tipo de stem
void StemLevelerAudioProcessor::clearDetector()
{
    lpLowState = lpMidState = 0.0f;
    detPos = 0;
    detSqLow = detSqMid = detSqHigh = detSqAll = 0.0;
    detActive = detLowFrames = detMidFrames = detHighFrames = 0;
    detRises = detFalls = detFlat = detSharp = 0;
    detFrameCount = 0;
    detDbHist.fill (-120.0f);
    detPitchChecks = detPitchHits = 0;
    decimCount = 0;
    decimAcc = 0.0f;
    pitchRing.fill (0.0f);
    pitchWrite = 0;
    pitchFilled = 0;
}

void StemLevelerAudioProcessor::detectorPush (float mono)
{
    lpLowState += alphaLow * (mono - lpLowState);
    lpMidState += alphaMid * (mono - lpMidState);
    const float mid  = lpMidState - lpLowState;
    const float high = mono - lpMidState;
    detSqLow  += static_cast<double> (lpLowState * lpLowState);
    detSqMid  += static_cast<double> (mid * mid);
    detSqHigh += static_cast<double> (high * high);
    detSqAll  += static_cast<double> (mono * mono);

    decimAcc += lpMidState;
    if (++decimCount >= decimFactor)
    {
        pitchRing[static_cast<size_t> (pitchWrite)] = decimAcc / static_cast<float> (decimFactor);
        pitchWrite = (pitchWrite + 1) % kPitchWinLen;
        pitchFilled = juce::jmin (kPitchWinLen, pitchFilled + 1);
        decimAcc = 0.0f;
        decimCount = 0;
    }

    if (++detPos >= detFrameSamples)
    {
        detectorFrame();
        detPos = 0;
        detSqLow = detSqMid = detSqHigh = detSqAll = 0.0;
    }
}

void StemLevelerAudioProcessor::detectorFrame()
{
    const float curDb = juce::jmax (-60.0f, ampToDb (static_cast<float> (std::sqrt (detSqAll / detFrameSamples))));
    const float change = curDb - detDbHist[static_cast<size_t> ((detFrameCount + 1) & 3)]; // frente a hace 30 ms
    detDbHist[static_cast<size_t> (detFrameCount & 3)] = curDb;
    ++detFrameCount;

    if (curDb < -50.0f)
        return;

    ++detActive;
    if (detSqLow > detSqMid && detSqLow > detSqHigh) ++detLowFrames;
    else if (detSqMid >= detSqHigh)                  ++detMidFrames;
    else                                             ++detHighFrames;

    if (change > 15.0f)      ++detSharp;
    if (change > 1.0f)       ++detRises;
    else if (change < -1.0f) ++detFalls;
    else                     ++detFlat;

    // Periodicidad (tono) cada 50 ms, sobre la señal reducida: coste bajo y fijo a cualquier frecuencia
    if (detFrameCount % 5 == 0 && pitchFilled == kPitchWinLen)
    {
        std::array<float, kPitchWinLen> win;
        float mean = 0.0f;
        for (int k = 0; k < kPitchWinLen; ++k)
        {
            win[static_cast<size_t> (k)] = pitchRing[static_cast<size_t> ((pitchWrite + k) % kPitchWinLen)];
            mean += win[static_cast<size_t> (k)];
        }
        mean /= static_cast<float> (kPitchWinLen);
        for (auto& v : win) v -= mean;

        const double rate = currentSampleRate / decimFactor;
        const int lagMin = juce::jmax (2, static_cast<int> (rate / 520.0));
        const int lagMax = juce::jmin (kPitchWinLen / 2, static_cast<int> (rate / 75.0));
        float best = 0.0f;
        for (int lag = lagMin; lag <= lagMax; ++lag)
        {
            float num = 0.0f, e1 = 0.0f, e2 = 0.0f;
            for (int k = 0; k + lag < kPitchWinLen; ++k)
            {
                const float a = win[static_cast<size_t> (k)];
                const float b = win[static_cast<size_t> (k + lag)];
                num += a * b;
                e1 += a * a;
                e2 += b * b;
            }
            const float den = std::sqrt (e1 * e2);
            if (den > 1.0e-8f) best = juce::jmax (best, num / den);
        }
        ++detPitchChecks;
        if (best >= 0.6f) ++detPitchHits;
    }

    if (detActive >= kFramesToLock)
        detectedCategory.store (classifyStem()); // decision unica: queda fijada hasta volver a analizar
}

int StemLevelerAudioProcessor::classifyStem() const
{
    const float n = static_cast<float> (juce::jmax (1, detActive));
    const float low    = static_cast<float> (detLowFrames) / n;
    const float high   = static_cast<float> (detHighFrames) / n;
    const float flat   = static_cast<float> (detFlat) / n;
    const float fall   = static_cast<float> (detFalls) / static_cast<float> (juce::jmax (1, detFalls + detRises));
    const float sharp  = static_cast<float> (detSharp) / n;
    const float voiced = static_cast<float> (detPitchHits) / static_cast<float> (juce::jmax (1, detPitchChecks));

    if (low > 0.75f && high < 0.04f)     return 3; // Bajo: casi todo el tiempo domina el grave
    if (voiced < 0.40f)                  return 2; // Percusion: apenas hay tono...
    if (sharp > 0.10f && fall > 0.78f)   return 2; // ...o golpes secos seguidos de caida (bombo afinado)
    if (low < 0.65f && flat < 0.45f && fall < 0.65f)
        return 1;                                  // Voz: con tono, nivel cambiante, subidas y bajadas parecidas
    return 4;                                      // Instrumento: sostenido, o ataque rapido y caida larga
}

//==============================================================================
// Calculo de ganancia, una vez por tramo de 2.5 ms.
// Funciona como una mano en el fader: mide el nivel de la frase entera (pasado y futuro), y mueve la
// ganancia despacio y sobre todo en los huecos. Las silabas conservan su relacion entre ellas.
void StemLevelerAudioProcessor::updateLevelWindow (float smoothMs)
{
    // Suavizado: 60 -> 0.5 s de memoria, 220 -> 1.1 s, 800 -> 2.5 s
    const int hops = juce::jlimit (200, kMaxPastHops, juce::roundToInt (110.0f + smoothMs * 1.5f));
    if (hops == pastHops)
        return;

    pastHops = hops;
    for (int k = -pastHops; k <= kFutureHops; ++k)
        levelWindow[static_cast<size_t> (k + pastHops)]
            = 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * static_cast<float> (k)
                                      / static_cast<float> ((k < 0 ? pastHops : juce::jmax (pastHops, kFutureHops)) + 1));
}

void StemLevelerAudioProcessor::finishHop (const Settings& s)
{
    const auto at = [this] (int hopsAgo) { return static_cast<size_t> ((hopIdx - 1 - hopsAgo) & (kRing - 1)); };
    const float hopSec = static_cast<float> (hopSamples / currentSampleRate);

    ringPeak[static_cast<size_t> (hopIdx)] = hopPeak;
    ringSq[static_cast<size_t> (hopIdx)] = hopSq / hopSamples;
    hopIdx = (hopIdx + 1) & (kRing - 1);
    hopPeak = 0.0f;
    hopSq = 0.0;
    updateLevelWindow (s.smoothMs);

    // 1) Nivel local, centrado
    constexpr int agoLevel = kLevelRadius;
    float localPeak = 0.0f;
    double localSq = 0.0;
    for (int k = 0; k <= 2 * kLevelRadius; ++k)
    {
        localSq += ringSq[at (k)];
        if (std::abs (k - agoLevel) <= 4)
            localPeak = juce::jmax (localPeak, ringPeak[at (k)]);
    }
    // Respiraciones y ruido de una pausa larga: muy por debajo de lo ultimo que se canto, no cuentan
    const float localDb = ampToDb (localPeak);
    refLevelDb = juce::jmax (localDb, refLevelDb - 0.5f * hopSec);
    const bool counts = localDb >= s.floorDb && localDb >= refLevelDb - 20.0f;
    ringLocalPeak[at (agoLevel)] = counts ? localPeak : 0.0f;
    ringLocalSq[at (agoLevel)] = static_cast<float> (localSq / (2 * kLevelRadius + 1));

    // 2) Nivel de la frase alrededor de este punto
    constexpr int agoPhrase = agoLevel + kFutureHops;
    const int windowSize = pastHops + kFutureHops + 1;
    float top = 0.0f;
    for (int k = 0; k < windowSize; ++k)
        top = juce::jmax (top, ringLocalPeak[at (agoLevel + k)]);

    float weight = 0.0f;
    if (top > 0.0f)
    {
        const float gate = top * 0.126f; // -18 dB: colas y consonantes flojas no bajan la medida
        double sum = 0.0, sumW = 0.0;
        for (int k = 0; k < windowSize; ++k)
        {
            const size_t i = at (agoLevel + k);
            const float q = ringLocalPeak[i];
            if (q <= gate) continue;
            const double w = levelWindow[static_cast<size_t> (windowSize - 1 - k)];
            const double rel = static_cast<double> (q / top);
            const double r2 = rel * rel, r4 = r2 * r2;
            sum += w * (s.usePeak ? r4 * r4 : static_cast<double> (ringLocalSq[i]));
            sumW += w;
        }
        if (sumW > 0.0 && sum > 0.0)
        {
            // Peak: media que da casi todo el peso a los picos, sin saltar con cada uno
            const float measuredDb = s.usePeak
                ? ampToDb (top) + static_cast<float> (2.5 * std::log10 (sum / sumW)) + kPeakMarginDb
                : static_cast<float> (10.0 * std::log10 (sum / sumW));
            wantedDb = juce::jlimit (-s.range, s.range, s.target - measuredDb);
        }
        weight = juce::jmin (1.0f, juce::square (ringLocalPeak[at (agoPhrase)] / top));
    }
    ringWanted[at (agoPhrase)] = wantedDb;
    ringWeight[at (agoPhrase)] = 0.001f + weight;

    // 3) Movimiento de la ganancia: manda la voz, asi que los cambios caen en los huecos
    constexpr int agoRide = agoPhrase + kGlideRadius;
    float num = 0.0f, den = 0.0f;
    for (int k = 0; k <= 2 * kGlideRadius; ++k)
    {
        const size_t i = at (agoPhrase + k);
        const float w = glideWindow[static_cast<size_t> (k)] * ringWeight[i];
        num += w * ringWanted[i];
        den += w;
    }
    ringRide[at (agoRide)] = den > 0.0f ? num / den : 0.0f;

    // 4) Techo: si un pico suelto lo pasaria, la ganancia ya viene bajando antes de que llegue
    float peakNear = 0.0f;
    for (int k = -(kCeilRadius + 2); k <= kCeilRadius + 2; ++k)
        peakNear = juce::jmax (peakNear, ringPeak[at (agoRide + k)]);
    ringCeil[at (agoRide)] = juce::jmin (0.0f, kCeilingDb - s.trim - ringRide[at (agoRide)] - ampToDb (peakNear));

    constexpr int agoOut = agoRide + kCeilRadius; // el tramo siguiente al que va a sonar
    static_assert (agoOut == kLookHops - 2, "el lookahead no cuadra");
    float ceil = 0.0f;
    for (int k = -kCeilRadius; k <= kCeilRadius; ++k)
        ceil += ringCeil[at (agoOut + k)];
    smoothedGainDb = ringRide[at (agoOut)] + ceil / static_cast<float> (2 * kCeilRadius + 1);

    // Red de seguridad exacta (por ejemplo, si Trim se mueve de golpe)
    const float dueDb = ampToDb (juce::jmax (ringPeak[at (kLookHops - 1)], ringPeak[at (kLookHops - 2)]));
    const float totalDb = juce::jmin (smoothedGainDb + s.trim, kCeilingDb - dueDb, 36.0f);
    gainStep = (dbToAmp (totalDb) - gainNow) / static_cast<float> (hopSamples);

    if (dueDb < s.floorDb)
        return; // los silencios no cuentan en "Gain Ride Aplicado"

    if (! hasGainStats)
    {
        statsMinGain = statsMaxGain = smoothedGainDb;
        hasGainStats = true;
    }
    statsMinGain = juce::jmin (statsMinGain, smoothedGainDb);
    statsMaxGain = juce::jmax (statsMaxGain, smoothedGainDb);
}

//==============================================================================
void StemLevelerAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    processInternal (buffer, false);
}

void StemLevelerAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    // Con bypass del DAW el audio sigue pasando por el retardo: la pista no se adelanta
    processInternal (buffer, true);
}

void StemLevelerAudioProcessor::processInternal (juce::AudioBuffer<float>& buffer, bool hostBypassed)
{
    juce::ScopedNoDenormals noDenormals;

    const int numIn  = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();
    const int numSamples = buffer.getNumSamples();

    for (int i = numIn; i < numOut; ++i)
        buffer.clear (i, 0, numSamples);

    const int delayLen = delayBuffer.getNumSamples();
    const int numCh = juce::jmin (numOut, delayBuffer.getNumChannels(), buffer.getNumChannels());
    if (numSamples == 0 || delayLen == 0 || numCh == 0)
        return;

    if (meterResetPending.exchange (false)) clearMeterState();
    if (reanalysisPending.exchange (false)) clearDetector();

    // Al darle a play se olvida lo que sono antes: solo cuenta lo que viene
    if (auto* head = getPlayHead())
        if (const auto pos = head->getPosition())
        {
            const bool playing = pos->getIsPlaying();
            if (playing && ! wasPlaying)
            {
                ringLocalPeak.fill (0.0f);
                refLevelDb = -120.0f;
            }
            wasPlaying = playing;
        }

    const auto readSettings = [this]
    {
        const int mode = static_cast<int> (std::lround (pMode->load()));
        const bool peak = mode == 1 || (mode == 0 && detectedCategory.load() <= 1);
        return Settings { peak, getEffectiveTargetDb(), pSmooth->load(), pFloor->load(), pRange->load(), pTrim->load() };
    };
    Settings settings = readSettings();

    const bool bypassed = hostBypassed || pBypassAb->load() > 0.5f;
    const float targetBypass = bypassed ? 1.0f : 0.0f;
    const float bypassCoeff = std::exp (-1.0f / static_cast<float> (0.004 * currentSampleRate));
    const int lastIn = juce::jmax (0, juce::jmin (numIn, numCh) - 1);
    const double invCh = 1.0 / numCh;
    const double floorSq = std::pow (10.0, settings.floorDb / 10.0);
    bool analysing = detectedCategory.load() == 0;

    float blockPeak = 0.0f;
    double blockSq = 0.0;

    for (int i = 0; i < numSamples; ++i)
    {
        // 1) Entrada -> retardo y medicion
        float inPeak = 0.0f, mono = 0.0f;
        double inSq = 0.0;
        for (int c = 0; c < numCh; ++c)
        {
            float x = buffer.getSample (juce::jmin (c, lastIn), i);
            if (! std::isfinite (x)) x = 0.0f;
            delayBuffer.setSample (c, delayWritePos, x);
            inPeak = juce::jmax (inPeak, std::abs (x));
            inSq += static_cast<double> (x) * x;
            mono += x;
        }
        hopPeak = juce::jmax (hopPeak, inPeak);
        hopSq += inSq * invCh;

        if (analysing)
            detectorPush (mono * static_cast<float> (invCh));

        // 2) Retardo -> ganancia -> salida
        gainNow += gainStep;
        bypassCrossfade = bypassCrossfade * bypassCoeff + targetBypass * (1.0f - bypassCoeff);

        int readPos = delayWritePos - lookaheadSamples;
        if (readPos < 0) readPos += delayLen;

        float dryPeak = 0.0f, wetPeak = 0.0f;
        double drySq = 0.0, wetSq = 0.0;
        for (int c = 0; c < numCh; ++c)
        {
            const float dry = delayBuffer.getSample (c, readPos);
            const float wet = dry * gainNow;
            const float out = wet + (dry - wet) * bypassCrossfade;
            buffer.setSample (c, i, out);

            dryPeak = juce::jmax (dryPeak, std::abs (dry));
            wetPeak = juce::jmax (wetPeak, std::abs (wet));
            blockPeak = juce::jmax (blockPeak, std::abs (out));
            drySq += static_cast<double> (dry) * dry;
            wetSq += static_cast<double> (wet) * wet;
            blockSq += static_cast<double> (out) * out;
        }
        if (++delayWritePos >= delayLen) delayWritePos = 0;

        // 3) Medidores. El RMS se acumula por bloques de 40 ms: solo se descartan los silencios reales
        statsOrigPeak = juce::jmax (statsOrigPeak, dryPeak);
        statsProcPeak = juce::jmax (statsProcPeak, wetPeak);
        statBlockOrig += drySq * invCh;
        statBlockProc += wetSq * invCh;
        if (++statBlockPos >= statBlockSamples)
        {
            if (statBlockOrig / statBlockSamples >= floorSq)
            {
                statsOrigSqSum += statBlockOrig / statBlockSamples;
                statsProcSqSum += statBlockProc / statBlockSamples;
                ++statsBlocks;
            }
            statBlockPos = 0;
            statBlockOrig = statBlockProc = 0.0;
        }

        histOrigAcc = juce::jmax (histOrigAcc, dryPeak);
        histProcAcc = juce::jmax (histProcAcc, wetPeak);
        if (++histHopCounter >= histHopSamples)
        {
            const int wi = histWriteIdx.load (std::memory_order_relaxed);
            const auto w = static_cast<size_t> (wi);
            histOrigPeak[w].store (histOrigAcc, std::memory_order_relaxed);
            histProcPeak[w].store (histProcAcc, std::memory_order_relaxed);
            histGainDb[w].store (smoothedGainDb, std::memory_order_relaxed);
            histWriteIdx.store ((wi + 1) % kHistorySize, std::memory_order_release);
            histHopCounter = 0;
            histOrigAcc = histProcAcc = 0.0f;
        }

        // 4) Fin de tramo: nueva ganancia para el siguiente
        if (++hopPos >= hopSamples)
        {
            hopPos = 0;
            if (analysing && detectedCategory.load() != 0)
            {
                analysing = false;
                settings = readSettings();
            }
            finishHop (settings);
        }
    }

    activeEffectiveMode.store (settings.usePeak ? 0 : 1);
    liveOutPeakDb.store (ampToDb (blockPeak));
    liveOutRmsDb.store (ampToDb (static_cast<float> (std::sqrt (blockSq * invCh / numSamples))));
    liveGainRideDb.store (bypassed ? 0.0f : smoothedGainDb);

    const auto meanDb = [this] (double sum)
    {
        return statsBlocks > 0 ? ampToDb (static_cast<float> (std::sqrt (sum / static_cast<double> (statsBlocks)))) : -120.0f;
    };
    origPeakDb.store (ampToDb (statsOrigPeak));
    procPeakDb.store (ampToDb (statsProcPeak));
    origRmsDb.store (meanDb (statsOrigSqSum));
    procRmsDb.store (meanDb (statsProcSqSum));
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
    state.setProperty ("stemCategory", detectedCategory.load(), nullptr);
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void StemLevelerAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes));
    if (xmlState == nullptr || ! xmlState->hasTagName (apvts.state.getType()))
        return;

    auto state = juce::ValueTree::fromXml (*xmlState);
    const int cat = juce::jlimit (0, 4, static_cast<int> (state.getProperty ("stemCategory", 0)));
    apvts.replaceState (state);

    // "Original" es solo para comparar: un proyecto siempre abre nivelando
    if (auto* p = apvts.getParameter ("bypassAb"))
        p->setValueNotifyingHost (0.0f);

    if (cat == 0) reanalysisPending.store (true);
    else          reanalysisPending.store (false);
    detectedCategory.store (cat);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new StemLevelerAudioProcessor();
}
