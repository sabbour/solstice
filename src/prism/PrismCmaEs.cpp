#include "PrismCmaEs.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <numeric>
#include <random>
#include <utility>

namespace solstice::prism
{
namespace
{

using Vector = std::vector<double>;

struct Matrix
{
    std::size_t size;
    Vector data;

    explicit Matrix(std::size_t dimension) : size(dimension), data(dimension * dimension) {}
    double& operator()(std::size_t row, std::size_t column) { return data[row * size + column]; }
    double operator()(std::size_t row, std::size_t column) const { return data[row * size + column]; }
};

struct Eigen
{
    Matrix vectors;
    Vector values;
};

double dot(const Vector& a, const Vector& b)
{
    return std::inner_product(a.begin(), a.end(), b.begin(), 0.0);
}

double norm(const Vector& vector)
{
    return std::sqrt(dot(vector, vector));
}

Vector product(const Matrix& matrix, const Vector& vector)
{
    Vector output(matrix.size);
    for (std::size_t i = 0; i < matrix.size; ++i)
        for (std::size_t j = 0; j < matrix.size; ++j)
            output[i] += matrix(i, j) * vector[j];
    return output;
}

bool finite(const Vector& values)
{
    return std::all_of(values.begin(), values.end(),
                       [](double value) { return std::isfinite(value); });
}

bool validLosses(const Vector& values)
{
    if (values.empty() || ! finite(values))
        return false;
    double sum = 0.0;
    for (const auto value : values) {
        sum += value / static_cast<double>(values.size());
        if (! std::isfinite(sum))
            return false;
    }
    return true;
}

double mean(const Vector& values)
{
    double result = 0.0;
    for (const auto value : values)
        result += value / static_cast<double>(values.size());
    return result;
}

bool improves(const Vector& candidate, const Vector& best)
{
    for (std::size_t i = 0; i < best.size(); ++i)
        if (candidate[i] > best[i])
            return false;
    return mean(candidate) < mean(best);
}

Eigen eigen(const Matrix& covariance)
{
    auto work = covariance;
    const auto n = work.size;
    Eigen result { Matrix(n), Vector(n) };
    for (std::size_t i = 0; i < n; ++i)
        result.vectors(i, i) = 1.0;
    for (std::size_t sweep = 0; sweep < 64; ++sweep) {
        double maximum = 0.0;
        for (std::size_t p = 0; p < n; ++p) {
            for (std::size_t q = p + 1; q < n; ++q) {
                const auto off = work(p, q);
                maximum = std::max(maximum, std::abs(off));
                if (std::abs(off) <= 1.0e-15 * std::max({1.0, std::abs(work(p, p)), std::abs(work(q, q))}))
                    continue;
                const auto tau = (work(q, q) - work(p, p)) / (2.0 * off);
                const auto t = std::copysign(1.0 / (std::abs(tau) + std::hypot(1.0, tau)), tau);
                const auto c = 1.0 / std::sqrt(1.0 + t * t);
                const auto s = t * c;
                work(p, p) -= t * off;
                work(q, q) += t * off;
                work(p, q) = work(q, p) = 0.0;
                for (std::size_t k = 0; k < n; ++k) {
                    if (k != p && k != q) {
                        const auto kp = work(k, p);
                        const auto kq = work(k, q);
                        work(k, p) = work(p, k) = c * kp - s * kq;
                        work(k, q) = work(q, k) = s * kp + c * kq;
                    }
                    const auto kp = result.vectors(k, p);
                    const auto kq = result.vectors(k, q);
                    result.vectors(k, p) = c * kp - s * kq;
                    result.vectors(k, q) = s * kp + c * kq;
                }
            }
        }
        if (maximum <= 1.0e-14)
            break;
    }
    for (std::size_t i = 0; i < n; ++i)
        result.values[i] = std::clamp(work(i, i), 1.0e-24, 1.0e24);
    return result;
}

Matrix scaled(const Eigen& decomposition, const double exponent)
{
    const auto n = decomposition.values.size();
    Matrix output(n);
    Vector powers(n);
    for (std::size_t k = 0; k < n; ++k)
        powers[k] = std::pow(decomposition.values[k], exponent);
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j)
            for (std::size_t k = 0; k < n; ++k)
                output(i, j) += decomposition.vectors(i, k)
                    * powers[k] * decomposition.vectors(j, k);
    return output;
}

Vector coordinates(const Vector& values, const std::vector<PrismCmaEsControl>& controls)
{
    Vector output;
    for (std::size_t i = 0; i < controls.size(); ++i)
        output.push_back((values[i] - controls[i].minimum) / (controls[i].maximum - controls[i].minimum));
    return output;
}

Vector raw(const Vector& values, const std::vector<PrismCmaEsControl>& controls)
{
    Vector output;
    for (std::size_t i = 0; i < controls.size(); ++i) {
        const auto& control = controls[i];
        output.push_back(values[i] <= 0.0 ? control.minimum : values[i] >= 1.0 ? control.maximum
            : std::clamp(control.minimum + values[i] * (control.maximum - control.minimum),
                         control.minimum, control.maximum));
    }
    return output;
}

double reflect(double value)
{
    if (value >= 0.0 && value <= 1.0)
        return value;
    if (! std::isfinite(value))
        return std::numeric_limits<double>::quiet_NaN();
    value = std::fmod(std::abs(value), 2.0);
    return value <= 1.0 ? value : 2.0 - value;
}

bool stopped(const PrismCmaEsCancellation& callback)
{
    return callback && callback();
}

double normal(std::mt19937_64& random)
{
    const auto uniform = [&]() {
        return (static_cast<double>(random() >> 11) + 0.5) / 9007199254740992.0;
    };
    return std::sqrt(-2.0 * std::log(uniform())) * std::cos(6.28318530717958647692 * uniform());
}

Vector evaluate(const PrismCmaEsObjective& objective, const Vector& values)
{
    try {
        return objective(values);
    } catch (const std::exception&) {
        return {};
    }
}

bool validRequest(const PrismCmaEsRequest& request)
{
    if (request.controls.empty() || request.generations < 150 || request.generations > 300
        || (request.population != 0 && request.population < 2)
        || (! request.initialLosses.empty() && ! validLosses(request.initialLosses)))
        return false;
    for (const auto& control : request.controls) {
        if (! std::isfinite(control.minimum) || ! std::isfinite(control.maximum)
            || ! std::isfinite(control.initial) || ! std::isfinite(control.step)
            || control.minimum >= control.maximum || ! std::isfinite(control.maximum - control.minimum)
            || control.initial < control.minimum || control.initial > control.maximum
            || control.step < 0.0 || control.step > control.maximum - control.minimum)
            return false;
    }
    return true;
}

struct Candidate
{
    Vector point;
    Vector losses;
};

struct Axis
{
    Vector direction;
    double width = 0.0;

