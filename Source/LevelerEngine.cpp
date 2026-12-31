#include "LevelerEngine.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace leveler
{
namespace
{
    constexpr float kPeakMarginDb = 2.2f; // de la media de picos al pico tipico de la frase

    float ampToDb (float a) { return 20.0f * std::log10 (std::max (a, 1.0e-6f)); }
    float dbToAmp (float d) { return std::pow (10.0f, d / 20.0f); }

    //==========================================================================
    // Tipo de stem: balance de graves/medios/agudos, tono y forma de la envolvente
    class StemDetector
    {
    public:
        explicit StemDetector (double rate) : currentSampleRate (rate)
        {
            const double w = juce::MathConstants<double>::twoPi / rate;
            alphaLow = static_cast<float> (1.0 - std::exp (-w * 160.0));
            alphaMid = static_cast<float> (1.0 - std::exp (-w * 3800.0));
            detFrameSamples = juce::jmax (1, juce::roundToInt (rate * 0.01));
            decimFactor = juce::jmax (1, juce::roundToInt (rate / 11025.0));
        }

        bool heardSomething() const { return detActive > 0; }

        void push (float mono)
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
                frame();
                detPos = 0;
                detSqLow = detSqMid = detSqHigh = detSqAll = 0.0;
            }
        }

        void frame()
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

        }

        int classify() const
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

    private:
        static constexpr int kPitchWinLen = 512; // sobre señal reducida a ~11 kHz
        double currentSampleRate;
        float alphaLow, alphaMid;
        float lpLowState = 0.0f, lpMidState = 0.0f;
        int detFrameSamples, detPos = 0;
        double detSqLow = 0.0, detSqMid = 0.0, detSqHigh = 0.0, detSqAll = 0.0;
        int detActive = 0, detLowFrames = 0, detMidFrames = 0, detHighFrames = 0;
        int detRises = 0, detFalls = 0, detFlat = 0, detSharp = 0, detFrameCount = 0;
        std::array<float, 4> detDbHist { -120.0f, -120.0f, -120.0f, -120.0f };
        int detPitchChecks = 0, detPitchHits = 0;
        int decimFactor, decimCount = 0;
        float decimAcc = 0.0f;
        std::array<float, kPitchWinLen> pitchRing {};
        int pitchWrite = 0, pitchFilled = 0;
    };

    struct Phrase { int start, end; float gain = 0.0f; bool own = true; };

    // Parte las frases largas por su punto mas bajo (entre palabras), nunca en medio de una silaba
    void splitPhrase (const std::vector<float>& env, int a, int b, int maxLen, std::vector<Phrase>& out)
    {
        const int margin = juce::jmax (120, juce::roundToInt (maxLen * 0.3f));
        if (b - a <= maxLen || b - a <= 2 * margin)
        {
            out.push_back ({ a, b });
            return;
        }

        int cut = (a + b) / 2;
        float best = 1.0e9f;
        for (int i = a + margin; i < b - margin; ++i)
        {
            const float offCentre = std::abs (static_cast<float> (i) - 0.5f * static_cast<float> (a + b)) / static_cast<float> (b - a);
            const float score = env[static_cast<size_t> (i)] + 8.0f * offCentre;
            if (score < best) { best = score; cut = i; }
        }
        splitPhrase (env, a, cut, maxLen, out);
        splitPhrase (env, cut, b, maxLen, out);
    }
}

namespace
{
    constexpr double kSame = 1.0e-6;

    bool isNothing (const Edit& e)
    {
        return std::abs (e.db) < 0.05f && (e.fadeIn <= 0.0 || std::abs (e.from) < 0.05f)
                                       && (e.fadeOut <= 0.0 || std::abs (e.to) < 0.05f);
    }

