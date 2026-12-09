#pragma once

// FH Key Finder im Look der FH Profi-Linie (kit/FhPro.h). Inhalt 960 x 520 Design-Pixel, zwei Ansichten:
//
//   Einfach (Standard)   links großer Hören-Knopf + Transport folgen; rechts die Tonart groß mit kleiner Sicherheit,
//                        darunter Camelot / Open Key / Parallele; Klaviatur mit Tonleiter; "Sync" (Tonart an andere
//                        Faderhaus-Plugins, FH Key Link) + Auto-Sync; unten Datei / Kopieren / Verwerfen / Details
//   Details offen        links dieselbe Ansicht schmal; rechts Quintenzirkel + Chroma, Kandidaten, Zeitleiste der
//                        Tonartwechsel, Stimmung / Tempo und der ausgewertete Abschnitt
//   Datei                ins Fenster ziehen (Überlagerung beim Ziehen)

#include "FhPro.h"
#include "FhKeyLink.h"
#include "KeyEngine.h"

namespace keyui
{
    namespace pro = pb::pro;
    using juce::Colour;
    using juce::Point;
    using juce::Rectangle;
    using juce::String;

    // Plugin.cpp
    bool loadFile (pb::Processor&, keyfind::KeyEngine&, const juce::File&);
    bool canRead (pb::Processor&, const String& path);
    String fileFilter (pb::Processor&);
    bool hostPlaying (pb::Processor&);
    double rangeSeconds (int index);
    bool publishKey (pb::Processor&, const keyfind::Result&);
    bool& detailsOpen (pb::Processor&);

    /** Akzent FH Key Finder: Jade (OKLCH L 0,80 / C 0,135 / Farbton 165, Lücke zwischen Spectral 150 und Filter 2 180).
        Dunkel #58D9A8, hell #1B8864 (3,8 : 1 auf #ECEEF1), Schrift hell #1C7B5A (4,5 : 1 auf #ECEEF1). */
    inline pro::Accent accent()   { return { Colour (0xff58d9a8), Colour (0xff1b8864), Colour (0xff1c7b5a) }; }

    //==============================================================================
    inline String keyName (int k)        { return k < 0 ? String::fromUTF8 ("\xe2\x80\x93") : pb::tr ("key." + String (k)); }
    inline String keyShort (int k)       { return k < 0 ? String::fromUTF8 ("\xe2\x80\x93") : pb::tr ("keyshort." + String (k)); }
    inline bool isBlack (int pc)         { pc = ((pc % 12) + 12) % 12; return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }
    inline String noteLabel (int pc, bool flats)
    {
        pc = ((pc % 12) + 12) % 12;
        return flats && isBlack (pc) ? pb::tr ("noteflat." + String (pc)) : pb::tr ("note." + String (pc));
    }
    inline String scaleText (int key, const String& separator = " ")
    {
        if (key < 0)
            return {};
        juce::StringArray parts;
        for (int pc : keyfind::scaleOf (key))
            parts.add (noteLabel (pc, keyfind::usesFlats (key)));
        return parts.joinIntoString (separator);
    }
    inline String timeText (double seconds)
    {
        const int s = juce::jmax (0, (int) std::floor (seconds + 0.5));
        return String (s / 60) + ":" + String (s % 60).paddedLeft ('0', 2);
    }
    inline String centsText (float cents)
    {
        const int c = juce::roundToInt (cents);
        return (c > 0 ? "+" : c < 0 ? pro::fmt::realMinus ("-") : String()) + String (std::abs (c)) + " ct";
    }
    inline void caption (juce::Graphics& g, const String& keyText, float x, float y, const pro::Look& look, float w = 200.0f)
    {
        const auto f = pro::font (10.0f, pro::Weight::bold, 0.14f);
        pro::drawText (g, pro::upper (keyText), { x, y, w, 12.0f }, f, look.tokens().muted, juce::Justification::centredLeft);
    }

    /** Was alle Anzeigen zeigen (Editor füllt es im Takt). */
    struct State
    {
        keyfind::Result res;
        keyfind::KeyEngine::Source source = keyfind::KeyEngine::Source::none;
        String fileName, error;
        double captured = 0.0;
        bool capturing = false, listenOn = false, syncOn = false, playing = false, autoSyncOn = false;
        int linkedKey = -1;            // was FH Key Link gerade enthält (Tonart-Index 0..23, -1 = nichts)
        bool linkedAuto = false;
        float progress = -1.0f, pulse = 0.0f;
        int rangeIndex = 2, errorTicks = 0;

        bool hasKey() const    { return res.valid && res.key >= 0; }
        String status() const
        {
            if (error.isNotEmpty())                                 return error;
            if (progress >= 0.0f)                                   return pb::tr ("label.reading") + " " + String (juce::roundToInt (progress * 100.0f)) + " %";
            if (source == keyfind::KeyEngine::Source::file)         return fileName.length() > 26 ? fileName.substring (0, 24) + String::fromUTF8 ("\xe2\x80\xa6") : fileName;
            if (capturing)                                          return pb::tr ("label.listening") + " " + timeText (captured);
            if (! listenOn)                                         return pb::tr ("label.paused");
            if (syncOn && ! playing)                                return pb::tr ("label.waitplay");
            return pb::tr ("label.nothing");
        }
    };

    //==============================================================================
    /** Ergebnis-Tafel: Tonart groß, kleine Sicherheit, darunter Camelot / Open Key / Parallele.
        Breit (einfache Ansicht) oder schmal (neben den Details) - richtet sich nach der Breite. */
    class KeyPanel : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit KeyPanel (const State& s) : state (s)   { setTooltip (pb::tr ("tip.result")); }

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto area = getLocalBounds().toFloat();
            const bool wide = area.getWidth() > 450.0f;
            pro::drawPanel (g, area, look, 12.0f);
            caption (g, pb::tr ("label.key"), 16.0f, 15.0f, look);

