#pragma once

#include <JuceHeader.h>
#include <functional>
#include <vector>

// Nivelado de un audio completo. No trabaja en tiempo real: conoce todo el archivo antes de decidir.
namespace leveler
{
    constexpr float kCeilingDb = -1.0f;         // ningun pico sale por encima
    constexpr float kAutoPeakTargetDb = -6.0f;  // objetivo de Auto para voz
    constexpr float kAutoRmsTargetDb = -18.0f;  // objetivo de Auto para el resto

    enum Category { analysing = 0, voice = 1, drums = 2, bass = 3, instrument = 4 };

    // Correccion manual: dB que se suman a lo automatico entre dos instantes (segundos).
    // Forma: sube de `from` a `db` durante fadeIn, se mantiene, y baja de `db` a `to` durante fadeOut.
    // La lista siempre esta ordenada y sin solapes
    struct Edit
    {
        double start = 0.0, end = 0.0;
        float db = 0.0f;
        double fadeIn = 0.0, fadeOut = 0.0; // 0 = borde recto (solo el cruce minimo para que no haga clic)
        float from = 0.0f, to = 0.0f;

        float valueAt (double t) const; // t dentro de la correccion; fuera, el valor del extremo
        bool operator== (const Edit& o) const
        {
            return start == o.start && end == o.end && db == o.db && fadeIn == o.fadeIn
                && fadeOut == o.fadeOut && from == o.from && to == o.to;
        }
    };
    using Edits = std::vector<Edit>;

    constexpr double kEditRamp = 0.02;    // cruce minimo en un borde recto, centrado en el
    constexpr double kMinEdit = 0.03;     // seccion minima
    constexpr float kMaxEditDb = 24.0f;

    // Todas cambian solo lo que hay dentro de su tramo; fuera queda exactamente igual
    Edits clearRange (const Edits&, double start, double end);
    Edits shiftRange (const Edits&, double start, double end, float addDb);
    Edits setRange (const Edits&, double start, double end, float db);
    Edits placeEdit (const Edits&, Edit);                            // reemplaza lo que hubiera debajo
    const Edit* findEdit (const Edits&, double start, double end);   // la correccion con justo esos bordes
    float neighbourDb (const Edits&, const Edit&, bool before);      // valor pegado a ese borde, 0 si no hay
    float editAt (const Edits&, double seconds);

    struct Settings
    {
        int mode = 0; // 0 = Auto, 1 = Peak, 2 = RMS
        float target = -6.0f, smoothMs = 220.0f, floorDb = -50.0f, range = 24.0f, trim = 0.0f;
        Edits edits;

        bool operator== (const Settings& o) const
        {
            return mode == o.mode && target == o.target && smoothMs == o.smoothMs
                && floorDb == o.floorDb && range == o.range && trim == o.trim && edits == o.edits;
        }
        bool operator!= (const Settings& o) const { return ! (*this == o); }
    };

    bool  usesPeak (int mode, int category);
    float effectiveTarget (const Settings&, int category);

    struct Stats { float peakDb = -120.0f, rmsDb = -120.0f; };

    struct Result
    {
        juce::AudioBuffer<float> audio; // misma duracion y alineacion que el original
        std::vector<float> gainDb;      // ganancia de nivelado, un valor cada 2.5 ms (sin Trim)
        std::vector<float> autoDb;      // lo mismo antes de correcciones y techo
        double hopSeconds = 0.0025;
        struct Span { double start, end; };
        std::vector<Span> spans;        // tramos automaticos
        Settings settings;
        Stats before, after;
        float minGainDb = 0.0f, maxGainDb = 0.0f;
        int phrases = 0;
    };

    using ShouldStop = std::function<bool()>;

    int detectCategory (const juce::AudioBuffer<float>&, double sampleRate, const ShouldStop&);

    // false si se interrumpe
    bool process (const juce::AudioBuffer<float>& in, double sampleRate, const Settings&, int category,
                  Result& out, const ShouldStop&);
}
