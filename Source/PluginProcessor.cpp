#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

namespace
{
    std::vector<float> makeWave (const juce::AudioBuffer<float>& b)
    {
        std::vector<float> w (static_cast<size_t> (StemLevelerAudioProcessor::kWaveBins), 0.0f);
        const auto n = static_cast<juce::int64> (b.getNumSamples());
        const auto bins = static_cast<juce::int64> (w.size());
        for (juce::int64 i = 0; i < bins; ++i)
        {
            const int from = static_cast<int> (i * n / bins);
            const int to = juce::jmin (static_cast<int> (n), juce::jmax (from + 1, static_cast<int> ((i + 1) * n / bins)));
            if (from < to) w[static_cast<size_t> (i)] = b.getMagnitude (from, to - from);
        }
        return w;
    }

    // Lectura entre muestras (Hermite) para escuchar a la frecuencia del DAW. No afecta al WAV exportado
    float readAt (const juce::AudioBuffer<float>& b, int ch, double pos)
    {
        const int n = b.getNumSamples();
        const int i = static_cast<int> (pos);
        const float t = static_cast<float> (pos - i);
        const float* d = b.getReadPointer (juce::jmin (ch, b.getNumChannels() - 1));
        const auto s = [d, n] (int k) { return k >= 0 && k < n ? d[k] : 0.0f; };
        const float y1 = s (i);
        if (t == 0.0f) return y1;
        const float y0 = s (i - 1), y2 = s (i + 1), y3 = s (i + 2);
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }
}

StemLevelerAudioProcessor::StemLevelerAudioProcessor()
    : AudioProcessor (BusesProperties()
                      .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                      .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      juce::Thread ("LOBO Stem Leveler"),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    pMode   = apvts.getRawParameterValue ("mode");
    pTarget = apvts.getRawParameterValue ("targetDb");
    pSmooth = apvts.getRawParameterValue ("smoothMs");
    pFloor  = apvts.getRawParameterValue ("floorDb");
    pRange  = apvts.getRawParameterValue ("maxRangeDb");
    pTrim   = apvts.getRawParameterValue ("trimDb");
    lastSeen = getSettings();

    formats.registerBasicFormats();
    startThread();
    startTimerHz (10);
}

StemLevelerAudioProcessor::~StemLevelerAudioProcessor()
{
    stopTimer();
    signalThreadShouldExit();
    notify();
    stopThread (10000);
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

    return { params.begin(), params.end() };
}

//==============================================================================
leveler::Settings StemLevelerAudioProcessor::getSettings() const
{
    return { static_cast<int> (std::lround (pMode->load())), pTarget->load(), pSmooth->load(),
             pFloor->load(), pRange->load(), pTrim->load(), getEdits() };
}

//==============================================================================
leveler::Edits StemLevelerAudioProcessor::getEdits() const
{
    const juce::ScopedLock sl (dataLock);
    return edits;
}

void StemLevelerAudioProcessor::setEdits (const leveler::Edits& e)
{
    const juce::ScopedLock sl (dataLock);
    if (source == nullptr || e == edits) return;
    undoStack.push_back (edits);
    if (undoStack.size() > 200) undoStack.erase (undoStack.begin());
    redoStack.clear();
    edits = e;
}

void StemLevelerAudioProcessor::undo()
{
    const juce::ScopedLock sl (dataLock);
    if (undoStack.empty()) return;
    redoStack.push_back (edits);
    edits = undoStack.back();
    undoStack.pop_back();
}

void StemLevelerAudioProcessor::redo()
{
    const juce::ScopedLock sl (dataLock);
    if (redoStack.empty()) return;
    undoStack.push_back (edits);
    edits = redoStack.back();
    redoStack.pop_back();
}

bool StemLevelerAudioProcessor::canUndo() const { const juce::ScopedLock sl (dataLock); return ! undoStack.empty(); }
bool StemLevelerAudioProcessor::canRedo() const { const juce::ScopedLock sl (dataLock); return ! redoStack.empty(); }

juce::String StemLevelerAudioProcessor::editsToText (const leveler::Edits& list)
{
    juce::String s;
    for (const auto& e : list)
        s << juce::String (e.start, 6) << ' ' << juce::String (e.end, 6) << ' ' << juce::String (e.db, 4) << ' '
          << juce::String (e.fadeIn, 6) << ' ' << juce::String (e.fadeOut, 6) << ' '
          << juce::String (e.from, 4) << ' ' << juce::String (e.to, 4) << ';';
    return s;
}

