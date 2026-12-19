#include "audio/AudioSystem.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <thread>

namespace {

void WriteU16(std::ofstream& stream, std::uint16_t value) {
    const char bytes[] = {
        static_cast<char>(value & 0xffu),
        static_cast<char>((value >> 8u) & 0xffu)};
    stream.write(bytes, sizeof(bytes));
}

void WriteU32(std::ofstream& stream, std::uint32_t value) {
    const char bytes[] = {
        static_cast<char>(value & 0xffu),
        static_cast<char>((value >> 8u) & 0xffu),
        static_cast<char>((value >> 16u) & 0xffu),
        static_cast<char>((value >> 24u) & 0xffu)};
    stream.write(bytes, sizeof(bytes));
}

bool WriteWave(const std::filesystem::path& path) {
    constexpr std::uint32_t sampleRate = 8000;
    constexpr std::uint32_t frames = sampleRate;
    constexpr std::uint32_t dataBytes = frames * 2;
    std::ofstream stream(path, std::ios::binary);
    stream.write("RIFF", 4);
    WriteU32(stream, 36 + dataBytes);
    stream.write("WAVEfmt ", 8);
    WriteU32(stream, 16);
    WriteU16(stream, 1);
    WriteU16(stream, 1);
    WriteU32(stream, sampleRate);
    WriteU32(stream, sampleRate * 2);
    WriteU16(stream, 2);
    WriteU16(stream, 16);
    stream.write("data", 4);
    WriteU32(stream, dataBytes);
    for (std::uint32_t frame = 0; frame < frames; ++frame) {
        const auto sample = static_cast<std::int16_t>(static_cast<int>(frame % 200u) - 100);
        WriteU16(stream, static_cast<std::uint16_t>(sample));
    }
    return stream.good();
}

bool Near(float actual, float expected, float tolerance = 0.002f) {
    return std::fabs(actual - expected) <= tolerance;
}

} // namespace

int main() {
    int failures = 0;
    auto expect = [&](bool condition, const std::string& message) {
        if (!condition) {
            std::cerr << "FAIL: " << message << '\n';
            ++failures;
        }
    };
    const auto temporary = std::filesystem::temp_directory_path() /
        ("astra-audio-" + std::to_string(
            std::chrono::high_resolution_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(temporary);
    const auto wave = temporary / "preview.wav";
    expect(WriteWave(wave), "binary WAV fixture is written");

    astra::AudioSystem audio;
    expect(audio.Initialize(), "null-backed miniaudio engine initializes without an audio device");
    expect(!audio.IsPreviewLoaded() && !audio.IsPreviewPlaying(), "preview starts unloaded and silent");
    expect(!audio.PlayPreview(), "play is rejected without a loaded preview");
    expect(audio.LoadPreview(wave), "streamed WAV preview loads");
    expect(audio.IsPreviewLoaded() && !audio.IsPreviewPlaying(), "loading alone does not start playback");
    expect(Near(audio.PreviewTime(), 0.0f), "a new preview starts at zero");
    expect(Near(audio.PreviewDuration(), 1.0f, 0.02f), "WAV duration comes from the decoder");

    audio.SetPreviewVolume(2.0f);
    expect(Near(audio.PreviewVolume(), 1.0f), "preview volume clamps to one");
    audio.SetPreviewVolume(-1.0f);
    expect(Near(audio.PreviewVolume(), 0.0f), "preview volume clamps to zero");
    audio.SetPreviewVolume(0.35f);
    expect(Near(audio.PreviewVolume(), 0.35f), "preview volume is independent and persistent");

    expect(audio.PlayMusic(wave, true, 0.2f), "independent music channel starts");
    expect(audio.PlayPreview(), "preview play starts the loaded stream");
    expect(audio.IsPreviewPlaying(), "preview reports playing");
    audio.StopMusic();
    expect(!audio.IsMusicPlaying() && audio.IsPreviewPlaying(), "stopping music does not stop preview");
    audio.SetSimulationPaused(true);
    expect(audio.IsPreviewPlaying(), "simulation pause does not pause asset preview");
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    expect(audio.PreviewTime() > 0.0f, "null backend advances the real stream cursor");

    audio.PausePreview();
    expect(!audio.IsPreviewPlaying() && audio.IsPreviewPaused(), "pause stops playback and reports paused state");
    const float pausedAt = audio.PreviewTime();
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    expect(Near(audio.PreviewTime(), pausedAt), "pause preserves the cursor while time passes");
    expect(audio.SeekPreview(0.25f), "seek works while paused");
    expect(Near(audio.PreviewTime(), 0.25f), "paused seek updates the displayed cursor");
    expect(audio.PlayPreview(), "play resumes a paused stream");
    expect(audio.IsPreviewPlaying() && !audio.IsPreviewPaused() && audio.PreviewTime() >= 0.24f,
        "resume starts from the paused/seek position and clears paused state");
    audio.SetSimulationPaused(false);
    expect(audio.IsPreviewPlaying(), "simulation resume does not alter preview transport");

    audio.StopPreview();
    expect(!audio.IsPreviewPlaying() && !audio.IsPreviewPaused(), "stop ends playback and clears paused state");
    expect(Near(audio.PreviewTime(), 0.0f), "stop rewinds to zero");
    expect(audio.PlayPreview() && audio.IsPreviewPlaying(), "play restarts a stopped preview");
    expect(audio.PreviewTime() < 0.1f, "restart after stop begins at zero");
    audio.StopPreview();
    expect(audio.SeekPreview(-10.0f) && Near(audio.PreviewTime(), 0.0f),
        "negative seeks clamp to the start");
    expect(audio.SeekPreview(10.0f) && Near(audio.PreviewTime(), audio.PreviewDuration(), 0.02f),
        "seeks beyond the stream clamp to its duration");
    expect(!audio.SeekPreview(std::numeric_limits<float>::quiet_NaN()), "NaN seek is rejected");
    expect(!audio.SeekPreview(std::numeric_limits<float>::infinity()), "infinite seek is rejected");

    audio.UnloadPreview();
    expect(!audio.IsPreviewLoaded() && !audio.IsPreviewPlaying(), "unload releases the preview channel");
    expect(Near(audio.PreviewTime(), 0.0f) && Near(audio.PreviewDuration(), 0.0f),
        "an unloaded preview has no cursor or duration");
    expect(!audio.LoadPreview(temporary / "missing.wav"), "a missing file reports load failure");
    expect(!audio.IsPreviewLoaded(), "failed load leaves no stale preview");

    audio.Shutdown();
    std::error_code ignored;
    std::filesystem::remove_all(temporary, ignored);
    if (failures == 0) std::cout << "All audio preview tests passed\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
