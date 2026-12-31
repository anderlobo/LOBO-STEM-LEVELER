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
    // La lista siempre esta ordenada y sin solapes
    struct Edit
    {
        double start = 0.0, end = 0.0;
        float db = 0.0f;
        bool operator== (const Edit& o) const { return start == o.start && end == o.end && db == o.db; }
    };
    using Edits = std::vector<Edit>;

    constexpr double kEditRamp = 0.02;    // cada borde es un cruce de 20 ms centrado en el, para que no haga clic
    constexpr double kMinEdit = 0.03;     // seccion minima
    constexpr float kMaxEditDb = 24.0f;

    // Cambia la correccion solo dentro de [start, end]; lo que hay fuera queda igual
    Edits changeRange (const Edits&, double start, double end, const std::function<float (float)>& newDb);
    float editAt (const Edits&, double seconds); // con los cruces de los bordes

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
