#include "PbPlugin.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include "KeyEngine.h"
#include "FhKeyLink.h"
#include "KeySynth.h"
#include "ProEditor.h"

using namespace juce;

/** FH Key Finder: hört mit (oder liest eine Audiodatei) und erkennt Tonart, Stimmung und Tempo.
    Das Audio läuft unverändert durch (bitgleich, keine Latenz). */
class KeyFinderProcessor : public pb::Processor, private Timer
{
public:
    KeyFinderProcessor() : pb::Processor (createLayout())
    {
        listen = params.getRawParameterValue ("listen");
        sync = params.getRawParameterValue ("sync");
        range = params.getRawParameterValue ("range");
        autoSync = params.getRawParameterValue ("autosync");
        formats.registerBasicFormats();
        demo = SystemStats::getEnvironmentVariable ("PB_DEMO", {}).isNotEmpty();
        if (! demo)
            startTimerHz (5);   // Auto-Sync auch bei geschlossenem Fenster
    }

    ~KeyFinderProcessor() override   { stopTimer(); }

    static pb::Layout createLayout()
    {
        pb::Layout layout;
        layout.add (pb::boolParam ("listen", "param.listen", true));
        layout.add (pb::boolParam ("sync", "param.sync", true));
        layout.add (pb::choiceParam ("range", "param.range", { "choice.range.30", "choice.range.60", "choice.range.120",
                                                               "choice.range.300", "choice.range.600" }, 2));
        layout.add (pb::boolParam ("autosync", "param.autosync", false));
        return layout;
    }

    static double rangeSeconds (int index)
    {
        static constexpr double s[] { 30.0, 60.0, 120.0, 300.0, 600.0 };
        return s[jlimit (0, 4, index)];
    }

    StringArray getEditorParameters() const override { return {}; }   // eigener Editor (createEditor)
    Colour getPluginColour() const override           { return keyui::accent().dark; }
    bool showsLatency() const override                { return false; }   // immer 0 ms: Chip im Kopf weglassen

    AudioProcessorEditor* createEditor() override
    {
        if (demo)
        {
            // Editor-Bild ohne Host: ein Demo-Song (a-Moll, moduliert nach h-Moll, +12 Cent, 120 BPM) als "Datei"
            demoEngine = std::make_unique<keyfind::KeyEngine>();
            const auto view = SystemStats::getEnvironmentVariable ("PB_DEMO_VIEW", {});
            if (view != "empty")
            {
                auto song = std::make_shared<std::vector<float>> (demoSong());
                auto pos = std::make_shared<size_t> (0);
                demoEngine->analyseSource ([song, pos] (float* dst, int max)
                {
                    const auto n = jmin ((size_t) max, song->size() - *pos);
                    std::copy (song->begin() + (std::ptrdiff_t) *pos, song->begin() + (std::ptrdiff_t) (*pos + n), dst);
                    *pos += n;
                    return (int) n;
                }, 48000.0, (double) song->size() / 48000.0, "demo-song.wav");
            }
            return new keyui::Editor (*this, *demoEngine, true);
        }
        return new keyui::Editor (*this, engine, false);
    }

    void prepareDsp (double rate, int, int) override
    {
        engine.prepare (rate);
        lastRange = -1;
    }

    void processDsp (AudioBuffer<float>& buffer) override
    {
        const int r = (int) range->load();
        if (r != lastRange)
        {
            lastRange = r;
            engine.setRange (rangeSeconds (r));
        }

        bool playing = true;   // ohne Transport-Info (manche Hosts): immer als "spielt" werten
        if (auto* head = getPlayHead())
            if (const auto pos = head->getPosition(); pos.hasValue())
                playing = pos->getIsPlaying();
        hostPlaying.store (playing);

        const bool capture = listen->load() > 0.5f && (sync->load() < 0.5f || playing);
        engine.process (buffer, capture);   // nur lesen: Ausgang bitgleich
    }