    // El trozo [a, b] de una correccion, con la misma forma exacta que tenia ahi
    Edit slice (const Edit& e, double a, double b)
    {
        Edit s = e;
        s.start = juce::jmax (a, e.start);
        s.end = juce::jmin (b, e.end);
        const double inEnd = e.start + e.fadeIn, outStart = e.end - e.fadeOut;
        const float va = e.valueAt (s.start), vb = e.valueAt (s.end);

        if (s.end <= inEnd + kSame && e.fadeIn > 0.0)            // todo dentro del fade de entrada
        {
            s.from = va; s.db = vb; s.fadeIn = s.end - s.start; s.fadeOut = 0.0; s.to = 0.0f;
        }
        else if (s.start >= outStart - kSame && e.fadeOut > 0.0) // todo dentro del de salida
        {
            s.db = va; s.to = vb; s.fadeOut = s.end - s.start; s.fadeIn = 0.0; s.from = 0.0f;
        }
        else
        {
            s.fadeIn = juce::jmax (0.0, inEnd - s.start);
            s.from = s.fadeIn > 0.0 ? va : 0.0f;
            s.fadeOut = juce::jmax (0.0, s.end - outStart);
            s.to = s.fadeOut > 0.0 ? vb : 0.0f;
        }
        return s;
    }

    void append (Edits& out, const Edit& e)
    {
        if (e.end - e.start < kSame || isNothing (e)) return;
        if (! out.empty())
        {
            auto& last = out.back();
            if (std::abs (last.end - e.start) < kSame && last.fadeOut <= 0.0 && e.fadeIn <= 0.0 && std::abs (last.db - e.db) < 0.001f)
            {
                last.end = e.end; // dos trozos planos iguales y pegados son uno
                last.fadeOut = e.fadeOut;
                last.to = e.to;
                return;
            }
        }
        out.push_back (e);
    }

    float limitDb (float db) { return juce::jlimit (-kMaxEditDb, kMaxEditDb, db); }
    float tenth (float db)   { return std::round (limitDb (db) * 10.0f) / 10.0f; }
}

float Edit::valueAt (double t) const
{
    if (fadeIn > 0.0 && t < start + fadeIn)
        return from + (db - from) * static_cast<float> (juce::jlimit (0.0, 1.0, (t - start) / fadeIn));
    if (fadeOut > 0.0 && t > end - fadeOut)
        return to + (db - to) * static_cast<float> (juce::jlimit (0.0, 1.0, (end - t) / fadeOut));
    return db;
}

const Edit* findEdit (const Edits& edits, double start, double end)
{
    for (const auto& e : edits)
        if (std::abs (e.start - start) < kSame && std::abs (e.end - end) < kSame) return &e;
    return nullptr;
}

Edits clearRange (const Edits& in, double start, double end)
{
    Edits out;
    for (const auto& e : in)
    {
        if (e.end <= start + kSame || e.start >= end - kSame) { append (out, e); continue; }
        if (e.start < start - kSame) append (out, slice (e, e.start, start));
        if (e.end > end + kSame)     append (out, slice (e, end, e.end));
    }
    return out;
}

Edits placeEdit (const Edits& in, Edit e)
{
    // Los fades caben siempre dentro de la seccion
    const double length = e.end - e.start, fades = e.fadeIn + e.fadeOut;
    if (fades > length)
    {
        e.fadeIn *= length / fades;
        e.fadeOut *= length / fades;
    }
    Edits out;
    bool placed = false;
    for (const auto& x : clearRange (in, e.start, e.end))
    {
        if (! placed && x.start >= e.start) { append (out, e); placed = true; }
        append (out, x);
    }
    if (! placed) append (out, e);
    return out;
}

Edits setRange (const Edits& in, double start, double end, float db)
{
    Edit e;
    if (const auto* same = findEdit (in, start, end)) e = *same; // conserva sus fades
    if (std::abs (db) < 0.05f) return clearRange (in, start, end);
    e.start = start;
    e.end = end;
    e.db = tenth (db);
    return placeEdit (in, e);
}

