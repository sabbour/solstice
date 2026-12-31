#include "Preset.h"
#include "PrismRefinement.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace
{
namespace app = solstice::app;
namespace preset = solstice::preset;

std::shared_ptr<const preset::PresetDocument> document()
{
    const auto parsed = preset::parse(preset::emitInitMpe("00000000000000000000000000006800"));
    REQUIRE(parsed.valid());
    return parsed.document;
}

std::shared_ptr<const preset::PresetDocument> set(
    const std::shared_ptr<const preset::PresetDocument>& document,
    const std::string& id, const std::string& value)
{
    const auto plan = preset::planParamValue(*document, id, value);
    REQUIRE(plan.valid());
    const auto applied = preset::apply(*document, plan.plan);
    REQUIRE(applied.valid());
    return applied.document;
}

double field(const preset::PresetDocument& document, const std::string& id)
{
    for (const auto& parameter : document.parameters())
        if (parameter.id == id)
            return std::stod(parameter.value.value);
    return 0.0;
}

app::PrismRenderAudio tone(const std::size_t frames, const double value, const int seed)
{
    app::PrismRenderAudio audio {48000, 2, frames, std::vector<float>(frames * 2), {}};
    const auto frequency = 250.0 + 400.0 * value + 70.0 * seed;
    for (std::size_t frame = 0; frame < frames; ++frame) {
        const auto position = static_cast<double>(frame) / 48000.0;
        const auto sample = static_cast<float>(0.2 * std::sin(2.0 * 3.141592653589793 * frequency * position));
        audio.samples[frame * 2] = sample;
        audio.samples[frame * 2 + 1] = sample;
    }
    return audio;
}

app::PrismRefinementRequest request(std::size_t clips = 1)
{
    app::PrismRefinementRequest result;
    result.revision = 17;
    result.document = set(document(), "Filter 1 Cutoff", "0.5");
    result.document = set(result.document, "Filter 1 Enabled", "1.0");
    result.controls = {"Filter 1 Cutoff"};
    for (std::size_t index = 0; index < clips; ++index) {
        const auto frames = 12000 + index * 1200;
        result.clips.push_back({std::to_string(index + 1),
            {tone(frames, 0.75, static_cast<int>(index)),
             {{0.01, 0.08 + index * 0.01, 60 + static_cast<int>(index), 440.0, 0.9F}}}});
    }
    return result;
}

app::PrismCandidateRenderer fake()
{
    return [](const preset::PresetDocument& document, const app::PrismRenderRequest& render,
              const std::function<bool()>&) {
        return tone(render.frames, field(document, "Filter 1 Cutoff"), static_cast<int>(render.seed));
    };
}

bool equal(const app::PrismRenderAudio& left, const app::PrismRenderAudio& right)
{
    return left.sampleRate == right.sampleRate && left.channels == right.channels
        && left.frames == right.frames && left.samples == right.samples;
}

std::shared_ptr<const preset::PresetDocument> multiModDocument()
{
    auto current = document();
    const auto wavetable = preset::planWavetableChoice(*current, 1, "sine", std::string("Sine"));
    REQUIRE(wavetable.valid());
    const auto applied = preset::apply(*current, wavetable.plan);
    REQUIRE(applied.valid());
    current = applied.document;
    current = set(current, "Amp Envelope Attack", "0.0");
    current = set(current, "Source 1 Level", "1.0");
    current = set(current, "Multi-mod 1 Mode", "2.0");
    current = set(current, "Multi-mod 1 Trigger Enabled", "1.0");
    current = set(current, "Multi-mod 1 Frequency", "0.05");
    current = set(current, "Multi-mod 1 Level", "0.5");
    current = set(current, "Multi-mod 1 Loop Start Position", "0.5");
    current = set(current, "Multi-mod 1 Loop End Position", "0.5000001");
    for (const auto& route : std::vector<std::pair<std::string, std::string>> {
             {"Slide 1:0", "Multi-mod 1:1"}, {"Multi-mod 1:0", "Source 1:0"}}) {
        const auto plan = preset::planModMatrixAdd(*current, route.first, route.second);
        REQUIRE(plan.valid());
        const auto routed = preset::apply(*current, plan.plan);
        REQUIRE(routed.valid());
        current = routed.document;
    }
    return current;
}

bool crossed(const preset::PresetDocument& doc)
{
    return static_cast<float>(field(doc, "Multi-mod 1 Loop Start Position"))
        >= static_cast<float>(field(doc, "Multi-mod 1 Loop End Position"));
}

} // namespace

TEST_CASE("PRISM refinement keeps near-adjacent Multi-mod bounds valid for a native Slide route")
{
    auto input = request();
    input.document = multiModDocument();
    input.controls = {"Multi-mod 1 Level", "Multi-mod 1 Loop Start Position", "Multi-mod 1 Loop End Position"};
    input.population = 2;
    input.seed = 2; // The first independent proposal crosses the loop bounds.
    const auto target = set(input.document, "Multi-mod 1 Level", "0.9");
    const app::PrismRenderRequest render {input.clips[0].clip.notes, 0, 48000, input.clips[0].clip.reference.frames};
    input.clips[0].clip.reference = app::renderPrismNotes(*target, render, {});
    REQUIRE(input.clips[0].clip.reference.ok());
    const auto baseline = app::renderPrismNotes(*input.document, render, {});
    REQUIRE(baseline.ok());
    CHECK(std::any_of(baseline.samples.begin(), baseline.samples.end(),
                      [](const float sample) { return std::abs(sample) > 0.0001F; }));
    CHECK_FALSE(crossed(*input.document));

    std::size_t calls = 0;
    const auto result = app::runPrismRefinement(input,
        [&](const preset::PresetDocument& doc, const app::PrismRenderRequest& trial,
            const std::function<bool()>& cancelled) {
            ++calls;
            CHECK_FALSE(crossed(doc));
            return app::renderPrismNotes(doc, trial, cancelled);
        });
    REQUIRE(result.status == app::PrismRefinementStatus::Completed);
    CHECK(result.generations == 150);
    CHECK(result.evaluations == 301);
    CHECK(calls == 301);
    CHECK(result.controls == std::vector<std::string> {
        "Multi-mod 1 Level", "Multi-mod 1 Loop End Position", "Multi-mod 1 Loop Start Position"});
    CHECK(equal(result.initial.audio.front(), baseline));
    CHECK(equal(result.best.audio.front(), app::renderPrismNotes(*result.best.document, render, {})));
    CHECK_FALSE(crossed(*result.best.document));
}

