#include "PluginState.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace solstice::plugin
{
namespace
{
constexpr std::array<std::uint8_t, 4> magic {'S', 'L', 'V', '3'};
constexpr std::size_t fixedHeaderSize = 52;
constexpr std::size_t documentHeaderSize = 12;
constexpr std::size_t digestSize = 64;
// Version 6 adds Arp start to the end of the 91-byte record of versions 3 to 5.
constexpr std::size_t legacyPerformanceSize = 91;
constexpr std::size_t performanceSize = 92;
constexpr std::size_t clockSize = 5;
constexpr std::size_t patternRoutesSize = 3 * synth::arpRouteLimits.size() * 3;
constexpr std::uint64_t maximumPresetBytes = 64ULL * 1024ULL * 1024ULL;
constexpr std::uint32_t maximumPathBytes = 32U * 1024U;

// Strict RFC 3629 UTF-8 validator: rejects NUL, overlong forms, surrogates,
// code points above U+10FFFF, truncated sequences, and bad continuation bytes.
bool validPathText (const std::uint8_t* const text, const std::uint32_t size)
{
    if (size == 0)
        return true;
    std::uint32_t i = 0;
    while (i < size)
    {
        const std::uint8_t b0 = text[i];
        if (b0 == 0)
            return false;
        if (b0 < 0x80u)
        {
            ++i;
            continue;
        }
        if (b0 >= 0xc2u && b0 <= 0xdfu)
        {
            if (i + 1 >= size || (text[i + 1] & 0xc0u) != 0x80u)
                return false;
            i += 2;
        }
        else if (b0 >= 0xe0u && b0 <= 0xefu)
        {
            if (i + 2 >= size)
                return false;
            const std::uint8_t b1 = text[i + 1];
            const std::uint8_t b2 = text[i + 2];
            if ((b1 & 0xc0u) != 0x80u || (b2 & 0xc0u) != 0x80u)
                return false;
            if (b0 == 0xe0u && b1 < 0xa0u)
                return false;
            if (b0 == 0xedu && b1 >= 0xa0u)
                return false;
            i += 3;
        }
        else if (b0 >= 0xf0u && b0 <= 0xf4u)
        {
            if (i + 3 >= size)
                return false;
            const std::uint8_t b1 = text[i + 1];
            const std::uint8_t b2 = text[i + 2];
            const std::uint8_t b3 = text[i + 3];
            if ((b1 & 0xc0u) != 0x80u || (b2 & 0xc0u) != 0x80u || (b3 & 0xc0u) != 0x80u)
                return false;
            if (b0 == 0xf0u && b1 < 0x90u)
                return false;
            if (b0 == 0xf4u && b1 >= 0x90u)
                return false;
            i += 4;
        }
        else
        {
            return false;
        }
    }
    return true;
}

void appendUint32 (
    std::vector<std::uint8_t>& bytes, const std::uint32_t value)
{
    for (std::size_t shift = 0; shift < sizeof (value); ++shift)
        bytes.push_back (static_cast<std::uint8_t> (value >> (shift * 8U)));
}

void appendUint64 (
    std::vector<std::uint8_t>& bytes, const std::uint64_t value)
{
    for (std::size_t shift = 0; shift < sizeof (value); ++shift)
        bytes.push_back (static_cast<std::uint8_t> (value >> (shift * 8U)));
}

std::uint32_t readUint32 (const std::uint8_t* bytes)
{
    std::uint32_t value = 0;
    for (std::size_t index = 0; index < 4; ++index)
        value |= static_cast<std::uint32_t> (bytes[index]) << (index * 8U);
    return value;
}

std::uint64_t readUint64 (const std::uint8_t* bytes)
{
    std::uint64_t value = 0;
    for (std::size_t index = 0; index < 8; ++index)
        value |= static_cast<std::uint64_t> (bytes[index]) << (index * 8U);
    return value;
}

void appendFloat (std::vector<std::uint8_t>& bytes, float value)
{
    std::uint32_t bits = 0;
    static_assert (sizeof (bits) == sizeof (value));
    std::memcpy (&bits, &value, sizeof (bits));
    appendUint32 (bytes, bits);
}

void appendUint16 (std::vector<std::uint8_t>& bytes, const int value)
{
    bytes.push_back (static_cast<std::uint8_t> (value));
    bytes.push_back (static_cast<std::uint8_t> (value >> 8));
}

int readUint16 (const std::uint8_t* bytes)
{
    return bytes[0] | (static_cast<int> (bytes[1]) << 8);
}

float readFloat (const std::uint8_t* bytes);

void appendPerformance (std::vector<std::uint8_t>& bytes, const synth::PerformanceConfig& config)
{
    const auto& chords = config.chords;
    bytes.push_back (chords.enabled);
    bytes.push_back (static_cast<std::uint8_t> (chords.root));
    bytes.push_back (static_cast<std::uint8_t> (chords.scale));
    for (const auto shape : chords.shapes)
        bytes.push_back (static_cast<std::uint8_t> (shape));
    bytes.push_back (chords.bass);
    bytes.push_back (chords.invert);
    bytes.push_back (static_cast<std::uint8_t> (chords.strum));
    bytes.push_back (static_cast<std::uint8_t> (chords.subdivision));
    bytes.push_back (config.arpeggiator);
    bytes.push_back (static_cast<std::uint8_t> (config.patternId));
    for (const auto& layer : config.layers)
    {
        bytes.push_back (static_cast<std::uint8_t> (layer.hits));
        bytes.push_back (static_cast<std::uint8_t> (layer.offset));
        bytes.push_back (static_cast<std::uint8_t> (layer.rate));
        bytes.push_back (static_cast<std::uint8_t> (layer.feel));
        bytes.push_back (static_cast<std::uint8_t> (layer.fineSubdivision));
        bytes.push_back (static_cast<std::uint8_t> (layer.octaves));
        bytes.push_back (static_cast<std::uint8_t> (layer.order));
        bytes.push_back (static_cast<std::uint8_t> (layer.gate));
    }
    bytes.push_back (static_cast<std::uint8_t> (config.swing));
    bytes.push_back (config.hold);
    bytes.push_back (config.sync);
    appendUint16 (bytes, config.freeBeatMs);
    bytes.push_back (config.audioEffects);
    for (const auto& pad : config.pads)
    {
        bytes.push_back (static_cast<std::uint8_t> (pad.effect));
        appendFloat (bytes, pad.x);
        appendFloat (bytes, pad.y);
        bytes.push_back (pad.hold);
    }
    bytes.push_back (static_cast<std::uint8_t> (config.arpStart));
}

bool readPerformance (const std::uint8_t* bytes, const std::size_t size, synth::PerformanceConfig& config)
{
    const auto flag = [&] (const auto value) { return value == 0 || value == 1; };
    auto& chords = config.chords;
    chords.enabled = bytes[0]; chords.root = bytes[1];
    chords.scale = static_cast<synth::PerformanceScale> (bytes[2]);
    for (std::size_t i = 0; i < chords.shapes.size(); ++i)
        chords.shapes[i] = static_cast<synth::ChordShape> (bytes[3 + i]);
    chords.bass = bytes[15]; chords.invert = bytes[16];
    chords.strum = bytes[17] < 128 ? bytes[17] : static_cast<int> (bytes[17]) - 256;
    chords.subdivision = bytes[18];
    config.arpeggiator = bytes[19]; config.patternId = bytes[20];
    for (std::size_t i = 0; i < config.layers.size(); ++i)
    {
        const auto* p = bytes + 21 + 8 * i;
        auto& layer = config.layers[i];
        layer.hits = p[0]; layer.offset = p[1]; layer.rate = p[2];
        layer.feel = static_cast<synth::ArpFeel> (p[3]);
        layer.fineSubdivision = p[4] < 128 ? p[4] : static_cast<int> (p[4]) - 256;
        layer.octaves = p[5]; layer.order = static_cast<synth::ArpOrder> (p[6]); layer.gate = p[7];
    }
    config.swing = bytes[45]; config.hold = bytes[46]; config.sync = bytes[47];
    config.freeBeatMs = readUint16 (bytes + 48);
    config.audioEffects = bytes[50];
    for (std::size_t i = 0; i < config.pads.size(); ++i)
    {
        const auto* p = bytes + 51 + 10 * i;
        auto& pad = config.pads[i];
        pad.effect = static_cast<synth::PerformanceEffect> (p[0]);
        pad.x = readFloat (p + 1); pad.y = readFloat (p + 5); pad.hold = p[9];
        if (! flag (p[9]))
            return false;
    }
    if (size == performanceSize)
    {
        if (! flag (bytes[91]))
            return false;
        config.arpStart = static_cast<synth::ArpStart> (bytes[91]);
    }
    return flag (bytes[0]) && flag (bytes[15]) && flag (bytes[16]) && flag (bytes[19])
        && flag (bytes[46]) && flag (bytes[47]) && flag (bytes[50]);
}

float readFloat (const std::uint8_t* bytes)
{
    const auto bits = readUint32 (bytes);
    float value = 0.0F;
    std::memcpy (&value, &bits, sizeof (value));
    return value;
}

PluginStateDecode corrupt (std::string message)
{
    return {PluginStateDecode::Status::Corrupt, 0, {},
            {}, std::move (message)};
}

bool validDigest (const std::string& digest)
{
    if (digest.empty())
        return true;
    return digest.size() == digestSize
        && std::all_of (digest.begin(), digest.end(), [] (const char value) {
               return (value >= '0' && value <= '9')
                   || (value >= 'A' && value <= 'F');
           });
}

bool validScale (const float scale)
{
    return std::isfinite (scale) && scale >= minimumEditorScale
        && scale <= maximumEditorScale;
}

PluginStateDecode unsupported (
    const std::uint8_t* source, const std::size_t size, const std::uint32_t version)
{
    return {
        PluginStateDecode::Status::UnsupportedVersion,
        version,
        {},
        std::vector<std::uint8_t> (source, source + size),
        "The Solstice state version " + std::to_string (version)
            + " is not supported."};
}
} // namespace

std::vector<std::uint8_t> encodePluginState (const PluginState& state)
{
    for (const auto value : state.performance)
        if (! std::isfinite (value) || value < 0.0F || value > 1.0F)
            throw std::invalid_argument (
                "The Solstice performance parameter is not valid.");
    if (state.mpe.mode < PluginMpeMode::Standard
        || state.mpe.mode > PluginMpeMode::Upper
        || state.mpe.memberChannels < 1
        || state.mpe.memberChannels > 15 || ! state.mpe.notes.valid())
        throw std::invalid_argument (
            "The Solstice MPE layout is not valid.");
    if (! synth::validPerformanceConfig (state.performanceConfig))
        throw std::invalid_argument ("The Solstice performance settings are not valid.");
    if (! state.clock.valid())
        throw std::invalid_argument ("The Solstice user tempo is not valid.");
    const auto tuningMode = state.tuningMode == synth::TuningMode::Standard
        && state.quarterTones ? synth::TuningMode::QuarterToneKeys : state.tuningMode;
    const auto tuning = synth::makeTuningSettings (
        tuningMode, state.maqamProfile, state.maqamTonic);
    if (! synth::validTuningSettings (tuning))
        throw std::invalid_argument ("The Solstice tuning settings are not valid.");
    const auto& document = state.document;
    if (document.source > PluginDocumentSource::Factory
        || ! validDigest (document.savedDigest)
        || ! validScale (document.editorScale))
        throw std::invalid_argument (
            "The Solstice editor document is not valid.");
    const auto requestedSize = state.requestedPreset.size();
    const auto acceptedSize = state.acceptedPreset.size();
    if (requestedSize > maximumPresetBytes
        || acceptedSize > maximumPresetBytes
        || document.path.size() > maximumPathBytes)
        throw std::length_error ("The Solstice preset exceeds the state limit.");

    std::vector<std::uint8_t> bytes;
    bytes.reserve (
        fixedHeaderSize + requestedSize + acceptedSize + documentHeaderSize
        + document.path.size() + document.savedDigest.size() + 11 + performanceSize + clockSize + patternRoutesSize);
    bytes.insert (bytes.end(), magic.begin(), magic.end());
    appendUint32 (bytes, stateFormatVersion);
    appendUint64 (bytes, requestedSize);
    appendUint64 (bytes, acceptedSize);
    for (const auto value : state.performance)
        appendFloat (bytes, value);
    bytes.push_back (static_cast<std::uint8_t> (state.mpe.mode));
    bytes.push_back (
        static_cast<std::uint8_t> (std::clamp (
            state.mpe.memberChannels, 1, 15)));
    bytes.push_back (0);
    bytes.push_back (0);
    bytes.insert (
        bytes.end(),
        state.requestedPreset.begin(), state.requestedPreset.end());
    bytes.insert (
        bytes.end(),
        state.acceptedPreset.begin(), state.acceptedPreset.end());
    appendUint32 (bytes, static_cast<std::uint32_t> (document.path.size()));
    bytes.push_back (static_cast<std::uint8_t> (document.source));
    bytes.push_back (
        static_cast<std::uint8_t> (document.savedDigest.size()));
    bytes.push_back (0);
    bytes.push_back (0);
    appendFloat (bytes, document.editorScale);
    bytes.insert (bytes.end(), document.path.begin(), document.path.end());
    bytes.insert (
        bytes.end(),
        document.savedDigest.begin(), document.savedDigest.end());
    appendUint16 (bytes, performanceSize);
    appendPerformance (bytes, state.performanceConfig);
    bytes.push_back (static_cast<std::uint8_t> (tuning.mode));
    bytes.push_back (static_cast<std::uint8_t> (state.maqamProfile));
    bytes.push_back (static_cast<std::uint8_t> (state.maqamTonic));
    bytes.push_back (state.clock.external);
    appendFloat (bytes, state.clock.userBpm);
    bytes.push_back (static_cast<std::uint8_t> (state.mpe.notes.standardChannel));
    bytes.push_back (static_cast<std::uint8_t> (state.mpe.notes.standardBend));
    bytes.push_back (static_cast<std::uint8_t> (state.mpe.notes.memberBend));
    bytes.push_back (static_cast<std::uint8_t> (state.mpe.notes.globalBend));
    bytes.push_back (state.mpe.standardUpperZone);
    for (const auto& layer : state.performanceConfig.routes)
        for (const auto& route : layer)
        {
            bytes.push_back (static_cast<std::uint8_t> (route.source));
            bytes.push_back (static_cast<std::uint8_t> (route.amount));
            bytes.push_back (route.bypassed);
        }
    const auto& gestures = state.performanceConfig.chords.gestures;
    bytes.push_back (static_cast<std::uint8_t> ((gestures.press ? 1 : 0) | (gestures.glide << 1)
        | (gestures.slide << 2) | (gestures.strike << 3) | (gestures.lift << 4)));
    return bytes;
}

PluginStateDecode decodePluginState (
    const void* data, const std::size_t size)
{
    if (data == nullptr || size < fixedHeaderSize)
        return corrupt ("The Solstice state header is incomplete.");
    const auto* const bytes = static_cast<const std::uint8_t*> (data);
    if (! std::equal (magic.begin(), magic.end(), bytes))
        return corrupt ("The Solstice state header is not valid.");

    const auto version = readUint32 (bytes + 4);
    const auto requestedSize = readUint64 (bytes + 8);
    const auto acceptedSize = readUint64 (bytes + 16);
    if (requestedSize > maximumPresetBytes
        || acceptedSize > maximumPresetBytes
        || fixedHeaderSize + requestedSize + acceptedSize > size)
        return corrupt ("The Solstice state length is not valid.");
    if (version < 1 || version > stateFormatVersion)
        return unsupported (bytes, size, version);
    const auto presetsEnd = static_cast<std::size_t> (
        fixedHeaderSize + requestedSize + acceptedSize);
    if (version == 1 && presetsEnd != size)
        return corrupt ("The Solstice state length is not valid.");

    PluginState state;
    for (std::size_t index = 0; index < state.performance.size(); ++index)
    {
        const auto value = readFloat (
            bytes + 24 + index * sizeof (std::uint32_t));
        if (! std::isfinite (value) || value < 0.0F || value > 1.0F)
            return corrupt (
                "The Solstice performance parameter is not valid.");
        state.performance[index] = value;
    }

    const auto mode = bytes[48];
    const auto memberChannels = static_cast<int> (bytes[49]);
    if (mode > static_cast<std::uint8_t> (PluginMpeMode::Upper)
        || memberChannels < 1 || memberChannels > 15)
        return corrupt ("The Solstice MPE layout is not valid.");
    if (bytes[50] != 0 || bytes[51] != 0)
        return corrupt ("The Solstice state flags are not valid.");
    state.mpe.mode = static_cast<PluginMpeMode> (mode);
    state.mpe.memberChannels = memberChannels;

    const auto requestedStart = bytes + fixedHeaderSize;
    state.requestedPreset.assign (
        reinterpret_cast<const char*> (requestedStart),
        static_cast<std::size_t> (requestedSize));
    state.acceptedPreset.assign (
        reinterpret_cast<const char*> (requestedStart + requestedSize),
        static_cast<std::size_t> (acceptedSize));
    if (version == 1)
        return {PluginStateDecode::Status::Valid, version,
                std::move (state), {}, {}};

    if (size - presetsEnd < documentHeaderSize)
        return corrupt ("The Solstice editor document is incomplete.");
    const auto* const tail = bytes + presetsEnd;
    const auto pathSize = readUint32 (tail);
    const auto source = tail[4];
    const auto savedDigestSize = static_cast<std::size_t> (tail[5]);
    const auto scale = readFloat (tail + 8);
    if (pathSize > maximumPathBytes
        || source > static_cast<std::uint8_t> (PluginDocumentSource::Factory)
        || (savedDigestSize != 0 && savedDigestSize != digestSize)
        || tail[6] != 0 || tail[7] != 0 || ! validScale (scale)
        || size - presetsEnd < documentHeaderSize + pathSize + savedDigestSize)
        return corrupt ("The Solstice editor document is not valid.");
    const auto documentEnd = presetsEnd + documentHeaderSize + pathSize + savedDigestSize;
    if (version == 2 && documentEnd != size)
        return corrupt ("The Solstice editor document is not valid.");
    if (version >= 3)
    {
        // Version 4 stores Quarter tones. Version 5 stores explicit tuning fields.
        const auto recordSize = version >= 6 ? performanceSize : legacyPerformanceSize;
        const std::size_t tailSize = 2 + recordSize
            + (version >= 5 ? 3 : version == 4 ? 1 : 0)
            + (version >= 7 ? clockSize : 0) + (version >= 8 ? 5 : 0)
            + (version >= 9 ? patternRoutesSize : 0) + (version >= 10 ? 1 : 0);
        if (size - documentEnd != tailSize || readUint16 (bytes + documentEnd) != recordSize
            || ! readPerformance (bytes + documentEnd + 2, recordSize, state.performanceConfig))
            return corrupt ("The Solstice performance settings are not valid.");
        if (version == 4)
        {
            const auto quarterTones = bytes[documentEnd + 2 + recordSize];
            if (quarterTones > 1)
                return corrupt ("The Solstice Quarter tones setting is not valid.");
            state.quarterTones = quarterTones == 1;
            state.tuningMode = state.quarterTones
                ? synth::TuningMode::QuarterToneKeys
                : synth::TuningMode::Standard;
        }
        else if (version >= 5)
        {
            const auto* const tuning = bytes + documentEnd + 2 + recordSize;
            if (tuning[0] > static_cast<std::uint8_t> (synth::TuningMode::Maqam)
                || ! synth::validMaqamProfile (static_cast<int> (tuning[1]))
                || tuning[2] >= 12)
                return corrupt ("The Solstice tuning settings are not valid.");
            state.tuningMode = static_cast<synth::TuningMode> (tuning[0]);
            state.maqamProfile = static_cast<synth::MaqamProfile> (tuning[1]);
            state.maqamTonic = tuning[2];
            state.quarterTones =
                state.tuningMode == synth::TuningMode::QuarterToneKeys;
        }
        if (version >= 7)
        {
            const auto* clock = bytes + documentEnd + 2 + recordSize + 3;
            state.clock = {clock[0] == 1, readFloat (clock + 1)};
            if (clock[0] > 1 || ! state.clock.valid())
                return corrupt ("The Solstice clock settings are not valid.");
            if (version >= 8)
            {
                const auto* notes = clock + clockSize;
                state.mpe.notes = {notes[0], notes[1], notes[2], notes[3]};
                if (! state.mpe.notes.valid() || notes[4] > 1)
                    return corrupt ("The Solstice note settings are not valid.");
                state.mpe.standardUpperZone = notes[4] != 0;
            }
        }
        if (version >= 9)
        {
            const auto* slot = bytes + documentEnd + 2 + recordSize + 3 + clockSize + 5;
            for (auto& layer : state.performanceConfig.routes)
                for (auto& route : layer)
                {
                    if (slot[2] > 1)
                        return corrupt ("The pattern route bypass setting is not valid.");
                    route.source = static_cast<synth::ArpSource> (slot[0]);
                    route.amount = slot[1] < 128 ? slot[1] : static_cast<int> (slot[1]) - 256;
                    route.bypassed = slot[2] != 0;
                    slot += 3;
                }
            if (version >= 10)
            {
                const auto flags = *slot;
                if (flags > 31)
                    return corrupt ("The Smart Chord gesture settings are not valid.");
                state.performanceConfig.chords.gestures = {(flags & 1) != 0, (flags & 2) != 0,
                    (flags & 4) != 0, (flags & 8) != 0, (flags & 16) != 0};
            }
        }
        if (! synth::validPerformanceConfig (state.performanceConfig))
            return corrupt ("The Solstice performance settings are not valid.");
    }
    const auto* const path = tail + documentHeaderSize;
    if (! validPathText (path, pathSize))
        return corrupt ("The Solstice editor document path is not valid UTF-8.");
    state.document.path.assign (
        reinterpret_cast<const char*> (path), pathSize);
    state.document.source = static_cast<PluginDocumentSource> (source);
    state.document.savedDigest.assign (
        reinterpret_cast<const char*> (path + pathSize), savedDigestSize);
    state.document.editorScale = scale;
    if (! validDigest (state.document.savedDigest))
        return corrupt ("The Solstice editor document is not valid.");
    return {PluginStateDecode::Status::Valid, version,
            std::move (state), {}, {}};
}
} // namespace solstice::plugin
