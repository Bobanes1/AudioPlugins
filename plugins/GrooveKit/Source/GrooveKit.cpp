#include "PluginBase.h"
#include "SampleKit.h"
#include "SynthKit.h"
#include "dsp/Dynamics.h"
#include "dsp/FdnReverb.h"

using namespace apb::groovekit;

/**
    Groove Kit 2.0 - Drum-Instrument mit echten Multisample-Kits (Velocity-Ebenen, Round-Robin)
    und Mixer pro Kit-Teil. Kit "Electronic" (und der Ersatz bei fehlenden Samples) ist synthetisiert.
    Signalfluss: Stimmen -> 6 Mixer-Kanaele (Tone, Pan, Pegel) -> Glue-Kompressor -> Raum -> Drive -> Volume
*/
class GrooveKit : public apb::PluginBase
{
public:
    GrooveKit()
    {
        static const char* prefixes[numChannels] = { "kick", "snare", "hat", "tom", "cym", "ride" };
        static const char* levels[numChannels]   = { "kick", "snare", "hats", "toms", "cymbals", "ride" };
        for (int c = 0; c < numChannels; ++c)
        {
            const juce::String p (prefixes[c]);
            auto& ch = channels[(size_t) c];
            ch.level = raw (levels[c]);
            ch.pan = raw (p + "pan");
            ch.tune = raw (p + "tune");
            ch.decay = raw (p + "decay");
            ch.tone = raw (p + "tone");
        }
    }

    ~GrooveKit() override
    {
        loader.retire (currentKit);   // Loader gibt den Speicher frei
        currentKit = nullptr;
    }

    void prepare (double newSampleRate, int maxBlock) override
    {
        sampleRate = newSampleRate;
        for (auto& v : synthVoices) v.active = false;
        for (auto& v : sampleVoices) v.active = false;
        for (auto* b : { &mixL, &mixR, &roomL, &roomR })
            b->assign ((size_t) maxBlock, 0.0f);
        for (auto& ch : channels)
        {
            ch.busL.assign ((size_t) maxBlock, 0.0f);
            ch.busR.assign ((size_t) maxBlock, 0.0f);
            ch.lastGain = -1.0f;
        }
        room.prepare (sampleRate);
        glueFollower.set (10.0f, 150.0f, sampleRate);
        volume.reset (sampleRate, 0.05);
        volume.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (get ("volume")));
        roomMix.reset (sampleRate, 0.05);
        roomMix.setCurrentAndTargetValue (get ("room") / 100.0f);