    /** Datei an die Analyse geben (Message-Thread). false = nicht lesbar. */
    bool analyseFile (keyfind::KeyEngine& target, const File& file)
    {
        std::shared_ptr<AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->sampleRate <= 1000.0 || reader->lengthInSamples <= 0)
            return false;
        auto pos = std::make_shared<int64> (0);
        auto temp = std::make_shared<AudioBuffer<float>> (jlimit (1, 2, (int) reader->numChannels), 1 << 15);
        target.analyseSource ([reader, pos, temp] (float* mono, int max)
        {
            const int n = (int) jmin ((int64) jmin (max, temp->getNumSamples()), reader->lengthInSamples - *pos);
            if (n <= 0)
                return 0;
            reader->read (temp.get(), 0, n, *pos, true, temp->getNumChannels() > 1);
            const auto* l = temp->getReadPointer (0);
            const auto* r = temp->getReadPointer (temp->getNumChannels() - 1);
            for (int i = 0; i < n; ++i)
                mono[i] = 0.5f * (l[i] + r[i]);
            *pos += n;
            return n;
        }, reader->sampleRate, (double) reader->lengthInSamples / reader->sampleRate, file.getFileName());
        return true;
    }

    String fileFilter() const    { return formats.getWildcardForAllFormats(); }
    bool canRead (const String& path) const
    {
        const auto ext = File (path).getFileExtension();
        return ext.isNotEmpty() && formats.getWildcardForAllFormats().containsIgnoreCase ("*" + ext);
    }

    bool isHostPlaying() const   { return hostPlaying.load(); }

    /** Tonart an andere Faderhaus-Plugins geben (FH Key Link, Message-Thread). Im Demo-Modus nichts schreiben. */
    bool publishKey (const keyfind::Result& r, bool automatic)
    {
        if (! r.valid || r.key < 0 || demo)
            return false;
        return fh::keylink::publish (keyfind::tonicOf (r.key), keyfind::isMinor (r.key) ? fh::keylink::minor : fh::keylink::major,
                                     r.tuningCents, r.confidence, "FH Key Finder",
                                     automatic ? (uint32_t) fh::keylink::automatic : 0u) != 0;
    }

    bool detailsOpen = false;   // Editor: Bereich "Details" aufgeklappt (für die Sitzung)

    keyfind::KeyEngine engine;

private:
    /** Auto-Sync: eine neue Tonart, die mindestens 4 s lang mit genug Sicherheit stabil bleibt, wird veröffentlicht. */
    void timerCallback() override
    {
        const bool on = autoSync->load() > 0.5f;
        if (! on)
        {
            lastAutoKey = candidateKey = -1;
            return;
        }
        engine.latest (autoRes, autoVersion);
        const int key = autoRes.valid && autoRes.confidence >= 0.35f ? autoRes.key : -1;
        const auto now = Time::getMillisecondCounter();
        if (key != candidateKey)
        {
            candidateKey = key;
            candidateSince = now;
            return;
        }
        if (key >= 0 && key != lastAutoKey && now - candidateSince >= 4000u && publishKey (autoRes, true))
            lastAutoKey = key;
    }

    static std::vector<float> demoSong()
    {
        using namespace keysynth;
        Options o;
        o.cents = 12.0;
        o.drums = true;
        o.bpm = 120.0;
        o.chordSeconds = 2.0;
        // a-Moll: i iv V i | i VII VI V (40 s), dann h-Moll: i iv V i (24 s)
        std::vector<Chord> a1 { min (9), min (2), maj (4), min (9) }, a2 { min (9), maj (7), maj (5), maj (4) };
        std::vector<Chord> b1 { min (11), min (4), maj (6), min (11) }, b2 { min (11), maj (9), maj (7), dom7 (6) };
        auto x = progression (a1, 3, o);
        x = progression (a2, 2, o, 24.0, std::move (x));
        x = progression (b1, 2, o, 40.0, std::move (x));
        x = progression (b2, 1, o, 56.0, std::move (x));
        return x;
    }

    std::atomic<float>* listen = nullptr;
    std::atomic<float>* sync = nullptr;
    std::atomic<float>* range = nullptr;
    std::atomic<float>* autoSync = nullptr;
    bool demo = false;
    keyfind::Result autoRes;
    juce::uint32 autoVersion = 0, candidateSince = 0;
    int candidateKey = -1, lastAutoKey = -1;
    std::atomic<bool> hostPlaying { false };
    int lastRange = -1;
    AudioFormatManager formats;
    std::unique_ptr<keyfind::KeyEngine> demoEngine;
};

namespace keyui
{
    bool loadFile (pb::Processor& p, keyfind::KeyEngine& e, const File& f)   { return static_cast<KeyFinderProcessor&> (p).analyseFile (e, f); }
    bool canRead (pb::Processor& p, const String& path)                      { return static_cast<KeyFinderProcessor&> (p).canRead (path); }
    String fileFilter (pb::Processor& p)                                     { return static_cast<KeyFinderProcessor&> (p).fileFilter(); }
    bool hostPlaying (pb::Processor& p)                                      { return static_cast<KeyFinderProcessor&> (p).isHostPlaying(); }
    double rangeSeconds (int index)                                          { return KeyFinderProcessor::rangeSeconds (index); }
    bool publishKey (pb::Processor& p, const keyfind::Result& r)             { return static_cast<KeyFinderProcessor&> (p).publishKey (r, false); }
    bool& detailsOpen (pb::Processor& p)                                     { return static_cast<KeyFinderProcessor&> (p).detailsOpen; }
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new KeyFinderProcessor(); }
