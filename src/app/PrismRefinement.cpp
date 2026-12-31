#include "PrismRefinement.h"

#include "PrismCmaEs.h"
#include "Preset.h"
#include "RuntimePreset.h"
#include "schema/ControlCatalog.h"
#include "schema/ControlValue.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <future>
#include <optional>
#include <set>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

namespace solstice::app
{
namespace
{

constexpr std::size_t kRate = 48000;
constexpr std::size_t kOffset = 1440;
constexpr std::size_t kAlignmentStep = 48;
constexpr double kMinimumGain = 0.25;
constexpr double kMaximumGain = 4.0;

bool stopped(const std::function<bool()>& callback)
{
    return callback && callback();
}

std::optional<double> number(const std::string& text)
{
    char* end = nullptr;
    const auto value = std::strtod(text.c_str(), &end);
    if (end == text.c_str() || *end != '\0' || ! std::isfinite(value))
        return std::nullopt;
    return value;
}

std::optional<double> field(const preset::PresetDocument& document, const std::string& id)
{
    for (const auto& parameter : document.parameters())
        if (parameter.id == id)
            return number(parameter.value.value);
    return std::nullopt;
}

bool stored(const preset::PresetDocument& document, const std::string& id)
{
    return std::any_of(document.parameters().begin(), document.parameters().end(),
                       [&](const auto& parameter) { return parameter.id == id; });
}

bool enabled(const preset::PresetDocument& document, const std::string& id)
{
    return field(document, id).value_or(0.0) > 0.5;
}

bool prefix(const std::string& text, const std::string& part)
{
    return text.compare(0, part.size(), part) == 0;
}

int indexed(const std::string& id, const std::string& name, const int maximum)
{
    const auto part = name + " ";
    if (! prefix(id, part))
        return 0;
    const auto start = part.size();
    std::size_t end = start;
    while (end < id.size() && id[end] >= '0' && id[end] <= '9')
        ++end;
    if (end == start || end == id.size() || id[end] != ' ')
        return 0;
    const auto value = std::atoi(id.substr(start, end - start).c_str());
    return value >= 1 && value <= maximum ? value : 0;
}

std::string suffix(const std::string& id, const std::string& name, const int index)
{
    const auto part = name + " " + std::to_string(index) + " ";
    return id.substr(part.size());
}

bool routed(const preset::PresetDocument& document, const std::string& name)
{
    for (const auto& connection : document.connections())
        if (prefix(connection.source, name + ":") || prefix(connection.destination, name + ":"))
            return true;
    return false;
}

struct Control
{
    prism::PrismCmaEsControl coordinate;
    const ui::ControlSpec* spec = nullptr;
    bool effect = false;
};

std::optional<Control> control(const preset::PresetDocument& document, const std::string& id)
{
    const auto* spec = ui::findSourceControl(id);
    const auto effect = indexed(id, "Effect", 12);
    if (effect != 0) {
        const auto tail = suffix(id, "Effect", effect);
        const auto effectPrefix = "Effect " + std::to_string(effect) + " ";
        const auto type = field(document, effectPrefix + "Type").value_or(0.0);
        if (enabled(document, "Effects Bypass") || ! enabled(document, effectPrefix + "Enabled")
            || type < 1.0 || type > 16.0 || std::floor(type) != type)
            return std::nullopt;
        for (const auto& setting : preset::effectSettings(static_cast<preset::EffectType>(static_cast<int>(type)))) {
            if (setting.name != tail || setting.step > 0.0 || setting.minimum >= setting.maximum)
                continue;
            const auto raw = field(document, id);
            if (stored(document, id) && ! raw)
                return std::nullopt;
            const auto initial = raw ? raw : number(setting.defaultValue);
            if (! initial || *initial < setting.minimum || *initial > setting.maximum)
                return std::nullopt;
            return Control {{id, setting.minimum, setting.maximum, *initial, 0.0}, nullptr, true};
        }
        return std::nullopt;
    }
    if (spec == nullptr || spec->editability != ui::Editability::Editable
        || ! spec->rangeKnown || ! spec->choices.empty() || spec->step > 0.0
        || spec->maximum <= spec->minimum || ! ui::dependenciesHold(document, *spec))
        return std::nullopt;
    const auto raw = field(document, id);
    if (! raw || *raw < spec->minimum || *raw > spec->maximum)
        return std::nullopt;

    const auto source = indexed(id, "Source", 6);
    if (source != 0) {
        const auto part = "Source " + std::to_string(source) + " ";
        const auto tail = suffix(id, "Source", source);
        bool solo = false;
        for (int index = 1; index <= 6; ++index) {
            const auto other = "Source " + std::to_string(index) + " ";
            if (enabled(document, other + "Enabled") && ! enabled(document, other + "Mute")
                && enabled(document, other + "Solo"))
                solo = true;
        }
        if (! enabled(document, part + "Enabled") || enabled(document, part + "Mute")
            || (solo && ! enabled(document, part + "Solo")))
            return std::nullopt;
        const auto type = field(document, part + "Type").value_or(0.0);
        for (const auto& [name, value] : std::array<std::pair<std::string_view, int>, 4> {{
                 {"Wavetable", 0}, {"Sampler", 1}, {"Noise", 2}, {"Granular", 3}}}) {
            if (prefix(tail, std::string(name) + " ") && type != value)
                return std::nullopt;
        }
        if (tail == "Wavetable Unison" || tail == "Wavetable Pulse Width")
            return std::nullopt;
        if (prefix(tail, "Filter ") && ! enabled(document, part + "Filter Enabled"))
            return std::nullopt;
        if (prefix(tail, "Filter Tone ") && ! enabled(document, part + "Filter Tone Enabled"))
            return std::nullopt;
        if (prefix(tail, "Filter Comb ") && field(document, part + "Filter Type").value_or(0.0) != 6.0)
            return std::nullopt;
        if (prefix(tail, "to ") && tail.find(" Mixer Gain") != std::string::npos
            && *raw <= 0.0)
            return std::nullopt;
        if (tail == "FM Source Amount 1" || tail == "FM Source Amount 2") {
            const auto modulator = tail.back();
            if (field(document, part + "FM Modulator " + modulator).value_or(0.0) <= 0.0)
                return std::nullopt;
        } else if (tail == "Ring Mod Amount") {
            if (field(document, part + "Ring Mod Source").value_or(source - 1.0) == source - 1.0)
                return std::nullopt;
        } else if (prefix(tail, "FM ") || prefix(tail, "Ring Mod ")) {
            return std::nullopt;
        }
    }
    const auto filter = indexed(id, "Filter", 2);
    if (filter != 0) {
        const auto part = "Filter " + std::to_string(filter) + " ";
        const auto tail = suffix(id, "Filter", filter);
        if (! synth::runtimeFilterEnabled(document, static_cast<std::size_t>(filter - 1))
            || (prefix(tail, "Tone ") && ! enabled(document, part + "Tone Enabled"))
            || (prefix(tail, "Comb ") && field(document, part + "Type").value_or(0.0) != 6.0))
            return std::nullopt;
    }
    if (prefix(id, "Envelope ") || prefix(id, "LFO ") || prefix(id, "Math ")) {
        const std::string name = prefix(id, "Envelope ") ? "Envelope" : prefix(id, "LFO ") ? "LFO" : "Math";
        const auto index = indexed(id, name, name == "LFO" ? 5 : 4);
        if (index == 0 || ! routed(document, name + " " + std::to_string(index)))
            return std::nullopt;
    }
    if (prefix(id, "Multi-mod ")) {
        const auto index = indexed(id, "Multi-mod", 2);
        if (index == 0 || ! routed(document, "Multi-mod " + std::to_string(index)))
            return std::nullopt;
    }
    if (prefix(id, "Macro ") && ! routed(document, id))
        return std::nullopt;
    if (prefix(id, "Input ") || prefix(id, "Ring Mod ") || id == "Transpose"
        || id == "Fine Tune" || id == "Portamento Duration")
        return std::nullopt;
    if (prefix(id, "Output to ") && *raw <= 0.0)
        return std::nullopt;
    if (id == "Effect Routing Feedback" && (enabled(document, "Effects Bypass")
        || field(document, "Effect Routing Type").value_or(0.0) < 2.0))
        return std::nullopt;
    return Control {{id, spec->minimum, spec->maximum, *raw, 0.0}, spec, false};
}

bool releaseTail(const PrismRefinementRequest& request)
{
    for (const auto& clip : request.clips) {
        double end = 0.0;
        for (const auto& note : clip.clip.notes)
            if (note.midiNote >= 0 && note.midiNote <= 127 && std::isfinite(note.endSeconds)
                && note.endSeconds > note.startSeconds && std::isfinite(note.startSeconds)
                && note.startSeconds >= 0.0)
                end = std::max(end, note.endSeconds);
        if (static_cast<double>(clip.clip.reference.frames) - std::ceil(end * kRate)
            >= static_cast<double>(prismMinimumReleaseTailFrames))
            return true;
    }
    return false;
}

std::vector<Control> controls(const PrismRefinementRequest& request, bool releaseEstimate)
{
    std::set<std::string> ids;
    if (! request.controls.empty()) {
        ids.insert(request.controls.begin(), request.controls.end());
    } else {
        for (const auto& parameter : request.document->parameters())
            ids.insert(parameter.id);
        for (int index = 1; index <= 12; ++index) {
            const auto part = "Effect " + std::to_string(index) + " ";
            const auto type = field(*request.document, part + "Type").value_or(0.0);
            if (type < 1.0 || type > 16.0 || std::floor(type) != type)
                continue;
            for (const auto& setting : preset::effectSettings(static_cast<preset::EffectType>(static_cast<int>(type))))
                ids.insert(part + setting.name);
        }
    }
    std::vector<Control> result;
    for (const auto& id : ids) {
        if (std::find(request.pinned.begin(), request.pinned.end(), id) != request.pinned.end())
            continue;
        if ((id == "Amp Envelope Release" || id == "Amp Envelope Release Slope") && releaseEstimate)
            continue;
        const auto found = control(*request.document, id);
        if (found)
            result.push_back(*found);
    }
    for (int index = 1; index <= 2; ++index) {
        const auto part = "Multi-mod " + std::to_string(index) + " Loop ";
        const auto start = field(*request.document, part + "Start Position");
        const auto end = field(*request.document, part + "End Position");
        if (! start || ! end || *start < 0.0 || *start > 1.0 || *end < 0.0 || *end > 1.0
            || static_cast<float>(*start) >= static_cast<float>(*end))
            continue;
        auto startMaximum = *start;
        auto endMinimum = *end;
        const auto startFloat = static_cast<float>(*start);
        const auto endFloat = static_cast<float>(*end);
        const auto next = std::nextafter(startFloat, endFloat);
        // Split the float gap so independent trials cannot cross. With no interior float, only expand outward.
        if (next < endFloat) {
            auto middle = static_cast<float>(*start + (*end - *start) / 2.0);
            if (middle <= startFloat)
                middle = next;
            if (middle >= endFloat)
                middle = std::nextafter(endFloat, startFloat);
            startMaximum = std::max(*start, static_cast<double>(middle));
            endMinimum = std::min(*end, static_cast<double>(std::nextafter(middle, endFloat)));
        }
        if (startMaximum == 0.0)
            startMaximum = static_cast<double>(endFloat) / 2.0;
        if (endMinimum == 1.0)
            endMinimum = std::nextafter(1.0, 0.0);
        for (auto& item : result) {
            if (item.coordinate.id == part + "Start Position")
                item.coordinate.maximum = startMaximum;
            if (item.coordinate.id == part + "End Position")
                item.coordinate.minimum = endMinimum;
        }
    }
    return result;
}

std::string raw(const double value)
{
    if (! std::isfinite(value))
        return {};
    // Fixed form can need 324 fractional digits for a subnormal double.
    std::array<char, 384> buffer {};
    const auto converted = std::to_chars(
        buffer.data(), buffer.data() + buffer.size(), value, std::chars_format::fixed);
    if (converted.ec != std::errc {})
        return {};
    std::string token(buffer.data(), converted.ptr);
    if (token.find('.') == std::string::npos)
        token += ".0";
    return token;
}

std::shared_ptr<const preset::PresetDocument> edit(
    const preset::PresetDocument& document, const std::vector<Control>& controls,
    const std::vector<double>& values)
{
    preset::EditPlan batch {document.revision(), {}};
    std::optional<preset::Edit> additions;
    for (std::size_t index = 0; index < controls.size(); ++index) {
        const auto& item = controls[index];
        const auto stored = field(document, item.coordinate.id);
        if (stored && *stored == values[index])
            continue;
        auto plan = item.effect
            ? stored ? preset::planParamValue(document, item.coordinate.id, raw(values[index]))
                     : preset::planParamAdd(document, item.coordinate.id, raw(values[index]))
            : ui::storedSourceControl(*item.spec)
                ? ui::planStoredControlRawValue(document, *item.spec, values[index])
                : ui::planControlRawValue(document, *item.spec, values[index]);
        if (! plan.valid())
            return {};
        for (auto& change : plan.plan.edits) {
            // Missing effect fields share the insertion point before the root close tag.
            if (change.start != change.end)
                batch.edits.push_back(std::move(change));
            else if (! additions)
                additions = std::move(change);
            else if (additions->start == change.start)
                additions->replacement += change.replacement;
            else
                return {};
        }
    }
    if (additions)
        batch.edits.push_back(std::move(*additions));
    const auto applied = preset::apply(document, std::move(batch));
    return applied.valid() ? applied.document : nullptr;
}

bool prepare(const PrismRefinementClip& input, PrismRenderRequest& output)
{
    if (input.id.empty() || ! input.clip.reference.ok() || input.clip.reference.channels != 2
        || input.clip.reference.sampleRate != kRate || input.clip.reference.frames > prismMaximumMatchFrames)
        return false;
    const auto last = static_cast<double>(input.clip.reference.frames - 1) / static_cast<double>(kRate);
    for (auto note : input.clip.notes) {
        note.endSeconds = std::min(note.endSeconds, last);
        if (note.midiNote < 0 || note.midiNote > 127 || ! std::isfinite(note.startSeconds)
            || ! std::isfinite(note.endSeconds) || note.startSeconds < 0.0
            || note.endSeconds <= note.startSeconds)
            continue;
        output.notes.push_back(note);
    }
    if (output.notes.empty())
        return false;
    output.sampleRate = kRate;
    output.frames = input.clip.reference.frames;
    return true;
}

constexpr std::size_t kWindow = kRate / 25;
constexpr double kTau = 6.283185307179586;

// One Hann-windowed Goertzel bin per channel keeps a sustained chord out of the attack measurement.
double pitchLevel(const PrismRenderAudio& audio, std::size_t start, double hz)
{
    static const auto window = [] {
        std::array<double, kWindow> weights{};
        for (std::size_t i = 0; i < kWindow; ++i)
            weights[i] = 0.5 - 0.5 * std::cos(kTau * i / kWindow);
        return weights;
    }();
    const auto coefficient = 2.0 * std::cos(kTau * hz / kRate);
    double power = 0.0;
    for (std::size_t channel = 0; channel < 2; ++channel) {
        double previous = 0.0, older = 0.0;
        for (std::size_t i = 0; i < kWindow; ++i) {
            const auto value = window[i] * audio.samples[2 * (start + i) + channel]
                + coefficient * previous - older;
            older = previous;
            previous = value;
        }
        power += previous * previous + older * older - coefficient * previous * older;
    }
    return std::sqrt(std::max(0.0, power)) / kWindow;
}

struct Attack
{
    double hz;
    std::array<std::size_t, 5> starts;
    bool release;
    std::array<double, 5> levels{};

