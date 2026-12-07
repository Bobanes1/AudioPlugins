#include "SampleKit.h"

namespace apb::groovekit
{
    juce::String kitFolderName (int kitIndex)
    {
        switch (kitIndex)
        {
            case 0:  return "Studio";
            case 1:  return "Vintage";
            case 3:  return "Jazz";
            default: return {};
        }
    }

    //==============================================================================
    juce::File KitLoader::findKitFolder (int kitIndex)
    {
        const auto name = kitFolderName (kitIndex);
        if (name.isEmpty())
            return {};

        juce::Array<juce::File> roots;
        if (auto env = juce::SystemStats::getEnvironmentVariable ("APB_SAMPLE_DIR", {}); env.isNotEmpty())
            roots.add (juce::File (env));

        const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
       #if JUCE_WINDOWS
        roots.add (juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("AudioPlugins"));
        roots.add (juce::File::getSpecialLocation (juce::File::commonApplicationDataDirectory).getChildFile ("AudioPlugins"));
       #elif JUCE_MAC
        roots.add (home.getChildFile ("Library/Application Support/AudioPlugins"));
        roots.add (juce::File ("/Library/Application Support/AudioPlugins"));
       #else
        roots.add (home.getChildFile (".local/share/AudioPlugins"));
        roots.add (juce::File ("/usr/share/AudioPlugins"));
       #endif

        for (auto& r : roots)
        {
            for (auto dir : { r.getChildFile ("Samples/GrooveKit/" + name), r.getChildFile (name) })
                if (dir.getChildFile ("kit.json").existsAsFile())
                    return dir;
        }
        return {};
    }

    std::unique_ptr<KitData> KitLoader::load (int kitIndex)
    {
        const auto folder = findKitFolder (kitIndex);
        if (! folder.isDirectory())
            return nullptr;

        const auto json = juce::JSON::parse (folder.getChildFile ("kit.json"));
        if (! json.isObject())
            return nullptr;

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();

        auto kit = std::make_unique<KitData>();
        kit->kitIndex = kitIndex;
        kit->shortCredit = json["short"].toString();

        // Artikulationen + Samples
        juce::StringArray artNames;
        auto* arts = json["articulations"].getDynamicObject();
        if (arts == nullptr)
            return nullptr;

        for (auto& prop : arts->getProperties())
        {
            Articulation art;
            art.name = prop.name.toString();
            art.group = juce::jlimit (0, numChannels - 1,
                                      juce::StringArray { "kick", "snare", "hats", "toms", "crash", "ride" }
                                          .indexOf (prop.value["group"].toString()));
            if (auto* layers = prop.value["layers"].getArray())
            {
                for (auto& l : *layers)
                {
                    Layer layer;
                    layer.db = (float) l["db"];
                    if (auto* files = l["files"].getArray())
                    {
                        for (auto& f : *files)
                        {
                            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (folder.getChildFile (f.toString())));
                            if (reader == nullptr || reader->lengthInSamples <= 0)
                                continue;

                            auto s = std::make_unique<Sample>();
                            s->frames = (int) std::min<juce::int64> (reader->lengthInSamples, (juce::int64) 44100 * 20);
                            s->sampleRate = reader->sampleRate;
                            juce::AudioBuffer<float> buf (2, s->frames);
                            reader->read (&buf, 0, s->frames, 0, true, true);
                            if (reader->numChannels == 1)
                                buf.copyFrom (1, 0, buf, 0, 0, s->frames);

                            s->data.resize ((size_t) s->frames * 2);
                            for (int i = 0; i < s->frames; ++i)
                                for (int ch = 0; ch < 2; ++ch)
                                    s->data[(size_t) (i * 2 + ch)] = (juce::int16) juce::jlimit (-32768, 32767,
                                        juce::roundToInt (buf.getSample (ch, i) * 32768.0f));

                            kit->bytes += s->data.size() * sizeof (juce::int16);
                            layer.samples.push_back (s.get());
                            kit->samples.push_back (std::move (s));
                        }
                    }
                    if (! layer.samples.empty())
                        art.layers.push_back (std::move (layer));
                }
            }
            artNames.add (art.name);
            kit->articulations.push_back (std::move (art));
        }

        // Choke-Gruppen: "hhopen": ["hhclosed", "hhpedal"]
        if (auto* chokes = json["chokes"].getDynamicObject())
            for (auto& prop : chokes->getProperties())
                if (auto idx = artNames.indexOf (prop.name.toString()); idx >= 0)
                    if (auto* list = prop.value.getArray())
                        for (auto& by : *list)
                            if (auto b = artNames.indexOf (by.toString()); b >= 0 && b < 32)
                                kit->articulations[(size_t) idx].chokedBy |= (1u << b);