TEST_CASE("PRISM refinement keeps a pinned Multi-mod endpoint and preserves invalid baseline failures")
{
    auto input = request();
    input.document = multiModDocument();
    input.controls = {"Multi-mod 1 Level", "Multi-mod 1 Loop Start Position", "Multi-mod 1 Loop End Position"};
    input.population = 2;
    input.seed = 2;
    for (const auto& pinned : {"Multi-mod 1 Loop Start Position", "Multi-mod 1 Loop End Position"}) {
        input.pinned = {pinned};
        const auto before = field(*input.document, pinned);
        const auto result = app::runPrismRefinement(input,
            [&](const preset::PresetDocument& doc, const app::PrismRenderRequest& trial,
                const std::function<bool()>& cancelled) {
                CHECK(field(doc, pinned) == before);
                CHECK_FALSE(crossed(doc));
                return fake()(doc, trial, cancelled);
            });
        REQUIRE(result.status == app::PrismRefinementStatus::Completed);
        CHECK(result.generations == 150);
        CHECK(field(*result.best.document, pinned) == before);
        CHECK(std::find(result.controls.begin(), result.controls.end(), pinned) == result.controls.end());
    }
    input.pinned.clear();
    input.controls = {"Multi-mod 1 Level"};
    input.document = set(input.document, "Multi-mod 1 Loop Start Position", "0.75");
    const auto result = app::runPrismRefinement(input, app::renderPrismNotes);
    CHECK(result.status == app::PrismRefinementStatus::EvaluationFailed);
    CHECK(result.error.find("Slide 1:0 to Multi-mod 1:1") != std::string::npos);
    CHECK(result.error.find("unsupported source shape or setting") != std::string::npos);
    CHECK(result.renders == 1);
    CHECK_FALSE(result.best.document);
    input.document = set(input.document, "Multi-mod 1 Loop Start Position", "0.50000001");
    input.document = set(input.document, "Multi-mod 1 Loop End Position", "0.50000002");
    CHECK(crossed(*input.document));
    const auto equalFloat = app::runPrismRefinement(input, app::renderPrismNotes);
    CHECK(equalFloat.status == app::PrismRefinementStatus::EvaluationFailed);
    CHECK(equalFloat.error.find("unsupported source shape or setting") != std::string::npos);
    CHECK(equalFloat.renders == 1);
    CHECK_FALSE(equalFloat.best.document);
}

TEST_CASE("PRISM refinement runs native CMA-ES generations and replays the exact snapshots")
{
    auto input = request(2);
    input.generations = 150;
    input.population = 4;
    input.seed = 67;
    const auto original = *input.document->bytes();
    const auto first = app::runPrismRefinement(input, fake());
    REQUIRE(first.status == app::PrismRefinementStatus::Completed);
    CHECK(first.revision == input.revision);
    CHECK(first.generations == 150);
    CHECK(first.population == 4);
    CHECK(first.evaluations == 1 + 150 * 4);
    CHECK(first.renders == first.evaluations * 2);
    CHECK(first.improved);
    CHECK(first.best.combined.loss < first.initial.combined.loss);
    CHECK(first.best.scores[0].loss <= first.initial.scores[0].loss);
    CHECK(first.best.scores[1].loss <= first.initial.scores[1].loss);
    REQUIRE(first.changes.size() == 1);
    CHECK(first.changes[0].fieldId == "Filter 1 Cutoff");
    CHECK(first.changes[0].value > 0.65);
    CHECK(first.initial.document == input.document);
    CHECK(*input.document->bytes() == original);
    REQUIRE(first.best.audio.size() == 2);
    for (std::size_t index = 0; index < first.best.audio.size(); ++index) {
        CHECK(first.best.clipIds[index] == input.clips[index].id);
        CHECK(first.best.requests[index].seed == index);
        CHECK(first.best.requests[index].notes.front().midiNote == 60 + static_cast<int>(index));
        CHECK(equal(first.best.audio[index], fake()(*first.best.document, first.best.requests[index], {})));
    }
    input.generations = 300;
    input.population = 2;
    const auto second = app::runPrismRefinement(input, fake());
    REQUIRE(second.status == app::PrismRefinementStatus::Completed);
    CHECK(second.generations == 300);
    CHECK(second.renders == (1 + 300 * 2) * 2);
    input.generations = 150;
    input.population = 4;
    const auto replay = app::runPrismRefinement(input, fake());
    REQUIRE(replay.status == app::PrismRefinementStatus::Completed);
    CHECK(*replay.best.document->bytes() == *first.best.document->bytes());
    for (std::size_t index = 0; index < replay.best.audio.size(); ++index)
        CHECK(equal(replay.best.audio[index], first.best.audio[index]));
}

TEST_CASE("PRISM refinement overlaps two safe renders and keeps serial progress and scores")
{
    auto input = request(2);
    input.population = 3;
    input.seed = 67;
    for (auto& clip : input.clips) {
        const auto index = static_cast<int>(input.initialAudio.size());
        clip.clip.reference = tone(2400, 0.75, index);
        clip.clip.notes.front().endSeconds = 0.04;
        input.initialAudio.push_back(tone(2400, 0.5, index));
    }
    const auto caller = std::this_thread::get_id();
    std::atomic<bool> wrongThread {false};
    const auto checkCaller = [&] {
        if (std::this_thread::get_id() != caller)
            wrongThread = true;
    };
    using Progress = std::pair<std::size_t, double>;
    std::vector<Progress> serialProgress, parallelProgress;
    std::mutex mutex;
    using Score = std::pair<std::size_t, std::pair<double, double>>;
    std::vector<Score> scores;
    input.scored = [&](std::size_t renders, double current, double best) {
        checkCaller();
        const std::lock_guard lock(mutex);
        scores.push_back({renders, {current, best}});
    };
    const auto update = [&](auto& entries, const auto& value) {
        checkCaller();
        const std::lock_guard lock(mutex);
        entries.emplace_back(value.renders, value.best.combined.loss);
    };
    const auto serial = app::runPrismRefinement(input,
        [&](const auto& doc, const auto& render, const auto& stop) {
            checkCaller();
            return fake()(doc, render, stop);
        }, {}, {}, [&](const auto& value) { update(serialProgress, value); });
    REQUIRE(serial.status == app::PrismRefinementStatus::Completed);
    REQUIRE_FALSE(serialProgress.empty());
    REQUIRE(scores.size() == serial.evaluations);
    const auto serialScores = scores;
    scores.clear();

    std::condition_variable ready;
    std::size_t active = 0, entered = 0, peak = 0;
    input.rendererSupportsConcurrentCalls = true;
    const auto parallel = app::runPrismRefinement(input,
        [&](const auto& doc, const auto& render, const auto& stop) {
            {
                std::unique_lock lock(mutex);
                peak = std::max(peak, ++active);
                ++entered;
                ready.notify_all();
                if (entered < 2)
                    ready.wait_for(lock, std::chrono::seconds(2), [&] { return entered >= 2; });
            }
            auto audio = fake()(doc, render, stop);
            const std::lock_guard lock(mutex);
            --active;
            return audio;
        }, [&] { checkCaller(); return true; }, [&] { checkCaller(); return false; },
        [&](const auto& value) { update(parallelProgress, value); });
    REQUIRE(parallel.status == app::PrismRefinementStatus::Completed);
    CHECK_FALSE(wrongThread.load());
    CHECK(peak == 2);
    CHECK(parallelProgress == serialProgress);
    CHECK(scores == serialScores);
    CHECK(parallel.generations == serial.generations);
    CHECK(parallel.evaluations == serial.evaluations);
    CHECK(parallel.renders == serial.renders);
    CHECK(parallel.best.combined.loss == serial.best.combined.loss);
    CHECK(*parallel.best.document->bytes() == *serial.best.document->bytes());
    REQUIRE(parallel.best.audio.size() == serial.best.audio.size());
    for (std::size_t i = 0; i < parallel.best.audio.size(); ++i) {
        CHECK(equal(parallel.best.audio[i], serial.best.audio[i]));
        CHECK(parallel.best.scores[i].loss == serial.best.scores[i].loss);
    }
}

