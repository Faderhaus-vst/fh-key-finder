#include "KeyEngine.h"

namespace keyfind
{
    KeyEngine::KeyEngine() : juce::Thread ("FH Key Finder analysis")
    {
        analyzer.prepare (48000.0, maxLiveSeconds);
        analyzerRate = 48000.0;
    }

    KeyEngine::~KeyEngine()
    {
        stopThread (4000);
    }

    void KeyEngine::prepare (double sampleRate)
    {
        if (sampleRate > 1000.0 && std::abs (sampleRate - hostRate.load()) > 0.5)
        {
            hostRate.store (sampleRate);
            rateChanged.store (true);
        }
        if (! isThreadRunning())
            startThread (juce::Thread::Priority::low);
        notify();
    }

    void KeyEngine::process (const juce::AudioBuffer<float>& buffer, bool capture) noexcept
    {
        capturingNow.store (capture);
        lastBlockMs.store (juce::Time::getMillisecondCounter());
        if (! capture)
            return;
        const int n = buffer.getNumSamples(), channels = juce::jmin (2, buffer.getNumChannels());
        if (n <= 0 || channels <= 0)
            return;
        const float gain = channels == 2 ? 0.5f : 1.0f;
        const auto* l = buffer.getReadPointer (0);
        const auto* r = buffer.getReadPointer (channels - 1);

        int start1, size1, start2, size2;
        fifo.prepareToWrite (n, start1, size1, start2, size2);   // zu wenig Platz: Rest fällt weg
        for (int i = 0; i < size1; ++i)
            fifoData[(size_t) (start1 + i)] = channels == 2 ? (l[i] + r[i]) * gain : l[i];
        for (int i = 0; i < size2; ++i)
            fifoData[(size_t) (start2 + i)] = channels == 2 ? (l[size1 + i] + r[size1 + i]) * gain : l[size1 + i];
        fifo.finishedWrite (size1 + size2);
    }

    void KeyEngine::analyseSource (Reader read, double sampleRate, double totalSeconds, const juce::String& name)
    {
        {
            const std::lock_guard<std::mutex> lock (jobLock);
            jobReader = std::move (read);
            jobRate = sampleRate;
            jobSeconds = totalSeconds;
            jobName = name;
            jobPending = true;
        }
        progress.store (0.0f);
        if (isThreadRunning())
            notify();
        else
            runFileJob();   // ohne Analyse-Thread (Editor-Bild, Tests): gleich hier
    }

    bool KeyEngine::latest (Result& out, juce::uint32& version) const
    {
        const std::lock_guard<std::mutex> lock (resultLock);
        if (resultVersion == version)
            return false;
        out = result;
        version = resultVersion;
        return true;
    }

    juce::String KeyEngine::sourceName() const
    {
        const std::lock_guard<std::mutex> lock (resultLock);
        return currentName;
    }

    void KeyEngine::run()
    {
        while (! threadShouldExit())
        {
            wait (40);

            bool hasJob;
            {
                const std::lock_guard<std::mutex> lock (jobLock);
                hasJob = jobPending;
            }
            if (hasJob)
            {
                runFileJob();
                continue;
            }

            if (rateChanged.exchange (false) || clearRequest.exchange (false))
            {
                discardFifo();
                analyzerRate = hostRate.load();
                analyzer.prepare (analyzerRate, maxLiveSeconds);
                analysedFrames = -1;
                captured.store (0.0);
                if (sourceNow.load() == Source::live || sourceNow.load() == Source::file)
                    sourceNow.store (Source::none);
                {
                    const std::lock_guard<std::mutex> lock (resultLock);
                    result = {};
                    currentName = {};
                    ++resultVersion;
                }
            }

            drainFifo();

            const auto now = juce::Time::getMillisecondCounter();
            const bool newFrames = analyzer.framesProduced() != analysedFrames;
            if ((newFrames && now - lastPublishMs >= 700) || dirty.exchange (false))
                publish();
        }
    }

    void KeyEngine::drainFifo()
    {
        const int ready = fifo.getNumReady();
        if (ready <= 0)
            return;

        // Live-Audio nach einer Datei: Datei verwerfen, frisch aufnehmen
        if (sourceNow.load() != Source::live)
        {
            if (sourceNow.load() == Source::file || std::abs (analyzerRate - hostRate.load()) > 0.5)
            {
                analyzerRate = hostRate.load();
                analyzer.prepare (analyzerRate, maxLiveSeconds);
            }
            analyzer.setMaxSeconds (maxLiveSeconds);
            sourceNow.store (Source::live);
            const std::lock_guard<std::mutex> lock (resultLock);
            currentName = {};
        }

        int start1, size1, start2, size2;
        fifo.prepareToRead (juce::jmin (ready, (int) scratch.size()), start1, size1, start2, size2);
        std::copy (fifoData.begin() + start1, fifoData.begin() + start1 + size1, scratch.begin());
        std::copy (fifoData.begin() + start2, fifoData.begin() + start2 + size2, scratch.begin() + size1);
        fifo.finishedRead (size1 + size2);
        analyzer.push (scratch.data(), size1 + size2);
        captured.store (analyzer.capturedSeconds());
    }

    void KeyEngine::discardFifo()
    {
        // reset() wäre bei gleichzeitigem Schreiben nicht sicher: alles Bereitliegende als gelesen markieren
        fifo.finishedRead (fifo.getNumReady());
    }

    void KeyEngine::publish()
    {
        const double r = sourceNow.load() == Source::file ? 0.0 : range.load();
        auto res = analyzer.analyse (r);
        analysedFrames = analyzer.framesProduced();
        lastPublishMs = juce::Time::getMillisecondCounter();
        const std::lock_guard<std::mutex> lock (resultLock);
        result = std::move (res);
        ++resultVersion;
    }

    void KeyEngine::runFileJob()
    {
        Reader read;
        double rate, seconds;
        juce::String name;
        {
            const std::lock_guard<std::mutex> lock (jobLock);
            read = std::move (jobReader);
            rate = jobRate;
            seconds = jobSeconds;
            name = jobName;
            jobPending = false;
        }
        if (! read || rate <= 1000.0)
        {
            progress.store (-1.0f);
            return;
        }

        sourceNow.store (Source::file);
        analyzerRate = rate;
        analyzer.prepare (rate, maxFileSeconds);
        const double total = juce::jmax (1.0, seconds * rate);
        double done = 0.0;
        std::vector<float> chunk (1 << 15);
        while (! threadShouldExit())
        {
            {
                const std::lock_guard<std::mutex> lock (jobLock);
                if (jobPending)
                    break;   // neue Datei: diese abbrechen
            }
            const int got = read (chunk.data(), (int) chunk.size());
            if (got <= 0)
                break;
            analyzer.push (chunk.data(), got);
            done += got;
            progress.store ((float) juce::jlimit (0.0, 1.0, done / total));
        }
        discardFifo();   // was live inzwischen kam, gehört nicht zur Datei
        captured.store (analyzer.capturedSeconds());
        {
            const std::lock_guard<std::mutex> lock (resultLock);
            currentName = name;
        }
        publish();
        progress.store (-1.0f);
    }
}