        // gewaehltes Kit hier synchron laden (nicht im Audio-Thread), Wechsel spaeter im Hintergrund
        const auto wanted = getChoice ("kit");
        if (kitFolderName (wanted).isNotEmpty() && (currentKit == nullptr || currentKit->kitIndex != wanted))
        {
            if (auto kit = KitLoader::load (wanted))
            {
                loader.retire (currentKit);
                currentKit = kit.release();
                loader.setLoadedSynchronously (wanted);
            }
        }
    }

    void resetState() override
    {
        for (auto& v : synthVoices) v.active = false;
        for (auto& v : sampleVoices) v.active = false;
        room.reset();
        glueFollower.reset();
    }

    juce::String getStatusText() const override
    {
        const auto kit = shownKit.load();
        switch (loader.getState (kit))
        {
            case KitLoader::State::ready:
                return apb::tr ("Samples: ") + creditText (kit) + "  |  Doppelklick = Standardwert";
            case KitLoader::State::loading:
                if (KitLoader::findKitFolder (kit).isDirectory())
                    return apb::tr ("Kit wird geladen …");
                [[fallthrough]];
            case KitLoader::State::missing:
                return apb::tr ("Samples nicht installiert – in der AudioPlugins-App installieren (Synthese-Ersatz aktiv)");
            case KitLoader::State::idle:
                break;
        }
        return {};
    }

    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        updateKit();

        const auto total = buffer.getNumSamples();
        const auto chunkMax = (int) mixL.size();

        apb::dsp::FdnReverb::Params rp;
        rp.size = 0.3f; rp.sizeMultiplier = 0.5f; rp.decaySeconds = 1.0f; rp.dampingHz = 6500.0f;
        rp.lowCutHz = 200.0f; rp.diffusion = 0.8f; rp.density = 0.8f; rp.modDepth = 0.1f; rp.modRate = 0.3f;
        room.setParams (rp);

        // Kanal-Einstellungen fuer diesen Block
        for (auto& ch : channels)
        {
            ch.targetGain = juce::Decibels::decibelsToGain (ch.level->load(), -35.9f);
            const auto p = juce::jlimit (-1.0f, 1.0f, ch.pan->load() / 100.0f);
            ch.panL = p > 0.0f ? 1.0f - p : 1.0f;
            ch.panR = p < 0.0f ? 1.0f + p : 1.0f;
            const auto tilt = ch.tone->load() / 100.0f * 9.0f;           // +-9 dB Kippung um 900 Hz
            ch.lowGain = apb::dsp::dbToGain (-tilt);
            ch.highGain = apb::dsp::dbToGain (tilt);
            for (auto& f : ch.toneSplit) f.set (900.0f, (float) sampleRate);
            if (ch.lastGain < 0.0f) ch.lastGain = ch.targetGain;
        }

        volume.setTargetValue (juce::Decibels::decibelsToGain (get ("volume")));
        roomMix.setTargetValue (get ("room") / 100.0f);
        const auto drive = get ("drive") / 100.0f;
        const auto driveGain = 1.0f + drive * 5.0f;
        const auto driveComp = 1.0f / std::tanh (driveGain);
        const auto glue = get ("glue") / 100.0f;
        const auto glueThr = -6.0f - 18.0f * glue, glueRatio = 1.5f + 2.5f * glue;
        const auto glueMakeup = apb::dsp::dbToGain (0.5f * apb::dsp::compressorGainReduction (-3.0f, glueThr, glueRatio, 6.0f));
        float maxGr = 0.0f;

        auto midiIt = midi.cbegin();
        int pos = 0;

        while (pos < total)
        {
            // bis zum naechsten MIDI-Event (oder Blockende) rendern -> sample-genaues Timing
            int nextEvent = total;
            while (midiIt != midi.cend())
            {
                const auto meta = *midiIt;
                if (meta.samplePosition > pos) { nextEvent = juce::jmin (total, meta.samplePosition); break; }
                handleMidi (meta.getMessage());
                ++midiIt;
            }

            const auto len = juce::jmin (nextEvent - pos, chunkMax);
            for (auto& ch : channels)
            {
                std::fill (ch.busL.begin(), ch.busL.begin() + len, 0.0f);
                std::fill (ch.busR.begin(), ch.busR.begin() + len, 0.0f);
            }

            for (auto& v : synthVoices)
                if (v.active)
                {
                    auto& ch = channels[(size_t) v.group()];
                    v.render (ch.busL.data(), ch.busR.data(), len);
                }
            for (auto& v : sampleVoices)
                if (v.active)
                {
                    auto& ch = channels[(size_t) v.group];
                    v.render (ch.busL.data(), ch.busR.data(), len);
                }

            // Mixer: Tone, Pan, Pegel (Pegel ueber den Abschnitt rampen)
            std::fill (mixL.begin(), mixL.begin() + len, 0.0f);
            std::fill (mixR.begin(), mixR.begin() + len, 0.0f);
            for (auto& ch : channels)
            {
                const auto step = (ch.targetGain - ch.lastGain) / (float) len;
                auto g = ch.lastGain;
                for (int i = 0; i < len; ++i)
                {
                    g += step;
                    auto l = ch.busL[(size_t) i], r = ch.busR[(size_t) i];
                    const auto lowL = ch.toneSplit[0].lowpass (l), lowR = ch.toneSplit[1].lowpass (r);
                    l = lowL * ch.lowGain + (l - lowL) * ch.highGain;
                    r = lowR * ch.lowGain + (r - lowR) * ch.highGain;
                    mixL[(size_t) i] += l * ch.panL * g;
                    mixR[(size_t) i] += r * ch.panR * g;
                }
                ch.lastGain = ch.targetGain;
            }

            // Glue-Kompressor auf der Summe
            if (glue > 0.001f)
            {
                for (int i = 0; i < len; ++i)
                {
                    const auto level = juce::jmax (std::abs (mixL[(size_t) i]), std::abs (mixR[(size_t) i]));
                    const auto gr = apb::dsp::compressorGainReduction (
                        apb::dsp::gainToDb (glueFollower.process (level)), glueThr, glueRatio, 6.0f);
                    maxGr = juce::jmax (maxGr, gr);
                    const auto gg = apb::dsp::dbToGain (-gr) * glueMakeup;
                    mixL[(size_t) i] *= gg;
                    mixR[(size_t) i] *= gg;
                }
            }

            room.process (mixL.data(), mixR.data(), roomL.data(), roomR.data(), len);

            auto* outL = buffer.getWritePointer (0) + pos;
            auto* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) + pos : nullptr;

            for (int i = 0; i < len; ++i)
            {
                const auto rm = roomMix.getNextValue() * 1.4f;
                auto l = mixL[(size_t) i] + rm * roomL[(size_t) i];
                auto r = mixR[(size_t) i] + rm * roomR[(size_t) i];
                if (drive > 0.001f)
                {
                    l = std::tanh (l * driveGain) * driveComp;
                    r = std::tanh (r * driveGain) * driveComp;
                }
                const auto g = volume.getNextValue();
                if (outR != nullptr) { outL[i] = l * g; outR[i] = r * g; }
                else                 { outL[i] = 0.5f * (l + r) * g; }
            }
            pos += len;
        }

        setGainReduction (maxGr);
    }