leveler::Edits StemLevelerAudioProcessor::editsFromText (const juce::String& text)
{
    leveler::Edits list;
    for (const auto& item : juce::StringArray::fromTokens (text, ";", ""))
    {
        const auto v = juce::StringArray::fromTokens (item, " ", "");
        if (v.size() != 3 && v.size() != 7) continue; // 3: proyectos de antes de los fades
        leveler::Edit e;
        e.start = v[0].getDoubleValue();
        e.end = v[1].getDoubleValue();
        e.db = v[2].getFloatValue();
        if (v.size() == 7)
        {
            e.fadeIn = v[3].getDoubleValue();
            e.fadeOut = v[4].getDoubleValue();
            e.from = v[5].getFloatValue();
            e.to = v[6].getFloatValue();
        }
        const auto okDb = [] (float d) { return std::isfinite (d) && std::abs (d) <= leveler::kMaxEditDb; };
        if (std::isfinite (e.start) && std::isfinite (e.end) && e.start >= 0.0 && e.end > e.start
            && std::isfinite (e.fadeIn) && std::isfinite (e.fadeOut) && e.fadeIn >= 0.0 && e.fadeOut >= 0.0
            && okDb (e.db) && okDb (e.from) && okDb (e.to))
            list = leveler::placeEdit (list, e);
    }
    return list;
}

void StemLevelerAudioProcessor::restoreDefaults()
{
    for (const char* id : { "mode", "targetDb", "smoothMs", "floorDb", "maxRangeDb", "trimDb" })
        if (auto* p = apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->getDefaultValue());
            p->endChangeGesture();
        }
}

bool StemLevelerAudioProcessor::canLoad (const juce::File& f)
{
    return f.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3");
}

StemLevelerAudioProcessor::View StemLevelerAudioProcessor::getView() const
{
    const juce::ScopedLock sl (dataLock);
    return { source, leveled, error, revision.load() };
}

bool StemLevelerAudioProcessor::isReady() const
{
    if (busy.load() || loadRequested.load() || levelRequested.load())
        return false;
    const juce::ScopedLock sl (dataLock);
    return leveled != nullptr && leveled->result.settings == getSettings();
}

//==============================================================================
// Hilo de trabajo
void StemLevelerAudioProcessor::loadFile (const juce::File& f) { loadFile (f, {}); }

void StemLevelerAudioProcessor::loadFile (const juce::File& f, const leveler::Edits& withEdits)
{
    {
        const juce::ScopedLock sl (dataLock);
        wantedFile = f;
        error.clear();
    }
    {
        const juce::ScopedLock sl (requestLock);
        requestedFile = f;
        requestedEdits = withEdits;
        loadRequested.store (true);
    }
    ++revision;
    notify();
}

void StemLevelerAudioProcessor::timerCallback()
{
    // Libera el resultado anterior cuando ya no suena
    LeveledPtr done; // se destruye al salir, con el candado ya suelto
    {
        const juce::SpinLock::ScopedLockType sl (playLock);
        if (playPrevious != nullptr && (swapFade <= 0.0f || ! playing.load()))
        {
            swapFade = 0.0f;
            playPrevious.swap (done);
        }
    }

    // Un ajuste cambio y ya se quedo quieto: se vuelve a nivelar solo, sin recargar el archivo
    const auto now = getSettings();
    // (las correcciones a mano ya llegan completas al soltar el mouse: solo se esperan los sliders)
    const bool still = now == lastSeen;
    lastSeen = now;
    if (! still || busy.load() || loadRequested.load() || levelRequested.load())
        return;

    const auto v = getView();
    if (v.source != nullptr && (v.leveled == nullptr || v.leveled->result.settings != now))
    {
        levelRequested.store (true);
        notify();
    }
}

void StemLevelerAudioProcessor::run()
{
    while (! threadShouldExit())
    {
        if (loadRequested.load())
        {
            busy.store (true);
            juce::File f;
            {
                const juce::ScopedLock sl (requestLock);
                f = requestedFile;
                loadRequested.store (false);
            }
            doLoad (f);
        }
        else if (levelRequested.exchange (false))
        {
            busy.store (true);
            doLevel();
        }
        else
        {
            busy.store (false);
            wait (-1);
        }
    }
}

void StemLevelerAudioProcessor::setError (const juce::String& text)
{
    {
        const juce::ScopedLock sl (dataLock);
        error = text;
        wantedFile = source != nullptr ? source->file : wantedFile; // sigue lo que ya estaba cargado
    }
    ++revision;
}