TEST_CASE("PRISM refinement stops and joins both in-flight renders before publication")
{
    auto input = request();
    input.population = 2;
    input.initialAudio = {tone(input.clips.front().clip.reference.frames, 0.5, 0)};
    input.rendererSupportsConcurrentCalls = true;
    for (const bool cancel : {false, true}) {
        std::atomic<int> entered {0}, stopped {0};
        std::size_t updates = 0;
        const auto result = app::runPrismRefinement(input,
            [&](const auto& doc, const auto& render, const auto& stop) {
                ++entered;
                const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                while (! stop() && std::chrono::steady_clock::now() < end)
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                if (stop())
                    ++stopped;
                return fake()(doc, render, stop);
            }, [&] { return cancel || entered.load() < 2; },
            [&] { return cancel && entered.load() == 2; }, [&](const auto&) { ++updates; });
        CHECK(result.status == (cancel ? app::PrismRefinementStatus::Cancelled : app::PrismRefinementStatus::Stale));
        CHECK(result.best.document == input.document);
        CHECK(result.renders == 2);
        CHECK(result.evaluations == 0);
        CHECK(result.generations == 0);
        CHECK(stopped.load() == 2);
        CHECK(updates == 0);
    }
}

TEST_CASE("PRISM refinement keeps an ordered improvement while the sibling render is pending")
{
    auto input = request();
    input.population = 2;
    const auto& reference = input.clips.front().clip.reference;
    input.initialAudio = {tone(reference.frames, 0.5, 0)};
    double firstDraw = 0.0;
    bool drew = false;
    const auto probe = app::runPrismRefinement(input,
        [&](const auto& doc, const auto&, const auto&) {
            firstDraw = field(doc, "Filter 1 Cutoff");
            drew = true;
            return reference;
        }, {}, [&] { return drew; });
    REQUIRE(probe.status == app::PrismRefinementStatus::Cancelled);

    input.rendererSupportsConcurrentCalls = true;
    std::atomic<bool> siblingStarted {false}, siblingStopped {false};
    bool published = false;
    const auto result = app::runPrismRefinement(input,
        [&](const auto& doc, const auto&, const auto& stop) {
            const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            if (field(doc, "Filter 1 Cutoff") == firstDraw) {
                while (! siblingStarted.load() && std::chrono::steady_clock::now() < end)
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
            } else {
                siblingStarted = true;
                while (! stop() && std::chrono::steady_clock::now() < end)
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                siblingStopped = stop();
            }
            return reference;
        }, {}, [&] { return published; }, [&](const auto& value) {
            CHECK(siblingStarted.load());
            CHECK_FALSE(siblingStopped.load());
            CHECK(value.renders == 1);
            published = true;
        });
    CHECK(published);
    CHECK(siblingStopped.load());
    CHECK(result.status == app::PrismRefinementStatus::Cancelled);
    CHECK(result.generations == 0);
    CHECK(result.evaluations == 1);
    CHECK(result.renders == 2);
    CHECK(result.improved);
    CHECK(equal(result.best.audio.front(), reference));
}

TEST_CASE("PRISM scratch tries a clean mix within the first pair and respects pins")
{
    auto input = request();
    input.tryCleanMix = true;
    input.document = set(input.document, "Source 2 Enabled", "1.0");
    input.document = set(input.document, "Source 2 Type", "2.0");
    input.document = set(input.document, "Amp Envelope Attack", "0.5");
    input.document = set(input.document, "Amp Envelope Sustain", "0.6");
    input.controls = {"Source 1 Level", "Source 2 Level", "Amp Envelope Attack", "Amp Envelope Sustain"};
    input.pinned = {"Amp Envelope Sustain"};
    input.initialAudio = {tone(12000, 0.5, 0)};
    input.rendererSupportsConcurrentCalls = true;
    std::vector<std::shared_ptr<const preset::PresetDocument>> trials;
    input.evaluated = [&](const auto& snapshot, auto, const auto&) { trials.push_back(snapshot.document); };
    const auto run = [&] {
        trials.clear();
        const auto result = app::runPrismRefinement(input, fake(), {}, [&] { return trials.size() == 2; });
        REQUIRE(result.renders == 2);
        REQUIRE(trials.size() == 2);
    };
    run();
    CHECK(field(*trials[0], "Source 2 Level") == 0.0);
    CHECK(field(*trials[0], "Source 1 Level") == field(*input.document, "Source 1 Level"));
    CHECK(field(*trials[0], "Amp Envelope Attack") == doctest::Approx(std::sqrt(0.07 / 32.0) / 4.0));
    CHECK(field(*trials[1], "Source 2 Level") > 0.0);
    for (const auto& trial : trials)
        CHECK(field(*trial, "Amp Envelope Sustain") == 0.6);
    input.pinned.push_back("Source 2 Level");
    run();
    CHECK(field(*trials[0], "Source 2 Level") == field(*input.document, "Source 2 Level"));
    const auto first = *trials[0]->bytes();
    input.tryCleanMix = false;
    run();
    CHECK(*trials[0]->bytes() == first);

    input.document = set(input.document, "Source 2 Enabled", "0.0");
    input.document = set(input.document, "Amp Envelope BPM Sync Enabled", "1.0");
    input.controls = {"Amp Envelope Sustain", "Source 1 Level"};
    input.pinned.clear();
    run();
    const auto synced = *trials[0]->bytes();
    input.tryCleanMix = true;
    run();
    CHECK(*trials[0]->bytes() == synced);
}

