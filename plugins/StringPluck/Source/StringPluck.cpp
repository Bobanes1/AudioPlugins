#include "PluginBase.h"
#include "dsp/Oscillators.h"
#include "dsp/Svf.h"

namespace
{
    using apb::dsp::Noise;
    using apb::dsp::Svf;
    using apb::dsp::OnePole;

    struct Sound : public juce::SynthesiserSound
    {
        bool appliesToNote (int) override    { return true; }
        bool appliesToChannel (int) override { return true; }
    };

    constexpr int maxDelay = 4096; // reicht bis ca. 12 Hz bei 48 kHz (Ringpuffer, Zweierpotenz)

    /** Phasenverzoegerung (in Samples) eines Einpol-Tiefpasses y = a*x + (1-a)*y[-1] bei Kreisfrequenz w. */
    float lowpassPhaseDelay (float a, float w)
    {
        const auto b = 1.0f - a;
        return std::atan2 (b * std::sin (w), 1.0f - b * std::cos (w)) / w;
    }

    /** Phasenverzoegerung eines Allpasses 1. Ordnung (c + z^-1) / (1 + c z^-1) bei w. */
    float allpassPhaseDelay (float c, float w)
    {
        const auto num = std::atan2 (-std::sin (w), c + std::cos (w));
        const auto den = std::atan2 (-c * std::sin (w), 1.0f + c * std::cos (w));
        return -(num - den) / w;
    }
}

//==============================================================================
/**
    Eine Saite (Karplus-Strong): Ringpuffer -> Tiefpass (Daempfung) -> Allpass (Feinstimmung) -> Rueckkopplung.
    Die Gesamtverzoegerung der Schleife wird auf genau sr / f abgestimmt.
*/
class PluckVoice : public juce::SynthesiserVoice
{
public:
    explicit PluckVoice (apb::PluginBase& p, juce::uint32 seed)
    {
        body = p.raw ("body");         pick = p.raw ("pick");       position = p.raw ("position");
        damping = p.raw ("damping");   decay = p.raw ("decay");     release = p.raw ("release");
        width = p.raw ("width");
        noise.seed (seed);
    }

    bool canPlaySound (juce::SynthesiserSound* s) override { return dynamic_cast<Sound*> (s) != nullptr; }

