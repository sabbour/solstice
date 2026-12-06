#pragma once

#include "PresetStateAdapter.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace juce
{
class AudioProcessor;
}

namespace solstice::host
{
class LiveAudio;

/**
 * Returns an unsupported-plugin error for another plugin name.
 * The caller owns the returned string. Any thread can call this pure function.
 * The function returns an empty string for the supported name.
 * Allocation exceptions propagate.
 */
[[nodiscard]] std::string pluginIdentityError (std::string_view name);

struct HostResult
{
    // Host operations report errors here. They do not throw.
    std::string error;

    // Any thread. If error is not empty, this function returns false.
    [[nodiscard]] bool ok() const { return error.empty(); }
};

/**
 * One copied parameter value. The result owns the name. Any thread can copy it.
 * It holds no process resource and cannot report an independent failure.
 */
struct ParameterInfo
{
    std::size_t index = 0;
    std::int64_t id = 0;
    std::string name;
    float value = 0.0F;
};

/**
 * Parameter data returned by HostSession. The result owns the vector.
 * The message thread receives it. HostResult reports collection failure.
 */
struct ParameterResult : HostResult
{
    std::vector<ParameterInfo> parameters;
};

/**
 * Offline render data. The result owns interleaved samples. A dedicated render
 * thread receives it. HostResult reports an unloaded host or render failure.
 */
struct RenderResult : HostResult
{
    std::uint32_t sampleRate = 0;
    std::size_t channels = 0;
    std::size_t frames = 0;
    std::vector<float> interleavedSamples;
};

// Owns one prepared plugin instance.
// A session does not support concurrent access.
// State calls and destruction must run on the message thread.
class HostSession
{
public:
    static constexpr double sampleRate = 48000.0;
    static constexpr int blockSize = 512;

    struct LoadResult
    {
        // The result owns the loaded plugin session.
        std::unique_ptr<HostSession> session;
        std::string error;

        // Any thread. If session exists and error is empty, this function returns true.
        [[nodiscard]] bool ok() const { return session != nullptr && error.empty(); }
    };

    // Message thread. Moves ownership. The source session no longer owns the plugin.
    HostSession (HostSession&&) noexcept;
    HostSession& operator= (HostSession&&) noexcept;
    ~HostSession();

    HostSession (const HostSession&) = delete;
    HostSession& operator= (const HostSession&) = delete;

    // Message thread. Returns a prepared session or a null session with an error.
    [[nodiscard]] static LoadResult load (const std::filesystem::path& pluginPath);

    // Message thread. Returns parameter data or an error with no data.
    [[nodiscard]] ParameterResult listParameters() const;

    // Message thread. Returns owned state bytes or an error with no bytes.
    [[nodiscard]] PluginStateBlob getState() const;

    // Message thread. The caller keeps the state. If loading fails, this function returns an error.
    [[nodiscard]] HostResult setState (const PluginStateBlob& state);

    // Call on a dedicated offline thread. This function returns owned interleaved audio or an error with no audio.
    [[nodiscard]] RenderResult renderFixedMidi();

    // Any thread. This function returns true while LiveAudio owns live processing.
    // It does not report an independent failure.
    [[nodiscard]] bool isLive() const noexcept;

private:
    friend class LiveAudio;

    class Impl;
    explicit HostSession (std::unique_ptr<Impl>);
    juce::AudioProcessor* audioProcessor() const noexcept;
    void setLive (bool live) noexcept;
    std::unique_ptr<Impl> impl;
};
} // namespace solstice::host
