#include "PluginBase.h"
#include "dsp/Dynamics.h"
#include "dsp/Oscillators.h"
#include "dsp/Svf.h"

using namespace apb::dsp;

/**
    Sub Boom - monophoner 808-Bass. Eigener Notenstapel (letzte Note gewinnt): neue Note ohne
    gehaltene Taste = neuer Anschlag, sonst Legato mit Glide. MIDI wird sample-genau verarbeitet.
*/
class SubBoom : public apb::PluginBase
{
public:
    void prepare (double sampleRate, int) override
    {
        sr = (float) sampleRate;
        volume.reset (sampleRate, 0.05);
        resetState();
    }

    void resetState() override
    {
        numHeld = 0;
        amp = 0.0f;
        gate = false;
        phase = 0.0f;
        pitchEnvTime = 1.0e9f;
        clickEnv = 0.0f;
        tone.reset();
        dc.reset();
    }

    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        // Parameter einmal pro Block
        tune = get ("tune");
        glideCoeff = timeCoeff (get ("glide"), sr);
        pitchAmt = get ("pitchamt");
        pitchTime = get ("pitchtime") * 0.001f;
        clickAmt = get ("click") / 100.0f;
        decayCoeff = std::pow (0.001f, 1.0f / (get ("decay") * 0.001f * sr));
        releaseCoeff = std::pow (0.001f, 1.0f / (get ("release") * 0.001f * sr));
        driveAmt = get ("drive") / 100.0f;
        tone.set (get ("tone"), 0.6f, sr);
        dc.set (15.0f, sr);
        clickDecay = std::exp (-1.0f / (0.003f * sr)); // ~3 ms
        volume.setTargetValue (juce::Decibels::decibelsToGain (get ("volume")));

        int pos = 0;
        for (const auto meta : midi)
        {
            const auto t = juce::jlimit (0, buffer.getNumSamples(), meta.samplePosition);
            render (buffer, pos, t - pos);
            pos = t;
            handle (meta.getMessage());
        }
        render (buffer, pos, buffer.getNumSamples() - pos);
    }

private:
    void handle (const juce::MidiMessage& m)
    {
        if (m.isNoteOn())
        {
            const auto note = m.getNoteNumber();
            removeHeld (note);
            const bool legato = numHeld > 0 && gate;
            if (numHeld < (int) held.size()) held[(size_t) numHeld++] = note;

            targetNote = (float) note;
            if (! legato)
            {
                // neuer Anschlag: Tonhoehe springt, Huellkurven neu
                currentNote = targetNote;
                pitchEnvTime = 0.0f;
                if (amp < 0.05f) phase = 0.0f; // nur aus der Stille mit Phase 0 starten (kein Knacks)
                clickEnv = 1.0f;
                velocity = m.getFloatVelocity();
                attackSamples = 0;
            }
            gate = true;
        }
        else if (m.isNoteOff())
        {
            removeHeld (m.getNoteNumber());
            if (numHeld > 0) targetNote = (float) held[(size_t) numHeld - 1]; // zurueck zur vorigen Taste
            else gate = false;
        }
        else if (m.isPitchWheel())
        {
            bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f * 2.0f;
        }
        else if (m.isAllNotesOff() || m.isAllSoundOff())
        {
            numHeld = 0;
            gate = false;
        }
    }

    void removeHeld (int note)
    {
        int w = 0;
        for (int r = 0; r < numHeld; ++r)
            if (held[(size_t) r] != note) held[(size_t) w++] = held[(size_t) r];
        numHeld = w;
    }

    void render (juce::AudioBuffer<float>& buffer, int start, int num)
    {
        const auto dt = 1.0f / sr;
        const auto driveGain = 1.0f + driveAmt * 9.0f;
        const auto driveNorm = 1.0f / std::tanh (driveGain);

        for (int i = start; i < start + num; ++i)
        {
            // Huellkurve: 1 ms Attack, danach exponentielles Abklingen (auch bei gehaltener Taste)
            if (gate && attackSamples < (int) (0.001f * sr))
            {
                amp = juce::jmin (velocity, amp + velocity / (0.001f * sr));
                ++attackSamples;
            }
            else
                amp *= gate ? decayCoeff : releaseCoeff;

            currentNote = targetNote + glideCoeff * (currentNote - targetNote);
            const auto pitchEnv = pitchAmt * std::exp (-pitchEnvTime / juce::jmax (0.0005f, pitchTime));
            pitchEnvTime += dt;

            const auto freq = 440.0f * std::pow (2.0f, (currentNote + tune + bend + pitchEnv - 69.0f) / 12.0f);
            phase += freq * dt;
            if (phase >= 1.0f) phase -= 1.0f;

            auto x = std::sin (phase * juce::MathConstants<float>::twoPi) * amp;

            // Click: sehr kurzer Rauschimpuls
            if (clickEnv > 1.0e-4f)
            {
                x += noise.next() * clickEnv * clickAmt * 0.5f * velocity;
                clickEnv *= clickDecay;
            }

            x = std::tanh (x * driveGain) * driveNorm;
            tone.process (x);
            x = dc.highpass (tone.lp);

            const auto y = x * volume.getNextValue();
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.setSample (ch, i, y);
        }
    }

    float sr = 44100.0f;
    std::array<int, 16> held {};
    int numHeld = 0, attackSamples = 0;
    bool gate = false;
    float targetNote = 36.0f, currentNote = 36.0f, bend = 0.0f, velocity = 1.0f;
    float amp = 0.0f, phase = 0.0f, pitchEnvTime = 1.0e9f, clickEnv = 0.0f;
    float tune = 0.0f, glideCoeff = 0.0f, pitchAmt = 0.0f, pitchTime = 0.03f, clickAmt = 0.0f;
    float decayCoeff = 0.999f, releaseCoeff = 0.99f, driveAmt = 0.0f, clickDecay = 0.99f;
    Svf tone;
    OnePole dc;
    Noise noise;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> volume { 1.0f };
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SubBoom();
}
