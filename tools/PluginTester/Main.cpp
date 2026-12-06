// PluginTester - laedt fertige .vst3-Plugins wie ein Host und prueft sie:
//  - laesst sich das Plugin laden, hat es Parameter und einen Editor?
//  - erzeugt es Audio (Instrument per MIDI-Note, Effekt per Testsignal)?
//  - bleiben alle Samples endlich (keine NaN/Inf), auch bei zufaelligen Parametern?
//  - klingen alle Presets (nicht stumm, nicht zu laut)? Sidechain-Bus bekommt einen Kick-Puls.
//
// Aufruf:  PluginTester "<pfad>/Plugin.vst3" [weitere ...]
//
// Gibt ausserdem pro Plugin eine Zeile "EDITOR <Name>|<Breite>|<Hoehe>" aus
// (wird von scripts/screenshots.py zum Zuschneiden der Screenshots genutzt).

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <juce_audio_formats/juce_audio_formats.h>

namespace
{
    struct Stats { double rms = 0.0; float peak = 0.0f; bool finite = true; };

    Stats analyse (const juce::AudioBuffer<float>& b)
    {
        Stats s;
        double sum = 0.0;
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            auto* d = b.getReadPointer (ch);
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                if (! std::isfinite (d[i])) s.finite = false;
                s.peak = juce::jmax (s.peak, std::abs (d[i]));
                sum += (double) d[i] * d[i];
            }
        }
        s.rms = std::sqrt (sum / juce::jmax (1, b.getNumChannels() * b.getNumSamples()));
        return s;
    }

    // Erzeugt einen Block Testmaterial: MIDI fuer Instrumente, Sinus+Rauschen fuer Effekte,
    // Kick-Puls auf dem Sidechain-Bus (Kanaele 2/3), falls vorhanden.
    void fillBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi, int block, bool synth,
                    int numMainIn, int numScIn, double sr, juce::Random& rng)
    {
        const int bs = buf.getNumSamples();
        midi.clear();
        buf.clear();

        if (synth)
        {
            if (block == 0)   { midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
                                midi.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 90), 10); }
            // kleiner GM-Drum-Groove (Kick, Snare, Hi-Hats, Tom, Crash) fuer Drum-Instrumente
            // (APB_NO_DRUMS=1: nur die beiden Noten, z.B. um Tonhoehen nachzumessen)
            static const bool noDrums = juce::SystemStats::getEnvironmentVariable ("APB_NO_DRUMS", {}).isNotEmpty();
            if (noDrums) { if (block == 200) { midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
                                               midi.addEvent (juce::MidiMessage::noteOff (1, 64), 0); }
                           return; }
            if (block % 20 == 0)  midi.addEvent (juce::MidiMessage::noteOn (10, block % 40 == 0 ? 36 : 38, (juce::uint8) 110), 0);
            if (block % 10 == 5)  midi.addEvent (juce::MidiMessage::noteOn (10, block % 80 == 75 ? 46 : 42, (juce::uint8) 80), 0);
            if (block == 120)     midi.addEvent (juce::MidiMessage::noteOn (10, 45, (juce::uint8) 100), 0);
            if (block == 160)     midi.addEvent (juce::MidiMessage::noteOn (10, 49, (juce::uint8) 120), 0);
            if (block == 200) { midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
                                midi.addEvent (juce::MidiMessage::noteOff (1, 64), 0); }
            return;
        }

        if (block >= 300)
            return;

        for (int i = 0; i < bs; ++i)
        {
            const auto n = block * bs + i;
            const auto t = (double) n / sr;
            const auto main = 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * t);
            for (int ch = 0; ch < numMainIn; ++ch)
                buf.setSample (ch, i, main + 0.05f * (rng.nextFloat() * 2.0f - 1.0f));

            // Kick auf jeder Viertel bei 120 BPM: abklingender 55-Hz-Sinus
            const auto tk = (double) (n % (int) (sr * 0.5)) / sr;
            const auto kick = 0.8f * (float) (std::exp (-tk * 18.0) * std::sin (juce::MathConstants<double>::twoPi * 55.0 * tk));
            for (int ch = 0; ch < numScIn; ++ch)
                buf.setSample (numMainIn + ch, i, kick);
        }
    }

    // Vom Host erzeugte Parameter (Bypass, Program, MIDI-CC) nicht zufaellig setzen:
    // Bypass "an" wuerde Instrumente stumm schalten.
    bool isRandomisable (juce::AudioPluginInstance& inst, juce::AudioProcessorParameter& p)
    {
        const auto name = p.getName (64);
        return &p != inst.getBypassParameter() && name != "Bypass" && name != "Program"
                && ! name.startsWith ("MIDI CC");
    }

    bool testPlugin (juce::AudioPluginFormatManager& fm, const juce::String& path)
    {
        constexpr double sr = 48000.0;
        constexpr int bs = 512;

        juce::OwnedArray<juce::PluginDescription> descs;
        for (auto* f : fm.getFormats())
            f->findAllTypesForFile (descs, path);

        if (descs.isEmpty())
        {
            std::cout << "FAIL  " << path << ": kein Plugin gefunden\n";
            return false;
        }

        juce::String err;
        auto inst = fm.createPluginInstance (*descs[0], sr, bs, err);
        if (inst == nullptr)
        {
            std::cout << "FAIL  " << path << ": " << err << "\n";
            return false;
        }

        const bool synth = descs[0]->isInstrument;
        inst->enableAllBuses(); // aktiviert auch einen optionalen Sidechain-Bus
        const int numMainIn = inst->getBusCount (true) > 0 ? inst->getChannelCountOfBus (true, 0) : 0;
        const int numScIn   = inst->getBusCount (true) > 1 ? inst->getChannelCountOfBus (true, 1) : 0;
        const int numIn  = inst->getTotalNumInputChannels();
        const int numOut = inst->getTotalNumOutputChannels();
        inst->setRateAndBufferSizeDetails (sr, bs);
        inst->prepareToPlay (sr, bs);

        const auto& params = inst->getParameters();
        juce::AudioBuffer<float> buf (juce::jmax (2, numIn, numOut), bs);
        juce::MidiBuffer midi;
        juce::Random rng (42);

        // Misst nur die Ausgangskanaele
        auto measure = [&] (Stats& st, double& rmsSum, int& blocks)
        {
            juce::AudioBuffer<float> out (buf.getArrayOfWritePointers(), numOut, bs);
            auto s = analyse (out);
            st.finite &= s.finite;
            st.peak = juce::jmax (st.peak, s.peak);
            rmsSum += s.rms; ++blocks;
        };

        // optional: ersten Durchlauf als WAV speichern (Umgebungsvariable APB_RENDER_DIR)
        juce::AudioBuffer<float> recording (2, 400 * bs);
        const auto renderDir = juce::SystemStats::getEnvironmentVariable ("APB_RENDER_DIR", {});

        Stats total; double rmsSum = 0.0; int blocks = 0;
        for (int pass = 0; pass < 2; ++pass)
        {
            if (pass == 1) // zweiter Durchlauf mit zufaelligen Parametern
                for (auto* p : params)
                    if (isRandomisable (*inst, *p))
                        p->setValueNotifyingHost (rng.nextFloat());

            for (int block = 0; block < 400; ++block)
            {
                fillBlock (buf, midi, block, synth, numMainIn, numScIn, sr, rng);
                inst->processBlock (buf, midi);
                if (pass == 0)
                    for (int ch = 0; ch < 2; ++ch)
                        recording.copyFrom (ch, block * bs, buf, juce::jmin (ch, numOut - 1), 0, bs);
                measure (total, rmsSum, blocks);
            }
        }

        if (renderDir.isNotEmpty())
        {
            const auto file = juce::File (renderDir).getChildFile (inst->getName().removeCharacters (" ") + ".wav");
            file.getParentDirectory().createDirectory();
            file.deleteFile();
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
            const auto options = juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24);
            if (auto out = wav.createWriterFor (stream, options))
                out->writeFromAudioSampleBuffer (recording, 0, recording.getNumSamples());
        }

        total.rms = rmsSum / juce::jmax (1, blocks);
        const bool silent = total.rms < 1.0e-5;
        const bool hot = total.peak > 8.0f;
        bool ok = total.finite && ! silent && ! hot && params.size() > 0 && inst->hasEditor();

        // Alle Presets durchspielen
        juce::StringArray badPresets;
        const int numPresets = inst->getNumPrograms() > 1 ? inst->getNumPrograms() : 0;
        for (int prog = 0; prog < numPresets; ++prog)
        {
            inst->setCurrentProgram (prog);
            inst->reset();
            Stats ps; double prms = 0.0; int pblocks = 0;
            for (int block = 0; block < 250; ++block)
            {
                fillBlock (buf, midi, block, synth, numMainIn, numScIn, sr, rng);
                inst->processBlock (buf, midi);
                measure (ps, prms, pblocks);
            }
            ps.rms = prms / juce::jmax (1, pblocks);
            if (! ps.finite || ps.rms < 1.0e-5 || ps.peak > 8.0f)
                badPresets.add (inst->getProgramName (prog) + " (Peak " + juce::String (ps.peak, 2)
                                + (ps.finite ? "" : ", NaN") + ")");
        }
        ok &= badPresets.isEmpty();

        // Zustand speichern + wiederherstellen
        juce::MemoryBlock state;
        inst->getStateInformation (state);
        inst->setStateInformation (state.getData(), (int) state.getSize());

        std::cout << (ok ? "OK    " : "FAIL  ") << inst->getName()
                  << "  [" << (synth ? "Instrument" : "Effekt") << "]"
                  << "  Parameter: " << params.size()
                  << "  Presets: " << numPresets
                  << (numScIn > 0 ? "  Sidechain: " + juce::String (numScIn) + "ch" : juce::String())
                  << "  Latenz: " << inst->getLatencySamples()
                  << "  RMS: " << juce::String (juce::Decibels::gainToDecibels ((float) total.rms), 1) << " dBFS"
                  << "  Peak: " << juce::String (total.peak, 3)
                  << (total.finite ? "" : "  NaN/Inf!")
                  << (silent ? "  STUMM!" : "")
                  << (hot ? "  ZU LAUT!" : "")
                  << "  State: " << (int) state.getSize() << " Bytes\n";
        for (auto& b : badPresets)
            std::cout << "      Preset fehlerhaft: " << b << "\n";

        inst->releaseResources();

        if (std::unique_ptr<juce::AudioProcessorEditor> editor { inst->createEditorAndMakeActive() })
        {
            std::cout << "EDITOR " << inst->getName() << "|" << editor->getWidth() << "|" << editor->getHeight() << "\n";
        }
        return ok;
    }
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::AudioPluginFormatManager fm;
    fm.addFormat (std::make_unique<juce::VST3PluginFormat>());

    juce::StringArray files;
    for (int i = 1; i < argc; ++i)
        files.add (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[i])).getFullPathName());

    bool allOk = ! files.isEmpty();
    for (auto& f : files)
        allOk &= testPlugin (fm, f);

    std::cout << (allOk ? "\nAlle Plugins bestanden.\n" : "\nMindestens ein Plugin ist durchgefallen.\n");
    return allOk ? 0 : 1;
}