Edits shiftRange (const Edits& in, double start, double end, float addDb)
{
    // Una correccion entera: se mueve su nivel y los fades siguen saliendo de donde salian
    if (const auto* same = findEdit (in, start, end))
    {
        Edit e = *same;
        e.db = limitDb (e.db + addDb);
        return placeEdit (in, e);
    }

    // Cualquier otra parte: se suma lo mismo a todo lo que haya dentro
    Edits out;
    double at = start;
    bool done = false;
    const auto flat = [&] (double a, double b) { Edit e; e.start = a; e.end = b; e.db = limitDb (addDb); append (out, e); };
    const auto finish = [&] { if (! done) { if (end > at) flat (at, end); done = true; } };
    for (const auto& e : in)
    {
        if (e.start >= end - kSame) finish();
        if (e.end <= start + kSame || e.start >= end - kSame) { append (out, e); continue; }
        if (e.start < start - kSame) append (out, slice (e, e.start, start));
        auto mid = slice (e, start, end);
        if (mid.start > at) flat (at, mid.start);
        mid.db = limitDb (mid.db + addDb);
        mid.from = limitDb (mid.from + addDb);
        mid.to = limitDb (mid.to + addDb);
        append (out, mid);
        at = mid.end;
        if (e.end > end + kSame)
        {
            finish();
            append (out, slice (e, end, e.end));
        }
    }
    finish();
    return out;
}

float neighbourDb (const Edits& edits, const Edit& e, bool before)
{
    for (const auto& x : edits)
    {
        if (before && std::abs (x.end - e.start) < kSame) return x.valueAt (x.end);
        if (! before && std::abs (x.start - e.end) < kSame) return x.valueAt (x.start);
    }
    return 0.0f;
}

float editAt (const Edits& edits, double t)
{
    // Paso de 0 a 1 en un borde. Si a los dos lados vale lo mismo no hace falta cruce
    const auto step = [] (double x, bool continuous)
    {
        if (continuous) return x >= 0.0 ? 1.0 : 0.0;
        const double u = juce::jlimit (0.0, 1.0, x / kEditRamp + 0.5);
        return u * u * (3.0 - 2.0 * u);
    };
    const auto joins = [&edits] (size_t left) // frontera entre left y left + 1
    {
        const auto& a = edits[left];
        const auto& b = edits[left + 1];
        return std::abs (a.end - b.start) < kSame && std::abs (a.valueAt (a.end) - b.valueAt (b.start)) < 0.001f;
    };

    double sum = 0.0;
    for (size_t i = 0; i < edits.size(); ++i)
    {
        const auto& e = edits[i];
        if (t < e.start - kEditRamp || t > e.end + kEditRamp) continue;
        const bool startsFromZero = e.fadeIn > 0.0 && std::abs (e.from) < 0.001f && (i == 0 || edits[i - 1].end < e.start - kSame);
        const bool endsAtZero = e.fadeOut > 0.0 && std::abs (e.to) < 0.001f && (i + 1 == edits.size() || edits[i + 1].start > e.end + kSame);
        const double w = step (t - e.start, startsFromZero || (i > 0 && joins (i - 1)))
                       - step (t - e.end, endsAtZero || (i + 1 < edits.size() && joins (i)));
        sum += w * e.valueAt (t);
    }
    return static_cast<float> (sum);
}

bool usesPeak (int mode, int category)
{
    return mode == 1 || (mode == 0 && category <= voice);
}

float effectiveTarget (const Settings& s, int category)
{
    if (s.mode != 0) return s.target;
    return usesPeak (0, category) ? kAutoPeakTargetDb : kAutoRmsTargetDb;
}

int detectCategory (const juce::AudioBuffer<float>& in, double sampleRate, const ShouldStop& stop)
{
    StemDetector det (sampleRate);
    const int n = in.getNumSamples();
    const float* l = in.getReadPointer (0);
    const float* r = in.getNumChannels() > 1 ? in.getReadPointer (1) : l;

    // Con los canales en contrafase la suma mono se anula: se escucha solo el izquierdo
    double sumSq = 0.0, sideSq = 0.0;
    for (int i = 0; i < n; ++i)
    {
        sumSq  += juce::square (static_cast<double> (l[i]) + r[i]);
        sideSq += juce::square (static_cast<double> (l[i]) - r[i]);
    }
    if (sideSq > sumSq * 50.0) r = l;

    for (int i = 0; i < n; ++i)
    {
        if ((i & 0xffff) == 0 && stop()) return analysing;
        det.push (0.5f * (l[i] + r[i]));
    }
    return det.heardSomething() ? det.classify() : analysing;
}

