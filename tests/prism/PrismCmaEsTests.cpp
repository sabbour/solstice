#include "PrismCmaEs.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace
{

using namespace solstice::prism;

PrismCmaEsRequest request()
{
    PrismCmaEsRequest value;
    value.controls = {{"x", -3.0, 2.0, -2.0}, {"y", 10.0, 20.0, 11.0}};
    value.population = 8;
    value.seed = 42;
    return value;
}

std::vector<double> quadratic(const std::vector<double>& point)
{
    const auto x = point[0] - 1.7;
    const auto y = (point[1] - 18.2) / 2.0;
    return {x * x + 0.8 * x * y + y * y};
}

TEST_CASE("CMA-ES replaces scheduled draws without shifting the population or the search plot")
{
    auto input = request();
    std::vector<std::vector<double>> draws;
    const auto collect = [&](const auto& point) {
        draws.push_back(point);
        return quadratic(point);
    };
    const auto stop = [&] { return draws.size() > input.population; };
    REQUIRE(runPrismCmaEs(input, collect, stop).status == PrismCmaEsStatus::Cancelled);
    const auto original = draws;
    draws.clear();
    input.proposals[{0, 0}] = {1.7, 18.2};
    input.proposals[{1, 0}] = {-1.0, 11.0};
    solstice::prism::PrismSearchGeneration first;
    input.search = [&](const auto& plot) { if (plot.generation == 1) first = plot; };
    const auto result = runPrismCmaEs(input, collect, [&] { return draws.size() == original.size() + 1; });
    REQUIRE(draws.size() == original.size() + 1);
    CHECK(draws[0] == original[0]);
    CHECK(draws[1] == input.proposals.at({0, 0}));
    CHECK(std::equal(original.begin() + 2, original.end(), draws.begin() + 2));
    CHECK(draws.back() == input.proposals.at({1, 0}));
    CHECK(result.bestValues == input.proposals.at({0, 0}));
    REQUIRE(first.samples.size() == input.population);
    CHECK(first.samples.front().values[0] == doctest::Approx(0.94));
    CHECK(first.samples.front().values[1] == doctest::Approx(0.82));
    input.proposals[{1, 0}] = {3.0, 18.2};
    CHECK(runPrismCmaEs(input, collect).status == PrismCmaEsStatus::InvalidInput);
    input.proposals[{1, 0}] = {1.0};
    CHECK(runPrismCmaEs(input, collect).status == PrismCmaEsStatus::InvalidInput);
    input.proposals.clear();
    input.proposals[{0, input.population}] = {1.0, 11.0};
    CHECK(runPrismCmaEs(input, collect).status == PrismCmaEsStatus::InvalidInput);
}

TEST_CASE("CMA-ES limits the previous best without resetting its other coordinates")
{
    auto input = request();
    input.proposals[{0, 0}] = {1.7, 18.2};
    input.bestLimits[1] = {2.0, 15.0};
    std::vector<std::vector<double>> draws;
    const auto result = runPrismCmaEs(input, [&](const auto& point) {
        draws.push_back(point);
        return quadratic(point);
    }, [&] { return draws.size() == input.population + 2; });
    REQUIRE(result.status == PrismCmaEsStatus::Cancelled);
    CHECK(draws.back() == std::vector<double>{1.7, 15.0});
    CHECK(result.bestValues == input.proposals.at({0, 0}));
    input.proposals[{1, 0}] = {1.0, 12.0};
    CHECK(runPrismCmaEs(input, quadratic).status == PrismCmaEsStatus::InvalidInput);
    input.proposals.clear();
    input.bestLimits[1] = {-1.0, 8.0};
    CHECK(runPrismCmaEs(input, quadratic).status == PrismCmaEsStatus::InvalidInput);
}

TEST_CASE("CMA-ES counts a full population for each generation and is repeatable")
{
    auto input = request();
    std::vector<std::vector<double>> first;
    const auto a = runPrismCmaEs(input, [&](const auto& point) {
        first.push_back(point);
        return quadratic(point);
    });
    std::vector<std::vector<double>> second;
    std::vector<PrismSearchGeneration> plots;
    input.search = [&](const auto& plot) { plots.push_back(plot); };
    const auto b = runPrismCmaEs(input, [&](const auto& point) {
        second.push_back(point);
        return quadratic(point);
    });
    REQUIRE(a.status == PrismCmaEsStatus::Completed);
    CHECK(a.generations == 150);
    CHECK(a.population == 8);
    CHECK(a.evaluations == 1201);
    CHECK(a.bestValues.size() == 2);
    CHECK(a.bestLosses[0] < 0.0001);
    CHECK(a.bestLosses[0] < a.initialLosses[0]);
    CHECK(b.bestValues == a.bestValues);
    CHECK(b.bestLosses == a.bestLosses);
    CHECK(b.evaluations == a.evaluations);
    CHECK(b.status == a.status);
    CHECK(first == second);
    REQUIRE(plots.size() == a.generations);
    CHECK(plots.front().previous.empty());
    const auto& best = plots.back().best;
    REQUIRE(best.generation > 0);
    REQUIRE(best.generation <= plots.size());
    REQUIRE(best.draw < plots[best.generation - 1].samples.size());
    const auto& accepted = plots[best.generation - 1].samples[best.draw];
    CHECK(best.x == accepted.x);
    CHECK(best.y == accepted.y);
    CHECK(best.values == accepted.values);
    CHECK(best.loss == a.bestLosses.front());
    REQUIRE(best.values.size() == 2);
    CHECK(best.values[0] == doctest::Approx((a.bestValues[0] + 3.0) / 5.0));
    CHECK(best.values[1] == doctest::Approx((a.bestValues[1] - 10.0) / 10.0));

    // In two dimensions the first population covariance gives the PCA angle directly.
    double xx = 0.0, yy = 0.0, xy = 0.0;
    for (std::size_t i = 1; i <= a.population; ++i) {
        for (std::size_t j = 1; j < i; ++j) {
            const auto dx = (first[i][0] - first[j][0]) / 5.0;
            const auto dy = (first[i][1] - first[j][1]) / 10.0;
            xx += dx * dx;
            yy += dy * dy;
            xy += dx * dy;
        }
    }
    const auto angle = 0.5 * std::atan2(2.0 * xy, xx - yy);
    const auto c = std::cos(angle), s = std::sin(angle);
    const auto width = std::abs(c) + std::abs(s);
    const auto position = [width](double u, double v, double x, double y) {
        const auto sign = std::copysign(1.0, std::abs(u) >= std::abs(v) ? u : v);
        return 0.5 + sign * (u * (x - 0.5) + v * (y - 0.5)) / width;
    };
    CHECK(plots.front().center.x == doctest::Approx(position(c, s, 0.2, 0.1)));
    CHECK(plots.front().center.y == doctest::Approx(position(-s, c, 0.2, 0.1)));
    CHECK(plots.front().majorRadius == doctest::Approx(0.25 / width));
    CHECK(plots.front().minorRadius == doctest::Approx(0.25 / width));
    for (std::size_t generation = 0; generation < 2; ++generation) {
        const auto& plot = plots[generation];
        CHECK(plot.generation == generation + 1);
        CHECK(plot.xLabel == "PC1");
        CHECK(plot.yLabel == "PC2");
        CHECK((plot.controls == std::vector<std::string> {"x", "y"}));
        CHECK(plot.explained == doctest::Approx(1.0));
        REQUIRE(plot.trail.size() == generation + 1);
        CHECK(plot.trail.front().x == plots.front().center.x);
        CHECK(plot.trail.back().y == plot.center.y);
        REQUIRE(plot.samples.size() == a.population);
        for (std::size_t i = 0; i < a.population; ++i) {
            const auto& raw = first[1 + generation * a.population + i];
            const auto& point = plot.samples[i];
            const auto x = (raw[0] + 3.0) / 5.0, y = (raw[1] - 10.0) / 10.0;
            CHECK(point.x == doctest::Approx(position(c, s, x, y)));
            CHECK(point.y == doctest::Approx(position(-s, c, x, y)));
            CHECK(point.generation == generation + 1);
            CHECK(point.draw == i);
            CHECK(point.loss == quadratic(raw).front());
        }
        const auto winner = std::min_element(plot.samples.begin(), plot.samples.end(),
            [](const auto& left, const auto& right) { return left.loss < right.loss; });
        CHECK(plot.winner == winner->values);
    }
    REQUIRE(plots[1].previous.size() == a.population);
    CHECK(plots[1].previous.front().x == plots[0].samples.front().x);
    CHECK(plots[1].previous.back().y == plots[0].samples.back().y);
    CHECK(plots[1].previous.back().loss == plots[0].samples.back().loss);
    CHECK(plots[1].previous.back().values == plots[0].samples.back().values);

    input.search = {};
    input.seed = 9;
    std::vector<double> other;
    std::size_t otherCalls = 0;
    const auto reseeded = runPrismCmaEs(input, [&](const auto& point) {
        if (++otherCalls == 2)
            other = point;
        return quadratic(point);
    });
    CHECK(reseeded.status == PrismCmaEsStatus::Completed);
    CHECK(other != first[1]);
    input.generations = 300;
    input.population = 0;
    input.initialLosses = quadratic({-2.0, 11.0});
    const auto d = runPrismCmaEs(input, quadratic);
    CHECK(d.status == PrismCmaEsStatus::Completed);
    CHECK(d.generations == 300);
    CHECK(d.population == 6);
    CHECK(d.evaluations == 1800);
    CHECK(d.initialLosses == input.initialLosses);
    CHECK(d.bestLosses[0] < 0.0001);
}

TEST_CASE("CMA-ES projects later controls and keeps a stable plane after a rank-one batch")
{
    auto input = request();
    input.controls = {{"a", 0, 1, 0.5, 1e-10}, {"b", 0, 1, 0.5, 1e-10},
                      {"c", 0, 1, 0.5}, {"d", 0, 1, 0.5}, {"e", 0, 1, 0.5}};
    input.population = 2;
    input.initialLosses = {1.0, 1.0};
    std::vector<PrismSearchGeneration> plots;
    input.search = [&](const auto& plot) { plots.push_back(plot); };
    const auto loss = [](const auto&) {
        return std::vector<double> {0.0, 1.5};
    };
    const auto result = runPrismCmaEs(input, loss, [&] { return plots.size() == 2; });
    REQUIRE(result.generations == 2);
    REQUIRE(plots.size() == 2);
    const auto& first = plots.front();
    REQUIRE(first.samples.size() == 2);
    CHECK(first.explained == doctest::Approx(1.0));
    CHECK(std::abs(first.samples[0].x - first.samples[1].x) > 0.01);
    CHECK(first.samples[0].y == doctest::Approx(first.samples[1].y));
    CHECK(first.best.generation == 0);
    CHECK(first.best.loss == 1.0);
    CHECK(first.best.values == std::vector<double>(5, 0.5));
    CHECK(first.samples[0].loss == 0.75);
    CHECK(first.winner == first.samples[0].values);
    const auto& next = plots.back();
    CHECK(next.explained > 0.0);
    CHECK(next.explained < 1.0);
    CHECK(next.center.x == doctest::Approx(first.samples[0].x));
    CHECK(next.center.y == doctest::Approx(first.samples[0].y));
    CHECK(std::isfinite(next.angleRadians));
    CHECK(next.majorRadius >= next.minorRadius);
    CHECK(next.minorRadius > 0.0);

    std::size_t count = 0;
    input.search = [&](const auto& plot) {
        const auto& expected = plots.at(count++);
        CHECK(plot.explained == expected.explained);
        for (const auto& point : plot.samples) {
            CHECK(point.x == expected.samples.at(point.draw).x);
            CHECK(point.y == expected.samples.at(point.draw).y);
        }
    };
    const auto replay = runPrismCmaEs(input, loss, [&] { return count == plots.size(); });
    CHECK(replay.generations == result.generations);
}

TEST_CASE("CMA-ES reflects out-of-range proposals and retains boundary optima")
{
    auto input = request();
    input.controls = {{"x", -2.0, 2.0, -2.0, 1.0}};
    input.population = 6;
    input.search = [](const auto&) { FAIL("One control cannot define two search axes."); };
    std::size_t calls = 0;
    const auto result = runPrismCmaEs(input, [&](const auto& point) {
        ++calls;
        CHECK(point[0] >= -2.0);
        CHECK(point[0] <= 2.0);
        return std::vector<double> {std::abs(point[0] - 2.0)};
    });
    REQUIRE(result.status == PrismCmaEsStatus::Completed);
    CHECK(calls == 901);
    CHECK(result.bestValues[0] > 1.999);
    CHECK(result.bestLosses[0] < 0.001);
}

TEST_CASE("CMA-ES paired evaluations keep the serial draw and tie order")
{
    auto input = request();
    input.population = 5;
    const auto loss = [](const auto& point) {
        return std::vector<double> {std::floor(4.0 * quadratic(point).front())};
    };
    std::vector<std::vector<double>> serialOrder, pairedOrder;
    const auto serial = runPrismCmaEs(input, [&](const auto& point) {
        serialOrder.push_back(point);
        return loss(point);
    });
    const auto paired = runPrismCmaEs(input, [&](const auto& point) {
        pairedOrder.push_back(point);
        return loss(point);
    }, {}, [&](const auto& first, const auto& second) {
        const auto complete = [&](const auto& point) {
            return [&, point] { pairedOrder.push_back(point); return loss(point); };
        };
        return std::array<PrismCmaEsPending, 2> {complete(first), complete(second)};
    });
    REQUIRE(serial.status == PrismCmaEsStatus::Completed);
    REQUIRE(paired.status == serial.status);
    CHECK(pairedOrder == serialOrder);
    CHECK(paired.bestValues == serial.bestValues);
    CHECK(paired.bestLosses == serial.bestLosses);
    CHECK(paired.generations == serial.generations);
    CHECK(paired.evaluations == serial.evaluations);
}

TEST_CASE("CMA-ES does not accept a later paired result after cancellation")
{
    auto input = request();
    input.initialLosses = {10.0};
    input.search = [](const auto&) { FAIL("A partial generation has no plot."); };
    bool stopped = false, secondRecorded = false;
    const auto result = runPrismCmaEs(input, quadratic, [&] { return stopped; },
        [&](const auto&, const auto&) {
            return std::array<PrismCmaEsPending, 2> {
                [&] { stopped = true; return std::vector<double> {8.0}; },
                [&] { secondRecorded = true; return std::vector<double> {1.0}; }
            };
        });
    CHECK(result.status == PrismCmaEsStatus::Cancelled);
    CHECK(result.bestLosses == std::vector<double> {8.0});
    CHECK_FALSE(secondRecorded);
    CHECK(result.evaluations == 1);
    CHECK(result.generations == 0);
}

TEST_CASE("CMA-ES never keeps a better mean that worsens another clip")
{
    auto input = request();
    input.controls = {{"x", 0.0, 1.0, 0.0}};
    input.initialLosses = {1.0, 1.0};
    const auto result = runPrismCmaEs(input, [](const auto& point) {
        return std::vector<double> {1.0 - point[0], 1.0 + 0.5 * point[0]};
    });
    CHECK(result.status == PrismCmaEsStatus::Completed);
    CHECK(result.bestValues == std::vector<double> {0.0});
    CHECK(result.bestLosses == input.initialLosses);
    CHECK(result.evaluations == 1200);

    const auto improved = runPrismCmaEs(input, [](const auto& point) {
        return std::vector<double> {1.0 - point[0], 1.0 - 0.5 * point[0]};
    });
    CHECK(improved.bestValues[0] > 0.99);
    CHECK(improved.bestLosses[0] < 0.01);
    CHECK(improved.bestLosses[1] < 0.51);

    const auto equal = runPrismCmaEs(input, [](const auto&) {
        return std::vector<double> {1.0, 1.0};
    });
    CHECK(equal.bestValues == std::vector<double> {0.0});
}

TEST_CASE("CMA-ES compares each accepted edit to the previous best for both clips")
{
    auto input = request();
    input.controls = {{"x", 0.0, 1.0, 0.0}};
    input.population = 2;
    input.initialLosses = {1.0, 1.0};
    std::size_t calls = 0;
    std::vector<double> first;
    const auto result = runPrismCmaEs(input, [&](const auto& point) {
        ++calls;
        if (calls == 1) {
            first = point;
            return std::vector<double> {0.8, 1.0};
        }
        return std::vector<double> {0.9, 0.6};
    }, [&]() { return calls >= 2; });
    CHECK(result.status == PrismCmaEsStatus::Cancelled);
    CHECK(result.generations == 0);
    CHECK(result.evaluations == 2);
    CHECK(result.bestValues == first);
    CHECK(result.bestLosses == std::vector<double> {0.8, 1.0});
}

TEST_CASE("CMA-ES cancellation preserves the best completed candidate and partial populations")
{
    auto input = request();
    input.population = 4;
    std::size_t calls = 0;
    std::vector<std::vector<double>> seen;
    const auto partial = runPrismCmaEs(input, [&](const auto& point) {
        ++calls;
        seen.push_back(point);
        return quadratic(point);
    }, [&]() { return calls >= 6; });
    CHECK(partial.status == PrismCmaEsStatus::Cancelled);
    CHECK(partial.generations == 1);
    CHECK(partial.evaluations == 6);
    auto best = seen.front();
    for (const auto& point : seen)
        if (quadratic(point)[0] < quadratic(best)[0])
            best = point;
    CHECK(partial.bestValues == best);

    calls = 0;
    const auto boundary = runPrismCmaEs(input, [&](const auto& point) {
        ++calls;
        return quadratic(point);
    }, [&]() { return calls >= 5; });
    CHECK(boundary.status == PrismCmaEsStatus::Cancelled);
    CHECK(boundary.generations == 0);
    CHECK(boundary.evaluations == 5);

    input.initialLosses = quadratic({-2.0, 11.0});
    const auto before = runPrismCmaEs(input, quadratic, []() { return true; });
    CHECK(before.status == PrismCmaEsStatus::Cancelled);
    CHECK(before.evaluations == 0);
    CHECK(before.generations == 0);
    CHECK(before.bestValues == std::vector<double> {-2.0, 11.0});
    CHECK(before.bestLosses == input.initialLosses);

    input.initialLosses.clear();
    calls = 0;
    const auto duringBaseline = runPrismCmaEs(input, [&](const auto& point) {
        ++calls;
        return quadratic(point);
    }, [&]() { return calls >= 1; });
    CHECK(duringBaseline.status == PrismCmaEsStatus::Cancelled);
    CHECK(duringBaseline.evaluations == 1);
    CHECK(duringBaseline.bestValues == std::vector<double> {-2.0, 11.0});
}

TEST_CASE("CMA-ES reports cancellation before updating the last generation at full budget")
{
    auto input = request();
    input.population = 2;
    input.initialLosses = quadratic({-2.0, 11.0});
    const auto total = input.generations * input.population;
    std::size_t calls = 0;
    std::vector<double> last;
    const auto result = runPrismCmaEs(input, [&](const auto& point) {
        ++calls;
        if (calls == total) {
            last = point;
            return std::vector<double> {0.0};
        }
        return quadratic(point);
    }, [&]() { return calls >= total; });
    CHECK(result.status == PrismCmaEsStatus::Cancelled);
    CHECK(result.generations == input.generations - 1);
    CHECK(result.evaluations == total);
    CHECK(result.bestValues == last);
    CHECK(result.bestLosses == std::vector<double> {0.0});

    calls = 0;
    const auto invalid = runPrismCmaEs(input, [&](const auto& point) {
        ++calls;
        if (calls == total)
            return std::vector<double> {};
        return quadratic(point);
    }, [&]() { return calls >= total; });
    CHECK(invalid.status == PrismCmaEsStatus::Cancelled);
    CHECK(invalid.generations == input.generations - 1);
    CHECK(invalid.evaluations == total);
    CHECK(invalid.bestValues.size() == 2);
    CHECK(invalid.bestLosses[0] < input.initialLosses[0]);
}

TEST_CASE("CMA-ES rejects invalid requests and objective results without fallback")
{
    auto input = request();
    const auto invalid = std::numeric_limits<double>::quiet_NaN();
    input.generations = 149;
    CHECK(runPrismCmaEs(input, quadratic).status == PrismCmaEsStatus::InvalidInput);
    input.generations = 301;
    CHECK(runPrismCmaEs(input, quadratic).status == PrismCmaEsStatus::InvalidInput);
    input.generations = 150;
    input.population = 1;
    CHECK(runPrismCmaEs(input, quadratic).status == PrismCmaEsStatus::InvalidInput);
    input = request();
    input.controls[0].initial = 3.0;
    CHECK(runPrismCmaEs(input, quadratic).status == PrismCmaEsStatus::InvalidInput);
    input = request();
    input.controls[0].step = invalid;
    CHECK(runPrismCmaEs(input, quadratic).status == PrismCmaEsStatus::InvalidInput);
    input = request();
    input.controls[0].minimum = invalid;
    CHECK(runPrismCmaEs(input, quadratic).status == PrismCmaEsStatus::InvalidInput);
    input = request();
    input.initialLosses = {invalid};
    CHECK(runPrismCmaEs(input, quadratic).status == PrismCmaEsStatus::InvalidInput);
    input = request();
    CHECK(runPrismCmaEs(input, {}).status == PrismCmaEsStatus::InvalidInput);

    std::size_t calls = 0;
    const auto failed = runPrismCmaEs(input, [&](const auto& point) {
        ++calls;
        return calls == 1 ? quadratic(point) : std::vector<double> {invalid};
    });
    CHECK(failed.status == PrismCmaEsStatus::EvaluationFailed);
    CHECK(failed.evaluations == 2);
    CHECK(failed.generations == 0);
    CHECK(failed.bestLosses == quadratic({-2.0, 11.0}));

    input.initialLosses = {1.0, 2.0};
    const auto mismatched = runPrismCmaEs(input, [](const auto&) {
        return std::vector<double> {1.0};
    });
    CHECK(mismatched.status == PrismCmaEsStatus::EvaluationFailed);
    CHECK(mismatched.evaluations == 1);
    CHECK(mismatched.bestLosses == input.initialLosses);

    input.initialLosses.clear();
    const auto thrown = runPrismCmaEs(input, [](const auto&) -> std::vector<double> {
        throw std::runtime_error("objective failed");
    });
    CHECK(thrown.status == PrismCmaEsStatus::EvaluationFailed);
    CHECK(thrown.evaluations == 1);
    CHECK(thrown.bestValues.empty());
}

} // namespace