    double position(const Vector& point) const
    {
        // The unit cube projects to an interval of width sum(abs(direction)).
        double offset = 0.0;
        for (std::size_t i = 0; i < direction.size(); ++i)
            offset += direction[i] * (point[i] - 0.5);
        return std::clamp(0.5 + offset / width, 0.0, 1.0);
    }
};

using Axes = std::array<Axis, 2>;

Axes fitAxes(const std::vector<Vector>& rows, double total)
{
    const auto n = rows.front().size();
    const auto size = std::min(n, rows.size());
    Matrix gram(size);
    // Use the smaller of X X' and X' X. Scale the trace to one for the Jacobi tolerance.
    if (total > 0.0) {
        for (std::size_t i = 0; i < size; ++i) {
            for (std::size_t j = 0; j <= i; ++j) {
                double value = 0.0;
                if (size < n)
                    value = dot(rows[i], rows[j]);
                else
                    for (const auto& row : rows)
                        value += row[i] * row[j];
                gram(i, j) = gram(j, i) = value / total;
            }
        }
    }
    const auto basis = eigen(gram);
    std::vector<std::size_t> order(size);
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](auto a, auto b) {
        return basis.values[a] > basis.values[b];
    });
    Axes axes;
    const auto byMagnitude = [](double a, double b) { return std::abs(a) < std::abs(b); };
    for (std::size_t k = 0; k < axes.size(); ++k) {
        const auto column = order[k];
        auto& axis = axes[k];
        auto& v = axis.direction;
        v.resize(n);
        if (basis.values[column] <= 1.0e-14) {
            // Complete a deficient basis with the least aligned control.
            const auto& first = axes[0].direction;
            const auto index = std::min_element(first.begin(), first.end(), byMagnitude) - first.begin();
            v[index] = 1.0;
        } else if (size < n) {
            for (std::size_t i = 0; i < size; ++i)
                for (std::size_t j = 0; j < n; ++j)
                    v[j] += basis.vectors(i, column) * rows[i][j];
        } else {
            for (std::size_t j = 0; j < n; ++j)
                v[j] = basis.vectors(j, column);
        }
        if (k == 1) {
            const auto& first = axes[0].direction;
            const auto overlap = dot(first, v);
            for (std::size_t j = 0; j < n; ++j)
                v[j] -= overlap * first[j];
        }
        const auto divisor = std::copysign(norm(v), *std::max_element(v.begin(), v.end(), byMagnitude));
        for (auto& value : v) {
            value /= divisor;
            axis.width += std::abs(value);
        }
    }
    return axes;
}