//==============================================================================
bool process (const juce::AudioBuffer<float>& in, double sampleRate, const Settings& s, int category,
              Result& out, const ShouldStop& stop)
{
    const int samples = in.getNumSamples();
    const int channels = in.getNumChannels();
    const int hop = juce::jmax (1, juce::roundToInt (sampleRate * 0.0025));
    const int n = (samples + hop - 1) / hop;
    const auto at = [] (int i) { return static_cast<size_t> (i); };
    out.settings = s;

    // 1) Medicion por tramos de 2.5 ms
    std::vector<float> peak (at (n), 0.0f);
    std::vector<double> sq (at (n), 0.0);
    for (int c = 0; c < channels; ++c)
    {
        const float* d = in.getReadPointer (c);
        for (int i = 0; i < samples; ++i)
        {
            const auto h = at (i / hop);
            peak[h] = std::max (peak[h], std::abs (d[i]));
            sq[h] += static_cast<double> (d[i]) * d[i];
        }
        if (stop()) return false;
    }
    for (int h = 0; h < n; ++h)
        sq[at (h)] /= static_cast<double> (juce::jmin (hop, samples - h * hop)) * channels;

    std::vector<float> localPeak (at (n)), localDb (at (n)), envDb (at (n));
    std::vector<double> localSq (at (n));
    std::vector<float> loud;
    for (int i = 0; i < n; ++i)
    {
        float p = 0.0f;
        for (int k = juce::jmax (0, i - 4); k <= juce::jmin (n - 1, i + 4); ++k) p = std::max (p, peak[at (k)]);
        double e = 0.0;
        int count = 0;
        for (int k = juce::jmax (0, i - 10); k <= juce::jmin (n - 1, i + 10); ++k) { e += sq[at (k)]; ++count; }
        localPeak[at (i)] = p;
        localDb[at (i)] = ampToDb (p);
        localSq[at (i)] = e / count;
        envDb[at (i)] = static_cast<float> (10.0 * std::log10 (e / count + 1.0e-12));
        if (localDb[at (i)] >= s.floorDb) loud.push_back (localDb[at (i)]);
    }

    std::vector<float> ride (at (n), 0.0f);
    std::vector<Phrase> phrases;

    if (! loud.empty())
    {
        // Nivel de referencia del archivo: lo que queda muy por debajo es respiracion o ruido
        const auto nth = loud.begin() + static_cast<std::ptrdiff_t> (static_cast<double> (loud.size() - 1) * 0.9);
        std::nth_element (loud.begin(), nth, loud.end());
        const float ref = *nth;
        const float activeDb = juce::jmax (s.floorDb, ref - 32.0f);

        // 2) Frases: separadas por pausas de 120 ms o mas
        // Suavizado: 60 -> tramos de hasta 1.2 s, 220 -> 2 s, 800 -> 4.9 s
        const int maxLen = juce::roundToInt ((0.9f + s.smoothMs * 0.005f) * 400.0f);
        int start = -1, last = 0;
        for (int i = 0; i <= n; ++i)
        {
            if (i < n && localDb[at (i)] >= activeDb)
            {
                if (start < 0) start = i;
                last = i;
            }
            else if (start >= 0 && (i == n || i - last >= 48))
            {
                splitPhrase (envDb, start, last + 1, maxLen, phrases);
                start = -1;
            }
        }
        if (stop()) return false;

        // 3) Una sola ganancia por frase
        const bool usePeak = usesPeak (s.mode, category);
        const float target = effectiveTarget (s, category);
        for (auto& p : phrases)
        {
            float top = 0.0f;
            for (int i = p.start; i < p.end; ++i) top = std::max (top, localPeak[at (i)]);

            // Restos sueltos (respiraciones, chasquidos) siguen a la frase vecina. Un tramo flojo pero
            // largo no es un resto: es una estrofa cantada bajito, y tambien se nivela
            const int length = p.end - p.start;
            const float below = ref - ampToDb (top);
            p.own = length >= 80 && (below <= 20.0f || (length >= 400 && below <= 27.0f));

            const float gate = top * 0.126f; // -18 dB: las colas no bajan la medida
            double sum = 0.0;
            int count = 0;
            for (int i = p.start; i < p.end; ++i)
            {
                if (localPeak[at (i)] <= gate) continue;
                const double r2 = juce::square (static_cast<double> (localPeak[at (i)] / top));
                sum += usePeak ? r2 * r2 * r2 * r2 : localSq[at (i)];
                ++count;
            }
            const float mean = static_cast<float> (std::log10 (sum / juce::jmax (1, count) + 1.0e-12));
            const float level = usePeak ? ampToDb (top) + 2.5f * mean + kPeakMarginDb : 10.0f * mean;
            p.gain = juce::jlimit (-s.range, s.range, target - level);
        }

        for (size_t i = 0; i < phrases.size(); ++i)
        {
            if (phrases[i].own) continue;
            int bestGap = std::numeric_limits<int>::max();
            float neighbour = 0.0f;
            for (int dir : { 1, -1 }) // a igual distancia, manda la que viene despues
                for (auto j = static_cast<std::ptrdiff_t> (i) + dir; j >= 0 && j < static_cast<std::ptrdiff_t> (phrases.size()); j += dir)
                {
                    const auto& q = phrases[static_cast<size_t> (j)];
                    if (! q.own) continue;
                    const int gap = dir > 0 ? q.start - phrases[i].end : phrases[i].start - q.end;
                    if (gap < bestGap) { bestGap = gap; neighbour = q.gain; }
                    break;
                }
            // Un grito corto nunca sale mas alto que el objetivo por estar junto a una frase floja
            phrases[i].gain = juce::jmin (phrases[i].gain, neighbour);
        }

        // 4) El cambio de ganancia ocurre en la pausa y termina antes de que entre la frase
        std::fill (ride.begin(), ride.end(), phrases.front().gain);
        for (size_t i = 1; i < phrases.size(); ++i)
        {
            const auto& a = phrases[i - 1];
            const auto& b = phrases[i];
            const int gap = b.start - a.end;
            int to = b.start - 2;
            int from = to - juce::jmin (gap - 2, 120);
            if (gap < 24)
            {
                // Frase partida. En un hueco entre palabras bastan 250 ms; si es una nota sostenida
                // no hay donde esconder el cambio, y se reparte hasta en 1 s
                const int centre = (a.end + b.start) / 2;
                const auto loudest = [&] (int x, int y)
                {
                    float m = -120.0f;
                    for (int k = juce::jmax (0, x); k < juce::jmin (n, y); ++k) m = std::max (m, envDb[at (k)]);
                    return m;
                };
                const float valley = envDb[at (juce::jlimit (0, n - 1, centre))];
                const float depth = juce::jmin (loudest (centre - 80, centre), loudest (centre, centre + 80)) - valley;
                const int radius = juce::roundToInt (juce::jmap (juce::jlimit (2.0f, 7.0f, depth), 2.0f, 7.0f, 200.0f, 50.0f));
                const int half = juce::jmin (radius, (a.end - a.start) / 3, (b.end - b.start) / 3);
                // Se carga hacia el lado flojo: asi la ganancia alta nunca pisa el final del lado fuerte
                const int shift = b.gain > a.gain ? half / 2 : -half / 2;
                from = centre - half + shift;
                to = centre + half + shift;
            }
            else if (b.gain < a.gain) // si toca bajar, se baja al empezar la pausa: menos ruido de fondo
            {
                from = a.end + juce::jmin (16, gap / 4);
                to = juce::jmin (b.start - 2, from + 120);
            }
            from = juce::jlimit (0, n, from);
            to = juce::jlimit (from, n, to);
            for (int k = from; k < to; ++k)
            {
                const float t = static_cast<float> (k - from) / static_cast<float> (to - from);
                ride[at (k)] = a.gain + (b.gain - a.gain) * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * t));
            }
            std::fill (ride.begin() + to, ride.end(), b.gain);
        }
    }
    if (stop()) return false;

    // Correcciones a mano, sobre lo automatico
    out.hopSeconds = hop / sampleRate;
    out.autoDb = ride;
    out.spans.clear();
    for (const auto& p : phrases)
        out.spans.push_back ({ p.start * out.hopSeconds, juce::jmin (p.end * out.hopSeconds, samples / sampleRate) });
    if (! s.edits.empty())
        for (int i = 0; i < n; ++i)
            ride[at (i)] += editAt (s.edits, (i + 0.5) * out.hopSeconds);

    // 5) Techo: la ganancia baja suavemente alrededor de un pico que lo pasaria. No recorta la onda
    constexpr int r = 16;
    std::vector<float> over (at (n)), total (at (n));
    for (int i = 0; i < n; ++i)
    {
        float p = 0.0f;
        for (int k = juce::jmax (0, i - r - 2); k <= juce::jmin (n - 1, i + r + 2); ++k) p = std::max (p, peak[at (k)]);
        over[at (i)] = juce::jmin (0.0f, kCeilingDb - s.trim - ride[at (i)] - ampToDb (p));
    }
    for (int i = 0; i < n; ++i)
    {
        float sum = 0.0f;
        for (int k = i - r; k <= i + r; ++k) sum += over[at (juce::jlimit (0, n - 1, k))];
        ride[at (i)] += sum / static_cast<float> (2 * r + 1);
        total[at (i)] = ride[at (i)] + s.trim;
    }

    // 6) Aplicar. edge(h) es la ganancia en la frontera entre los tramos h-1 y h, segura para los dos
    const auto edge = [&] (int h)
    {
        const int a = juce::jlimit (0, n - 1, h - 1), b = juce::jlimit (0, n - 1, h);
        const float wanted = 0.5f * (total[at (a)] + total[at (b)]);
        return dbToAmp (juce::jmin (wanted, kCeilingDb - ampToDb (std::max (peak[at (a)], peak[at (b)]))));
    };

    out.audio.setSize (channels, samples);
    float g0 = n > 0 ? edge (0) : 1.0f;
    for (int h = 0; h < n; ++h)
    {
        const float g1 = edge (h + 1);
        const int from = h * hop, len = juce::jmin (hop, samples - from);
        for (int c = 0; c < channels; ++c)
            out.audio.copyFromWithRamp (c, from, in.getReadPointer (c, from), len, g0, g1);
        g0 = g1;
        if ((h & 0xfff) == 0 && stop()) return false;
    }

    // 7) Lecturas. El RMS descarta solo los silencios reales (bloques de 40 ms)
    const double floorSq = std::pow (10.0, s.floorDb / 10.0);
    double sumIn = 0.0, sumOut = 0.0;
    int blocks = 0;
    bool any = false;
    for (int h = 0; h < n; h += 16)
    {
        double a = 0.0, b = 0.0;
        const int end = juce::jmin (n, h + 16);
        for (int k = h; k < end; ++k)
        {
            a += sq[at (k)];
            b += sq[at (k)] * std::pow (10.0, total[at (k)] / 10.0);
        }
        a /= end - h;
        b /= end - h;
        if (a < floorSq) continue;
        sumIn += a;
        sumOut += b;
        ++blocks;
        const float g = ride[at (h)];
        out.minGainDb = any ? juce::jmin (out.minGainDb, g) : g;
        out.maxGainDb = any ? juce::jmax (out.maxGainDb, g) : g;
        any = true;
    }
    out.before.peakDb = ampToDb (in.getMagnitude (0, samples));
    out.after.peakDb  = ampToDb (out.audio.getMagnitude (0, samples));
    if (blocks > 0)
    {
        out.before.rmsDb = static_cast<float> (10.0 * std::log10 (sumIn / blocks));
        out.after.rmsDb  = static_cast<float> (10.0 * std::log10 (sumOut / blocks));
    }
    out.phrases = static_cast<int> (std::count_if (phrases.begin(), phrases.end(), [] (const Phrase& p) { return p.own; }));
    out.gainDb = std::move (ride);
    return true;
}
}
