// Messprogramm für FH Key Finder - läuft im Release-CI, Release nur wenn alles grün ist.
#include "KeyAnalyzer.h"
#include "KeyEngine.h"
#include "KeySynth.h"
#include "PbTest.h"
#define FH_KEYLINK_MAPPING_NAME L"Local\\FaderhausKeyLink_test"   // nie die Tonart eines laufenden Hosts ändern
#include "FhKeyLink.h"
#include <cstring>
#include <limits>

using namespace keyfind;

namespace
{
    constexpr double sr = 48000.0;
    const char* names[] { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };

    juce::String keyText (int k)
    {
        if (k < 0) return "-";
        return juce::String (names[tonicOf (k)]) + (isMinor (k) ? " minor" : " major");
    }

    Result analyse (const std::vector<float>& x, double rate = sr, double range = 0.0)
    {
        KeyAnalyzer a;
        a.prepare (rate, 3600.0);
        a.push (x.data(), (int) x.size());
        return a.analyse (range);
    }

    bool finite (const Result& r)
    {
        bool ok = std::isfinite (r.confidence) && std::isfinite (r.tuningCents) && std::isfinite (r.tuningStrength)
               && std::isfinite (r.bpm) && std::isfinite (r.bpmConfidence) && std::isfinite (r.seconds);
        for (auto v : r.correlation) ok = ok && std::isfinite (v);
        for (auto v : r.probability) ok = ok && std::isfinite (v);
        for (auto v : r.chroma)      ok = ok && std::isfinite (v);
        for (auto& s : r.timeline)   ok = ok && std::isfinite (s.start) && std::isfinite (s.end);
        return ok;
    }

    std::vector<keysynth::Chord> minorProgression (int t, int which)
    {
        using namespace keysynth;
        switch (which)
        {
            case 0:  return { min (t), min (t + 5), maj (t + 7), min (t) };                  // i iv V i
            case 1:  return { min (t), maj ((t + 10) % 12), maj ((t + 8) % 12), maj ((t + 7) % 12) };   // i VII VI V
            default: return { min (t), maj ((t + 8) % 12), min ((t + 5) % 12), dom7 ((t + 7) % 12) };   // i VI iv V7
        }
    }

    std::vector<keysynth::Chord> majorProgressionCase (int t, int which)
    {
        switch (which)
        {
            case 0:  return keysynth::majorProgression (t, { 1, 4, 5, 1 });
            case 1:  return keysynth::majorProgression (t, { 1, 6, 4, 5 });
            default: return keysynth::majorProgression (t, { 1, 5, 6, 4 });
        }
    }
}