void StemLevelerAudioProcessor::publish (SourcePtr s, LeveledPtr l)
{
    {
        const juce::ScopedLock sl (dataLock);
        if (source != s) // stem nuevo: sus correcciones, y nada que deshacer
        {
            edits = l->result.settings.edits;
            undoStack.clear();
            redoStack.clear();
        }
        source = s;
        leveled = l;
        error.clear();
    }
    LeveledPtr retired;
    {
        const juce::SpinLock::ScopedLockType sl (playLock);
        if (playSource != s)
        {
            playing.store (false);
            playFade = 0.0f;
            readPos = 0.0;
            seekSeconds.store (-1.0);
            positionSeconds.store (0.0);
        }
        const bool sameAudio = playSource == s;
        playSource.swap (s);
        playLeveled.swap (l);
        // Ahora l tiene el resultado que sonaba
        const bool cross = sameAudio && l != nullptr && playing.load();
        swapFade = cross ? 1.0f : 0.0f;
        playPrevious.swap (retired);
        if (cross) playPrevious.swap (l);
    }
    ++revision; // lo anterior se libera aqui, nunca en el hilo de audio
}

void StemLevelerAudioProcessor::doLoad (const juce::File& f)
{
    const auto stop = [this] { return threadShouldExit() || loadRequested.load(); };

    if (! f.existsAsFile())
        return setError (juce::String::fromUTF8 ("No encuentro el archivo: ") + f.getFullPathName());

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
        return setError (juce::String::fromUTF8 ("No puedo leer este audio: ") + f.getFileName());
    if (reader->numChannels > 2)
        return setError (juce::String::fromUTF8 ("Solo acepta audio mono o est\xc3\xa9reo"));
    if (static_cast<double> (reader->lengthInSamples) / reader->sampleRate > kMaxMinutes * 60.0)
        return setError (juce::String::fromUTF8 ("El audio dura m\xc3\xa1s de 15 minutos"));

    auto s = std::make_shared<Source>();
    s->file = f;
    s->sampleRate = reader->sampleRate;
    s->bits = reader->usesFloatingPointData && reader->bitsPerSample == 32 ? 32 : 24;
    if (f.hasFileExtension ("wav")) s->metadata = reader->metadataValues; // tempo y marcas

    const int total = static_cast<int> (reader->lengthInSamples);
    const int channels = static_cast<int> (reader->numChannels);
    s->audio.setSize (channels, total);
    constexpr int chunk = 1 << 17;
    for (int pos = 0; pos < total; pos += chunk)
    {
        if (stop()) return;
        if (! reader->read (&s->audio, pos, juce::jmin (chunk, total - pos), pos, true, true))
            return setError (juce::String::fromUTF8 ("El archivo est\xc3\xa1 da\xc3\xb1""ado: ") + f.getFileName());
    }
    for (int c = 0; c < channels; ++c)
    {
        float* d = s->audio.getWritePointer (c);
        for (int i = 0; i < total; ++i)
            if (! std::isfinite (d[i])) d[i] = 0.0f;
    }

    s->category = leveler::detectCategory (s->audio, s->sampleRate, stop);
    s->wave = makeWave (s->audio);

    auto settings = getSettings();
    {
        const juce::ScopedLock sl (requestLock);
        settings.edits = requestedEdits;
    }
    auto l = std::make_shared<Leveled>();
    if (stop() || ! leveler::process (s->audio, s->sampleRate, settings, s->category, l->result, stop))
        return;
    l->wave = makeWave (l->result.audio);
    publish (s, l);
}

void StemLevelerAudioProcessor::doLevel()
{
    const auto s = getView().source;
    if (s == nullptr) return;

    const auto stop = [this] { return threadShouldExit() || loadRequested.load(); };
    auto l = std::make_shared<Leveled>();
    if (! leveler::process (s->audio, s->sampleRate, getSettings(), s->category, l->result, stop))
        return;
    l->wave = makeWave (l->result.audio);
    publish (s, l);
}

//==============================================================================
juce::File StemLevelerAudioProcessor::getExportFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("LOBO STEM LEVELER");
}

static juce::File helpFlagFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("LOBO STEM LEVELER").getChildFile ("sin-ayudas.txt");
}

bool StemLevelerAudioProcessor::loadHelpEnabled() { return ! helpFlagFile().existsAsFile(); }

void StemLevelerAudioProcessor::saveHelpEnabled (bool on)
{
    if (on) helpFlagFile().deleteFile();
    else    helpFlagFile().create();
}