TEST_CASE("PRISM scratch tries short and sustained notes without forcing a clean winner")
{
    auto input = request();
    input.population = 8;
    input.tryCleanMix = true;
    input.document = set(input.document, "Source 2 Enabled", "1.0");
    input.document = set(input.document, "Source 2 Type", "2.0");
    input.document = set(input.document, "Amp Envelope Sustain", "0.6");
    input.document = set(input.document, "Amp Envelope Release", "0.5");
    input.document = set(input.document, "Filter 1 Drive", "0.7");
    input.document = set(input.document, "Source 1 Wavetable Unison", "1.0");
    input.document = set(input.document, "Source 1 Wavetable Detune", "0.3");
    input.controls = {"Source 1 Level", "Source 2 Level", "Amp Envelope Sustain",
                      "Amp Envelope Release", "Filter 1 Drive", "Source 1 Wavetable Detune"};
    input.pinned = {"Filter 1 Drive"};
    input.initialAudio = {input.clips.front().clip.reference};
    std::vector<std::shared_ptr<const preset::PresetDocument>> trials;
    input.evaluated = [&](const auto& snapshot, auto, const auto&) { trials.push_back(snapshot.document); };
    const auto run = [&](std::size_t generations) {
        trials.clear();
        std::size_t completed = 0;
        input.search = [&](const auto& plot) { completed = plot.generation; };
        const auto result = app::runPrismRefinement(input, fake(), {}, [&] { return completed == generations; });
        REQUIRE(result.status == app::PrismRefinementStatus::Cancelled);
        REQUIRE(result.generations == generations);
        REQUIRE(result.renders == generations * input.population);
        REQUIRE(trials.size() == result.renders);
        for (const auto& trial : trials)
            CHECK(field(*trial, "Filter 1 Drive") == 0.7);
        CHECK(result.best.document == input.document);
    };
    run(5);
    CHECK(field(*trials[32], "Amp Envelope Sustain") < field(*trials[0], "Amp Envelope Sustain"));
    CHECK(field(*trials[32], "Amp Envelope Release") < field(*trials[0], "Amp Envelope Release"));
    CHECK(field(*trials[33], "Amp Envelope Sustain") > field(*trials[0], "Amp Envelope Sustain"));
    CHECK(field(*trials[34], "Source 1 Wavetable Detune") == 0.04);
    CHECK(field(*trials[34], "Source 1 Wavetable Unison") == 1.0);
    input.population = 2;
    run(5);
    CHECK(field(*trials[8], "Amp Envelope Sustain") < field(*trials[9], "Amp Envelope Sustain"));
    run(2);
    CHECK(field(*trials.front(), "Source 2 Level") == 0.0);
}

TEST_CASE("PRISM scratch tries note shapes without a noise source")
{
    auto input = request();
    input.population = 8;
    input.tryCleanMix = true;
    input.document = set(input.document, "Source 2 Enabled", "0.0");
    input.document = set(input.document, "Amp Envelope Attack", "0.5");
    input.document = set(input.document, "Amp Envelope Sustain", "0.6");
    input.document = set(input.document, "Amp Envelope Release", "0.5");
    input.controls = {"Amp Envelope Attack", "Amp Envelope Sustain", "Amp Envelope Release"};
    input.initialAudio = {input.clips.front().clip.reference};
    std::vector<std::shared_ptr<const preset::PresetDocument>> trials;
    input.evaluated = [&](const auto& snapshot, auto, const auto&) { trials.push_back(snapshot.document); };
    std::size_t completed = 0;
    input.search = [&](const auto& plot) { completed = plot.generation; };
    const auto result = app::runPrismRefinement(input, fake(), {}, [&] { return completed == 5; });
    REQUIRE(result.status == app::PrismRefinementStatus::Cancelled);
    REQUIRE(result.generations == 5);
    REQUIRE(trials.size() == 40);
    CHECK(field(*trials[32], "Amp Envelope Attack") < field(*trials[0], "Amp Envelope Attack"));
    CHECK(field(*trials[32], "Amp Envelope Sustain") < field(*trials[0], "Amp Envelope Sustain"));
    CHECK(field(*trials[32], "Amp Envelope Release") < field(*trials[0], "Amp Envelope Release"));
    CHECK(field(*trials[33], "Amp Envelope Sustain") > field(*trials[0], "Amp Envelope Sustain"));
    CHECK(result.best.document == input.document);
}

TEST_CASE("PRISM selects a shorter release for a clean lead and a repeated phrase")
{
    auto input = request();
    input.population = 2;
    input.tryCleanMix = true;
    input.document = set(input.document, "Source 2 Enabled", "0.0");
    input.document = set(input.document, "Amp Envelope Attack", "0.3751");
    input.document = set(input.document, "Amp Envelope Decay", "0.4824");
    input.document = set(input.document, "Amp Envelope Sustain", "0.8725");
    input.document = set(input.document, "Amp Envelope Release", "0.333");
    input.controls = {"Amp Envelope Attack", "Amp Envelope Decay",
                      "Amp Envelope Sustain", "Amp Envelope Release"};
    auto target = set(input.document, "Amp Envelope Attack", "0.03");
    target = set(target, "Amp Envelope Decay", "0.16");
    target = set(target, "Amp Envelope Release", "0.05");
    auto& clip = input.clips.front().clip;
    clip.notes = {{0.0, 0.35, 77, 698.456, 123.0F / 127.0F}};
    for (int phrase = 0; phrase < 2; ++phrase) {
        if (phrase)
            clip.notes.push_back({0.4, 0.75, 79, 783.991, 0.9F});
        const std::size_t offset = phrase ? 19200 : 0;
        const app::PrismRenderRequest render {clip.notes, 0, 48000, offset + 36000};
        clip.reference = app::renderPrismNotes(*target, render, {});
        REQUIRE(clip.reference.ok());
        input.initialAudio = {app::renderPrismNotes(*input.document, render, {})};
        std::size_t completed = 0;
        input.search = [&](const auto& plot) { completed = plot.generation; };
        const auto result = app::runPrismRefinement(
            input, app::renderPrismNotes, {}, [&] { return completed == 5; });
        REQUIRE(result.improved);
        REQUIRE(result.best.audio.size() == 1);
        const auto power = [&](std::size_t begin, std::size_t end) {
            double sum = 0;
            for (auto i = (offset + begin) * 2; i < (offset + end) * 2; ++i) {
                const auto sample = result.best.audio.front().samples.at(i);
                sum += sample * sample;
            }
            return sum / (end - begin);
        };
        const auto tail = power(28800, 31200);
        CHECK(tail < power(0, 2400));
        CHECK(tail < power(9600, 16800));
    }
}

namespace
{
app::PrismPairMatchClip phrase(bool slow = false, bool carry = false, bool repeat = false)
{
    app::PrismPairMatchClip clip;
    clip.reference = tone(38400, 0.0, 0);
    for (int i = 0; i < 4; ++i) {
        const auto midi = repeat || i % 2 == 0 ? 69 : 76;
        const double hz = 440.0 * std::exp2((midi - 69) / 12.0);
        clip.notes.push_back({i * 0.2, (i + 1) * 0.2, midi, hz, 0.4F});
        for (int j = 0; j < (carry && i < 3 ? 14400 : 9600); ++j) {
            const auto t = j / 48000.0;
            const auto gain = slow ? std::min(1.0, t / 0.125) : std::max(0.3, 1.0 - t * 5);
            const auto sample = static_cast<float>(0.08 * gain * std::sin(6.283185307179586 * hz * t));
            const auto frame = 2 * (9600 * i + j);
            clip.reference.samples[frame] += sample;
            clip.reference.samples[frame + 1] -= sample;
        }
    }
    return clip;
}
}