    void startNote (int note, float velocity, juce::SynthesiserSound*, int) override
    {
        const auto sr = (float) getSampleRate();
        freq = (float) juce::MidiMessage::getMidiNoteInHertz (note);
        const auto w = juce::MathConstants<float>::twoPi * freq / sr;

        // Daempfung: Tiefpass in der Schleife, hoehere Noten etwas heller
        a = juce::jlimit (0.05f, 1.0f, 1.0f - 0.9f * damping->load() / 100.0f * (1.0f - 0.4f * velocity));

        // Gesamtverzoegerung = Ringpuffer (ganzzahlig) + Tiefpass + Allpass
        const auto period = sr / freq;
        const auto lpDelay = lowpassPhaseDelay (a, w);
        auto rest = period - lpDelay;
        len = juce::jlimit (2, maxDelay - 2, (int) std::floor (rest - 0.5f));
        auto frac = rest - (float) len;              // 0.5 .. 1.5 -> gut konditionierter Allpass
        // zwei Korrekturschritte: Allpass-Verzoegerung bei w statt Naeherung bei w=0
        float d = frac;
        for (int it = 0; it < 2; ++it)
        {
            const auto c = (1.0f - d) / (1.0f + d);
            d += frac - allpassPhaseDelay (c, w);
        }
        apCoeff = (1.0f - d) / (1.0f + d);
        apState = apIn = 0.0f;
        lpState = 0.0f;

        // Rueckkopplung: -60 dB nach "decay" Sekunden
        holdGain = std::pow (0.001f, 1.0f / (decay->load() * freq));
        releaseGain = std::pow (0.001f, 1.0f / (release->load() * 0.001f * freq));
        loopGain = holdGain;

        // Anregung: Rauschen, je nach Pick gefiltert, Zupfposition als Kammfilter
        const int pickType = juce::roundToInt (pick->load());
        const float pickCoeff[] = { 0.18f, 0.5f, 1.0f };
        OnePole shape;
        shape.a = pickCoeff[juce::jlimit (0, 2, pickType)] * (0.5f + 0.5f * velocity);
        const int combDelay = juce::jmax (1, (int) ((float) len * position->load() / 100.0f));

        std::array<float, maxDelay> excite {};
        float mean = 0.0f;
        for (int i = 0; i < len; ++i)
        {
            excite[(size_t) i] = shape.lowpass (noise.next());
            mean += excite[(size_t) i];
        }
        mean /= (float) len;
        float peak = 1.0e-6f;
        for (int i = 0; i < len; ++i)
        {
            const auto x = excite[(size_t) i] - mean;
            const auto delayed = i >= combDelay ? excite[(size_t) (i - combDelay)] - mean : 0.0f;
            line[(size_t) i] = x - delayed;
            peak = juce::jmax (peak, std::abs (line[(size_t) i]));
        }
        const auto amp = velocity * 0.5f / peak;
        for (int i = 0; i < len; ++i) line[(size_t) i] *= amp;
        writePos = 0; // naechster Schreibvorgang ueberschreibt das aelteste Sample

        // Resonanzkoerper
        const int bodyType = juce::jlimit (0, 2, juce::roundToInt (body->load()));
        static constexpr float bodyHz[3][3] = { { 105.0f, 210.0f, 2400.0f }, { 280.0f, 900.0f, 3500.0f }, { 480.0f, 1500.0f, 3200.0f } };
        static constexpr float bodyQ[3][3]  = { { 2.5f, 2.0f, 1.2f },        { 1.5f, 1.2f, 1.0f },        { 4.0f, 3.0f, 2.0f } };
        static constexpr float bodyG[3][3]  = { { 0.9f, 0.6f, 0.25f },       { 0.4f, 0.3f, 0.2f },        { 0.5f, 0.6f, 0.5f } };
        for (int k = 0; k < 3; ++k)
        {
            resonators[(size_t) k].reset();
            resonators[(size_t) k].set (bodyHz[bodyType][k], bodyQ[bodyType][k], sr);
            resGain[(size_t) k] = bodyG[bodyType][k];
        }
        dcBlock.set (20.0f, sr);
        dcBlock.reset();

        // Panorama nach Tonhoehe
        const auto pan = juce::jlimit (-1.0f, 1.0f, (float) (note - 60) / 24.0f) * width->load() / 100.0f;
        const auto angle = (pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
        panL = std::cos (angle) * 1.41f;
        panR = std::sin (angle) * 1.41f;

        silentSamples = 0;
    }

    void stopNote (float, bool allowTailOff) override
    {
        if (allowTailOff)
            loopGain = releaseGain;
        else
            clearCurrentNote();
    }

    using juce::SynthesiserVoice::renderNextBlock;
    void pitchWheelMoved (int) override {}
    void controllerMoved (int, int) override {}

    void renderNextBlock (juce::AudioBuffer<float>& out, int start, int num) override
    {
        if (! isVoiceActive())
            return;

        const bool stereo = out.getNumChannels() > 1;
        const auto b = 1.0f - a;

        for (int i = 0; i < num; ++i)
        {
            // Ringpuffer der Laenge len: aeltestes Sample lesen
            const auto y = line[(size_t) writePos];

            // Schleifenfilter: Tiefpass + Allpass + Verlust
            lpState = a * y + b * lpState;
            const auto ap = apCoeff * lpState + apIn - apCoeff * apState;
            apIn = lpState;
            apState = ap;
            line[(size_t) writePos] = ap * loopGain;
            writePos = writePos + 1 >= len ? 0 : writePos + 1;

            // Resonanzkoerper
            auto s = y * 0.6f;
            for (int k = 0; k < 3; ++k)
            {
                resonators[(size_t) k].process (y);
                s += resonators[(size_t) k].bp * resGain[(size_t) k];
            }
            s = dcBlock.highpass (s);

            if (stereo)
            {
                out.addSample (0, start + i, s * panL);
                out.addSample (1, start + i, s * panR);
            }
            else
            {
                out.addSample (0, start + i, s);
            }

            // Stimme freigeben, sobald sie verklungen ist
            silentSamples = std::abs (s) < 1.0e-4f ? silentSamples + 1 : 0;
            if (silentSamples > 2048)
            {
                clearCurrentNote();
                break;
            }
        }
    }

private:
    std::atomic<float> *body, *pick, *position, *damping, *decay, *release, *width;
    std::array<float, maxDelay> line {};
    int len = 100, writePos = 0, silentSamples = 0;
    float freq = 440.0f, a = 0.5f, lpState = 0.0f, apCoeff = 0.0f, apIn = 0.0f, apState = 0.0f;
    float loopGain = 0.99f, holdGain = 0.99f, releaseGain = 0.9f, panL = 1.0f, panR = 1.0f;
    std::array<Svf, 3> resonators;
    std::array<float, 3> resGain {};
    OnePole dcBlock;
    Noise noise;
};

//==============================================================================
/** String Pluck - polyphone gezupfte Saiten (Physical Modeling, 12 Stimmen). */
class StringPluck : public apb::PluginBase
{
public:
    StringPluck()
    {
        for (int i = 0; i < 12; ++i)
            synth.addVoice (new PluckVoice (*this, 0x9e3779b9u * (juce::uint32) (i + 1)));
        synth.addSound (new Sound());
    }

    void prepare (double sampleRate, int) override
    {
        synth.setCurrentPlaybackSampleRate (sampleRate);
        volume.reset (sampleRate, 0.05);
        volume.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (get ("volume")));
    }

    void resetState() override { synth.allNotesOff (0, false); }

    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        synth.renderNextBlock (buffer, midi, 0, buffer.getNumSamples());
        volume.setTargetValue (juce::Decibels::decibelsToGain (get ("volume")));
        volume.applyGain (buffer, buffer.getNumSamples());
    }

private:
    juce::Synthesiser synth;
    juce::SmoothedValue<float> volume;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new StringPluck();
}
