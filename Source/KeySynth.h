#pragma once

// FH Key Finder: synthetische Musik für Messprogramm und Editor-Bild (Akkordfolgen mit Obertönen, Bass, Schlagzeug).

#include <juce_core/juce_core.h>
#include <cmath>
#include <vector>

namespace keysynth
{
    struct Chord
    {
        int root = 0;                  // Tonklasse
        std::vector<int> intervals;    // über dem Grundton, z.B. { 0, 4, 7 }
    };

    inline Chord maj (int root)   { return { root, { 0, 4, 7 } }; }
    inline Chord min (int root)   { return { root, { 0, 3, 7 } }; }
    inline Chord dom7 (int root)  { return { root, { 0, 4, 7, 10 } }; }

    struct Options
    {
        double sampleRate = 48000.0;
        double chordSeconds = 2.0;
        double cents = 0.0;            // Verstimmung gegen A440
        int harmonics = 8;
        double brightness = 1.0;       // Obertöne fallen mit 1 / h^(1 / brightness)
        bool bass = true, drums = false, melody = true;
        double bpm = 120.0;
        float level = 0.25f;
        juce::uint32 seed = 1;
    };

    inline double hz (double midi, double cents)   { return 440.0 * std::pow (2.0, (midi - 69.0 + cents / 100.0) / 12.0); }

    /** Note mit Obertönen und Hüllkurve (Anschlag 10 ms, Abklingen, Ausklang 30 ms) zum Puffer addieren. */
    inline void addNote (std::vector<float>& out, const Options& o, double start, double length, double midi, float amp)
    {
        const double sr = o.sampleRate;
        const int s0 = (int) (start * sr), n = (int) (length * sr);
        const double f0 = hz (midi, o.cents);
        for (int h = 1; h <= o.harmonics; ++h)
        {
            const double f = f0 * h;
            if (f > sr * 0.45)
                break;
            const double a = amp / std::pow ((double) h, 1.0 / o.brightness);
            const double w = juce::MathConstants<double>::twoPi * f / sr;
            const double ph = 0.37 * h * h;   // feste, unterschiedliche Phasen
            for (int i = 0; i < n && s0 + i < (int) out.size(); ++i)
            {
                const double t = i / sr;
                const double env = std::min (1.0, t / 0.01) * std::exp (-t * 0.6) * std::min (1.0, (length - t) / 0.03);
                out[(size_t) (s0 + i)] += (float) (a * env * std::sin (w * i + ph));
            }
        }
    }

    /** Akkordfolge (Wiederholungen hintereinander), Akkord in Lage C4.., Bass zwei Oktaven tiefer, Arpeggio-Melodie,
        optional Schlagzeug (Kick auf 1 und 3, Snare-Rauschen auf 2 und 4, Hi-Hat auf Achteln). */
    inline std::vector<float> progression (const std::vector<Chord>& chords, int repeats, const Options& o, double startAt = 0.0,
                                           std::vector<float> out = {})
    {
        const double total = startAt + chords.size() * repeats * o.chordSeconds;
        if (out.size() < (size_t) (total * o.sampleRate) + 1)
            out.resize ((size_t) (total * o.sampleRate) + 1, 0.0f);
        double t = startAt;
        for (int r = 0; r < repeats; ++r)
            for (const auto& c : chords)
            {
                for (auto iv : c.intervals)
                {
                    int m = 60 + c.root + iv;
                    if (c.root > 6) m -= 12;   // Lage um C4
                    addNote (out, o, t, o.chordSeconds, m, o.level);
                }
                if (o.bass)
                    addNote (out, o, t, o.chordSeconds, 36 + c.root, o.level * 1.2f);
                if (o.melody)
                    for (int k = 0; k < 4; ++k)   // Akkordtöne als Viertel eine Oktave höher
                    {
                        const int iv = c.intervals[(size_t) (k % (int) c.intervals.size())];
                        addNote (out, o, t + k * o.chordSeconds / 4, o.chordSeconds / 4, 72 + (c.root > 6 ? c.root - 12 : c.root) + iv, o.level * 0.6f);
                    }
                t += o.chordSeconds;
            }

        if (o.drums)
        {
            juce::Random rng ((juce::int64) o.seed);
            const double beat = 60.0 / o.bpm;
            for (double b = startAt; b < total; b += beat / 2)
            {
                const int idx = (int) std::lround ((b - startAt) / (beat / 2));
                const int s0 = (int) (b * o.sampleRate);
                for (int i = 0; i < (int) (0.25 * o.sampleRate) && s0 + i < (int) out.size(); ++i)
                {
                    const double tt = i / o.sampleRate;
                    float v = 0.08f * (float) std::exp (-tt * 70.0) * (rng.nextFloat() * 2.0f - 1.0f);   // Hi-Hat
                    if (idx % 4 == 0)   // Kick
                        v += 0.7f * (float) (std::exp (-tt * 14.0) * std::sin (juce::MathConstants<double>::twoPi * (50.0 * tt + 60.0 * (1.0 - std::exp (-tt * 35.0)) / 35.0)));
                    else if (idx % 4 == 2)   // Snare
                        v += 0.35f * (float) std::exp (-tt * 22.0) * (rng.nextFloat() * 2.0f - 1.0f);
                    out[(size_t) (s0 + i)] += v;
                }
            }
        }
        return out;
    }

    /** Stufen einer Tonart als Akkorde (römisch: 1..7, Dur/Moll aus der Leiter). */
    inline std::vector<Chord> majorProgression (int tonic, std::initializer_list<int> degrees)
    {
        static const int steps[] { 0, 2, 4, 5, 7, 9, 11 };
        static const bool minorDeg[] { false, true, true, false, false, true, true };
        std::vector<Chord> c;
        for (int d : degrees)
        {
            const int root = (tonic + steps[d - 1]) % 12;
            c.push_back (minorDeg[d - 1] ? min (root) : maj (root));
        }
        return c;
    }
}