void project(PrismSearchGeneration& plot, Axes& axes, const std::vector<Candidate>& candidates,
             const Vector& center, const Matrix& root, double sigma)
{
    const auto n = center.size();
    Vector average(n);
    for (std::size_t i = 0; i < candidates.size(); ++i)
        for (std::size_t j = 0; j < n; ++j)
            average[j] += (candidates[i].point[j] - average[j]) / static_cast<double>(i + 1);
    std::vector<Vector> rows;
    double total = 0.0;
    for (const auto& candidate : candidates) {
        auto& row = rows.emplace_back(candidate.point);
        for (std::size_t j = 0; j < n; ++j)
            row[j] -= average[j];
        total += dot(row, row);
    }
    if (plot.generation == 1)
        axes = fitAxes(rows, total);
    const auto& [x, y] = axes;
    double captured = 0.0;
    for (const auto& row : rows) {
        const auto dx = dot(row, x.direction), dy = dot(row, y.direction);
        captured += dx * dx + dy * dy;
    }
    plot.explained = total > 0.0 ? std::clamp(captured / total, 0.0, 1.0) : 0.0;
    plot.previous.swap(plot.samples);
    plot.samples.clear();
    for (std::size_t i = 0; i < candidates.size() && i < 64; ++i) {
        const auto& sample = candidates[i];
        plot.samples.push_back({x.position(sample.point), y.position(sample.point),
                                mean(sample.losses), plot.generation, i, sample.point});
    }
    plot.best.x = x.position(plot.best.values);
    plot.best.y = y.position(plot.best.values);
    plot.center.x = x.position(center);
    plot.center.y = y.position(center);
    plot.center.generation = plot.generation;
    plot.trail.push_back(plot.center);

    // Project the same symmetric square root that generated this batch.
    const auto a = product(root, x.direction), b = product(root, y.direction);
    const auto sx = sigma / x.width, sy = sigma / y.width;
    const auto xx = dot(a, a) * sx * sx;
    const auto yy = dot(b, b) * sy * sy;
    const auto xy = dot(a, b) * sx * sy;
    // Measure the narrow axis directly to avoid cancellation when the trace is close to the gap.
    const auto gap = std::hypot(xx - yy, 2.0 * xy);
    plot.majorRadius = std::sqrt((xx + yy + gap) * 0.5);
    plot.angleRadians = gap == 0.0 ? 0.0 : 0.5 * std::atan2(2.0 * xy, xx - yy);
    const auto u = -sx * std::sin(plot.angleRadians), v = sy * std::cos(plot.angleRadians);
    double minor = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const auto value = u * a[i] + v * b[i];
        minor += value * value;
    }
    plot.minorRadius = std::min(plot.majorRadius, std::sqrt(minor));
}

} // namespace