juce::File StemLevelerAudioProcessor::exportLeveled()
{
    const auto v = getView();
    if (! isReady() || v.source == nullptr || v.leveled == nullptr)
        return {};
    if (exportedFrom == v.leveled && exported.existsAsFile())
        return exported;

    // Nombre nuevo cada vez: un WAV que ya esta en un proyecto nunca se sobrescribe
    const auto folder = getExportFolder();
    folder.createDirectory();
    const auto name = juce::File::createLegalFileName (v.source->file.getFileNameWithoutExtension() + " (nivelado)");
    const auto file = folder.getNonexistentChildFile (name, ".wav", true);

    bool ok = false;
    if (auto stream = file.createOutputStream())
    {
        const auto& audio = v.leveled->result.audio;
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), v.source->sampleRate,
            static_cast<unsigned int> (audio.getNumChannels()), v.source->bits, v.source->metadata, 0));
        if (writer != nullptr)
        {
            stream.release(); // ahora es del writer
            ok = writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()) && writer->flush();
        }
    }
    if (! ok)
    {
        file.deleteFile();
        const juce::ScopedLock sl (dataLock);
        error = juce::String::fromUTF8 ("No pude guardar en ") + folder.getFullPathName();
        ++revision;
        return {};
    }
    exported = file;
    exportedFrom = v.leveled;
    return file;
}

//==============================================================================
// Audio
void StemLevelerAudioProcessor::prepareToPlay (double sampleRate, int)
{
    hostRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    playFade = 0.0f;
    setLatencySamples (0);
}

bool StemLevelerAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void StemLevelerAudioProcessor::setPlaying (bool b) { playing.store (b); }
void StemLevelerAudioProcessor::seek (double s)
{
    seekSeconds.store (juce::jmax (0.0, s));
    positionSeconds.store (juce::jmax (0.0, s));
}

void StemLevelerAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    if (isNonRealtime())
        return; // al exportar la cancion nunca se cuela la escucha de prueba

    // La entrada pasa intacta; la escucha de prueba se suma encima
    const juce::SpinLock::ScopedTryLockType lock (playLock);
    if (! lock.isLocked() || playSource == nullptr || playLeveled == nullptr)
        return;

    const auto& original = playSource->audio;
    const auto& processed = playLeveled->result.audio;
    const double rate = playSource->sampleRate;

    const double jump = seekSeconds.exchange (-1.0);
    if (jump >= 0.0)
    {
        readPos = jump * rate;
        playFade = 0.0f; // entra desde cero para no hacer clic
    }

    const bool on = playing.load();
    if (! on && playFade <= 0.0f)
        return;

    const float step = static_cast<float> (1.0 / (0.005 * hostRate));
    const float wantOriginal = listenOriginal.load() ? 1.0f : 0.0f;
    const double inc = rate / hostRate;
    const int channels = juce::jmin (2, buffer.getNumChannels());

    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        playFade = juce::jlimit (0.0f, 1.0f, playFade + (on ? step : -step));
        originalFade += juce::jlimit (-step, step, wantOriginal - originalFade);
        if (playFade <= 0.0f) break;

        for (int c = 0; c < channels; ++c)
        {
            const float a = originalFade > 0.0f ? readAt (original, c, readPos) : 0.0f;
            float b = originalFade < 1.0f ? readAt (processed, c, readPos) : 0.0f;
            if (swapFade > 0.0f)
                b += (readAt (playPrevious->result.audio, c, readPos) - b) * swapFade;
            buffer.addSample (c, i, playFade * (b + (a - b) * originalFade));
        }

        swapFade = juce::jmax (0.0f, swapFade - step * 0.25f);
        readPos += inc;
        if (readPos >= original.getNumSamples())
        {
            playing.store (false);
            playFade = 0.0f;
            readPos = 0.0;
            break;
        }
    }
    positionSeconds.store (readPos / rate);
}

//==============================================================================
juce::AudioProcessorEditor* StemLevelerAudioProcessor::createEditor()
{
    return new StemLevelerAudioProcessorEditor (*this);
}

void StemLevelerAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    {
        const juce::ScopedLock sl (dataLock);
        const juce::ScopedLock rl (requestLock);
        const bool pending = source == nullptr || source->file != wantedFile; // aun cargando, o no se encontro
        state.setProperty ("audioFile", wantedFile.getFullPathName(), nullptr);
        state.setProperty ("edits", editsToText (pending ? requestedEdits : edits), nullptr);
    }
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void StemLevelerAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;

    const auto state = juce::ValueTree::fromXml (*xml);
    apvts.replaceState (state);

    const auto path = state.getProperty ("audioFile").toString();
    if (! juce::File::isAbsolutePath (path))
        return;

    const juce::File f (path);
    bool same;
    {
        const juce::ScopedLock sl (dataLock);
        same = wantedFile == f;
    }
    const auto saved = editsFromText (state.getProperty ("edits").toString());
    if (same && getView().source != nullptr) setEdits (saved);
    else                                     loadFile (f, saved);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new StemLevelerAudioProcessor();
}