TEST_CASE("PRISM articulation distinguishes late attacks and lingering pitches under a sustained tone")
{
    auto ref = phrase();
    const auto pad = phrase(true);
    const auto extra = [&](const app::PrismPairMatchClip& clip, const app::PrismRenderAudio& candidate) {
        return app::scorePrismRefinementAudio(clip.reference, candidate, clip.notes).loss
            - app::scorePrismRefinementAudio(clip.reference, candidate).loss;
    };
    CHECK(extra(ref, ref.reference) == 0.0);
    CHECK(extra(ref, pad.reference) > 0.15);
    CHECK(extra(ref, phrase(false, true).reference) > 0.02);
    CHECK(extra(pad, ref.reference) == 0.0);
    for (auto& note : ref.notes)
        note.confidence = 0.1F;
    CHECK(extra(ref, pad.reference) == 0.0);
}

TEST_CASE("PRISM articulation uses one tight draw in both modes and respects masked releases")
{
    auto input = request();
    input.population = 4;
    input.controls = {"Amp Envelope Attack", "Amp Envelope Decay", "Amp Envelope Sustain"};
    input.document = set(input.document, "Amp Envelope Attack", "0.4");
    input.document = set(input.document, "Amp Envelope Release", "0.4");
    input.document = set(input.document, "Amp Envelope Sustain", "0.7");
    input.initialAudio = {phrase(true).reference};
    for (const bool scratch : {false, true}) {
        input.tryCleanMix = scratch;
        for (const bool repeat : {false, true}) {
            input.clips.front().clip = phrase(false, false, repeat);
            input.pinned = repeat ? std::vector<std::string>{"Amp Envelope Sustain"} : std::vector<std::string>{};
            input.controls.resize(3);
            if (! repeat || scratch)
                input.controls.push_back("Amp Envelope Release");
            std::vector<std::shared_ptr<const preset::PresetDocument>> draws;
            input.evaluated = [&](const auto& snapshot, auto, const auto&) { draws.push_back(snapshot.document); };
            std::size_t completed = 0;
            input.search = [&](const auto& plot) { completed = plot.generation; };
            input.rendererSupportsConcurrentCalls = scratch;
            const auto result = app::runPrismRefinement(input,
                [&](const auto& doc, const auto&, const auto&) {
                    return std::abs(field(doc, "Amp Envelope Attack") - 0.01127) < 0.0001
                        ? input.clips.front().clip.reference : input.initialAudio.front();
                }, {}, [&] { return completed == 1; });
            REQUIRE(result.improved);
            CHECK(result.renders == 4);
            REQUIRE(draws.size() == 4);
            CHECK(result.initial.combined.loss == app::scorePrismRefinementAudio(
                input.clips.front().clip.reference, input.initialAudio.front(), input.clips.front().clip.notes).loss);
            CHECK(result.releaseEstimate == repeat);
            CHECK(result.best.combined.loss == 0.0);
            const auto& best = *result.best.document;
            CHECK(field(best, "Amp Envelope Decay") == doctest::Approx(0.04838).epsilon(0.001));
            CHECK(field(best, "Amp Envelope Sustain") == doctest::Approx(repeat ? 0.7 : 0.28));
            CHECK(field(best, "Amp Envelope Release") == doctest::Approx(repeat ? 0.4 : 0.01382).epsilon(0.001));
            CHECK(field(*draws[2], "Amp Envelope Attack") == field(best, "Amp Envelope Attack"));
            for (const auto* id : {"Amp Envelope Decay", "Amp Envelope Sustain", "Amp Envelope Release"})
                CHECK(field(*draws[2], id) == field(*input.document, id));
        }
    }
}

TEST_CASE("PRISM articulation keeps the attack draw ahead of the other stages in small populations")
{
    auto input = request();
    input.controls = {"Amp Envelope Release", "Amp Envelope Decay", "Amp Envelope Sustain", "Amp Envelope Attack"};
    input.clips.front().clip = phrase();
    input.initialAudio = {input.clips.front().clip.reference};
    for (const auto& id : input.controls)
        input.document = set(input.document, id, "0.4");
    for (const auto population : {2u, 3u, 8u}) {
        input.population = population;
        const auto count = std::max(3u, population);
        std::vector<std::vector<app::PrismFieldChange>> edits;
        input.evaluated = [&](const auto&, auto, const auto& changes) { edits.push_back(changes); };
        const auto result = app::runPrismRefinement(input, fake(), {}, [&] { return edits.size() == count; });
        REQUIRE(result.renders == count);
        REQUIRE(edits.size() == count);
        REQUIRE(edits[2].size() == 1);
        CHECK(edits[2].front().fieldId == "Amp Envelope Attack");
        if (population == 8) {
            REQUIRE(edits[6].size() == 1);
            CHECK(edits[6].front().fieldId == "Amp Envelope Decay");
            REQUIRE(edits[7].size() == 1);
            CHECK(edits[7].front().fieldId == "Amp Envelope Release");
            const auto raw = edits[7].front().value;
            const auto release = 0.005 + (32.0 - 0.005) * raw * raw;
            CHECK(release > 0.02);
            CHECK(release < 0.2);
        }
    }
}

TEST_CASE("PRISM articulation selects a single envelope stage in the first population of both modes")
{
    auto input = request();
    input.population = 8;
    input.controls = {"Amp Envelope Attack", "Amp Envelope Decay", "Amp Envelope Sustain", "Amp Envelope Release"};
    input.document = set(input.document, "Source 2 Enabled", "0.0");
    input.document = set(input.document, "Amp Envelope Attack", "0.01");
    input.document = set(input.document, "Amp Envelope Decay", "0.09");
    input.document = set(input.document, "Amp Envelope Sustain", "0.08");
    input.document = set(input.document, "Amp Envelope Release", "0.08");
    auto& clip = input.clips.front().clip;
    clip.notes = phrase(false, false, true).notes;
    for (auto& note : clip.notes)
        note.endSeconds -= 0.025;
    const app::PrismRenderRequest render{clip.notes, 0, 48000, 48000};
    input.initialAudio = {app::renderPrismNotes(*input.document, render, {})};
    REQUIRE(input.initialAudio.front().ok());
    for (const std::string stage : {"Amp Envelope Decay", "Amp Envelope Release"}) {
        const auto target = set(input.document, stage, stage == app::prismReleaseFieldId ? "0.014" : "0.047");
        clip.reference = app::renderPrismNotes(*target, render, {});
        REQUIRE(clip.reference.ok());
        for (const bool scratch : {false, true}) {
            CAPTURE(stage);
            CAPTURE(scratch);
            input.tryCleanMix = scratch;
            std::size_t completed = 0;
            input.search = [&](const auto& plot) { completed = plot.generation; };
            const auto result = app::runPrismRefinement(input, app::renderPrismNotes, {}, [&] { return completed == 1; });
            REQUIRE(result.renders == 8);
            REQUIRE(result.best.combined.loss < result.initial.combined.loss);
            REQUIRE(result.changes.size() == 1);
            CHECK(result.changes.front().fieldId == stage);
            CHECK(result.changes.front().value < result.changes.front().startValue);
        }
    }
}