PrismCmaEsResult runPrismCmaEs(
    const PrismCmaEsRequest& request,
    const PrismCmaEsObjective& objective,
    const PrismCmaEsCancellation& cancelled,
    const PrismCmaEsPairObjective& pairObjective)
{
    PrismCmaEsResult result;
    if (! validRequest(request) || ! objective)
        return result;
    const auto n = request.controls.size();
    const auto population = request.population == 0
        ? 4 + static_cast<std::size_t>(3.0 * std::log(static_cast<double>(n)))
        : request.population;
    const auto validDraw = [&](const Vector& draw) {
        if (draw.size() != n)
            return false;
        for (std::size_t i = 0; i < n; ++i)
            if (! std::isfinite(draw[i]) || draw[i] < request.controls[i].minimum
                || draw[i] > request.controls[i].maximum)
                return false;
        return true;
    };
    for (const auto& [slot, draw] : request.proposals)
        if (slot.first >= request.generations || slot.second >= population || ! validDraw(draw))
            return result;
    for (const auto& [generation, limits] : request.bestLimits)
        if (generation >= request.generations || request.proposals.count({generation, 0}) || ! validDraw(limits))
            return result;
    result.population = population;
    Vector initial;
    for (const auto& control : request.controls)
        initial.push_back(control.initial);
    if (! request.initialLosses.empty()) {
        result.bestValues = initial;
        result.initialLosses = result.bestLosses = request.initialLosses;
    }
    if (stopped(cancelled)) {
        result.status = PrismCmaEsStatus::Cancelled;
        return result;
    }
    if (request.initialLosses.empty()) {
        result.initialLosses = evaluate(objective, initial);
        ++result.evaluations;
        if (stopped(cancelled)) {
            result.status = PrismCmaEsStatus::Cancelled;
            if (validLosses(result.initialLosses)) {
                result.bestValues = initial;
                result.bestLosses = result.initialLosses;
            } else
                result.initialLosses.clear();
            return result;
        }
        if (! validLosses(result.initialLosses)) {
            result.status = PrismCmaEsStatus::EvaluationFailed;
            result.initialLosses.clear();
            return result;
        }
        result.bestValues = initial;
        result.bestLosses = result.initialLosses;
    }

    auto center = coordinates(initial, request.controls);
    Matrix covariance(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto& control = request.controls[i];
        const auto step = control.step == 0.0 ? 0.25
            : control.step / (control.maximum - control.minimum);
        covariance(i, i) = step * step;
    }
    const auto mu = population / 2;
    Vector weights(mu);
    double sumWeights = 0.0;
    double sumSquares = 0.0;
    for (std::size_t i = 0; i < mu; ++i) {
        weights[i] = std::log(static_cast<double>(mu) + 0.5) - std::log(static_cast<double>(i) + 1.0);
        sumWeights += weights[i];
    }
    for (auto& weight : weights) {
        weight /= sumWeights;
        sumSquares += weight * weight;
    }
    const auto muEffective = 1.0 / sumSquares;
    const auto dimension = static_cast<double>(n);
    const auto cc = (4.0 + muEffective / dimension) / (dimension + 4.0 + 2.0 * muEffective / dimension);
    const auto cs = (muEffective + 2.0) / (dimension + muEffective + 5.0);
    const auto ds = 1.0 + 2.0 * std::max(0.0, std::sqrt((muEffective - 1.0) / (dimension + 1.0)) - 1.0) + cs;
    const auto c1 = 2.0 / (std::pow(dimension + 1.3, 2.0) + muEffective);
    const auto cmu = std::min(1.0 - c1,
        2.0 * (muEffective - 2.0 + 1.0 / muEffective) / (std::pow(dimension + 2.0, 2.0) + muEffective));
    const auto chi = std::sqrt(dimension) * (1.0 - 1.0 / (4.0 * dimension) + 1.0 / (21.0 * dimension * dimension));
    Vector pc(n), ps(n);
    double sigma = 1.0;
    std::mt19937_64 random(request.seed);
    PrismSearchGeneration plot;
    Axes axes;
    if (request.search && n >= 2) {
        plot.xLabel = "PC1";
        plot.yLabel = "PC2";
        for (const auto& control : request.controls)
            plot.controls.push_back(control.id);
        plot.best.values = center;
        plot.best.loss = mean(result.initialLosses);
    }

    for (std::size_t generation = 0; generation < request.generations; ++generation) {
        if (stopped(cancelled)) {
            result.status = PrismCmaEsStatus::Cancelled;
            return result;
        }
        const auto decomposition = eigen(covariance);
        const auto root = scaled(decomposition, 0.5);
        const auto inverseRoot = scaled(decomposition, -0.5);
        std::vector<Candidate> candidates;
        const auto sample = [&] {
            Vector draw(n);
            for (auto& value : draw)
                value = normal(random);
            auto step = product(root, draw);
            Vector point(n);
            for (std::size_t i = 0; i < n; ++i)
                point[i] = reflect(center[i] + sigma * step[i]);
            return point;
        };
        for (std::size_t index = 0; index < population;) {
            if (stopped(cancelled)) {
                result.status = PrismCmaEsStatus::Cancelled;
                return result;
            }
            const std::size_t count = pairObjective && index + 1 < population ? 2 : 1;
            std::array<Vector, 2> points, values;
            for (std::size_t item = 0; item < count; ++item) {
                points[item] = sample();
                // Consume the normal draw so the rest of this population stays reproducible.
                if (index + item == 0) {
                    const auto limits = request.bestLimits.find(generation);
                    if (limits != request.bestLimits.end()) {
                        values[item] = result.bestValues;
                        for (std::size_t i = 0; i < n; ++i)
                            values[item][i] = std::min(values[item][i], limits->second[i]);
                        points[item] = coordinates(values[item], request.controls);
                        continue;
                    }
                }
                const auto proposal = request.proposals.find({generation, index + item});
                if (proposal != request.proposals.end()) {
                    values[item] = proposal->second;
                    points[item] = coordinates(values[item], request.controls);
                    continue;
                }
                if (! finite(points[item])) {
                    result.status = PrismCmaEsStatus::EvaluationFailed;
                    return result;
                }
                values[item] = raw(points[item], request.controls);
            }
            std::array<PrismCmaEsPending, 2> pair;
            if (count == 2) {
                try {
                    pair = pairObjective(values[0], values[1]);
                } catch (const std::exception&) {
                    // Empty losses report a failed evaluation.
                }
            }
            for (std::size_t item = 0; item < count; ++item, ++index) {
                if (count == 2 && stopped(cancelled)) {
                    result.status = PrismCmaEsStatus::Cancelled;
                    return result;
                }
                Vector losses;
                if (count == 1) {
                    losses = evaluate(objective, values[item]);
                } else if (pair[item]) {
                    try {
                        losses = pair[item]();
                    } catch (const std::exception&) {
                        // Empty losses report a failed evaluation.
                    }
                }
                ++result.evaluations;
                const auto valid = validLosses(losses) && losses.size() == result.initialLosses.size();
                if (valid && improves(losses, result.bestLosses)) {
                    result.bestValues = values[item];
                    result.bestLosses = losses;
                    if (request.search && n >= 2)
                        plot.best = {0.0, 0.0, mean(losses), generation + 1, index, points[item]};
                }
                if (stopped(cancelled)) {
                    result.status = PrismCmaEsStatus::Cancelled;
                    return result;
                }
                if (! valid) {
                    result.status = PrismCmaEsStatus::EvaluationFailed;
                    return result;
                }
                candidates.push_back({std::move(points[item]), std::move(losses)});
            }
        }
        if (stopped(cancelled)) {
            result.status = PrismCmaEsStatus::Cancelled;
            return result;
        }
        if (request.search && n >= 2) {
            plot.generation = generation + 1;
            project(plot, axes, candidates, center, root, sigma);
        }
        std::stable_sort(candidates.begin(), candidates.end(),
            [](const Candidate& a, const Candidate& b) { return mean(a.losses) < mean(b.losses); });
        const auto oldCenter = center;
        Vector y(n);
        for (std::size_t i = 0; i < mu; ++i)
            for (std::size_t j = 0; j < n; ++j)
                y[j] += weights[i] * (candidates[i].point[j] - center[j]) / sigma;
        for (std::size_t i = 0; i < n; ++i)
            center[i] += sigma * y[i];
        const auto inverseY = product(inverseRoot, y);
        for (std::size_t i = 0; i < n; ++i)
            ps[i] = (1.0 - cs) * ps[i] + std::sqrt(cs * (2.0 - cs) * muEffective) * inverseY[i];
        const auto h = norm(ps) / std::sqrt(1.0 - std::pow(1.0 - cs, 2.0 * (generation + 1)))
            < (1.4 + 2.0 / (dimension + 1.0)) * chi ? 1.0 : 0.0;
        for (std::size_t i = 0; i < n; ++i)
            pc[i] = (1.0 - cc) * pc[i] + h * std::sqrt(cc * (2.0 - cc) * muEffective) * y[i];
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j <= i; ++j) {
                double update = 0.0;
                for (std::size_t k = 0; k < mu; ++k) {
                    const auto& point = candidates[k].point;
                    update += weights[k] * (point[i] - oldCenter[i])
                        * (point[j] - oldCenter[j]) / (sigma * sigma);
                }
                const auto value = (1.0 - c1 - cmu + (1.0 - h) * c1 * cc * (2.0 - cc)) * covariance(i, j)
                    + c1 * pc[i] * pc[j] + cmu * update;
                covariance(i, j) = covariance(j, i) = value;
            }
        }
        sigma *= std::exp(cs / ds * (norm(ps) / chi - 1.0));
        sigma = std::clamp(sigma, 1.0e-12, 1.0e12);
        if (! finite(covariance.data) || ! std::isfinite(sigma)) {
            result.status = PrismCmaEsStatus::EvaluationFailed;
            return result;
        }
        ++result.generations;
        if (request.search && n >= 2) {
            plot.winner = candidates.front().point;
            request.search(plot);
        }
        if (stopped(cancelled)) {
            result.status = PrismCmaEsStatus::Cancelled;
            return result;
        }
    }
    result.status = PrismCmaEsStatus::Completed;
    return result;
}

} // namespace solstice::prism
