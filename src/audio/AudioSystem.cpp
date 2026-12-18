#include "audio/AudioSystem.h"

#include <unordered_map>
#include <utility>

#include "core/Log.h"

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio/miniaudio.h"

namespace astra {

struct AudioSystem::Impl {
    struct SoundEntry {
        ma_sound Sound{};
        bool Initialized = false;
        bool Spatial = true;
        bool ResumeAfterPause = false;
        ma_uint64 PausedFrame = 0;

        ~SoundEntry() {
            if (Initialized) ma_sound_uninit(&Sound);
        }
    };

    ma_engine Engine{};
    bool EngineInitialized = false;
    std::unordered_map<std::string, std::unique_ptr<SoundEntry>> Sounds;
    ma_sound Music{};
    bool MusicInitialized = false;
    float MusicVolume = 0.35f;
    bool SimulationPaused = false;

    bool InitializeSound(ma_sound& sound, const std::filesystem::path& path, ma_uint32 flags) {
#ifdef _WIN32
        return ma_sound_init_from_file_w(&Engine, path.wstring().c_str(), flags,
            nullptr, nullptr, &sound) == MA_SUCCESS;
#else
        return ma_sound_init_from_file(&Engine, path.string().c_str(), flags,
            nullptr, nullptr, &sound) == MA_SUCCESS;
#endif
    }
};

AudioSystem::AudioSystem() : m_impl(std::make_unique<Impl>()) {
}

AudioSystem::~AudioSystem() {
    Shutdown();
}

bool AudioSystem::Initialize() {
    if (m_impl->EngineInitialized) return true;
    const ma_result result = ma_engine_init(nullptr, &m_impl->Engine);
    if (result != MA_SUCCESS) {
        Log::Warn("Audio initialization failed (result " + std::to_string(result) + "); continuing silently");
        return false;
    }
    m_impl->EngineInitialized = true;
    ma_engine_set_volume(&m_impl->Engine, 0.8f);
    Log::Info("miniaudio engine initialized");
    return true;
}

void AudioSystem::Shutdown() {
    if (!m_impl) return;
    for (auto& entry : m_impl->Sounds) {
        if (entry.second->Initialized) {
            ma_sound_uninit(&entry.second->Sound);
            entry.second->Initialized = false;
        }
    }
    m_impl->Sounds.clear();
    m_impl->SimulationPaused = false;
    if (m_impl->MusicInitialized) {
        ma_sound_uninit(&m_impl->Music);
        m_impl->MusicInitialized = false;
    }
    if (m_impl->EngineInitialized) {
        ma_engine_uninit(&m_impl->Engine);
        m_impl->EngineInitialized = false;
    }
}

bool AudioSystem::IsInitialized() const {
    return m_impl && m_impl->EngineInitialized;
}

bool AudioSystem::LoadSound(const std::string& name, const std::filesystem::path& path, bool spatial) {
    if (!IsInitialized()) return false;
    auto entry = std::make_unique<Impl::SoundEntry>();
    if (!m_impl->InitializeSound(entry->Sound, path, MA_SOUND_FLAG_DECODE)) {
        Log::Warn("Could not load sound '" + path.string() + "'");
        return false;
    }
    entry->Initialized = true;
    entry->Spatial = spatial;
    ma_sound_set_spatialization_enabled(&entry->Sound, spatial ? MA_TRUE : MA_FALSE);
    ma_sound_set_attenuation_model(&entry->Sound, ma_attenuation_model_inverse);
    ma_sound_set_min_distance(&entry->Sound, 1.0f);
    ma_sound_set_max_distance(&entry->Sound, 40.0f);
    m_impl->Sounds[name] = std::move(entry);
    return true;
}

bool AudioSystem::PlaySound(const std::string& name) {
    if (!IsInitialized()) return false;
    const auto found = m_impl->Sounds.find(name);
    if (found == m_impl->Sounds.end()) return false;
    Impl::SoundEntry& entry = *found->second;
    entry.ResumeAfterPause = false;
    ma_sound_stop(&entry.Sound);
    ma_sound_seek_to_pcm_frame(&entry.Sound, 0);
    ma_sound_set_spatialization_enabled(&entry.Sound, MA_FALSE);
    return ma_sound_start(&entry.Sound) == MA_SUCCESS;
}

bool AudioSystem::PlaySound(const std::string& name, const Vec3& position) {
    if (!IsInitialized()) return false;
    const auto found = m_impl->Sounds.find(name);
    if (found == m_impl->Sounds.end()) return false;
    Impl::SoundEntry& entry = *found->second;
    entry.ResumeAfterPause = false;
    ma_sound_stop(&entry.Sound);
    ma_sound_seek_to_pcm_frame(&entry.Sound, 0);
    ma_sound_set_spatialization_enabled(&entry.Sound, entry.Spatial ? MA_TRUE : MA_FALSE);
    ma_sound_set_position(&entry.Sound, position.x, position.y, position.z);
    return ma_sound_start(&entry.Sound) == MA_SUCCESS;
}

bool AudioSystem::PlayMusic(const std::filesystem::path& path, bool loop, float volume) {
    if (!IsInitialized()) return false;
    if (m_impl->MusicInitialized) {
        ma_sound_uninit(&m_impl->Music);
        m_impl->MusicInitialized = false;
    }
    if (!m_impl->InitializeSound(m_impl->Music, path, MA_SOUND_FLAG_STREAM)) {
        Log::Warn("Could not load music '" + path.string() + "'");
        return false;
    }
    m_impl->MusicInitialized = true;
    m_impl->MusicVolume = Saturate(volume);
    ma_sound_set_looping(&m_impl->Music, loop ? MA_TRUE : MA_FALSE);
    ma_sound_set_volume(&m_impl->Music, m_impl->MusicVolume);
    ma_sound_set_spatialization_enabled(&m_impl->Music, MA_FALSE);
    return ma_sound_start(&m_impl->Music) == MA_SUCCESS;
}

void AudioSystem::StopMusic() {
    if (!m_impl || !m_impl->MusicInitialized) return;
    ma_sound_stop(&m_impl->Music);
    ma_sound_seek_to_pcm_frame(&m_impl->Music, 0);
}

bool AudioSystem::IsMusicPlaying() const {
    return m_impl && m_impl->MusicInitialized && ma_sound_is_playing(&m_impl->Music) == MA_TRUE;
}

void AudioSystem::SetMusicVolume(float volume) {
    if (!m_impl) return;
    m_impl->MusicVolume = Saturate(volume);
    if (m_impl->MusicInitialized) ma_sound_set_volume(&m_impl->Music, m_impl->MusicVolume);
}

float AudioSystem::MusicVolume() const {
    return m_impl ? m_impl->MusicVolume : 0.0f;
}

void AudioSystem::SetSimulationPaused(bool paused) {
    if (!IsInitialized() || m_impl->SimulationPaused == paused) return;
    m_impl->SimulationPaused = paused;
    for (auto& pair : m_impl->Sounds) {
        Impl::SoundEntry& entry = *pair.second;
        if (!entry.Initialized) continue;
        if (paused) {
            entry.ResumeAfterPause = ma_sound_is_playing(&entry.Sound) == MA_TRUE;
            if (entry.ResumeAfterPause) {
                ma_sound_get_cursor_in_pcm_frames(&entry.Sound, &entry.PausedFrame);
                ma_sound_stop(&entry.Sound);
            }
        } else if (entry.ResumeAfterPause) {
            ma_sound_seek_to_pcm_frame(&entry.Sound, entry.PausedFrame);
            if (ma_sound_start(&entry.Sound) != MA_SUCCESS) {
                Log::Warn("Could not resume a paused sound effect");
            }
            entry.ResumeAfterPause = false;
        }
    }
}

void AudioSystem::SetListener(const Vec3& position, const Vec3& forward, const Vec3& up) {
    if (!IsInitialized()) return;
    ma_engine_listener_set_position(&m_impl->Engine, 0, position.x, position.y, position.z);
    ma_engine_listener_set_direction(&m_impl->Engine, 0, forward.x, forward.y, forward.z);
    ma_engine_listener_set_world_up(&m_impl->Engine, 0, up.x, up.y, up.z);
}

} // namespace astra