TEST_CASE("PRISM scratch compares a measured rest without changing pins or adding a draw")
{
    auto input = request();
    const auto effect = preset::planEffectType(*input.document, 1, preset::EffectType::RoomReverb);
    REQUIRE(effect.valid());
    const auto applied = preset::apply(*input.document, effect.plan);
    REQUIRE(applied.valid());
    constexpr auto wet = "Effect 1 Room Reverb Dry / Wet";
    input.document = set(applied.document, wet, "0.7");
    input.document = set(input.document, "Amp Envelope Attack", "0.4");
    input.document = set(input.document, "Amp Envelope Release", "0.4");
    input.tryCleanMix = true;
    input.population = 8;
    input.controls = {"Amp Envelope Attack", "Amp Envelope Release", wet, "Filter 1 Cutoff"};
    input.pinned = {"Amp Envelope Attack"};
    input.clips.front().rest = app::PrismRest::ShortenedNote;
    input.clips.front().clip.notes = {{0.0, 0.08, 60, 261.63, 0.9F}, {0.18, 0.25, 62, 293.66, 0.9F}};
    input.initialAudio = {tone(12000, 0.5, 0)};
    std::vector<std::shared_ptr<const preset::PresetDocument>> draws;
    input.evaluated = [&](const auto& snapshot, auto, const auto&) { draws.push_back(snapshot.document); };
    std::shared_ptr<const preset::PresetDocument> previous;
    const auto result = app::runPrismRefinement(input, fake(), {}, [&] { return draws.size() == 17; },
        [&](const auto& update) {
            if (update.evaluations <= 16)
                previous = update.best.document;
        });
    REQUIRE_MESSAGE(draws.size() == 17, result.error);
    CHECK_FALSE(result.releaseEstimate);
    CHECK(result.renders == 17);
    CHECK(field(*draws[3], "Amp Envelope Attack") == 0.4);
    CHECK(field(*draws[3], "Amp Envelope Release") == doctest::Approx(std::sqrt(0.015 / 31.995)));
    CHECK(field(*draws[3], wet) == 0.1);
    CHECK(field(*draws[3], "Filter 1 Cutoff") == 0.5);
    REQUIRE(previous);
    CHECK(field(*draws[16], "Filter 1 Cutoff") == field(*previous, "Filter 1 Cutoff"));
    CHECK(field(*draws[16], "Amp Envelope Release") <= 0.022);
    CHECK(field(*draws[16], wet) <= 0.1);
    CHECK(field(*draws[16], "Amp Envelope Attack") == 0.4);
}

TEST_CASE("PRISM articulation keeps release when just one note ending is exposed")
{
    auto input = request();
    auto& clip = input.clips.front().clip;
    clip = phrase(false, false, true);
    clip.notes.back().midiNote = 76;
    input.controls = {"Amp Envelope Release"};
    const auto result = app::runPrismRefinement(input, fake());
    CHECK(result.status == app::PrismRefinementStatus::FieldInactive);
    CHECK(result.releaseEstimate);
    CHECK(result.renders == 0);
}

TEST_CASE("PRISM articulation skips pinned stages and leaves synced draws unchanged")
{
    auto input = request();
    input.population = 8;
    input.clips.front().clip = phrase();
    input.initialAudio = {input.clips.front().clip.reference};
    input.controls = {"Amp Envelope Decay", "Amp Envelope Release", "Amp Envelope Sustain", "Filter 1 Cutoff"};
    input.document = set(input.document, "Amp Envelope Decay", "0.35");
    input.document = set(input.document, "Amp Envelope Release", "0.35");
    input.pinned = {"Amp Envelope Decay", "Amp Envelope Release"};
    std::vector<std::string> draws;
    input.evaluated = [&](const auto& snapshot, auto, const auto&) {
        CHECK(field(*snapshot.document, "Amp Envelope Decay") == 0.35);
        CHECK(field(*snapshot.document, "Amp Envelope Release") == 0.35);
        draws.push_back(*snapshot.document->bytes());
    };
    const auto run = [&] {
        draws.clear();
        const auto result = app::runPrismRefinement(input, fake(), {}, [&] { return draws.size() == 8; });
        REQUIRE(result.renders == 8);
    };
    run();
    input.document = set(input.document, "Amp Envelope BPM Sync Enabled", "1.0");
    run();
    const auto synced = draws;
    for (auto& note : input.clips.front().clip.notes)
        note.confidence = 0.1F;
    run();
    CHECK(draws == synced);
}

TEST_CASE("PRISM keeps a deliberate pad envelope when alternate note shapes score worse")
{
    auto input = request();
    input.population = 2;
    input.tryCleanMix = true;
    input.document = set(input.document, "Source 2 Enabled", "0.0");
    input.document = set(input.document, "Amp Envelope Attack", "0.2");
    input.document = set(input.document, "Amp Envelope Decay", "0.4");
    input.document = set(input.document, "Amp Envelope Sustain", "0.8");
    input.document = set(input.document, "Amp Envelope Release", "0.7");
    input.controls = {"Amp Envelope Attack", "Amp Envelope Decay",
                      "Amp Envelope Sustain", "Amp Envelope Release"};
    input.clips.front().clip.notes = {{0.0, 1.0, 60, 440.0, 0.9F}};
    input.clips.front().clip.reference.frames = 72000;
    const app::PrismRenderRequest render {input.clips.front().clip.notes, 0, 48000,
        input.clips.front().clip.reference.frames};
    input.clips.front().clip.reference = app::renderPrismNotes(*input.document, render, {});
    REQUIRE(input.clips.front().clip.reference.ok());
    input.initialAudio = {input.clips.front().clip.reference};
    std::size_t completed = 0;
    input.search = [&](const auto& plot) { completed = plot.generation; };
    const auto result = app::runPrismRefinement(
        input, app::renderPrismNotes, {}, [&] { return completed == 5; });
    REQUIRE(result.status == app::PrismRefinementStatus::Cancelled);
    CHECK_FALSE(result.improved);
    CHECK(result.best.document == input.document);
    CHECK(equal(result.best.audio.front(), input.initialAudio.front()));
}

TEST_CASE("PRISM refinement pins controls and rejects inactive or categorical controls")
{
    auto input = request();
    input.pinned = {"Filter 1 Cutoff"};
    auto result = app::runPrismRefinement(input, fake());
    CHECK(result.status == app::PrismRefinementStatus::FieldInactive);
    CHECK(result.renders == 0);
    input.pinned.clear();
    input.controls = {"Source 1 Wavetable Unison"};
    result = app::runPrismRefinement(input, fake());
    CHECK(result.status == app::PrismRefinementStatus::FieldInactive);
    input.controls = {"Source 2 Level"};
    result = app::runPrismRefinement(input, fake());
    CHECK(result.status == app::PrismRefinementStatus::FieldInactive);
    input.controls = {"Filter 1 Type"};
    result = app::runPrismRefinement(input, fake());
    CHECK(result.status == app::PrismRefinementStatus::FieldInactive);
    input.controls.clear();
    input.pinned = {"Filter 1 Cutoff"};
    std::size_t calls = 0;
    result = app::runPrismRefinement(input,
        [&](const preset::PresetDocument& doc, const app::PrismRenderRequest& render,
            const std::function<bool()>& cancelled) {
            ++calls;
            return fake()(doc, render, cancelled);
        }, {}, [&] { return calls >= 1; });
    REQUIRE(result.status == app::PrismRefinementStatus::Cancelled);
    CHECK(std::find(result.controls.begin(), result.controls.end(), "Filter 1 Cutoff") == result.controls.end());
    CHECK(std::find(result.controls.begin(), result.controls.end(), "Source 1 Wavetable Unison") == result.controls.end());
    CHECK(std::find(result.controls.begin(), result.controls.end(), "Source 2 Level") == result.controls.end());
}

