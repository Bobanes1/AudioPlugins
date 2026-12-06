// PluginTester - laedt fertige .vst3-Plugins wie ein Host und prueft sie:
//  - laesst sich das Plugin laden, hat es Parameter und einen Editor?
//  - erzeugt es Audio (Instrument per MIDI-Note, Effekt per Testsignal)?
//  - bleiben alle Samples endlich (keine NaN/Inf), auch bei zufaelligen Parametern?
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
        inst->enableAllBuses();
        inst->setPlayConfigDetails (synth ? 0 : 2, 2, sr, bs);
        inst->prepareToPlay (sr, bs);

        const auto& params = inst->getParameters();
        juce::AudioBuffer<float> buf (2, bs);
        juce::Random rng (42);
        Stats total; double rmsSum = 0.0; int blocks = 0;

        // optional: ersten Durchlauf als WAV speichern (Umgebungsvariable APB_RENDER_DIR)
        juce::AudioBuffer<float> recording (2, 400 * bs);
        const auto renderDir = juce::SystemStats::getEnvironmentVariable ("APB_RENDER_DIR", {});
        bool ok = true;

        for (int pass = 0; pass < 2; ++pass)
        {
            if (pass == 1) // zweiter Durchlauf mit zufaelligen Parametern
                for (auto* p : params)
                    p->setValueNotifyingHost (rng.nextFloat());

            for (int block = 0; block < 400; ++block)
            {
                juce::MidiBuffer midi;
                buf.clear();

                if (synth)
                {
                    if (block == 0)   { midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
                                        midi.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 90), 10); }
                    // kleiner GM-Drum-Groove (Kick, Snare, Hi-Hats, Tom, Crash) fuer Drum-Instrumente
                    if (block % 20 == 0)  midi.addEvent (juce::MidiMessage::noteOn (10, block % 40 == 0 ? 36 : 38, (juce::uint8) 110), 0);
                    if (block % 10 == 5)  midi.addEvent (juce::MidiMessage::noteOn (10, block % 80 == 75 ? 46 : 42, (juce::uint8) 80), 0);
                    if (block == 120)     midi.addEvent (juce::MidiMessage::noteOn (10, 45, (juce::uint8) 100), 0);
                    if (block == 160)     midi.addEvent (juce::MidiMessage::noteOn (10, 49, (juce::uint8) 120), 0);
                    if (block == 200) { midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
                                        midi.addEvent (juce::MidiMessage::noteOff (1, 64), 0); }
                }
                else if (block < 300)
                {
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < bs; ++i)
                        {
                            const auto t = (double) (block * bs + i) / sr;
                            buf.setSample (ch, i, 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * t)
                                                  + 0.05f * (rng.nextFloat() * 2.0f - 1.0f));
                        }
                }

                inst->processBlock (buf, midi);
                if (pass == 0)
                    for (int ch = 0; ch < 2; ++ch)
                        recording.copyFrom (ch, block * bs, buf, ch, 0, bs);
                auto s = analyse (buf);
                total.finite &= s.finite;
                total.peak = juce::jmax (total.peak, s.peak);
                rmsSum += s.rms; ++blocks;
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
        ok = total.finite && ! silent && ! hot && params.size() > 0 && inst->hasEditor();

        // Zustand speichern + wiederherstellen
        juce::MemoryBlock state;
        inst->getStateInformation (state);
        inst->setStateInformation (state.getData(), (int) state.getSize());

        std::cout << (ok ? "OK    " : "FAIL  ") << inst->getName()
                  << "  [" << (synth ? "Instrument" : "Effekt") << "]"
                  << "  Parameter: " << params.size()
                  << "  Latenz: " << inst->getLatencySamples()
                  << "  RMS: " << juce::String (juce::Decibels::gainToDecibels ((float) total.rms), 1) << " dBFS"
                  << "  Peak: " << juce::String (total.peak, 3)
                  << (total.finite ? "" : "  NaN/Inf!")
                  << (silent ? "  STUMM!" : "")
                  << (hot ? "  ZU LAUT!" : "")
                  << "  State: " << (int) state.getSize() << " Bytes\n";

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
