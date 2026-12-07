#pragma once

#include "PluginBase.h"
#include <atomic>

/*
    Sample-Kits fuer Groove Kit:
    - KitData: alle Samples eines Kits im RAM (16 Bit, Stereo) + Notenbelegung aus kit.json
    - KitLoader: laedt Kits in einem Hintergrund-Thread und uebergibt sie lock-frei an den Audio-Thread
    - SampleVoice: spielt ein Sample mit Tonhoehe, Abkling-Huellkurve und Choke ab
*/
namespace apb::groovekit
{
    constexpr int numChannels = 6;                       // Kick, Snare, Hi-Hat, Toms, Crash, Ride
    constexpr int electronicKit = 2;                     // Index des Synthese-Kits im Parameter "kit"

    /** Name des Kit-Ordners zum Index des Parameters "kit" (leer = Synthese). */
    juce::String kitFolderName (int kitIndex);

    struct Sample
    {
        std::vector<juce::int16> data;                   // Stereo, verschraenkt (L, R, L, R ...)
        int frames = 0;
        double sampleRate = 44100.0;

        float get (int frame, int ch) const noexcept
        {
            return frame < 0 || frame >= frames ? 0.0f : (float) data[(size_t) (frame * 2 + ch)] * (1.0f / 32768.0f);
        }
    };

    struct Layer
    {
        float db = 0.0f;                                 // Anschlagspegel dieser Ebene
        std::vector<const Sample*> samples;              // Round-Robins
    };

    struct Articulation
    {
        juce::String name;
        int group = 0;
        std::vector<Layer> layers;
        juce::uint32 chokedBy = 0;                       // Bitmaske der Artikulationen, die diese abwuergen
        int lastRoundRobin = -1;                         // nur vom Audio-Thread benutzt
    };

    struct NoteMapping
    {
        int articulation = -1;
        float tune = 0.0f, gainDb = 0.0f;
    };

    struct KitData
    {
        int kitIndex = -1;
        juce::String shortCredit;
        std::vector<std::unique_ptr<Sample>> samples;
        std::vector<Articulation> articulations;
        std::array<NoteMapping, 128> notes {};
        size_t bytes = 0;
    };

    //==============================================================================
    class KitLoader : private juce::Thread
    {
    public:
        enum class State { idle, loading, ready, missing };

        KitLoader();
        ~KitLoader() override;

        /** Laedt synchron (z.B. in prepareToPlay). nullptr, wenn das Kit fehlt. */
        static std::unique_ptr<KitData> load (int kitIndex);

        /** Sucht den Sample-Ordner eines Kits (APB_SAMPLE_DIR, Benutzer-, System-Ordner). */
        static juce::File findKitFolder (int kitIndex);

        // --- Audio-Thread (lock-frei)
        void request (int kitIndex) noexcept;
        KitData* takeReady() noexcept { return ready.exchange (nullptr); }
        void retire (KitData* old) noexcept;

        // --- beliebiger Thread
        State getState (int kitIndex) const noexcept;
        void setLoadedSynchronously (int kitIndex) noexcept { loadedIndex.store (kitIndex); requested.store (kitIndex); }

    private:
        void run() override;
        void freeRetired();

        std::atomic<int> requested { -1 }, loadedIndex { -1 }, loadingIndex { -1 };
        std::atomic<juce::uint32> missingMask { 0 };
        std::atomic<KitData*> ready { nullptr };
        std::array<std::atomic<KitData*>, 8> retired {};
    };

    //==============================================================================
    /** Abspielstimme fuer ein Sample. */
    struct SampleVoice
    {
        bool active = false;
        int group = 0, articulation = -1;
        juce::uint64 age = 0;

        void start (const Sample& s, int art, int grp, float gain, double step, float decay01, double hostRate) noexcept;
        void choke() noexcept { choking = true; }
        void render (float* outL, float* outR, int num) noexcept;

    private:
        const Sample* sample = nullptr;
        double pos = 0.0, inc = 1.0;
        float gain = 1.0f, env = 1.0f, envCoef = 1.0f, chokeGain = 1.0f, chokeCoef = 0.99f;
        int holdSamples = 0;
        bool choking = false;
    };
}