            const auto status = state.status();
            const auto cb = pro::chipBounds ({ 0.0f, 0.0f }, status, pro::ChipStyle::plain, 22.0f);
            const auto chip = pro::drawChip (g, { area.getRight() - cb.getWidth() - 10.0f, 10.0f }, status, look, pro::ChipStyle::plain, 22.0f);
            if (state.capturing && state.error.isEmpty() && state.progress < 0.0f)
            {
                g.setColour (look.acc().withAlpha (0.55f + 0.45f * state.pulse));
                g.fillEllipse (Rectangle<float> (6.0f, 6.0f).withCentre ({ chip.getX() - 8.0f, chip.getCentreY() }));
            }

            const auto& r = state.res;
            const float keySize = wide ? 66.0f : 40.0f;
            const float keyY = wide ? 40.0f : 36.0f, keyH = wide ? 80.0f : 50.0f;
            if (! state.hasKey())
            {
                const bool soon = state.capturing || (state.res.seconds > 0.0 && state.source == keyfind::KeyEngine::Source::live);
                pro::drawText (g, String::fromUTF8 ("\xe2\x80\x93"), { 16.0f, keyY, 100.0f, keyH }, pro::font (keySize * 0.8f, pro::Weight::bold),
                               T.faint, juce::Justification::centredLeft);
                g.setColour (T.muted);
                g.setFont (pro::font (13.0f, pro::Weight::semiBold));
                g.drawFittedText (pb::tr (soon ? "label.toolittle" : "label.nothing2"),
                                  juce::Rectangle<int> (16, (int) (keyY + keyH + 6.0f), (int) area.getWidth() - 32, 60),
                                  juce::Justification::topLeft, 3, 1.0f);
                return;
            }

            const auto keyFont = pro::font (keySize, pro::Weight::bold);
            const auto name = keyName (r.key);
            pro::drawText (g, name, { 15.0f, keyY, area.getWidth() - 30.0f, keyH }, keyFont, look.accText(), juce::Justification::centredLeft);