private:
    struct Channel
    {
        std::atomic<float> *level = nullptr, *pan = nullptr, *tune = nullptr, *decay = nullptr, *tone = nullptr;
        std::vector<float> busL, busR;
        std::array<apb::dsp::OnePole, 2> toneSplit;
        float targetGain = 1.0f, lastGain = -1.0f, panL = 1.0f, panR = 1.0f, lowGain = 1.0f, highGain = 1.0f;
    };

    static juce::String creditText (int kit)
    {
        switch (kit)
        {
            case 0:  return "DRSKit – DrumGizmo & DRSDrums (CC-BY 4.0)";
            case 1:  return "MuldjordKit – DrumGizmo (CC-BY 4.0)";
            case 3:  return "Big Rusty Drums – Karoryfer Samples (CC0)";
            default: return {};
        }
    }

    /** Fertig geladenes Kit uebernehmen bzw. anderes Kit anfordern (Audio-Thread, lock-frei). */
    void updateKit()
    {
        const auto wanted = getChoice ("kit");
        shownKit.store (wanted);

        if (auto* fresh = loader.takeReady())
        {
            for (auto& v : sampleVoices) v.active = false;   // Stimmen zeigen auf das alte Kit
            loader.retire (currentKit);
            currentKit = fresh;
        }

        if (kitFolderName (wanted).isNotEmpty() && (currentKit == nullptr || currentKit->kitIndex != wanted))
        {
            // Offline-Rendern (Bounce/Export): Zeit spielt keine Rolle, also sofort laden,
            // damit kein Takt mit dem Synthese-Ersatz exportiert wird
            if (isNonRealtime() && loader.getState (wanted) != KitLoader::State::missing)
            {
                if (auto kit = KitLoader::load (wanted))
                {
                    for (auto& v : sampleVoices) v.active = false;
                    loader.retire (currentKit);
                    currentKit = kit.release();
                    loader.setLoadedSynchronously (wanted);
                    return;
                }
            }
            loader.request (wanted);
        }
    }

    void handleMidi (const juce::MidiMessage& m)
    {
        if (! m.isNoteOn())
            return;

        const auto note = m.getNoteNumber();
        const auto vel = m.getFloatVelocity();
        const auto kitIndex = getChoice ("kit");
        const auto humanize = get ("humanize") / 100.0f;
        auto& rng = random;

        // 1) Sample-Kit, falls geladen und die Note belegt ist
        if (currentKit != nullptr && currentKit->kitIndex == kitIndex)
        {
            const auto& map = currentKit->notes[(size_t) note];
            if (map.articulation >= 0)
            {
                auto& art = currentKit->articulations[(size_t) map.articulation];
                const auto& ch = channels[(size_t) art.group];

                // Choke (z.B. offene Hi-Hat durch geschlossene/Pedal)
                for (auto& v : sampleVoices)
                    if (v.active && v.articulation >= 0
                        && (currentKit->articulations[(size_t) v.articulation].chokedBy & (1u << map.articulation)) != 0)
                        v.choke();
                chokeSynthHats (note);

                // Velocity-Ebene + Round-Robin (nie zweimal dasselbe Sample hintereinander)
                const auto numLayers = (int) art.layers.size();
                const auto layerIdx = juce::jlimit (0, numLayers - 1, (int) (std::pow (vel, 0.85f) * (float) numLayers));
                const auto& layer = art.layers[(size_t) layerIdx];
                int rr = rng.nextInt ((int) layer.samples.size());
                if (layer.samples.size() > 1 && rr == art.lastRoundRobin)
                    rr = (rr + 1) % (int) layer.samples.size();
                art.lastRoundRobin = rr;

                // Lautstaerke folgt der Velocity stufenlos, die Ebene liefert die Klangfarbe
                const auto topDb = art.layers.back().db;
                const auto targetDb = topDb + 34.0f * std::log10 (juce::jmax (0.02f, vel));
                const auto gainDb = 1.0f + juce::jlimit (-18.0f, 8.0f, targetDb - layer.db) + map.gainDb
                                    + (rng.nextFloat() * 2.0f - 1.0f) * 2.0f * humanize;
                const auto cents = (rng.nextFloat() * 2.0f - 1.0f) * 8.0f * humanize;
                const auto semis = ch.tune->load() + map.tune + cents / 100.0f;

                // max. 4 gleichzeitige Treffer pro Artikulation: aeltesten ausblenden
                int count = 0;
                SampleVoice* oldest = nullptr;
                for (auto& v : sampleVoices)
                    if (v.active && v.articulation == map.articulation)
                    {
                        ++count;
                        if (oldest == nullptr || v.age < oldest->age) oldest = &v;
                    }
                if (count >= 4 && oldest != nullptr)
                    oldest->choke();

                auto* target = freeSampleVoice();
                target->age = ++hitCounter;
                target->start (*layer.samples[(size_t) rr], map.articulation, art.group,
                               apb::dsp::dbToGain (gainDb), std::pow (2.0, (double) semis / 12.0),
                               ch.decay->load() / 100.0f, sampleRate);
                return;
            }
        }

        // 2) Synthese (Kit "Electronic", Clap, oder Ersatz ohne Samples)
        const auto info = lookupNote (note);
        if (! info)
            return;

        if (info->piece == Piece::closedHat || info->piece == Piece::pedalHat)
        {
            chokeSynthHats (note);
            for (auto& v : sampleVoices)
                if (v.active && v.group == 2) v.choke();
        }

        const auto& ch = channels[(size_t) groupOf (info->piece)];
        HitParams hp;
        hp.kit = kitIndex == electronicKit ? 2 : kitIndex == 1 ? 1 : 0;
        hp.snappy = get ("snappy") / 100.0f;
        hp.tune = std::pow (2.0f, ch.tune->load() / 12.0f);
        // Decay 100 % entspricht dem doppelten bisherigen Standard der Synthese
        static constexpr float synthDecay[numChannels] = { 0.8f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
        hp.decay = ch.decay->load() / 100.0f * synthDecay[(size_t) groupOf (info->piece)];

        SynthDrumVoice* target = nullptr;
        for (auto& v : synthVoices)
            if (! v.active) { target = &v; break; }
        if (target == nullptr)
        {
            target = &synthVoices[0];
            for (auto& v : synthVoices)
                if (v.age < target->age) target = &v;
        }
        target->age = ++hitCounter;
        target->start (*info, vel * vel * 0.8f + 0.2f * vel, hp, (float) sampleRate,
                       (juce::uint32) (hitCounter * 2654435761u));
    }

    void chokeSynthHats (int note)
    {
        if (note == 42 || note == 44)
            for (auto& v : synthVoices)
                if (v.active && v.piece == Piece::openHat)
                    v.chokeNow();
    }

    SampleVoice* freeSampleVoice()
    {
        SampleVoice* oldest = &sampleVoices[0];
        for (auto& v : sampleVoices)
        {
            if (! v.active) return &v;
            if (v.age < oldest->age) oldest = &v;
        }
        return oldest;
    }

    double sampleRate = 44100.0;
    KitLoader loader;
    KitData* currentKit = nullptr;                 // gehoert dem Audio-Thread; Freigabe ueber loader.retire
    std::atomic<int> shownKit { 0 };
    std::array<Channel, numChannels> channels;
    std::array<SampleVoice, 48> sampleVoices;
    std::array<SynthDrumVoice, 32> synthVoices;
    juce::uint64 hitCounter = 0;
    juce::Random random { 0x4b697421 };
    std::vector<float> mixL, mixR, roomL, roomR;
    apb::dsp::FdnReverb room;
    apb::dsp::EnvelopeFollower glueFollower;
    juce::SmoothedValue<float> volume, roomMix;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GrooveKit();
}