TEST_CASE("PRISM refinement selects a routed fifth LFO control")
{
    auto input = request();
    input.controls = {"LFO 5 Fade"};
    CHECK(app::runPrismRefinement(input, fake()).status == app::PrismRefinementStatus::FieldInactive);

    const auto plan = preset::planModMatrixAdd(*input.document, "LFO 5:0", "Filter 1:0");
    REQUIRE(plan.valid());
    const auto applied = preset::apply(*input.document, plan.plan);
    REQUIRE(applied.valid());
    input.document = applied.document;
    std::size_t calls = 0;
    const auto result = app::runPrismRefinement(input,
        [&](const preset::PresetDocument& doc, const app::PrismRenderRequest& render,
            const std::function<bool()>& cancelled) {
            ++calls;
            return fake()(doc, render, cancelled);
        }, {}, [&] { return calls >= 1; });
    CHECK(result.status == app::PrismRefinementStatus::Cancelled);
    REQUIRE(result.controls == std::vector<std::string> {"LFO 5 Fade"});
    CHECK(result.renders == 1);
}

TEST_CASE("PRISM refinement preserves completed pairs on cancellation, stale input and failure")
{
    auto input = request(2);
    std::size_t calls = 0;
    app::PrismCandidateRenderer renderer = [&](const preset::PresetDocument& doc, const app::PrismRenderRequest& render,
                                               const std::function<bool()>& cancelled) {
        ++calls;
        return fake()(doc, render, cancelled);
    };
    auto result = app::runPrismRefinement(input, renderer, {}, [&] { return calls >= 5; });
    CHECK(result.status == app::PrismRefinementStatus::Cancelled);
    CHECK(result.renders == 5);
    REQUIRE(result.best.audio.size() == 2);
    CHECK(result.best.clipIds[0] == "1");
    CHECK(result.best.clipIds[1] == "2");
    CHECK(result.initial.document == input.document);

    calls = 0;
    result = app::runPrismRefinement(input, renderer, [&] { return calls < 3; });
    CHECK(result.status == app::PrismRefinementStatus::Stale);
    CHECK(result.renders == 3);
    REQUIRE(result.best.audio.size() == 2);

    calls = 0;
    renderer = [&](const preset::PresetDocument& doc, const app::PrismRenderRequest& render,
                   const std::function<bool()>& cancelled) {
        ++calls;
        if (calls == 5)
            throw std::runtime_error("synthetic render failure");
        return fake()(doc, render, cancelled);
    };
    result = app::runPrismRefinement(input, renderer);
    CHECK(result.status == app::PrismRefinementStatus::EvaluationFailed);
    CHECK(result.error == "synthetic render failure");
    CHECK(result.renders == 5);
    REQUIRE(result.best.audio.size() == 2);
    CHECK(result.initial.document == input.document);

    calls = 0;
    renderer = [&](const preset::PresetDocument&, const app::PrismRenderRequest&,
                   const std::function<bool()>&) {
        ++calls;
        return app::PrismRenderAudio {{}, {}, {}, {}, "synthetic invalid render"};
    };
    result = app::runPrismRefinement(input, renderer);
    CHECK(result.status == app::PrismRefinementStatus::EvaluationFailed);
    CHECK(result.error == "synthetic invalid render");
    CHECK(result.renders == 1);
    CHECK_FALSE(result.best.document);
}

TEST_CASE("PRISM refinement waits for sound on each audible clip and accepts a quiet tail")
{
    auto input = request(2);
    const auto& first = input.clips[0].clip.reference;
    auto silence = input.clips[1].clip.reference;
    std::fill(silence.samples.begin(), silence.samples.end(), 0.0F);
    input.initialAudio = {first, silence};
    auto tail = silence;
    tail.samples.back() = 1.0e-8F;
    std::size_t draws = 0;
    input.evaluated = [&](const auto&, auto, const auto&) { ++draws; };
    const auto result = app::runPrismRefinement(input,
        [&](const auto&, const auto& render, const auto&) {
            if (render.seed == 0)
                return first;
            return draws == 1 ? tail : silence;
        }, {}, [&] { return draws == 3; });
    REQUIRE(result.status == app::PrismRefinementStatus::Cancelled);
    REQUIRE(result.best.audio.size() == 2);
    CHECK(equal(result.best.audio[1], tail));
}

TEST_CASE("PRISM refinement reuses a supplied baseline and rejects invalid baseline audio")
{
    auto input = request();
    input.initialAudio = {fake()(*input.document, {input.clips[0].clip.notes, 0, 48000,
        input.clips[0].clip.reference.frames}, {})};
    std::size_t calls = 0;
    const auto result = app::runPrismRefinement(input,
        [&](const preset::PresetDocument& doc, const app::PrismRenderRequest& render,
            const std::function<bool()>& cancelled) {
            ++calls;
            return fake()(doc, render, cancelled);
        }, {}, [&] { return calls >= 1; });
    CHECK(result.status == app::PrismRefinementStatus::Cancelled);
    CHECK(result.renders == 1);
    REQUIRE(result.best.audio.size() == 1);
    CHECK(equal(result.best.audio.front(), input.initialAudio.front()));
    input.initialAudio.front().frames = 1;
    CHECK(app::runPrismRefinement(input, fake()).status == app::PrismRefinementStatus::InvalidInput);
}

TEST_CASE("PRISM refinement scales unsynced amp attack and decay trials to note duration")
{
    const auto firstTrial = [](const std::string& id, double duration, bool synced) {
        auto input = request();
        input.document = set(input.document, id, "0.0");
        input.document = set(input.document, "Amp Envelope BPM Sync Enabled", synced ? "1.0" : "0.0");
        input.controls = {id};
        auto& clip = input.clips.front().clip;
        clip.notes = {{0.0, duration, 60, 440.0, 0.9F}, {0.0, 0.01, 62, 440.0, 0.9F},
                      {0.0, 1.0, 64, 440.0, 0.9F}};
        input.initialAudio = {clip.reference};
        double trial = -1.0;
        const auto result = app::runPrismRefinement(input,
            [&](const preset::PresetDocument& doc, const app::PrismRenderRequest&, const std::function<bool()>&) {
                trial = field(doc, id);
                return clip.reference;
            }, {}, [&] { return trial >= 0.0; });
        REQUIRE(result.status == app::PrismRefinementStatus::Cancelled);
        REQUIRE(trial > 0.0);
        return trial;
    };
    for (const auto* id : {"Amp Envelope Attack", "Amp Envelope Decay"}) {
        CHECK(firstTrial(id, 0.16, false) == doctest::Approx(2.0 * firstTrial(id, 0.04, false)));
        CHECK(firstTrial(id, 0.16, true) == firstTrial(id, 0.04, true));
    }
}