int main()
{
    pbtest::Report r ("FH Key Finder");

    //--- Camelot / Open Key ----------------------------------------------------------
    {
        // Dur C..B und Moll C..B nach der Camelot-Tabelle
        const char* camMajor[] { "8B", "3B", "10B", "5B", "12B", "7B", "2B", "9B", "4B", "11B", "6B", "1B" };
        const char* camMinor[] { "5A", "12A", "7A", "2A", "9A", "4A", "11A", "6A", "1A", "8A", "3A", "10A" };
        const char* openMajor[] { "1d", "8d", "3d", "10d", "5d", "12d", "7d", "2d", "9d", "4d", "11d", "6d" };
        const char* openMinor[] { "10m", "5m", "12m", "7m", "2m", "9m", "4m", "11m", "6m", "1m", "8m", "3m" };
        int wrong = 0;
        for (int pc = 0; pc < 12; ++pc)
        {
            wrong += camelot (makeKey (pc, false)) != camMajor[pc];
            wrong += camelot (makeKey (pc, true)) != camMinor[pc];
            wrong += openKey (makeKey (pc, false)) != openMajor[pc];
            wrong += openKey (makeKey (pc, true)) != openMinor[pc];
            // Parallele: gleiche Camelot-Zahl, A <-> B
            wrong += camelotNumber (relativeKey (makeKey (pc, true))) != camelotNumber (makeKey (pc, true));
            wrong += relativeKey (relativeKey (makeKey (pc, false))) != makeKey (pc, false);
        }
        r.check (wrong == 0, "Camelot/Open Key: alle 24 Tonarten nach Tabelle, Paralleltonarten (" + juce::String (wrong) + " falsch)");
        r.check (camelot (makeKey (9, true)) == "8A" && relativeKey (makeKey (9, true)) == makeKey (0, false),
                 "A minor = 8A, Parallele C major");
        const auto s = scaleOf (makeKey (9, true));
        r.check (s[0] == 9 && s[1] == 11 && s[2] == 0 && s[6] == 7, "Tonleiter A minor = A B C D E F G");
    }

    //--- Akkordfolgen in allen Tonarten -----------------------------------------------
    {
        int total = 0, correct = 0, majorCorrect = 0, minorCorrect = 0, relativeErrors = 0;
        float minConfidence = 1.0f;
        for (int mode = 0; mode < 2; ++mode)
            for (int which = 0; which < 3; ++which)
                for (int t = 0; t < 12; ++t)
                {
                    keysynth::Options o;
                    o.brightness = 0.6 + 0.3 * ((t + which) % 4);   // dunkle bis helle Klangfarbe
                    o.drums = (t + which) % 2 == 1;
                    o.melody = which != 2;
                    o.seed = (juce::uint32) (t * 7 + which);
                    const auto chords = mode == 0 ? majorProgressionCase (t, which) : minorProgression (t, which);
                    const auto x = keysynth::progression (chords, 3, o);
                    const auto res = analyse (x);
                    const int expected = makeKey (t, mode == 1);
                    const bool ok = res.valid && res.key == expected;
                    ++total;
                    correct += ok;
                    (mode == 0 ? majorCorrect : minorCorrect) += ok;
                    relativeErrors += (! ok && res.key == relativeKey (expected));
                    minConfidence = ok ? juce::jmin (minConfidence, res.confidence) : minConfidence;
                    if (! ok)
                        std::printf ("    falsch: %s (Folge %d) -> %s (%.0f %%)\n", keyText (expected).toRawUTF8(), which,
                                     keyText (res.key).toRawUTF8(), res.confidence * 100.0f);
                }
        const float acc = 100.0f * correct / total;
        r.check (acc >= 97.0f, "Akkordfolgen 72 Faelle (3 Dur-, 3 Moll-Folgen x 12 Grundtoene): " + juce::String (acc, 1) + " % richtig (Dur "
                                 + juce::String (majorCorrect) + "/36, Moll " + juce::String (minorCorrect) + "/36, Parallel-Verwechslung "
                                 + juce::String (relativeErrors) + ")");
        r.check (minConfidence > 0.2f, "Sicherheit der richtigen Ergebnisse mindestens " + juce::String (minConfidence * 100.0f, 0) + " %");
    }

    //--- Mit Rauschen (Rauschabstand ~6 dB) --------------------------------------------
    {
        int correct = 0;
        for (int t = 0; t < 12; ++t)
        {
            keysynth::Options o;
            o.drums = true;
            auto x = keysynth::progression (t % 2 == 0 ? majorProgressionCase (t, 1) : minorProgression (t, 2), 3, o);
            float rms = 0.0f;
            for (auto v : x) rms += v * v;
            rms = std::sqrt (rms / (float) x.size());
            juce::Random rng ((juce::int64) t + 100);
            for (auto& v : x) v += rms * 0.5f * 1.732f * (rng.nextFloat() * 2.0f - 1.0f);
            const auto res = analyse (x);
            correct += res.key == makeKey (t, t % 2 == 1);
        }
        r.check (correct == 12, "Mit weissem Rauschen (-6 dB): " + juce::String (correct) + "/12 richtig");
    }

    //--- Kandidaten, Wahrscheinlichkeiten ---------------------------------------------
    {
        keysynth::Options o;
        const auto x = keysynth::progression (minorProgression (9, 0), 3, o);   // A minor
        const auto res = analyse (x);
        const auto top = res.top (3);
        float sum = 0.0f;
        for (auto p : res.probability) sum += p;
        r.check (res.key == makeKey (9, true) && top[0].key == res.key && top[0].probability >= top[1].probability
                     && top[1].probability >= top[2].probability && std::abs (sum - 1.0f) < 1.0e-3f,
                 "A minor (i iv V i): " + keyText (res.key) + " " + juce::String (res.confidence * 100.0f, 0) + " %, dann "
                     + keyText (top[1].key) + " " + juce::String (top[1].probability * 100.0f, 0) + " %, "
                     + keyText (top[2].key) + " " + juce::String (top[2].probability * 100.0f, 0) + " %");
        int peak = 0;
        for (int i = 1; i < 12; ++i)
            if (res.chroma[(size_t) i] > res.chroma[(size_t) peak]) peak = i;
        r.check (peak == 9 || peak == 4 || peak == 0, "Chroma: staerkste Tonklasse im A-minor-Dreiklang (" + juce::String (names[peak]) + ")");
    }

    //--- Stimmung -----------------------------------------------------------------------
    {
        float worst = 0.0f;
        bool keysOk = true;
        for (double cents : { 0.0, 12.0, -20.0, 35.0, -42.0 })
        {
            keysynth::Options o;
            o.cents = cents;
            o.drums = true;
            const auto x = keysynth::progression (keysynth::majorProgression (7, { 1, 4, 5, 1 }), 3, o);   // G major
            const auto res = analyse (x);
            const float err = std::abs (res.tuningCents - (float) cents);
            worst = juce::jmax (worst, err);
            keysOk = keysOk && res.key == makeKey (7, false);
            std::printf ("    %+5.0f Cent -> %+6.1f Cent, A4 = %.1f Hz, %s\n", cents, res.tuningCents, res.referenceA4(), keyText (res.key).toRawUTF8());
        }
        r.check (worst <= 1.5f, "Stimmung: 0, +12, -20, +35, -42 Cent auf 1,5 Cent genau (schlechtester " + juce::String (worst, 1) + " Cent)");
        r.check (keysOk, "Tonart trotz Verstimmung richtig (G major)");
        keysynth::Options o;
        o.cents = 12.0;
        const auto res = analyse (keysynth::progression (keysynth::majorProgression (0, { 1, 4, 5, 1 }), 3, o));
        r.check (std::abs (res.referenceA4() - 443.05f) < 0.5f, "+12 Cent = A4 " + juce::String (res.referenceA4(), 1) + " Hz (Soll 443,0)");
    }

    //--- Abtastraten ------------------------------------------------------------------
    {
        bool ok = true;
        for (double rate : { 44100.0, 88200.0, 96000.0 })
        {
            keysynth::Options o;
            o.sampleRate = rate;
            o.cents = 10.0;
            const auto res = analyse (keysynth::progression (minorProgression (2, 1), 3, o), rate);   // D minor
            ok = ok && res.key == makeKey (2, true) && std::abs (res.tuningCents - 10.0f) < 3.0f;
        }
        r.check (ok, "44,1 / 88,2 / 96 kHz: D minor und +10 Cent");
    }

    //--- Tempo --------------------------------------------------------------------------
    {
        float worst = 0.0f;
        for (double bpm : { 128.0, 95.0, 140.0 })
        {
            keysynth::Options o;
            o.drums = true;
            o.bpm = bpm;
            o.chordSeconds = 60.0 / bpm * 4.0;
            const auto res = analyse (keysynth::progression (keysynth::majorProgression (2, { 1, 6, 4, 5 }), 3, o));
            worst = juce::jmax (worst, std::abs (res.bpm - (float) bpm));
            std::printf ("    %.0f BPM -> %.2f BPM\n", bpm, res.bpm);
        }
        r.check (worst <= 1.0f, "Tempo 95 / 128 / 140 BPM auf 1 BPM genau (schlechtester " + juce::String (worst, 2) + ")");
    }

    //--- Modulation und Abschnitt --------------------------------------------------------
    {
        keysynth::Options o;
        auto x = keysynth::progression (keysynth::majorProgression (0, { 1, 4, 5, 1 }), 4, o);            // C major 0..32 s
        x = keysynth::progression (keysynth::majorProgression (4, { 1, 4, 5, 1 }), 4, o, 32.0, x);        // E major 32..64 s
        const auto res = analyse (x);
        const auto& tl = res.timeline;
        const bool ok = tl.size() == 2 && tl[0].key == makeKey (0, false) && tl[1].key == makeKey (4, false)
                        && std::abs (tl[1].start - 32.0) <= 4.0;
        juce::String text;
        for (auto& s : tl)
            text << keyText (s.key) << " " << juce::String (s.start, 0) << "-" << juce::String (s.end, 0) << " s; ";
        r.check (ok, "Zeitleiste C major -> E major bei 32 s: " + text);

        KeyAnalyzer a;
        a.prepare (sr, 600.0);
        a.push (x.data(), (int) x.size());
        const auto last = a.analyse (20.0);
        r.check (last.key == makeKey (4, false) && last.rangeEnd - last.rangeStart <= 20.5, "Abschnitt letzte 20 s: " + keyText (last.key));
    }

    //--- Kein NaN, Stille, Extremwerte -------------------------------------------------
    {
        bool ok = true;
        const auto silence = std::vector<float> ((size_t) (sr * 10), 0.0f);
        const auto rs = analyse (silence);
        ok = ok && finite (rs) && ! rs.valid;

        std::vector<float> wild ((size_t) (sr * 12));
        juce::Random rng (3);
        for (size_t i = 0; i < wild.size(); ++i)
        {
            const int part = (int) (i / (size_t) sr) % 6;
            wild[i] = part == 0 ? rng.nextFloat() * 2.0f - 1.0f                       // Rauschen
                    : part == 1 ? 0.7f                                                // Gleichspannung
                    : part == 2 ? (rng.nextFloat() - 0.5f) * 1.0e6f                   // riesig
                    : part == 3 ? (i % 997 == 0 ? std::numeric_limits<float>::quiet_NaN() : 0.3f * std::sin ((float) i * 0.05f))
                    : part == 4 ? (i % 501 == 0 ? std::numeric_limits<float>::infinity() : 1.0e-38f)   // Inf, Denormale
                    : 0.0f;
        }
        const auto rw = analyse (wild);
        ok = ok && finite (rw);
        const auto empty = KeyAnalyzer().analyse (0.0);
        ok = ok && finite (empty) && ! empty.valid;
        r.check (ok, "Kein NaN/Inf: Stille, Rauschen, Gleichspannung, 1e6, NaN/Inf im Eingang, Denormale");
    }

    //--- Engine: Durchreichen bitgleich, Datei, Thread ---------------------------------
    {
        KeyEngine engine;
        pbtest::Buffer b (2, 512);
        juce::Random rng (9);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
                b.setSample (ch, i, rng.nextFloat() * 2.0f - 1.0f);
        pbtest::Buffer copy (b);
        engine.process (b, true);
        bool same = true;
        for (int ch = 0; ch < 2; ++ch)
            same = same && std::memcmp (b.getReadPointer (ch), copy.getReadPointer (ch), sizeof (float) * 512) == 0;
        r.check (same, "Durchreichen bitgleich (Block wird nur gelesen), keine Latenz");

        // Datei-Weg ohne Thread (wie im Editor-Bild)
        keysynth::Options o;
        const auto x = keysynth::progression (minorProgression (4, 0), 3, o);   // E minor
        size_t pos = 0;
        KeyEngine fileEngine;
        fileEngine.analyseSource ([&] (float* dst, int max)
        {
            const int n = (int) juce::jmin ((size_t) max, x.size() - pos);
            std::copy (x.begin() + (std::ptrdiff_t) pos, x.begin() + (std::ptrdiff_t) pos + n, dst);
            pos += (size_t) n;
            return n;
        }, sr, x.size() / sr, "test.wav");
        Result fr;
        juce::uint32 v = 0;
        const bool got = fileEngine.latest (fr, v);
        r.check (got && fr.key == makeKey (4, true) && fileEngine.source() == KeyEngine::Source::file,
                 "Datei-Analyse: " + keyText (fr.key));

        // Live mit Analyse-Thread: Blöcke wie ein Host, Ergebnis kommt asynchron
        KeyEngine live;
        live.prepare (sr);
        const auto y = keysynth::progression (keysynth::majorProgression (10, { 1, 4, 5, 1 }), 2, o);   // Bb major, 16 s
        for (size_t start = 0; start + 512 <= y.size(); start += 512)
        {
            float* chans[] { const_cast<float*> (y.data() + start), const_cast<float*> (y.data() + start) };
            pbtest::Buffer view (chans, 2, 512);
            live.process (view, true);
            if ((start / 512) % 64 == 0)
                juce::Thread::sleep (2);
        }
        Result lr;
        juce::uint32 lv = 0;
        for (int i = 0; i < 100 && ! (lr.valid && lr.seconds > 10.0); ++i)
        {
            juce::Thread::sleep (50);
            live.latest (lr, lv);
        }
        r.check (lr.valid && lr.key == makeKey (10, false) && live.source() == KeyEngine::Source::live,
                 "Live (Analyse-Thread): " + keyText (lr.key) + ", " + juce::String (lr.seconds, 1) + " s");
        live.clear();
        juce::Thread::sleep (300);
        Result cr;
        live.latest (cr, lv);
        r.check (! cr.valid && live.capturedSeconds() == 0.0, "Verwerfen leert Aufnahme und Ergebnis");
    }

    // FH Key Link (eigene Test-Zuordnung): veröffentlichen, folgen, Skalen-IDs wie FH Tune
    {
        namespace kl = fh::keylink;
        kl::Follower follow;
        kl::KeyState s;
        const bool quiet = ! follow.poll (s);
        const auto seq = kl::publish (9, kl::minor, 12.0f, 0.8f, "FH Key Finder");
        const bool got = follow.poll (s);
        const bool once = ! follow.poll (s);
        r.check (quiet && seq > 0 && got && once && s.sequence == seq && s.key == 9 && s.scale == kl::minor
                 && std::abs (s.tuningCents - 12.0f) < 1.0e-4f && std::strcmp (s.source, "FH Key Finder") == 0,
                 "Key Link: veroeffentlichen -> Follower bekommt A minor +12 ct genau einmal");

        kl::Follower late;   // startet hinter dem Stand: nichts Altes
        kl::KeyState t;
        const bool lateQuiet = ! late.poll (t);
        late.catchUp();
        const bool caught = late.poll (t) && t.sequence == seq;
        kl::publish (-1, kl::major, std::numeric_limits<float>::quiet_NaN(), 7.0f,
                     "A very long plugin name that is much longer than sixty-three bytes \xc3\xa4\xc3\xa4\xc3\xa4", kl::automatic);
        kl::KeyState u;
        const bool readOk = kl::read (u);
        r.check (lateQuiet && caught && readOk && u.key == 11 && u.tuningCents == 0.0f && u.confidence == 1.0f
                 && (u.flags & kl::automatic) != 0 && std::strlen (u.source) <= 63 && u.sequence == seq + 1,
                 "Key Link: neuer Follower ignoriert Altes, catchUp, Grenzen (Key -1 = H, NaN-Cent = 0, Name gekuerzt)");

        // scaleMask = Töne der erkannten Tonart (Dur/Moll), für alle 24
        bool masks = true;
        for (int k = 0; k < numKeys; ++k)
        {
            int m = 0;
            for (int pc : scaleOf (k))
                m |= 1 << pc;
            masks &= kl::scaleMask (tonicOf (k), isMinor (k) ? kl::minor : kl::major) == m;
        }
        r.check (masks && kl::scaleMask (2, kl::chromatic) == 0xFFF && kl::numScales == 10,
                 "Key Link: Skalen-IDs/-Masken passen zu FH Tune (Dur = 1, Moll = 2) fuer alle 24 Tonarten");
    }

    return r.finish();
}
