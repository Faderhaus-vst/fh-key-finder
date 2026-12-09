#pragma once

// FH Key Finder: Echtzeit-Hülle um KeyAnalyzer.
//
//   Audio-Thread  process(): liest den Block nur (Ausgang bleibt bitgleich), schreibt bei Aufnahme die
//                 Mono-Summe in einen lock-freien FIFO. Keine Latenz, keine Allokation.
//   Analyse-Thread holt den FIFO ab, rechnet Merkmale und etwa jede Sekunde ein neues Ergebnis.
//   Datei         analyseSource(): liest eine Quelle (Rückruf) im Analyse-Thread und ersetzt die Aufnahme.
//   Editor        latest(): Kopie des neuesten Ergebnisses, wenn es neuer ist.

#include "KeyAnalyzer.h"
#include <functional>
#include <mutex>

namespace keyfind
{
    class KeyEngine : private juce::Thread
    {
    public:
        enum class Source { none, live, file };

        KeyEngine();
        ~KeyEngine() override;

        /** Message-/Host-Thread (prepareToPlay). Startet den Analyse-Thread beim ersten Aufruf. */
        void prepare (double sampleRate);

        /** Audio-Thread. capture = jetzt aufnehmen. Der Block wird nicht verändert. */
        void process (const juce::AudioBuffer<float>& buffer, bool capture) noexcept;

        /** Ausgewerteter Abschnitt (Sekunden, <= 0 = alles Aufgenommene). */
        void setRange (double seconds)                   { range.store (seconds); dirty.store (true); }
        /** Aufnahme verwerfen. */
        void clear()                                     { clearRequest.store (true); notify(); }

        /** Datei analysieren: read füllt bis zu max Mono-Samples und gibt die Anzahl zurück (0 = Ende).
            Läuft im Analyse-Thread (ohne Thread: sofort im aufrufenden Thread). */
        using Reader = std::function<int (float* mono, int max)>;
        void analyseSource (Reader read, double sampleRate, double totalSeconds, const juce::String& name);

        /** Neuestes Ergebnis, wenn neuer als version (version wird nachgezogen). */
        bool latest (Result& out, juce::uint32& version) const;

        Source source() const                            { return sourceNow.load(); }
        juce::String sourceName() const;
        double capturedSeconds() const                   { return captured.load(); }
        /** Nimmt gerade auf (letzter Block mit Aufnahme vor weniger als 0,5 s). */
        bool isCapturing() const                         { return capturingNow.load() && juce::Time::getMillisecondCounter() - lastBlockMs.load() < 500; }
        /** Datei wird gelesen: Fortschritt 0..1, sonst -1. */
        float fileProgress() const                       { return progress.load(); }

        static constexpr double maxLiveSeconds = 600.0, maxFileSeconds = 3600.0;

    private:
        void run() override;
        void drainFifo();
        void discardFifo();
        void publish();
        void runFileJob();

        KeyAnalyzer analyzer;   // nur im Analyse-Thread (bzw. ohne Thread im Aufrufer)
        juce::AbstractFifo fifo { 1 << 19 };
        std::vector<float> fifoData = std::vector<float> ((size_t) (1 << 19));
        std::vector<float> scratch = std::vector<float> ((size_t) (1 << 16));

        std::atomic<double> hostRate { 48000.0 }, range { 120.0 }, captured { 0.0 };
        std::atomic<bool> rateChanged { false }, clearRequest { false }, dirty { false }, capturingNow { false };
        std::atomic<Source> sourceNow { Source::none };
        std::atomic<float> progress { -1.0f };
        std::atomic<juce::uint32> lastBlockMs { 0 };

        mutable std::mutex resultLock;
        Result result;
        juce::uint32 resultVersion = 0;

        std::mutex jobLock;
        Reader jobReader;
        double jobRate = 0.0, jobSeconds = 0.0;
        juce::String jobName, currentName;
        bool jobPending = false;

        long long analysedFrames = -1;
        juce::uint32 lastPublishMs = 0;
        double analyzerRate = 0.0;
    };
}