    double measure(const PrismRenderAudio& audio)
    {
        for (std::size_t i = 0; i < (release ? 5u : 4u); ++i)
            levels[i] = pitchLevel(audio, starts[i], hz);
        const auto peak = *std::max_element(levels.begin(), levels.begin() + 4);
        if (peak > 0.0)
            for (auto& level : levels)
                level = std::min(1.0, level / peak);
        return peak;
    }
};

double pitch(const PrismNote& note)
{
    return 440.0 * std::exp2((note.midiNote - 69.0) / 12.0);
}

std::vector<Attack> attacks(const PrismRenderAudio& reference, const std::vector<PrismNote>& notes)
{
    if (notes.size() < 3)
        return {};
    double power = 0.0;
    for (const double sample : reference.samples)
        power += sample * sample;
    const auto floor = 0.05 * std::sqrt(power / reference.samples.size());
    std::vector<Attack> result;
    std::set<std::size_t> onsets;
    std::size_t audible = 0;
    for (const auto& note : notes) {
        if (!(note.confidence >= 0.4F && note.startSeconds >= 0.0
              && note.endSeconds * kRate <= reference.frames
              && note.endSeconds - note.startSeconds >= 0.1 && note.endSeconds - note.startSeconds <= 0.6))
            continue;
        const auto start = static_cast<std::size_t>(note.startSeconds * kRate);
        const auto end = std::min(reference.frames - 1, static_cast<std::size_t>(note.endSeconds * kRate));
        Attack attack{pitch(note), {start, start + kWindow, start + (end - start) / 2,
                                    end - kWindow, end + kWindow}, false};
        double strongest = 0.0;
        for (int harmonic = 1; harmonic <= 3; ++harmonic) {
            const auto hz = pitch(note) * harmonic;
            if (hz >= kRate / 2)
                break;
            const auto level = std::max(pitchLevel(reference, start, hz),
                                        pitchLevel(reference, start + kWindow, hz));
            if (level > strongest) {
                strongest = level;
                attack.hz = hz;
            }
        }
        if (strongest <= floor)
            continue;
        ++audible;
        // A new note within the main lobe of this bin masks the old release.
        attack.release = end + prismMinimumReleaseTailFrames <= reference.frames
            && std::none_of(notes.begin(), notes.end(), [&](const auto& other) {
                if (other.endSeconds <= note.endSeconds || other.startSeconds >= note.endSeconds + 0.1)
                    return false;
                const auto fundamental = pitch(other);
                return std::abs(attack.hz - fundamental * std::max(1.0, std::round(attack.hz / fundamental))) < 50.0;
            });
        attack.measure(reference);
        if (std::max(attack.levels[0], attack.levels[1]) < 0.95 || attack.levels[3] > 0.8)
            continue;
        result.push_back(attack);
        onsets.insert(start);
    }
    if (result.size() * 3 < audible || onsets.size() < 3)
        return {};
    return result;
}

double medianNoteDuration(const std::vector<PrismRenderRequest>& requests)
{
    std::vector<double> durations;
    for (const auto& request : requests)
        for (const auto& note : request.notes)
            durations.push_back(note.endSeconds - note.startSeconds);
    const auto middle = durations.begin() + durations.size() / 2;
    std::nth_element(durations.begin(), middle, durations.end());
    return *middle;
}

std::vector<std::vector<double>> cleanMixes(const preset::PresetDocument& document,
                                            const std::vector<prism::PrismCmaEsControl>& controls,
                                            bool synced, double noteTime)
{
    bool wavetable = false, noise = false, shape = false;
    bool activeNoise = false;
    for (int source = 1; source <= 6; ++source) {
        const auto part = "Source " + std::to_string(source) + " ";
        if (enabled(document, part + "Enabled") && ! enabled(document, part + "Mute")
            && field(document, part + "Type").value_or(0.0) == 2.0
            && field(document, part + "Level").value_or(0.0) > 0.0)
            activeNoise = true;
    }
    std::vector<double> values, shortNotes, heldNotes, layered;
    for (const auto& control : controls) {
        const auto& id = control.id;
        auto value = control.initial;
        const auto source = indexed(id, "Source", 6);
        const bool drive = id == "Filter 1 Drive" || id == "Filter 2 Drive";
        const bool wet = prefix(id, "Effect ") && id.size() >= 4 && id.compare(id.size() - 4, 4, " Wet") == 0;
        if (source && suffix(id, "Source", source) == "Level" && value > 0.0) {
            const auto type = field(document, "Source " + std::to_string(source) + " Type");
            if (type == 0.0)
                wavetable = true;
            if (type == 2.0) {
                noise = true;
                value = control.minimum;
            }
        } else if (drive || wet) {
            value = std::min(value, 0.1);
        } else if (! synced && id == "Amp Envelope Attack") {
            // The square-law attack takes at most one sixteenth of the median note.
            value = std::min(value, noteTime / 4.0);
            shape = true;
        } else if (! synced && (id == "Amp Envelope Decay" || id == "Amp Envelope Release")) {
            value = std::min(value, noteTime);
            shape = true;
        }
        const auto bounded = [&](double v) { return std::clamp(v, control.minimum, control.maximum); };
        values.push_back(bounded(value));
        auto brief = drive ? std::min(value, 0.04) : value;
        auto held = brief;
        if (wet)
            brief = control.minimum;
        if (id == "Amp Envelope Sustain") {
            brief = std::min(value, 0.45);
            held = std::max(value, 0.85);
            shape = true;
        } else if (id == "Amp Envelope Attack") {
            brief = std::min(value, noteTime / 16.0);
        } else if (id == "Amp Envelope Release") {
            brief = std::min(value, noteTime / 4.0);
        }
        shortNotes.push_back(bounded(brief));
        heldNotes.push_back(bounded(held));
        const bool detune = source && suffix(id, "Source", source) == "Wavetable Detune"
            && field(document, "Source " + std::to_string(source) + " Wavetable Unison").value_or(0.0) > 0.0;
        layered.push_back(bounded(detune ? 0.04 : value));
    }
    if ((! wavetable || ! noise) && (synced || ! shape || activeNoise))
        return {};
    std::vector<std::vector<double>> mixes{values};
    if (synced)
        return mixes;
    if (shortNotes != values)
        mixes.push_back(shortNotes);
    if (heldNotes != values && heldNotes != shortNotes)
        mixes.push_back(heldNotes);
    if (layered != values)
        mixes.push_back(layered);
    return mixes;
}

double envelopeTime(double seconds, double minimum = 0.0001)
{
    return std::sqrt((seconds - minimum) / (32.0 - minimum));
}

void proposeRest(prism::PrismCmaEsRequest& search, PrismRest rest, bool scratch)
{
    const std::size_t slot = scratch ? 3 : 0;
    if (search.population != 0 && slot >= search.population)
        return;
    std::vector<double> values, limits;
    bool shorter = false;
    for (const auto& control : search.controls) {
        const auto& id = control.id;
        auto limit = control.maximum;
        if (id == prismReleaseFieldId)
            limit = envelopeTime(0.020, 0.005);
        else if (id == "Amp Envelope Attack")
            limit = envelopeTime(0.0075);
        else if (prefix(id, "Effect ") && id.compare(id.size() - 4, 4, " Wet") == 0
                 && (id.find(" Delay ") != std::string::npos || id.find(" Reverb ") != std::string::npos))
            limit = 0.1;
        limits.push_back(std::clamp(limit, control.minimum, control.maximum));
        const auto capped = std::min(control.initial, limits.back());
        if (id == prismReleaseFieldId)
            shorter = capped < control.initial;
        values.push_back(id == prismReleaseFieldId || rest == PrismRest::ShortenedNote ? capped : control.initial);
    }
    if (shorter) {
        search.proposals.emplace(std::make_pair(0, slot), std::move(values));
        // Scratch often improves the source mix before a shorter envelope helps.
        if (scratch)
            search.bestLimits.emplace(2, std::move(limits));
    }
}

void proposeAttacks(prism::PrismCmaEsRequest& search, double duration)
{
    // Scale with the median note, but keep these proposals percussive for slower phrases.
    const auto attack = envelopeTime(std::clamp(duration / 48.0, 0.002, 0.012));
    const auto tightRelease = std::clamp(duration / 18.0, 0.01, 0.035);
    std::vector<double> values, initial;
    std::size_t changes = 0;
    for (const auto& control : search.controls) {
        const auto& id = control.id;
        auto value = control.initial;
        initial.push_back(value);
        if (id == "Amp Envelope Attack")
            value = attack;
        else if (id == "Amp Envelope Decay")
            value = envelopeTime(std::clamp(duration * 0.375, 0.05, 0.2));
        else if (id == "Amp Envelope Sustain")
            value = 0.28;
        else if (id == "Amp Envelope Release")
            value = envelopeTime(tightRelease, 0.005);
        else if (prefix(id, "Effect ") && id.find(" Delay ") != std::string::npos
                 && id.compare(id.size() - 4, 4, " Wet") == 0)
            value = control.minimum;
        values.push_back(std::clamp(value, control.minimum, control.maximum));
        if (values.back() != control.initial)
            ++changes;
    }
    // Reserve the original attack slot even when the caller lists other controls first.
    // Automatic populations with two or more controls have at least six draws.
    std::size_t slot = search.population >= 5 ? search.population - 2 : 3;
    for (std::size_t i = 0; i < search.controls.size(); ++i) {
        const auto& id = search.controls[i].id;
        if (values[i] >= initial[i])
            continue;
        if (id == "Amp Envelope Attack") {
            const auto position = search.population == 2 ? std::make_pair(1, 0) : std::make_pair(0, 2);
            auto& fast = search.proposals[position];
            fast = initial;
            fast[i] = values[i];
        } else if (changes > 1 && (id == "Amp Envelope Decay" || id == "Amp Envelope Release")
                   && (search.population == 0 || slot < search.population)) {
            auto& single = search.proposals[{0, slot++}];
            single = initial;
            if (id == "Amp Envelope Release") {
                // Use the midpoint on a log time scale. Limit long tails to one note before interpolation.
                const auto original = 0.005 + (32.0 - 0.005) * initial[i] * initial[i];
                const auto bounded = std::clamp(duration, tightRelease, original);
                single[i] = envelopeTime(std::sqrt(tightRelease * bounded), 0.005);
            } else {
                single[i] = values[i];
            }
        }
    }
    if (changes != 0)
        search.proposals[{0, 1}] = std::move(values);
}

std::vector<double> envelope(const PrismRenderAudio& audio)
{
    std::vector<double> result((audio.frames + kAlignmentStep - 1) / kAlignmentStep);
    for (std::size_t frame = 0; frame < audio.frames; ++frame)
        for (std::size_t channel = 0; channel < 2; ++channel)
            result[frame / kAlignmentStep] += std::abs(audio.samples[frame * 2 + channel])
                / static_cast<double>(kAlignmentStep * 2);
    return result;
}

double correlation(const std::vector<double>& reference, const std::vector<double>& candidate,
                   const int offset)
{
    double dot = 0.0, a = 0.0, b = 0.0;
    for (std::size_t index = 0; index < reference.size(); ++index) {
        const auto shifted = static_cast<int>(index) - offset;
        const auto x = reference[index];
        const auto y = shifted < 0 || shifted >= static_cast<int>(candidate.size())
            ? 0.0 : candidate[static_cast<std::size_t>(shifted)];
        dot += x * y;
        a += x * x;
        b += y * y;
    }
    return dot / std::sqrt(std::max(a, 1.0e-30) * std::max(b, 1.0e-30));
}

PrismRenderAudio align(const PrismRenderAudio& reference, const std::vector<double>& referenceEnvelope,
                       const PrismRenderAudio& candidate)
{
    const auto candidateEnvelope = envelope(candidate);
    int offset = 0;
    double highest = correlation(referenceEnvelope, candidateEnvelope, 0);
    const auto maximum = static_cast<int>(kOffset / kAlignmentStep);
    for (int trial = -maximum; trial <= maximum; ++trial) {
        const auto score = correlation(referenceEnvelope, candidateEnvelope, trial);
        if (score > highest + 1.0e-12) {
            highest = score;
            offset = trial;
        }
    }
    const auto frames = offset * static_cast<int>(kAlignmentStep);
    // Independent oscillator phases can cancel in a sample dot product.
    double referencePower = 0.0, candidatePower = 0.0;
    auto aligned = candidate;
    for (std::size_t frame = 0; frame < reference.frames; ++frame) {
        const auto shifted = static_cast<std::int64_t>(frame) - frames;
        for (std::size_t channel = 0; channel < 2; ++channel) {
            const double a = reference.samples[frame * 2 + channel];
            const double b = shifted < 0 || shifted >= static_cast<std::int64_t>(candidate.frames)
                ? 0.0 : candidate.samples[static_cast<std::size_t>(shifted) * 2 + channel];
            referencePower += a * a;
            candidatePower += b * b;
            aligned.samples[frame * 2 + channel] = static_cast<float>(b);
        }
    }
    const auto gain = candidatePower > 1.0e-20
        ? std::clamp(std::sqrt(referencePower / candidatePower), kMinimumGain, kMaximumGain)
        : 1.0;
    for (auto& sample : aligned.samples)
        sample = static_cast<float>(sample * gain);
    return aligned;
}

PrismAudioScore scoreClip(const PrismRenderAudio& reference, const std::vector<double>& referenceEnvelope,
                          const std::vector<Attack>& phrase, const PrismRenderAudio& candidate)
{
    auto score = scorePrismFullClip(reference, align(reference, referenceEnvelope, candidate));
    if (! score.valid || phrase.empty())
        return score;
    double difference = 0.0;
    for (const auto& expected : phrase) {
        auto actual = expected;
        actual.measure(candidate);
        for (std::size_t i = 0; i < expected.levels.size(); ++i)
            difference += std::abs(expected.levels[i] - actual.levels[i]);
    }
    score.loss += difference / (5.0 * phrase.size());
    score.score = std::floor(100.0 / (1.0 + score.loss));
    return score;
}

PrismAudioScore combined(const std::vector<PrismAudioScore>& scores)
{
    double loss = 0.0;
    for (const auto& score : scores)
        loss += score.loss / static_cast<double>(scores.size());
    return {true, loss, std::floor(100.0 / (1.0 + loss))};
}

bool better(const PrismRefinementSnapshot& next, const PrismRefinementSnapshot& baseline,
            const std::vector<PrismRefinementClip>& clips)
{
    bool restoresSound = false;
    for (std::size_t i = 0; i < clips.size(); ++i) {
        if (next.audio[i].silent() && ! clips[i].clip.reference.silent())
            return false;
        if (! baseline.document)
            continue;
        if (baseline.audio[i].silent() && ! clips[i].clip.reference.silent())
            restoresSound = true;
        else if (next.scores[i].loss > baseline.scores[i].loss)
            return false;
    }
    return ! baseline.document || restoresSound || next.combined.loss < baseline.combined.loss;
}

bool finite(const PrismRenderAudio& audio)
{
    return std::all_of(audio.samples.begin(), audio.samples.end(),
                       [](const float value) { return std::isfinite(value); });
}

bool clear(const PrismRefinementRequest& request, const std::string& id)
{
    const auto release = id == prismReleaseFieldId || id == "Amp Envelope Release Slope";
    if (! release && id != prismMatchFieldId
        && !(prefix(id, "Source ") && id.size() >= 6 && id.compare(id.size() - 6, 6, " Level") == 0))
        return false;
    for (const auto& clip : request.clips) {
        double end = 0.0, notes = 0.0;
        for (const auto& note : clip.clip.notes) {
            if (note.midiNote < 0 || note.midiNote > 127 || ! std::isfinite(note.startSeconds)
                || ! std::isfinite(note.endSeconds) || note.startSeconds < 0.0
                || note.endSeconds <= note.startSeconds)
                continue;
            end = std::max(end, note.endSeconds);
            notes += note.endSeconds - note.startSeconds;
        }
        if (release ? static_cast<double>(clip.clip.reference.frames) - std::ceil(end * kRate)
                < static_cast<double>(prismClearReleaseTailFrames)
            : notes < prismClearNoteSeconds)
            return false;
    }
    return true;
}

} // namespace

PrismAudioScore scorePrismRefinementAudio(const PrismRenderAudio& reference, const PrismRenderAudio& candidate,
                                         const std::vector<PrismNote>& notes)
{
    if (! reference.ok() || ! candidate.ok() || reference.sampleRate != kRate || candidate.sampleRate != kRate
        || reference.channels != 2 || candidate.channels != 2 || reference.frames != candidate.frames
        || reference.frames > prismMaximumMatchFrames || ! finite(reference) || ! finite(candidate))
        return {};
    return scoreClip(reference, envelope(reference), attacks(reference, notes), candidate);
}

PrismRefinementResult runPrismRefinement(
    const PrismRefinementRequest& request, const PrismCandidateRenderer& renderer,
    const std::function<bool()>& current, const std::function<bool()>& cancelled,
    const std::function<void(const PrismRefinementResult&)>& progress)
{
    PrismRefinementResult result;
    result.revision = request.revision;
    const auto fail = [&](const PrismRefinementStatus status, std::string error) {
        result.status = status;
        result.error = std::move(error);
        return result;
    };
    if (stopped(cancelled))
        return fail(PrismRefinementStatus::Cancelled, "The PRISM refinement was cancelled.");
    if (current && ! current())
        return fail(PrismRefinementStatus::Stale, "The PRISM refinement inputs changed.");
    if (! request.document || ! request.document->valid() || ! request.document->bytes()
        || request.clips.empty() || request.clips.size() > 2
        || request.generations < 150 || request.generations > 300
        || (request.population != 0 && request.population < 2))
        return fail(PrismRefinementStatus::InvalidInput, "The PRISM refinement inputs are invalid.");
    if (std::set<std::string>(request.controls.begin(), request.controls.end()).size() != request.controls.size())
        return fail(PrismRefinementStatus::InvalidInput, "A PRISM refinement control is repeated.");
    const bool synced = enabled(*request.document, "Amp Envelope BPM Sync Enabled");
    auto rest = PrismRest::None;
    if (! synced)
        for (const auto& clip : request.clips)
            rest = std::max(rest, clip.rest);
    result.releaseEstimate = rest == PrismRest::None && ! releaseTail(request);
    std::vector<PrismRenderRequest> requests;
    std::vector<std::vector<double>> referenceEnvelopes;
    std::vector<std::vector<Attack>> phrases;
    std::set<std::string> clipIds;
    for (const auto& clip : request.clips) {
        PrismRenderRequest render;
        if (! prepare(clip, render) || ! clipIds.insert(clip.id).second || ! finite(clip.clip.reference))
            return fail(PrismRefinementStatus::InvalidInput, "A PRISM refinement clip is invalid.");
        render.seed = static_cast<std::uint32_t>(requests.size());
        const auto& phrase = phrases.emplace_back(attacks(clip.clip.reference, render.notes));
        std::set<std::size_t> releases;
        for (const auto& attack : phrase)
            if (attack.release)
                releases.insert(attack.starts.back());
        if (releases.size() >= 2)
            result.releaseEstimate = false;
        requests.push_back(std::move(render));
        referenceEnvelopes.push_back(envelope(clip.clip.reference));
    }
    const auto selected = controls(request, result.releaseEstimate);
    if (selected.empty())
        return fail(PrismRefinementStatus::FieldInactive, "No active continuous PRISM control is available.");
    for (const auto& requested : request.controls) {
        if (request.tryCleanMix && result.releaseEstimate && requested == prismReleaseFieldId)
            continue;
        if (std::find(request.pinned.begin(), request.pinned.end(), requested) != request.pinned.end())
            continue;
        if (std::none_of(selected.begin(), selected.end(), [&](const auto& item) {
                return item.coordinate.id == requested;
            }))
            return fail(PrismRefinementStatus::InvalidInput, "A PRISM refinement control is invalid or inactive: " + requested);
    }
    const auto native = renderer ? renderer : PrismCandidateRenderer(renderPrismNotes);
    const auto function = native.target<decltype(&renderPrismNotes)>();
    const auto parallel = request.rendererSupportsConcurrentCalls
        || (std::thread::hardware_concurrency() > 2 && function
            && (*function == renderPrismNotes || *function == renderPrismNotesSeeded));
    prism::PrismCmaEsRequest search;
    search.generations = request.generations;
    search.population = request.population;
    search.seed = request.seed;
    search.search = request.search;
    const auto duration = medianNoteDuration(requests);
    // Unsynced attack and decay span 32 seconds on a square-law scale.
    const auto timeStep = std::sqrt(duration / 32.0);
    for (const auto& item : selected) {
        result.controls.push_back(item.coordinate.id);
        auto coordinate = item.coordinate;
        if (! synced && (coordinate.id == "Amp Envelope Attack" || coordinate.id == "Amp Envelope Decay"))
            coordinate.step = std::min(0.25, std::max(coordinate.initial, timeStep));
        search.controls.push_back(std::move(coordinate));
    }
    if (request.tryCleanMix) {
        auto mixes = cleanMixes(*request.document, search.controls, synced, timeStep);
        if (! mixes.empty())
            search.proposals[{0, 0}] = std::move(mixes.front());
        // Let the original population adapt before comparing the alternate note shapes.
        // Automatic populations have at least four slots.
        for (std::size_t i = 1; i < mixes.size() && (search.population == 0 || i <= search.population); ++i)
            search.proposals[{4, i - 1}] = std::move(mixes[i]);
    }
    if (! synced && std::all_of(phrases.begin(), phrases.end(), [](const auto& phrase) { return ! phrase.empty(); }))
        proposeAttacks(search, duration);
    if (rest != PrismRest::None)
        proposeRest(search, rest, request.tryCleanMix);
    if (! request.initialAudio.empty()) {
        if (request.initialAudio.size() != request.clips.size())
            return fail(PrismRefinementStatus::InvalidInput, "The PRISM refinement baseline clips are invalid.");
        for (std::size_t index = 0; index < requests.size(); ++index) {
            const auto& audio = request.initialAudio[index];
            if (! audio.ok() || ! finite(audio) || audio.sampleRate != kRate || audio.channels != 2
                || audio.frames != requests[index].frames)
                return fail(PrismRefinementStatus::InvalidInput, "A PRISM refinement baseline render is invalid.");
            const auto score = scoreClip(request.clips[index].clip.reference, referenceEnvelopes[index],
                                         phrases[index], audio);
            if (! score.valid)
                return fail(PrismRefinementStatus::InvalidInput, "A PRISM refinement baseline score is invalid.");
            result.initial.clipIds.push_back(request.clips[index].id);
            result.initial.requests.push_back(requests[index]);
            result.initial.audio.push_back(audio);
            result.initial.scores.push_back(score);
            search.initialLosses.push_back(score.loss);
        }
        result.initial.document = request.document;
        result.initial.combined = combined(result.initial.scores);
        if (better(result.initial, result.best, request.clips))
            result.best = result.initial;
    }
    const auto interruption = [&]() -> std::optional<PrismRefinementStatus> {
        if (stopped(cancelled))
            return PrismRefinementStatus::Cancelled;
        if (current && ! current())
            return PrismRefinementStatus::Stale;
        return {};
    };
    const std::function<bool()> interrupted = [&] { return interruption().has_value(); };
    struct Evaluation
    {
        PrismRefinementSnapshot snapshot;
        std::string error;
        std::size_t renders = 0;
    };
    std::atomic<std::size_t> actualRenders {0};
    const auto evaluate = [&](const std::vector<double>& values, const std::function<bool()>& stop,
                              const std::function<bool()>& renderStop) {
        Evaluation trial;
        auto& snapshot = trial.snapshot;
        try {
            if (stop())
                return trial;
            const bool unchanged = std::equal(values.begin(), values.end(), selected.begin(),
                [](const double value, const auto& item) { return value == item.coordinate.initial; });
            snapshot.document = unchanged ? request.document : edit(*request.document, selected, values);
            if (! snapshot.document) {
                trial.error = "A PRISM refinement edit cannot be applied.";
                return trial;
            }
            for (std::size_t index = 0; index < requests.size(); ++index) {
                if (stop())
                    return trial;
                snapshot.clipIds.push_back(request.clips[index].id);
                snapshot.requests.push_back(requests[index]);
                ++trial.renders;
                actualRenders.fetch_add(1, std::memory_order_relaxed);
                auto audio = native(*snapshot.document, requests[index], renderStop);
                if (stop())
                    return trial;
                if (! audio.ok() || ! finite(audio) || audio.sampleRate != kRate || audio.channels != 2
                    || audio.frames != requests[index].frames) {
                    trial.error = audio.error.empty() ? "A PRISM refinement render is invalid." : audio.error;
                    return trial;
                }
                const auto score = scoreClip(request.clips[index].clip.reference, referenceEnvelopes[index],
                                             phrases[index], audio);
                if (! score.valid) {
                    trial.error = "A PRISM refinement score is invalid.";
                    return trial;
                }
                snapshot.audio.push_back(std::move(audio));
                snapshot.scores.push_back(score);
            }
            if (! stop())
                snapshot.combined = combined(snapshot.scores);
        } catch (const std::exception& error) {
            trial.error = error.what();
        }
        return trial;
    };
    std::string problem;
    const auto changes = [&](const PrismRefinementSnapshot& snapshot, bool closer) {
        std::vector<PrismFieldChange> edits;
        for (const auto& item : selected) {
            const auto start = item.coordinate.initial;
            const auto end = field(*snapshot.document, item.coordinate.id);
            if (end && *end != start)
                edits.push_back({item.coordinate.id, start, *end,
                    closer ? "This value scores closer to the reference." : "The search tried this value.",
                    clear(request, item.coordinate.id)});
        }
        return edits;
    };
    const auto record = [&](Evaluation trial) -> std::vector<double> {
        result.renders += trial.renders;
        if (! trial.snapshot.combined.valid) {
            problem = std::move(trial.error);
            return {};
        }
        auto& snapshot = trial.snapshot;
        const auto currentScore = snapshot.combined.score;
        std::vector<double> losses;
        for (const auto& score : snapshot.scores)
            losses.push_back(score.loss);
        ++result.evaluations;
        const bool baseline = ! result.initial.document;
        const bool improved = better(snapshot, result.best.document ? result.best : result.initial, request.clips);
        if (baseline)
            result.initial = snapshot;
        if (improved) {
            result.best = std::move(snapshot);
            result.improved = ! baseline;
        }
        if (improved && result.improved)
            result.changes = changes(result.best, true);
        if (request.scored)
            request.scored(result.renders, currentScore, result.best.combined.score);
        if (improved && progress)
            progress(result);
        if (request.evaluated) {
            if (improved)
                request.evaluated(result.best, result.renders, result.changes);
            else
                request.evaluated(snapshot, result.renders, changes(snapshot, false));
        }
        return losses;
    };
    const auto objective = [&](const std::vector<double>& values) {
        return record(evaluate(values, interrupted, cancelled));
    };
    std::optional<PrismRefinementStatus> pairInterruption;
    prism::PrismCmaEsPairObjective pairObjective;
    if (parallel) {
        struct Pair
        {
            std::atomic<bool> stopping {false};
            std::array<std::future<Evaluation>, 2> tasks;

            ~Pair()
            {
                stopping.store(true, std::memory_order_relaxed);
                // The remaining async futures join before the stop flag is destroyed.
            }
        };
        pairObjective = [&](const std::vector<double>& first, const std::vector<double>& second) {
            auto pair = std::make_shared<Pair>();
            const auto pollStop = [&, state = pair.get()] {
                if (! pairInterruption)
                    pairInterruption = interruption();
                if (pairInterruption)
                    state->stopping.store(true, std::memory_order_relaxed);
                return state->stopping.load(std::memory_order_relaxed);
            };
            const std::array<const std::vector<double>*, 2> values {&first, &second};
            std::array<prism::PrismCmaEsPending, 2> pending;
            for (std::size_t i = 0; i < pending.size(); ++i) {
                const auto* draw = values[i];
                if (! pollStop()) {
                    try {
                        pair->tasks[i] = std::async(std::launch::async, [&, draw, state = pair.get()] {
                            const std::function<bool()> stopWorker = [&] {
                                return state->stopping.load(std::memory_order_relaxed);
                            };
                            return evaluate(*draw, stopWorker, stopWorker);
                        });
                    } catch (const std::system_error&) {
                        // The calling thread evaluates this draw if a worker cannot start.
                    }
                }
                pending[i] = [&, pair, pollStop, draw, i]() -> std::vector<double> {
                    auto& task = pair->tasks[i];
                    if (! task.valid())
                        return record(evaluate(*draw, pollStop, pollStop));
                    while (task.wait_for(std::chrono::milliseconds(5)) != std::future_status::ready)
                        pollStop();
                    auto trial = task.get();
                    return pollStop() ? std::vector<double> {} : record(std::move(trial));
                };
            }
            return pending;
        };
    }
    const auto searchResult = prism::runPrismCmaEs(search, objective,
        [&] { return pairInterruption.has_value() || interrupted(); }, pairObjective);
    result.generations = searchResult.generations;
    result.population = searchResult.population;
    result.renders = actualRenders.load(std::memory_order_relaxed);
    if (pairInterruption == PrismRefinementStatus::Cancelled || stopped(cancelled))
        return fail(PrismRefinementStatus::Cancelled, "The PRISM refinement was cancelled.");
    if (pairInterruption == PrismRefinementStatus::Stale || (current && ! current()))
        return fail(PrismRefinementStatus::Stale, "The PRISM refinement inputs changed.");
    if (problem == "cancelled")
        return fail(PrismRefinementStatus::Cancelled, "The PRISM refinement was cancelled.");
    if (searchResult.status == prism::PrismCmaEsStatus::EvaluationFailed)
        return fail(PrismRefinementStatus::EvaluationFailed,
                    problem.empty() ? "A PRISM refinement evaluation failed." : problem);
    if (searchResult.status != prism::PrismCmaEsStatus::Completed)
        return fail(PrismRefinementStatus::InvalidInput, "The PRISM refinement search is invalid.");
    if (! result.best.document)
        return fail(PrismRefinementStatus::EvaluationFailed, "PRISM found no playable candidate during refinement.");
    result.status = PrismRefinementStatus::Completed;
    return result;
}

} // namespace solstice::app