        // Notenbelegung
        if (auto* notes = json["notes"].getDynamicObject())
            for (auto& prop : notes->getProperties())
            {
                const auto note = prop.name.toString().getIntValue();
                const auto art = artNames.indexOf (prop.value["art"].toString());
                if (note >= 0 && note < 128 && art >= 0 && ! kit->articulations[(size_t) art].layers.empty())
                    kit->notes[(size_t) note] = { art, (float) prop.value["tune"], (float) prop.value["gain"] };
            }

        return kit->samples.empty() ? nullptr : std::move (kit);
    }

    //==============================================================================
    KitLoader::KitLoader() : juce::Thread ("GrooveKit Loader")
    {
        for (auto& r : retired) r.store (nullptr);
        startThread (juce::Thread::Priority::low);
    }

    KitLoader::~KitLoader()
    {
        stopThread (4000);
        delete ready.exchange (nullptr);
        freeRetired();
    }

    void KitLoader::request (int kitIndex) noexcept
    {
        if (requested.exchange (kitIndex) != kitIndex)
            notify();
    }

    void KitLoader::retire (KitData* old) noexcept
    {
        if (old == nullptr)
            return;
        for (auto& slot : retired)
        {
            KitData* expected = nullptr;
            if (slot.compare_exchange_strong (expected, old))
                return;
        }
        jassertfalse; // alle Plaetze belegt: Speicher bleibt bis zum Beenden reserviert (sehr unwahrscheinlich)
    }

    void KitLoader::freeRetired()
    {
        for (auto& slot : retired)
            delete slot.exchange (nullptr);
    }

    KitLoader::State KitLoader::getState (int kitIndex) const noexcept
    {
        if (kitFolderName (kitIndex).isEmpty())
            return State::idle;
        if (loadedIndex.load() == kitIndex)
            return State::ready;
        if ((missingMask.load() & (1u << kitIndex)) != 0)
            return State::missing;
        return State::loading;
    }

    void KitLoader::run()
    {
        int ticks = 0;
        while (! threadShouldExit())
        {
            wait (100);
            freeRetired();

            // alle 5 s erneut nach fehlenden Kits suchen (z.B. nach Installation in der App)
            if (++ticks % 50 == 0)
                missingMask.store (0);

            const auto want = requested.load();
            if (want < 0 || kitFolderName (want).isEmpty() || want == loadedIndex.load()
                || (missingMask.load() & (1u << want)) != 0)
                continue;

            // bereits fertig geladen, aber vom Audio-Thread noch nicht abgeholt?
            if (auto* pending = ready.load(); pending != nullptr && pending->kitIndex == want)
                continue;

            loadingIndex.store (want);
            auto kit = load (want);
            loadingIndex.store (-1);

            if (kit == nullptr)
            {
                missingMask.fetch_or (1u << want);
                continue;
            }
            if (requested.load() != want)
                continue; // inzwischen anderes Kit gewuenscht

            loadedIndex.store (want);
            delete ready.exchange (kit.release());  // nicht abgeholtes aelteres Kit verwerfen
        }
    }

    //==============================================================================
    void SampleVoice::start (const Sample& s, int art, int grp, float g, double step, float decay01, double hostRate) noexcept
    {
        sample = &s;
        articulation = art;
        group = grp;
        gain = g;
        pos = 0.0;
        inc = step * s.sampleRate / hostRate;
        env = 1.0f;
        chokeGain = 1.0f;
        choking = false;
        chokeCoef = (float) std::exp (-1.0 / (0.008 * hostRate));
        holdSamples = (int) (0.01 * hostRate);

        // Decay: 100 % = natuerlicher Ausklang, darunter zusaetzliche exponentielle Abklingkurve
        if (decay01 >= 0.995f)
            envCoef = 1.0f;
        else
            envCoef = (float) std::exp (-1.0 / (0.03 * std::pow (150.0, (double) decay01) * hostRate));
        active = true;
    }

    void SampleVoice::render (float* outL, float* outR, int num) noexcept
    {
        const auto& s = *sample;
        for (int i = 0; i < num; ++i)
        {
            const int i0 = (int) pos;
            if (i0 >= s.frames)
            {
                active = false;
                return;
            }
            const auto t = (float) (pos - (double) i0);

            // kubische Hermite-Interpolation (sauberes Umstimmen)
            float v[2];
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto xm1 = s.get (i0 - 1, ch), x0 = s.get (i0, ch), x1 = s.get (i0 + 1, ch), x2 = s.get (i0 + 2, ch);
                const auto c1 = 0.5f * (x1 - xm1);
                const auto c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
                const auto c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
                v[ch] = ((c3 * t + c2) * t + c1) * t + x0;
            }

            if (holdSamples > 0) --holdSamples;
            else                 env *= envCoef;
            if (choking)         chokeGain *= chokeCoef;

            const auto a = gain * env * chokeGain;
            outL[i] += v[0] * a;
            outR[i] += v[1] * a;

            pos += inc;
            if (env < 1.0e-4f || chokeGain < 1.0e-4f)
            {
                active = false;
                return;
            }
        }
    }
}
