#include "Model.h"

#if JUCE_WINDOWS
 #include <windows.h>
 #include <shellapi.h>
 #pragma comment (lib, "shell32.lib")
#endif

namespace apb::app::Platform
{
    juce::String osKey()
    {
       #if JUCE_WINDOWS
        return "windows";
       #elif JUCE_MAC
        return "macos";
       #else
        return "linux";
       #endif
    }

    juce::String osLabel()
    {
       #if JUCE_WINDOWS
        return "Windows";
       #elif JUCE_MAC
        return "macOS";
       #else
        return "Linux";
       #endif
    }

    juce::File vst3Dir()
    {
       #if JUCE_WINDOWS
        return juce::File (juce::SystemStats::getEnvironmentVariable ("CommonProgramFiles", "C:\\Program Files\\Common Files"))
                   .getChildFile ("VST3");
       #elif JUCE_MAC
        return juce::File ("~/Library/Audio/Plug-Ins/VST3");
       #else
        return juce::File ("~/.vst3");
       #endif
    }

    juce::File auDir()
    {
       #if JUCE_MAC
        return juce::File ("~/Library/Audio/Plug-Ins/Components");
       #else
        return {};
       #endif
    }

    juce::File appDataDir()
    {
       #if JUCE_MAC
        return juce::File ("~/Library/Application Support/AudioPlugins");
       #else
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("AudioPlugins");
       #endif
    }

    juce::Array<juce::File> setupManifests()
    {
        const juce::String name ("installed-by-setup.json");
        juce::Array<juce::File> files { appDataDir().getChildFile (name) };
       #if JUCE_WINDOWS
        // Windows-Setup laeuft als Administrator und schreibt nach C:\ProgramData\AudioPlugins
        files.add (juce::File::getSpecialLocation (juce::File::commonApplicationDataDirectory)
                       .getChildFile ("AudioPlugins").getChildFile (name));
       #endif
        return files;
    }

    juce::File userSampleDir()
    {
       #if JUCE_LINUX
        return juce::File ("~/.local/share/AudioPlugins/Samples");
       #else
        return appDataDir().getChildFile ("Samples");
       #endif
    }

    juce::Array<juce::File> sampleDirs()
    {
        juce::Array<juce::File> dirs { userSampleDir() };
       #if JUCE_WINDOWS
        dirs.add (juce::File::getSpecialLocation (juce::File::commonApplicationDataDirectory).getChildFile ("AudioPlugins/Samples"));
       #elif JUCE_MAC
        dirs.add (juce::File ("/Library/Application Support/AudioPlugins/Samples"));
       #else
        dirs.add (juce::File ("/usr/share/AudioPlugins/Samples"));
       #endif
        return dirs;
    }

    bool canWrite (const juce::File& dir)
    {
        if (! dir.isDirectory() && ! dir.createDirectory().wasOk())
            return false;
        const auto probe = dir.getChildFile (".audioplugins-write-test");
        const bool ok = probe.replaceWithText ("ok");
        probe.deleteFile();
        return ok;
    }

    bool runElevated (const juce::String& exe, const juce::String& params)
    {
       #if JUCE_WINDOWS
        SHELLEXECUTEINFOW info {};
        info.cbSize = sizeof (info);
        info.fMask = SEE_MASK_NOCLOSEPROCESS;
        info.lpVerb = L"runas";
        info.lpFile = exe.toWideCharPointer();
        info.lpParameters = params.toWideCharPointer();
        info.nShow = SW_HIDE;

        if (! ShellExecuteExW (&info) || info.hProcess == nullptr)
            return false; // z.B. UAC-Abfrage abgelehnt

        WaitForSingleObject (info.hProcess, 5 * 60 * 1000);
        DWORD code = 1;
        GetExitCodeProcess (info.hProcess, &code);
        CloseHandle (info.hProcess);
        return code == 0;
       #else
        juce::ignoreUnused (exe, params);
        return false;
       #endif
    }

    void reveal (const juce::File& f)
    {
        if (f.exists())
            f.revealToUser();
        else if (f.getParentDirectory().exists())
            f.getParentDirectory().startAsProcess();
    }
}
