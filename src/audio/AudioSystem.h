#pragma once

#include <filesystem>
#include <memory>
#include <string>

#include "core/Math.h"

namespace astra {

class AudioSystem {
public:
    AudioSystem();
    ~AudioSystem();

    AudioSystem(const AudioSystem&) = delete;
    AudioSystem& operator=(const AudioSystem&) = delete;

    bool Initialize();
    void Shutdown();
    bool IsInitialized() const;

    bool LoadSound(const std::string& name, const std::filesystem::path& path, bool spatial = true);
    bool PlaySound(const std::string& name);
    bool PlaySound(const std::string& name, const Vec3& position);
    bool PlayMusic(const std::filesystem::path& path, bool loop = true, float volume = 0.35f);
    void StopMusic();
    bool IsMusicPlaying() const;
    void SetMusicVolume(float volume);
    float MusicVolume() const;

    // Independent asset-preview channel. Loading is silent; Play resumes from
    // the current cursor, Pause preserves it, and Stop rewinds to zero.
    bool LoadPreview(const std::filesystem::path& path);
    void UnloadPreview();
    bool PlayPreview();
    void PausePreview();
    void StopPreview();
    bool IsPreviewLoaded() const;
    bool IsPreviewPlaying() const;
    bool IsPreviewPaused() const;
    float PreviewTime() const;
    float PreviewDuration() const;
    bool SeekPreview(float seconds);
    void SetPreviewVolume(float volume);
    float PreviewVolume() const;

    // Pauses positional/non-positional effects at their current PCM cursor.
    // Intentional music is independent and remains under explicit UI control.
    void SetSimulationPaused(bool paused);
    void SetListener(const Vec3& position, const Vec3& forward, const Vec3& up);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace astra