TEST_CASE("PRISM refinement validates clips and keeps release without a tail")
{
    auto input = request(2);
    input.clips[1].id = "1";
    CHECK(app::runPrismRefinement(input, fake()).status == app::PrismRefinementStatus::InvalidInput);
    input = request();
    input.clips[0].clip.reference.frames = 0;
    CHECK(app::runPrismRefinement(input, fake()).status == app::PrismRefinementStatus::InvalidInput);
    input = request();
    input.clips[0].clip.notes[0].endSeconds = 0.49;
    input.controls = {"Amp Envelope Release"};
    const auto noTail = app::runPrismRefinement(input, fake());
    CHECK(noTail.status == app::PrismRefinementStatus::FieldInactive);
    CHECK(noTail.releaseEstimate);
    input.generations = 149;
    CHECK(app::runPrismRefinement(input, fake()).status == app::PrismRefinementStatus::InvalidInput);
}

TEST_CASE("PRISM refinement fits bounded gain and onset without changing replay audio")
{
    auto input = request();
    auto reference = tone(24000, 0.5, 0);
    const auto unshifted = reference;
    for (std::size_t frame = 0; frame < reference.frames; ++frame) {
        for (std::size_t channel = 0; channel < 2; ++channel) {
            const auto source = frame >= 240 ? frame - 240 : 0;
            reference.samples[frame * 2 + channel] = frame >= 240
                ? static_cast<float>(0.5 * unshifted.samples[source * 2 + channel]) : 0.0F;
        }
    }
    input.clips[0].clip.reference = reference;
    std::size_t calls = 0;
    const auto result = app::runPrismRefinement(input,
        [&](const preset::PresetDocument& doc, const app::PrismRenderRequest& render,
            const std::function<bool()>& cancelled) {
            ++calls;
            return fake()(doc, render, cancelled);
        }, {}, [&] { return calls >= 2; });
    REQUIRE(result.status == app::PrismRefinementStatus::Cancelled);
    CHECK(result.renders == 2);
    REQUIRE(result.initial.audio.size() == 1);
    CHECK(result.initial.scores[0].loss < 0.02);
    CHECK_FALSE(equal(result.initial.audio[0], reference));
    CHECK(equal(result.initial.audio[0], fake()(*result.initial.document, result.initial.requests[0], {})));
}

TEST_CASE("PRISM refinement applies existing controls and missing effect fields in one revision")
{
    auto input = request();
    const auto effect = preset::planEffectType(*input.document, 1, preset::EffectType::Bitcrusher);
    REQUIRE(effect.valid());
    const auto applied = preset::apply(*input.document, effect.plan);
    REQUIRE(applied.valid());
    auto bytes = *applied.document->bytes();
    for (const auto* id : {"Effect 1 Bitcrusher Drive", "Effect 1 Bitcrusher Dry / Wet"}) {
        const auto start = bytes.find(std::string("<PARAM id=\"") + id + "\"");
        REQUIRE(start != std::string::npos);
        const auto end = bytes.find("/>", start);
        REQUIRE(end != std::string::npos);
        bytes.erase(start, end + 2 - start);
        input.controls.push_back(id);
    }
    const auto parsed = preset::parse(bytes);
    REQUIRE(parsed.valid());
    input.document = parsed.document;
    int calls = 0;
    const auto result = app::runPrismRefinement(input,
        [&](const preset::PresetDocument& doc, const app::PrismRenderRequest& render,
            const std::function<bool()>&) {
            if (++calls == 2) {
                CHECK(doc.revision() == input.document->revision() + 1);
                CHECK(field(doc, "Filter 1 Cutoff") != 0.5);
                CHECK(field(doc, "Effect 1 Bitcrusher Drive") > 0.0);
                CHECK(field(doc, "Effect 1 Bitcrusher Dry / Wet") > 0.0);
            }
            return tone(render.frames, 0.5, 0);
        }, {}, [&] { return calls == 2; });
    REQUIRE(result.status == app::PrismRefinementStatus::Cancelled);
    CHECK(result.renders == 2);
    CHECK(*input.document->bytes() == bytes);
}

TEST_CASE("PRISM refinement writes small effect values as plain decimals and keeps the original")
{
    auto input = request();
    const auto effect = preset::planEffectType(*input.document, 1, preset::EffectType::Bitcrusher);
    REQUIRE(effect.valid());
    const auto applied = preset::apply(*input.document, effect.plan);
    REQUIRE(applied.valid());
    input.document = set(applied.document, "Effect 1 Bitcrusher Drive", "0.16644212882149085");
    const auto original = *input.document->bytes();
    input.controls = {"Effect 1 Bitcrusher Drive"};
    input.seed = 4;
    input.population = 2;

    std::vector<std::shared_ptr<const preset::PresetDocument>> candidates;
    const auto result = app::runPrismRefinement(input,
        [&](const preset::PresetDocument& doc, const app::PrismRenderRequest& render,
            const std::function<bool()>&) {
            for (const auto& parameter : doc.parameters())
                if (parameter.id == "Effect 1 Bitcrusher Drive") {
                    const auto parsed = preset::parse(*doc.bytes());
                    REQUIRE(parsed.valid());
                    candidates.push_back(parsed.document);
                }
            return tone(render.frames, 0.5, 0);
        }, {}, [&] { return candidates.size() >= 2; });

    REQUIRE(result.status == app::PrismRefinementStatus::Cancelled);
    REQUIRE(candidates.size() == 2);
    CHECK(result.renders == 2);
    CHECK(result.evaluations == 1);
    CHECK(result.initial.document == input.document);
    CHECK(result.best.document == input.document);
    CHECK(*input.document->bytes() == original);
    CHECK(*candidates[0]->bytes() == original);
    std::string token;
    for (const auto& parameter : candidates[1]->parameters())
        if (parameter.id == "Effect 1 Bitcrusher Drive")
            token = parameter.value.value;
    REQUIRE_FALSE(token.empty());
    CHECK(token.find_first_of("eE") == std::string::npos);
    CHECK(std::stod(token) == doctest::Approx(0.00000001).epsilon(1.0e-7));
    CHECK(token.find("0.0000000") == 0);
    CHECK(preset::planParamValue(*input.document, "Effect 1 Bitcrusher Drive", token).valid());
    const auto empty = document();
    CHECK(std::none_of(empty->parameters().begin(), empty->parameters().end(), [](const auto& parameter) {
        return parameter.id == "Effect 1 Bitcrusher Drive";
    }));
    CHECK(preset::planParamAdd(*empty, "Effect 1 Bitcrusher Drive", token).valid());
}