            // Sicherheit: klein - Prozent + feiner Balken (breit: neben der Tonart, schmal: darunter)
            const auto pf = pro::font (11.5f, pro::Weight::bold, 0.0f, true);
            const auto pct = pro::fmt::percent (r.confidence * 100.0f);
            Rectangle<float> conf;
            if (wide)
            {
                const float x = juce::jmin (area.getRight() - 150.0f, 15.0f + pro::textWidth (keyFont, name) + 22.0f);
                conf = { x, keyY + keyH * 0.5f - 2.0f, 130.0f, 22.0f };
            }
            else
                conf = { 16.0f, keyY + keyH + 16.0f, area.getWidth() - 32.0f, 22.0f };
            caption (g, pb::tr ("label.confidence"), conf.getX(), conf.getY() - 12.0f, look, conf.getWidth());
            const auto bar = Rectangle<float> (conf.getX(), conf.getCentreY() - 1.5f, conf.getWidth() - 46.0f, 3.0f);
            g.setColour (T.track);
            g.fillRoundedRectangle (bar, 1.5f);
            g.setColour (look.acc());
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, r.confidence)), 1.5f);
            pro::drawText (g, pct, { bar.getRight() + 6.0f, conf.getY(), 40.0f, conf.getHeight() }, pf, T.muted, juce::Justification::centredRight);

            // Camelot, Open Key, Parallele: klein
            const std::pair<String, String> items[] { { pb::tr ("label.camelot"), keyfind::camelot (r.key) },
                                                      { pb::tr ("label.openkey"), keyfind::openKey (r.key) },
                                                      { pb::tr ("label.relative"), keyName (keyfind::relativeKey (r.key)) } };
            const auto vf = pro::font (wide ? 17.0f : 14.0f, pro::Weight::bold);
            if (wide)
            {
                float x = 16.0f;
                const float y = keyY + keyH + 14.0f;
                for (int i = 0; i < 3; ++i)
                {
                    caption (g, items[i].first, x, y, look);
                    const float w = juce::jmax (pro::textWidth (vf, items[i].second),
                                                pro::textWidth (pro::font (10.0f, pro::Weight::bold, 0.14f), pro::upper (items[i].first)));
                    pro::drawText (g, items[i].second, { x, y + 14.0f, w + 4.0f, 24.0f }, vf, i == 0 ? look.accText() : T.text,
                                   juce::Justification::centredLeft);
                    x += w + 40.0f;
                }
            }
            else
            {
                float y = keyY + keyH + 48.0f;
                for (int i = 0; i < 3; ++i, y += 24.0f)
                {
                    caption (g, items[i].first, 16.0f, y + 5.0f, look, 90.0f);
                    pro::drawText (g, items[i].second, { 104.0f, y, area.getWidth() - 120.0f, 22.0f }, vf, i == 0 ? look.accText() : T.text,
                                   juce::Justification::centredLeft);
                }
            }
        }

    private:
        const State& state;
    };

    //==============================================================================
    /** Details: Stimmung und Tempo (Abschnitt-Pillen liegen rechts darüber). */
    class DetailInfo : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit DetailInfo (const State& s) : state (s)   { setTooltip (pb::tr ("tip.detailinfo")); }

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto area = getLocalBounds().toFloat();
            pro::drawPanel (g, area, look, 12.0f);
            const auto& r = state.res;
            const bool has = state.hasKey();
            const auto vf = pro::font (14.0f, pro::Weight::semiBold, 0.0f, true);
            const float cy = 18.0f;   // Zeile 1: Stimmung, Tempo - Zeile 2: Abschnitt (Pillen liegen darüber)
            const auto dash = String::fromUTF8 ("\xe2\x80\x93");
            caption (g, pb::tr ("label.tuning"), 16.0f, cy - 6.0f, look);
            caption (g, pb::tr ("label.range"), 16.0f, 40.0f, look, 76.0f);
            pro::drawText (g, has ? centsText (r.tuningCents) + String::fromUTF8 ("  \xc2\xb7  A4 = ") + pro::fmt::number (r.referenceA4(), 1) + " Hz" : dash,
                           { 96.0f, cy - 10.0f, 230.0f, 20.0f }, vf, has ? T.text : T.faint, juce::Justification::centredLeft);
            caption (g, pb::tr ("label.tempo"), 330.0f, cy - 6.0f, look);
            pro::drawText (g, has && r.bpm > 0.0f ? pro::fmt::number (r.bpm, 1) + " BPM" : dash,
                           { 400.0f, cy - 10.0f, 120.0f, 20.0f }, vf, has && r.bpm > 0.0f ? T.text : T.faint, juce::Justification::centredLeft);
        }

    private:
        const State& state;
    };

    //==============================================================================
    /** Quintenzirkel: außen Dur, innen Moll, Balken = Energie je Tonklasse, Band = leitereigene Töne. */
    class FifthsWheel : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit FifthsWheel (const State& s) : state (s)   { setTooltip (pb::tr ("tip.wheel")); }

        static juce::Path sector (Point<float> c, float r0, float r1, float a0Deg, float a1Deg)
        {
            const float a0 = juce::degreesToRadians (a0Deg), a1 = juce::degreesToRadians (a1Deg);
            juce::Path p;
            p.addCentredArc (c.x, c.y, r1, r1, 0.0f, a0, a1, true);
            p.addCentredArc (c.x, c.y, r0, r0, 0.0f, a1, a0, false);
            p.closeSubPath();
            return p;
        }

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto area = getLocalBounds().toFloat();
            pro::drawPanel (g, area, look, 12.0f);

            const Point<float> c (area.getCentreX(), area.getCentreY() + 2.0f);
            constexpr float rOut = 118.0f, rMid = 88.0f, rIn = 62.0f, rBar0 = 20.0f, rBar1 = 58.0f;
            const auto& r = state.res;
            const bool has = state.hasKey();
            const int key = has ? r.key : -1;
            const int second = has ? r.top (2)[1].key : -1;
            const int home = has ? (7 * keyfind::majorTonicOf (key)) % 12 : 0;   // Position der Dur-Tonart mit gleichen Vorzeichen

            for (int i = 0; i < 12; ++i)
            {
                const float a0 = i * 30.0f - 15.0f, a1 = i * 30.0f + 15.0f;
                const int major = keyfind::makeKey ((7 * i) % 12, false), minor = keyfind::relativeKey (major);
                const int d = ((i - home) % 12 + 12) % 12;
                const bool inKey = has && (d <= 5 || d == 11);   // eine Quinte darunter bis fünf darüber
                for (int ring = 0; ring < 2; ++ring)
                {
                    const int k = ring == 0 ? major : minor;
                    const auto p = sector (c, ring == 0 ? rMid : rIn, ring == 0 ? rOut : rMid, a0, a1);
                    g.setColour (k == key ? look.acc() : inKey ? look.A (look.dark ? 0.16f : 0.13f) : T.ctrl);
                    g.fillPath (p);
                    if (k == second)
                    {
                        g.setColour (look.A (0.9f));
                        g.strokePath (sector (c, (ring == 0 ? rMid : rIn) + 1.5f, (ring == 0 ? rOut : rMid) - 1.5f, a0 + 0.8f, a1 - 0.8f),
                                      juce::PathStrokeType (1.5f));
                    }
                    const float mid = juce::degreesToRadians (i * 30.0f);
                    const float lr = ring == 0 ? (rMid + rOut) * 0.5f : (rIn + rMid) * 0.5f;
                    const Point<float> lp (c.x + lr * std::sin (mid), c.y - lr * std::cos (mid));
                    const auto f = ring == 0 ? pro::font (13.0f, pro::Weight::bold) : pro::font (11.0f, pro::Weight::semiBold);
                    const Colour col = k == key ? T.bgBottom : ring == 0 ? (inKey ? T.text : T.muted) : (inKey ? T.text.withAlpha (0.85f) : T.faint);
                    pro::drawText (g, keyShort (k), Rectangle<float> (40.0f, 16.0f).withCentre (lp), f, col);
                }
            }
            // Trennlinien
            g.setColour (T.line2);
            for (float rr : { rIn, rMid, rOut })
                g.drawEllipse (Rectangle<float> (rr * 2.0f, rr * 2.0f).withCentre (c), 1.0f);
            for (int i = 0; i < 12; ++i)
            {
                const float a = juce::degreesToRadians (i * 30.0f - 15.0f);
                g.drawLine (c.x + rIn * std::sin (a), c.y - rIn * std::cos (a), c.x + rOut * std::sin (a), c.y - rOut * std::cos (a), 1.0f);
            }

            // Chroma-Balken (Tonklasse pc liegt bei Position 7·pc mod 12, unter ihrem Dur-Namen)
            g.setColour (T.line);
            g.drawEllipse (Rectangle<float> (rBar1 * 2.0f, rBar1 * 2.0f).withCentre (c).reduced (2.0f), 1.0f);
            if (has)
            {
                const auto scale = keyfind::scaleOf (key);
                for (int pc = 0; pc < 12; ++pc)
                {
                    const int i = (7 * pc) % 12;
                    const float v = juce::jlimit (0.0f, 1.0f, r.chroma[(size_t) pc]);
                    if (v <= 0.01f)
                        continue;
                    const bool inScale = std::find (scale.begin(), scale.end(), pc) != scale.end();
                    const auto p = sector (c, rBar0, rBar0 + (rBar1 - 4.0f - rBar0) * v, i * 30.0f - 10.0f, i * 30.0f + 10.0f);
                    g.setColour (pc == keyfind::tonicOf (key) ? look.lineColour() : inScale ? look.A (0.6f) : T.faint.withAlpha (0.6f));
                    g.fillPath (p);
                }
            }
            g.setColour (T.ctrlHi);
            g.fillEllipse (Rectangle<float> (rBar0 * 2.0f - 6.0f, rBar0 * 2.0f - 6.0f).withCentre (c));
            if (has)
                pro::drawText (g, keyfind::camelot (key), Rectangle<float> (40.0f, 18.0f).withCentre (c),
                               pro::font (12.0f, pro::Weight::bold, 0.0f, true), look.accText());
        }

    private:
        const State& state;
    };

    //==============================================================================
    /** Die fünf wahrscheinlichsten Tonarten. */
    class CandidateList : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit CandidateList (const State& s) : state (s)   { setTooltip (pb::tr ("tip.candidates")); }

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto area = getLocalBounds().toFloat();
            pro::drawPanel (g, area, look, 12.0f);
            caption (g, pb::tr ("label.candidates"), 16.0f, 15.0f, look);
            if (! state.hasKey())
            {
                for (int i = 0; i < 5; ++i)   // leere Zeilen
                {
                    g.setColour (T.track.withMultipliedAlpha (0.6f));
                    g.fillRoundedRectangle ({ 34.0f, 42.0f + i * 43.0f + 25.0f, area.getWidth() - 50.0f, 4.0f }, 2.0f);
                }
                return;
            }

            const auto top = state.res.top (5);
            float y = 42.0f;
            for (size_t i = 0; i < top.size(); ++i, y += 43.0f)
            {
                const auto& c = top[i];
                const bool first = i == 0;
                pro::drawText (g, String ((int) i + 1), { 16.0f, y, 14.0f, 20.0f }, pro::font (11.0f, pro::Weight::bold, 0.0f, true), T.faint,
                               juce::Justification::centredLeft);
                pro::drawText (g, keyName (c.key), { 34.0f, y, 150.0f, 20.0f }, pro::font (15.0f, pro::Weight::bold),
                               first ? look.accText() : T.text, juce::Justification::centredLeft);
                const auto cam = keyfind::camelot (c.key) + String::fromUTF8 (" \xc2\xb7 ") + keyfind::openKey (c.key);
                pro::drawText (g, cam, { 172.0f, y, 80.0f, 20.0f }, pro::font (11.5f, pro::Weight::semiBold, 0.0f, true), T.muted,
                               juce::Justification::centredLeft);
                pro::drawText (g, pro::fmt::percent (c.probability * 100.0f), { area.getRight() - 72.0f, y, 56.0f, 20.0f },
                               pro::font (13.0f, pro::Weight::bold, 0.0f, true), first ? T.text : T.muted, juce::Justification::centredRight);
                const auto bar = Rectangle<float> (34.0f, y + 25.0f, area.getWidth() - 50.0f, 4.0f);
                g.setColour (T.track);
                g.fillRoundedRectangle (bar, 2.0f);
                g.setColour (first ? look.acc() : look.A (0.45f));
                g.fillRoundedRectangle (bar.withWidth (juce::jmax (4.0f, bar.getWidth() * juce::jlimit (0.0f, 1.0f, c.probability))), 2.0f);
            }
        }

    private:
        const State& state;
    };

    //==============================================================================
    /** Zeitleiste: Tonart je Abschnitt über den ausgewerteten Bereich. */
    class Timeline : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit Timeline (const State& s) : state (s)   { setTooltip (pb::tr ("tip.timeline")); }

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto area = getLocalBounds().toFloat();
            pro::drawPanel (g, area, look, 12.0f);
            caption (g, pb::tr ("label.timeline"), 16.0f, 13.0f, look);

            const auto& r = state.res;
            const double len = r.rangeEnd - r.rangeStart;
            String info;
            if (state.source == keyfind::KeyEngine::Source::file && len > 0.0)
                info = pb::tr ("label.whole") + String::fromUTF8 (" \xc2\xb7 ") + timeText (len);
            else if (state.source == keyfind::KeyEngine::Source::live)
                info = pb::tr ("label.last") + " " + pb::tr ("choice.range." + String ((int) rangeSeconds (state.rangeIndex)))
                       + String::fromUTF8 (" \xc2\xb7 ") + timeText (len);
            if (info.isNotEmpty())
                pro::drawText (g, info, { area.getRight() - 316.0f, 11.0f, 300.0f, 14.0f }, pro::font (11.5f, pro::Weight::semiBold, 0.0f, true),
                               T.muted, juce::Justification::centredRight);

            const auto bars = Rectangle<float> (16.0f, 32.0f, area.getWidth() - 32.0f, 32.0f);
            g.setColour (T.ctrl);
            g.fillRoundedRectangle (bars, 6.0f);
            if (! state.hasKey() || len <= 0.0 || r.timeline.empty())
                return;

            const auto xOf = [&] (double t) { return bars.getX() + (float) ((t - r.rangeStart) / len) * bars.getWidth(); };
            {
                juce::Graphics::ScopedSaveState save (g);
                juce::Path clip;
                clip.addRoundedRectangle (bars, 6.0f);
                g.reduceClipRegion (clip);
                for (const auto& s : r.timeline)
                {
                    const float x0 = xOf (s.start), x1 = xOf (s.end);
                    const auto box = Rectangle<float> (x0, bars.getY(), juce::jmax (1.0f, x1 - x0), bars.getHeight());
                    const bool main = s.key == r.key;
                    g.setColour (main ? look.acc() : look.A (look.dark ? 0.28f : 0.22f));
                    g.fillRect (box.reduced (0.5f, 0.0f));
                    const auto name = keyName (s.key);
                    const auto f = pro::font (12.0f, pro::Weight::bold);
                    const auto label = pro::textWidth (f, name) + 12.0f < box.getWidth() ? name
                                     : pro::textWidth (f, keyShort (s.key)) + 8.0f < box.getWidth() ? keyShort (s.key) : String();
                    if (label.isNotEmpty())
                        pro::drawText (g, label, box, f, main ? T.bgBottom : T.text);
                }
            }

            // Zeitmarken
            const double steps[] { 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0 };
            double step = 600.0;
            for (auto s : steps)
                if (len / s <= 8.0) { step = s; break; }
            const auto tf = pro::font (10.0f, pro::Weight::semiBold, 0.0f, true);
            for (double t = 0.0; t <= len + 0.01; t += step)
            {
                const float x = xOf (r.rangeStart + t);
                g.setColour (T.tick);
                g.fillRect (Rectangle<float> (x - 0.5f, bars.getBottom() + 3.0f, 1.0f, 4.0f));
                const auto text = state.source == keyfind::KeyEngine::Source::file ? timeText (t)
                                                                                   : pro::fmt::realMinus ("-") + timeText (len - t);
                pro::drawText (g, text, { juce::jlimit (bars.getX(), bars.getRight() - 40.0f, x - 20.0f), bars.getBottom() + 8.0f, 40.0f, 12.0f },
                               tf, T.faint, x < bars.getX() + 20.0f ? juce::Justification::centredLeft : juce::Justification::centred);
            }
        }

    private:
        const State& state;
    };

    //==============================================================================
    /** Zwei Oktaven ab C: leitereigene Töne in Akzent, Grundton markiert; darunter die Tonleiter als Text. */
    class Keyboard : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit Keyboard (const State& s) : state (s)   { setTooltip (pb::tr ("tip.keyboard")); }
        void paint (juce::Graphics& g) override
        {
            // passt sich der Größe an: 14 weiße Tasten über die Breite, darunter 30 px für die Tonleiter als Text
            const float whiteW = (float) getWidth() / 14.0f, whiteH = (float) getHeight() - 30.0f;
            const float blackW = whiteW * 0.6f, blackH = whiteH * 0.6f;
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const bool has = state.hasKey();
            const int key = has ? state.res.key : -1;
            const auto scale = has ? keyfind::scaleOf (key) : std::array<int, 7> {};
            const auto inScale = [&] (int pc) { return has && std::find (scale.begin(), scale.end(), pc) != scale.end(); };
            const bool flats = has && keyfind::usesFlats (key);
            static constexpr int whitePc[] { 0, 2, 4, 5, 7, 9, 11 };

            const Colour whiteFill = look.dark ? Colour (0xff2a2e34) : juce::Colours::white;
            const Colour blackFill = look.dark ? Colour (0xff0c0d0f) : Colour (0xff2a2e34);
            for (int o = 0; o < 2; ++o)
                for (int w = 0; w < 7; ++w)
                {
                    const int pc = whitePc[w];
                    const auto r = Rectangle<float> ((o * 7 + w) * whiteW, 0.0f, whiteW - 2.0f, whiteH);
                    g.setColour (whiteFill);
                    g.fillRoundedRectangle (r, 3.0f);
                    if (inScale (pc))
                    {
                        g.setColour (pc == keyfind::tonicOf (key) ? look.acc() : look.A (look.dark ? 0.45f : 0.35f));
                        g.fillRoundedRectangle (r.withTrimmedTop (whiteH * 0.45f), 3.0f);
                        pro::drawText (g, noteLabel (pc, flats), { r.getX(), whiteH - 18.0f, r.getWidth(), 14.0f },
                                       pro::font (whiteW < 24.0f ? 9.0f : 10.5f, pro::Weight::bold), pc == keyfind::tonicOf (key) ? T.bgBottom : T.text);
                    }
                    g.setColour (T.line2);
                    g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
                }
            for (int o = 0; o < 2; ++o)
                for (int w = 0; w < 7; ++w)
                {
                    if (w == 2 || w == 6)
                        continue;
                    const int pc = whitePc[w] + 1;
                    const auto r = Rectangle<float> ((o * 7 + w + 1) * whiteW - 1.0f - blackW * 0.5f, 0.0f, blackW, blackH);
                    g.setColour (blackFill);
                    g.fillRoundedRectangle (r, 2.5f);
                    if (inScale (pc))
                    {
                        g.setColour (pc == keyfind::tonicOf (key) ? look.acc() : look.A (0.8f));
                        g.fillRoundedRectangle (r.reduced (2.0f).withTrimmedTop (blackH * 0.35f), 2.0f);
                    }
                }

            // Tonleiter als Text
            caption (g, pb::tr ("label.scale"), 0.0f, whiteH + 12.0f, look);
            const auto cf = pro::font (10.0f, pro::Weight::bold, 0.14f);
            const float x0 = pro::textWidth (cf, pro::upper (pb::tr ("label.scale"))) + 12.0f;
            pro::drawText (g, has ? scaleText (key, String::fromUTF8 ("  ")) : String::fromUTF8 ("\xe2\x80\x93"),
                           { x0, whiteH + 8.0f, (float) getWidth() - x0, 20.0f }, pro::font (whiteW < 24.0f ? 12.5f : 14.0f, pro::Weight::bold), has ? T.text : T.faint,
                           juce::Justification::centredLeft);
        }

    private:
        const State& state;
    };

    //==============================================================================
    /** Hören: runder Knopf am Bool-Parameter "listen", leuchtet bei Aufnahme. */
    class ListenButton : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        ListenButton (juce::AudioProcessorValueTreeState& p, const State& s) : param (p, "listen"), state (s)
        {
            setTooltip (pb::tr ("tip.listen"));
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
        }

        /** Kreis passt sich der Größe an; darunter Beschriftung und Aufnahmedauer (48 px). */
        Point<float> centre() const   { return { getWidth() * 0.5f, radius() + 9.0f }; }
        float radius() const          { return juce::jmax (16.0f, juce::jmin ((float) getWidth(), (float) getHeight() - 48.0f) * 0.5f - 9.0f); }

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const bool on = param.plain() > 0.5f;
            const auto c = centre();
            const float rad = radius();
            if (on)
            {
                const float glow = state.capturing ? 0.25f + 0.25f * state.pulse : 0.12f;
                g.setColour (look.A (glow));
                g.fillEllipse (Rectangle<float> (rad * 2.0f + 14.0f, rad * 2.0f + 14.0f).withCentre (c));
            }
            g.setColour (hover ? T.ctrlHi : T.ctrl);
            g.fillEllipse (Rectangle<float> (rad * 2.0f, rad * 2.0f).withCentre (c));
            g.setColour (on ? look.acc() : T.line2);
            g.drawEllipse (Rectangle<float> (rad * 2.0f, rad * 2.0f).withCentre (c).reduced (1.0f), on ? 2.5f : 1.5f);
            // Symbol: Punkt (Aufnahme), aus = Ring
            const float d = rad * 0.62f;
            const auto dot = Rectangle<float> (d, d).withCentre (c);
            if (on)
            {
                g.setColour (look.acc());
                g.fillEllipse (dot);
            }
            else
            {
                g.setColour (T.muted);
                g.drawEllipse (dot.reduced (1.0f), juce::jmax (2.0f, rad * 0.06f));
            }
            const float y = c.y + rad + 12.0f;
            pro::drawText (g, pro::upper (pb::tr ("label.listen")), { 0.0f, y, (float) getWidth(), 12.0f },
                           pro::font (rad > 50.0f ? 12.0f : 10.0f, pro::Weight::bold, 0.14f), on ? look.accText() : T.muted);
            pro::drawText (g, state.source == keyfind::KeyEngine::Source::live || state.capturing ? timeText (state.captured) : keyName (-1),
                           { 0.0f, y + 15.0f, (float) getWidth(), 18.0f }, pro::font (rad > 50.0f ? 16.0f : 14.0f, pro::Weight::bold, 0.0f, true), T.text);
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (e.mouseWasClicked() && e.position.getDistanceFrom (centre()) <= radius() + 4.0f)
                param.setOncePlain (param.plain() > 0.5f ? 0.0f : 1.0f);
        }
        void mouseEnter (const juce::MouseEvent&) override  { hover = true; repaint(); }
        void mouseExit (const juce::MouseEvent&) override   { hover = false; repaint(); }

    private:
        pro::ParamRef param;
        const State& state;
        bool hover = false;
    };

    //==============================================================================
    /** Text-Knopf (Datei laden, Kopieren, Verwerfen, Sync, Details). primary = gefüllt in Akzent. */
    class ActionButton : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        ActionButton (const String& textKey, const String& tipKey) : key (textKey)
        {
            setTooltip (pb::tr (tipKey));
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
        }
        std::function<void()> onClick;
        int flashTicks = 0;              // > 0: flashKey zeigen ("Kopiert", "Gesendet")
        String flashKey = "label.copied";
        bool enabled = true, primary = false;
        int chevron = 0;                 // 0 keins, 1 nach unten (aufklappen), -1 nach oben

        void setTextKey (const String& k)   { if (k != key) { key = k; repaint(); } }

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto r = getLocalBounds().toFloat().reduced (0.5f);
            const float rr = r.getHeight() * 0.5f;
            const bool fill = primary && enabled;
            if (fill)
            {
                g.setColour (hover ? look.acc().brighter (0.12f) : look.acc());
                g.fillRoundedRectangle (r, rr);
            }
            else
            {
                g.setColour (hover && enabled ? T.ctrlHi : T.ctrl);
                g.fillRoundedRectangle (r, rr);
                g.setColour (flashTicks > 0 || (primary && ! enabled) ? look.A (flashTicks > 0 ? 1.0f : 0.3f) : T.line2);
                g.drawRoundedRectangle (r, rr, 1.0f);
            }
            const auto text = flashTicks > 0 ? pb::tr (flashKey) : pb::tr (key);
            const auto f = pro::font (r.getHeight() > 30.0f ? 13.5f : 12.0f, pro::Weight::bold);
            const Colour col = fill ? T.bgBottom : ! enabled ? T.faint : flashTicks > 0 ? look.accText() : T.text;
            if (chevron == 0)
            {
                pro::drawText (g, text, r, f, col);
                return;
            }
            const float tw = pro::textWidth (f, text);
            const float x0 = r.getCentreX() - (tw + 16.0f) * 0.5f;
            pro::drawText (g, text, { x0, r.getY(), tw + 2.0f, r.getHeight() }, f, col, juce::Justification::centredLeft);
            juce::Path p;
            const float cx = x0 + tw + 11.0f, cy = r.getCentreY(), h = 2.5f * (float) chevron;
            p.startNewSubPath (cx - 4.0f, cy - h);
            p.lineTo (cx, cy + h);
            p.lineTo (cx + 4.0f, cy - h);
            g.setColour (col);
            g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (e.mouseWasClicked() && enabled && onClick)
                onClick();
        }
        void mouseEnter (const juce::MouseEvent&) override  { hover = true; repaint(); }
        void mouseExit (const juce::MouseEvent&) override   { hover = false; repaint(); }

    private:
        String key;
        bool hover = false;
    };

    //==============================================================================
    /** Trennlinie über der Knopfleiste, Beschriftung "Abschnitt", Stand von FH Key Link (nimmt keine Klicks). */
    struct Decor : juce::Component
    {
        explicit Decor (const State& s) : state (s)   { setInterceptsMouseClicks (false, false); }
        const State& state;
        float lineY = 452.0f;
        Rectangle<float> rangeCaption, linkText;   // leer = nicht zeigen

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            g.setColour (T.line);
            g.fillRect (Rectangle<float> (0.0f, lineY, (float) getWidth(), 1.0f));
            if (! rangeCaption.isEmpty())
                caption (g, pb::tr ("label.range"), rangeCaption.getX(), rangeCaption.getY(), look, rangeCaption.getWidth());
            if (! linkText.isEmpty())
            {
                const bool has = state.linkedKey >= 0;
                const auto text = has ? pb::tr ("label.linked") + " " + keyName (state.linkedKey)
                                            + (state.linkedAuto ? String::fromUTF8 (" \xc2\xb7 ") + pb::tr ("label.auto") : String())
                                      : pb::tr ("label.linkempty");
                pro::drawText (g, text, linkText.withHeight (16.0f), pro::font (12.0f, pro::Weight::semiBold), has ? T.text : T.muted,
                               juce::Justification::centredLeft);
                pro::drawText (g, pb::tr ("label.linkhint"), linkText.withTrimmedTop (17.0f).withHeight (14.0f), pro::font (11.0f, pro::Weight::semiBold),
                               T.faint, juce::Justification::centredLeft);
            }
        }
    };

    /** Überlagerung beim Ziehen einer Datei. */
    struct DropOverlay : juce::Component
    {
        DropOverlay()   { setInterceptsMouseClicks (false, false); }
        bool active = false;
        void paint (juce::Graphics& g) override
        {
            if (! active)
                return;
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto r = getLocalBounds().toFloat().reduced (10.0f);
            g.setColour (T.bgBottom.withAlpha (0.86f));
            g.fillRoundedRectangle (r, 14.0f);
            juce::Path p, dashed;
            p.addRoundedRectangle (r.reduced (1.0f), 14.0f);
            const float pattern[] { 10.0f, 7.0f };
            juce::PathStrokeType (2.0f).createDashedStroke (dashed, p, pattern, 2);
            g.setColour (look.acc());
            g.fillPath (dashed);
            pro::drawText (g, pb::tr ("label.drop"), r, pro::font (22.0f, pro::Weight::bold), look.accText());
        }
    };

    //==============================================================================
    class Editor : public pro::Editor, public juce::FileDragAndDropTarget
    {
    public:
        Editor (pb::Processor& p, keyfind::KeyEngine& e, bool demoMode)
            : pro::Editor (p, keyui::accent()), engine (e), demo (demoMode), decor (state),
              keyPanel (state), info (state), wheel (state), candidates (state), timeline (state), keyboard (state),
              listen (p.params, state), sync (p.params, "sync", "label.sync"), autoSync (p.params, "autosync", "label.autosync"),
              range (p.params, "range", 24, 9, 11.5f),
              shareKey ("label.share", "tip.share"), details ("label.details", "tip.details"),
              load ("label.load", "tip.load"), copyKey ("label.copykey", "tip.copykey"), copyScale ("label.copyscale", "tip.copyscale"),
              clear ("label.clear", "tip.clear"), listenParam (p.params, "listen"), syncParam (p.params, "sync"), rangeParam (p.params, "range"),
              autoSyncParam (p.params, "autosync")
        {
            content().addAndMakeVisible (decor);
            for (juce::Component* c : std::initializer_list<juce::Component*> { &keyPanel, &keyboard, &listen, &sync, &autoSync, &shareKey,
                                                                                 &details, &load, &copyKey, &copyScale, &clear })
                content().addAndMakeVisible (c);
            for (juce::Component* c : detailComponents())
                content().addChildComponent (c);
            content().addChildComponent (overlay);
            sync.setTooltip (pb::tr ("tip.sync"));
            autoSync.setTooltip (pb::tr ("tip.autosync"));
            range.setTooltipKey ("tip.range");

            shareKey.primary = true;
            shareKey.flashKey = "label.shared";
            shareKey.onClick = [this]
            {
                if (! state.hasKey())
                    return;
                if (demo || publishKey (getProcessor(), state.res))
                    shareKey.flashTicks = 45;
                if (demo)
                    state.linkedKey = state.res.key;
            };
            details.onClick = [this] { detailsOpen (getProcessor()) = ! detailsOpen (getProcessor()); layoutContent(); };
            load.onClick = [this] { chooseFile(); };
            copyKey.onClick = [this]
            {
                if (! state.hasKey()) return;
                const int k = state.res.key;
                const auto dot = String::fromUTF8 (" \xc2\xb7 ");
                juce::SystemClipboard::copyTextToClipboard (keyName (k) + dot + keyfind::camelot (k) + dot + keyfind::openKey (k) + dot + scaleText (k));
                copyKey.flashTicks = 45;
            };
            copyScale.onClick = [this]
            {
                if (! state.hasKey()) return;
                juce::SystemClipboard::copyTextToClipboard (scaleText (state.res.key));
                copyScale.flashTicks = 45;
            };
            clear.onClick = [this] { engine.clear(); state.res = {}; state.source = keyfind::KeyEngine::Source::none; repaintAll(); };

            setHintKey ("hint.main");
            hidePresetBar();
            if (demo)
            {
                state.playing = true;
                const auto view = juce::SystemStats::getEnvironmentVariable ("PB_DEMO_VIEW", {});
                if (view.contains ("details"))
                    detailsOpen (getProcessor()) = true;
            }
            layoutContent();
            tick();
            if (demo && state.hasKey())
                state.linkedKey = state.res.key;   // Bild: so sieht es nach "Sync" aus
        }

        bool isInterestedInFileDrag (const juce::StringArray& files) override
        {
            for (auto& f : files)
                if (canRead (getProcessor(), f))
                    return true;
            return false;
        }
        void fileDragEnter (const juce::StringArray&, int, int) override   { overlay.active = true; overlay.setVisible (true); overlay.repaint(); }
        void fileDragExit (const juce::StringArray&) override              { overlay.active = false; overlay.setVisible (false); }
        void filesDropped (const juce::StringArray& files, int, int) override
        {
            fileDragExit (files);
            for (auto& f : files)
                if (canRead (getProcessor(), f))
                {
                    analyse (juce::File (f));
                    return;
                }
        }

    protected:
        void layoutContent() override
        {
            hidePresetBar();
            const bool open = detailsOpen (getProcessor());
            for (auto* c : detailComponents())
                c->setVisible (open);
            details.setTextKey (open ? "label.lessdetails" : "label.details");
            details.chevron = open ? -1 : 1;
            details.repaint();

            decor.setBounds (0, 0, designW, contentH);
            overlay.setBounds (0, 0, designW, contentH);
            const auto ss = sync.preferredSize();
            const auto as = autoSync.preferredSize();
            constexpr int rowY = 468, rowH = 34;

            if (! open)
            {
                // einfach: links Hören groß, rechts die Tonart; Klaviatur + Sync darunter
                listen.setBounds (24, 34, 240, 250);
                sync.setBounds (144 - ss.x / 2, 316, ss.x, ss.y);
                keyPanel.setBounds (288, 20, 658, 226);
                keyboard.setBounds (300, 268, 392, 112);
                shareKey.setBounds (724, 268, 222, 40);
                autoSync.setBounds (726, 320, as.x, as.y);
                decor.linkText = { 726.0f, 354.0f, 220.0f, 32.0f };
                decor.rangeCaption = {};
                decor.lineY = 448.0f;

                const int bw = 128;
                load.setBounds (24, rowY, bw, rowH);
                copyKey.setBounds (24 + (bw + 8), rowY, bw, rowH);
                copyScale.setBounds (24 + 2 * (bw + 8), rowY, bw, rowH);
                clear.setBounds (24 + 3 * (bw + 8), rowY, bw, rowH);
                details.setBounds (786, rowY, 160, rowH);
            }
            else
            {
                // Details offen: einfache Ansicht schmal links (14..300), Details rechts (312..946)
                keyPanel.setBounds (14, 12, 286, 226);
                keyboard.setBounds (22, 250, 270, 84);
                listen.setBounds (14, 344, 110, 104);
                shareKey.setBounds (136, 352, 164, 34);
                autoSync.setBounds (138, 396, as.x, as.y);
                decor.linkText = {};
                sync.setBounds (14, rowY + (rowH - ss.y) / 2, ss.x, ss.y);

                wheel.setBounds (312, 12, 264, 264);
                candidates.setBounds (588, 12, 358, 264);
                timeline.setBounds (312, 288, 634, 88);
                info.setBounds (312, 386, 634, 66);
                const auto rs = range.preferredSize();
                range.setBounds (312 + 96, 386 + 46 - rs.y / 2, rs.x, rs.y);
                decor.rangeCaption = {};
                decor.lineY = 459.0f;

                const int bw = 116;
                load.setBounds (312, rowY, bw, rowH);
                copyKey.setBounds (312 + (bw + 8), rowY, bw, rowH);
                copyScale.setBounds (312 + 2 * (bw + 8), rowY, bw, rowH);
                clear.setBounds (312 + 3 * (bw + 8), rowY, bw, rowH);
                details.setBounds (816, rowY, 130, rowH);
            }
            decor.repaint();
        }

        void tick() override
        {
            keyfind::Result res;
            if (engine.latest (res, version))
            {
                state.res = std::move (res);
                state.fileName = engine.sourceName();
            }
            state.source = engine.source();
            state.captured = engine.capturedSeconds();
            state.capturing = ! demo && engine.isCapturing();
            state.progress = engine.fileProgress();
            state.listenOn = listenParam.plain() > 0.5f;
            state.syncOn = syncParam.plain() > 0.5f;
            state.autoSyncOn = autoSyncParam.plain() > 0.5f;
            if (! demo)
            {
                state.playing = hostPlaying (getProcessor());
                fh::keylink::KeyState ks;
                const int before = state.linkedKey;
                const bool beforeAuto = state.linkedAuto;
                if (fh::keylink::read (ks) && (ks.scale == fh::keylink::major || ks.scale == fh::keylink::minor))
                {
                    state.linkedKey = keyfind::makeKey ((int) ks.key, ks.scale == fh::keylink::minor);
                    state.linkedAuto = (ks.flags & fh::keylink::automatic) != 0;
                }
                else
                    state.linkedKey = -1;
                if (before != state.linkedKey || beforeAuto != state.linkedAuto)
                    decor.repaint();
            }
            state.rangeIndex = (int) rangeParam.plain();
            phase += 0.07f;
            state.pulse = 0.5f + 0.5f * std::sin (phase);
            if (state.errorTicks > 0 && --state.errorTicks == 0)
                state.error = {};
            for (auto* b : { &copyKey, &copyScale, &shareKey })
                if (b->flashTicks > 0 && --b->flashTicks == 0)
                    b->repaint();
            copyKey.enabled = copyScale.enabled = shareKey.enabled = state.hasKey();
            repaintAll();
        }

    private:
        /** Key Finder hat keine Presets: die Preset-Kapsel im Kopf ausblenden (das Kit hat dafür keine Option). */
        void hidePresetBar()
        {
            std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
            {
                for (auto* child : c.getChildren())
                {
                    if (dynamic_cast<pro::PresetCapsule*> (child) != nullptr)
                        child->setVisible (false);
                    else
                        walk (*child);
                }
            };
            walk (*this);
        }

        std::array<juce::Component*, 5> detailComponents()
        {
            return { &wheel, &candidates, &timeline, &info, &range };
        }

        void repaintAll()
        {
            for (juce::Component* c : std::initializer_list<juce::Component*> { &keyPanel, &keyboard, &listen, &copyKey, &copyScale, &shareKey })
                c->repaint();
            if (detailsOpen (getProcessor()))
                for (juce::Component* c : std::initializer_list<juce::Component*> { &wheel, &candidates, &timeline, &info })
                    c->repaint();
        }

        void chooseFile()
        {
            chooser = std::make_unique<juce::FileChooser> (pb::tr ("label.choosefile"), juce::File(), fileFilter (getProcessor()));
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [safe = juce::Component::SafePointer<Editor> (this)] (const juce::FileChooser& fc)
                                  {
                                      if (safe != nullptr && fc.getResult().existsAsFile())
                                          safe->analyse (fc.getResult());
                                  });
        }

        void analyse (const juce::File& f)
        {
            // Datei ersetzt die Aufnahme: Hören aus, sonst überschreibt laufendes Audio das Ergebnis
            if (listenParam.plain() > 0.5f)
                listenParam.setOncePlain (0.0f);
            if (! loadFile (getProcessor(), engine, f))
            {
                state.error = pb::tr ("label.unsupported");
                state.errorTicks = 90;
            }
        }

        keyfind::KeyEngine& engine;
        bool demo;
        State state;
        Decor decor;
        KeyPanel keyPanel;
        DetailInfo info;
        FifthsWheel wheel;
        CandidateList candidates;
        Timeline timeline;
        Keyboard keyboard;
        ListenButton listen;
        pro::Switch sync, autoSync;
        pro::Pills range;
        ActionButton shareKey, details, load, copyKey, copyScale, clear;
        DropOverlay overlay;
        pro::ParamRef listenParam, syncParam, rangeParam, autoSyncParam;
        std::unique_ptr<juce::FileChooser> chooser;
        juce::uint32 version = 0;
        float phase = 0.0f;
    };
}
