#include "LocalAssetResolver.h"

#include "AssetDecoder.h"
#include "Win.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <list>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace solstice::synth
{
namespace
{
enum class AssetKind
{
    Wavetable,
    Instrument
};

struct IndexedFile
{
    std::filesystem::path file;
    std::filesystem::path root;
};

struct InstalledRoots
{
    std::vector<std::filesystem::path> wavetable;
    std::vector<std::filesystem::path> instrument;
};

const DecodedWavetable* builtInWavetable(std::string_view id)
{
    constexpr std::size_t cycleLength = 2048;
    constexpr double tau = 6.2831853071795864769;
    static const auto tables = []
    {
        std::unordered_map<std::string, DecodedWavetable> result;
        // Low-note Equator2 renders supply the phase-aligned coefficients for digital_8.
        constexpr std::array<std::array<double, 2>, 64> digital8 {{
            {{ .0213795, .4413207}}, {{ .0489433, 0}}, {{ .0602034, 0}},
            {{ .0277143, .1100162}}, {{ .0082589, 0}}, {{-.0108133, .1100141}},
            {{-.0418475,-.0000001}}, {{-.0258136,-.0000001}}, {{-.0079967,-.0287252}},
            {{ .0094900, 0}}, {{-.0018215, .0287240}}, {{-.0106710, 0}},
            {{-.0049058, 0}}, {{-.0043630, .0048902}}, {{-.0040960, 0}},
            {{-.0041790, .0048899}}, {{-.0049849, .0000001}}, {{-.0037643, 0}},
            {{-.0028840,-.0006190}}, {{-.0021518, 0}}, {{-.0021205, .0006190}},
            {{-.0020905, .0000001}}, {{-.0017887, .0000001}}, {{-.0016091, .0000625}},
            {{-.0014625, 0}}, {{-.0013416, .0000625}}, {{-.0012463, 0}},
            {{-.0011381, .0000001}}, {{-.0010466,-.0000052}}, {{-.0009664, 0}},
            {{-.0009004, .0000053}}, {{-.0008414, 0}}, {{-.0007859, 0}},
            {{-.0007366, .0000004}}, {{-.0006920, .0000001}}, {{-.0006515, .0000004}},
            {{-.0006146, 0}}, {{-.0005807, 0}}, {{-.0005496,-.0000001}},
            {{-.0005210, 0}}, {{-.0004947, .0000001}}, {{-.0004703, 0}},
            {{-.0004477, 0}}, {{-.0004268, 0}}, {{-.0004073, 0}},
            {{-.0003891, 0}}, {{-.0003722, 0}}, {{-.0003563, 0}},
            {{-.0003414, 0}}, {{-.0003275, 0}}, {{-.0003144, .0000001}},
            {{-.0003021, 0}}, {{-.0002905, 0}}, {{-.0002796, 0}},
            {{-.0002692, 0}}, {{-.0002595, 0}}, {{-.0002502, 0}},
            {{-.0002415, 0}}, {{-.0002332, 0}}, {{-.0002253, 0}},
            {{-.0002178, .0000001}}, {{-.0002108, 0}}, {{-.0002040, 0}},
            {{-.0001975, 0}},
        }};
        constexpr std::array<std::string_view, 18> ids {
            "sine", "sawtooth", "square", "triangle", "pulse", "digital_3", "digital_4",
            "digital_8", "digital_9", "digital_12", "digital_19", "digital_21", "digital_22",
            "digital_23", "digital_29",
            "Analog - Pro-1 Hard Sync", "Cyberentix", "Hard-to-Comb",
        };
        for (const auto tableId : ids)
        {
            DecodedWavetable table;
            table.id = tableId;
            table.cycleLength = cycleLength;
            table.samples.resize(cycleLength);
            for (std::size_t index = 0; index < cycleLength; ++index)
            {
                const double phase = static_cast<double>(index) / cycleLength;
                double sample = 0.0;
                if (tableId == "sine")
                    sample = std::sin(tau * phase);
                else if (tableId == "sawtooth")
                    sample = 2.0 * phase - 1.0;
                else if (tableId == "square")
                    sample = phase < 0.5 ? -1.0 : 1.0;
                else if (tableId == "triangle")
                    sample = 1.0 - 4.0 * std::abs(phase - 0.5);
                else if (tableId == "pulse")
                    sample = phase < 0.25 ? 1.0 : -1.0;
                else if (tableId == "digital_3" || tableId == "digital_4")
                {
                    // The old numbered tables keep the measured amplitudes, without normalization.
                    const auto firstHarmonic = tableId == "digital_3" ? 1U : 2U;
                    for (std::size_t harmonic = firstHarmonic; harmonic <= 32; ++harmonic)
                        sample += 0.25059 * std::sin(
                            tau * static_cast<double>(harmonic) * phase)
                            / static_cast<double>(harmonic);
                }
                else if (tableId == "digital_8")
                {
                    sample = -0.004070390;
                    for (std::size_t harmonic = 0; harmonic < digital8.size(); ++harmonic)
                    {
                        const auto angle = tau * static_cast<double>(harmonic + 1U) * phase;
                        sample += digital8[harmonic][0] * std::cos(angle)
                            + digital8[harmonic][1] * std::sin(angle);
                    }
                }
                else if (tableId == "digital_9")
                {
                    sample = 0.25 * (
                        std::cos(4.0 * tau * phase) - std::cos(2.0 * tau * phase));
                }
                else if (tableId == "digital_19")
                {
                    sample = 0.34656338 * std::sin(tau * phase)
                        + 0.17328116 * std::sin(2.0 * tau * phase)
                        + 0.11552013 * std::sin(3.0 * tau * phase);
                }
                else if (tableId == "digital_21")
                {
                    sample = 0.34805175 * std::sin(tau * phase)
                        + 0.17402530 * std::sin(2.0 * tau * phase)
                        + 0.04971944 * std::sin(7.0 * tau * phase);
                }
                else if (tableId == "digital_22")
                {
                    sample = 0.46190401 * std::sin(tau * phase)
                        + 0.15396685 * std::sin(3.0 * tau * phase)
                        + 0.11547428 * std::sin(4.0 * tau * phase);
                }
                else if (tableId == "digital_23")
                {
                    constexpr std::array<std::size_t, 3> harmonics {{1, 4, 9}};
                    for (const auto harmonic : harmonics)
                        sample += 0.4305 * std::sin(tau * phase * harmonic)
                            / static_cast<double>(harmonic);
                }
                else if (tableId == "digital_29")
                {
                    constexpr std::array<std::size_t, 3> harmonics {{4, 6, 16}};
                    for (const auto harmonic : harmonics)
                        sample += 1.344 * std::sin(tau * phase * harmonic)
                            / static_cast<double>(harmonic);
                }
                else if (tableId == "Analog - Pro-1 Hard Sync"
                    || tableId == "Cyberentix" || tableId == "Hard-to-Comb")
                    sample = 0.0;
                else
                {
                    constexpr std::array<std::pair<std::size_t, double>, 12> harmonics {{
                        {1, 0.670}, {2, 0.195}, {3, 0.035}, {4, 0.003},
                        {7, 0.003}, {8, 0.017}, {9, 0.184}, {10, 0.874},
                        {12, 1.000}, {13, 0.162}, {14, 0.017}, {15, 0.003},
                    }};
                    for (const auto& [harmonic, ratio] : harmonics)
                        sample += ratio * std::sin(tau * phase * harmonic);
                }
                table.samples[index] = static_cast<float>(sample);
            }
            if (tableId == "digital_12")
            {
                const float peak = *std::max_element(
                    table.samples.begin(), table.samples.end(),
                    [](const float left, const float right) {
                        return std::abs(left) < std::abs(right);
                    });
                const float scale = std::abs(peak);
                for (auto& sample : table.samples)
                    sample /= scale;
            }
            result.emplace(table.id, std::move(table));
        }
        // Studio Player renders of each Equator 1 oscillator code give these cycles. Equator2 renders
        // give the levels. Codes 0 to 4 play the basic shapes at the level of the named tables.
        struct LegacyCopy
        {
            std::string_view code;
            std::string_view source;
            float gain;
        };
        constexpr std::array<LegacyCopy, 14> legacyCopies {{
            {"0", "pulse", 1.0F}, {"1", "sine", 1.0F}, {"2", "square", 1.0F},
            {"3", "triangle", 1.0F}, {"4", "sawtooth", 1.0F}, {"7", "digital_3", 1.0F},
            {"8", "digital_4", 1.0F}, {"12", "digital_8", 1.0F}, {"13", "digital_9", 1.0F},
            {"23", "digital_19", 1.0F}, {"25", "digital_21", 1.0F},
            {"26", "digital_22", 1.0F}, {"27", "digital_23", 1.0F},
            {"33", "digital_29", 1.0F}}};
        for (const auto& legacy : legacyCopies)
        {
            auto copy = result.at (std::string (legacy.source));
            copy.id = legacy.code;
            for (auto& sample : copy.samples)
                sample *= legacy.gain;
            result.emplace (copy.id, std::move (copy));
        }

        // The other measured codes are sums of harmonic sines or cosines.
        // A zero gain scales the peak to 0.5, the same as the named digital tables.
        struct Partial
        {
            int harmonic;
            double amplitude;
            bool cosine;
        };
        const auto additive = [&] (std::string_view code, std::vector<Partial> partials, double gain)
        {
            DecodedWavetable table;
            table.id = code;
            table.cycleLength = cycleLength;
            table.samples.resize(cycleLength);
            std::vector<double> cycle(cycleLength);
            for (std::size_t index = 0; index < cycleLength; ++index)
            {
                const double phase = static_cast<double>(index) / cycleLength;
                for (const auto& partial : partials)
                {
                    const auto angle = tau * partial.harmonic * phase;
                    cycle[index] += partial.amplitude
                        * (partial.cosine ? std::cos(angle) : std::sin(angle));
                }
            }
            if (gain == 0.0)
                gain = 0.5 / std::abs(*std::max_element(cycle.begin(), cycle.end(),
                    [] (const double left, const double right)
                    { return std::abs(left) < std::abs(right); }));
            for (std::size_t index = 0; index < cycleLength; ++index)
                table.samples[index] = static_cast<float>(gain * cycle[index]);
            result.emplace(table.id, std::move(table));
        };
        const auto inverse = [] (std::initializer_list<int> harmonics)
        {
            std::vector<Partial> partials;
            for (const auto harmonic : harmonics)
                partials.push_back({harmonic, 1.0 / harmonic, false});
            return partials;
        };
        additive("5", {{1, 1.0, false}, {14, 0.5, true}, {18, -0.5, true}}, 0.25);
        additive("9", inverse({4, 5, 6, 7, 8}), 0.5);
        additive("11", inverse({4, 5, 6, 7, 8}), 0.5);
        additive("10", inverse({8, 9, 10, 11, 12, 13, 14, 15}), 0.0);
        std::vector<Partial> evenCosines;
        for (int harmonic = 2; harmonic <= 32; harmonic += 2)
            evenCosines.push_back({harmonic, 1.0, true});
        additive("14", evenCosines, 0.0);
        additive("24", inverse({1, 2, 5}), 0.0);
        additive("28", inverse({1, 5, 6}), 0.0);
        additive("29", inverse({1, 7, 8}), 0.0);
        additive("30", inverse({1, 32}), 0.0);
        additive("31", inverse({2, 32}), 0.0);
        additive("32", inverse({3, 32}), 0.0);
        additive("34", inverse({4, 32}), 0.0);
        additive("35", inverse({5, 32}), 0.0);
        additive("36", inverse({6, 32}), 0.0);
        additive("37", inverse({7, 32}), 0.0);
        additive("38", inverse({12, 32}), 0.0);
        additive("39", inverse({16, 32}), 0.0);
        DecodedWavetable morph;
        morph.id = "scratch-morph";
        morph.cycleLength = cycleLength;
        constexpr std::size_t morphCycles = 8;
        morph.samples.resize(morphCycles * cycleLength);
        for (std::size_t cycle = 0; cycle < morphCycles; ++cycle)
        {
            const double blend = static_cast<double>(cycle) / (morphCycles - 1);
            for (std::size_t index = 0; index < cycleLength; ++index)
            {
                const double phase = tau * static_cast<double>(index) / cycleLength;
                morph.samples[cycle * cycleLength + index] = static_cast<float>(
                    (std::sin(phase) + 0.5 * blend * std::sin(2.0 * phase)
                     + 0.25 * blend * blend * std::sin(3.0 * phase))
                    / (1.0 + 0.5 * blend + 0.25 * blend * blend));
            }
        }
        result.emplace(morph.id, std::move(morph));
        return result;
    }();
    const auto found = tables.find(std::string(id));
    return found == tables.end() ? nullptr : &found->second;
}

std::optional<std::pair<std::uint32_t, std::string>> readIdentity(
    const std::filesystem::path& file)
{
    std::ifstream input(file, std::ios::binary);
    if (!input)
        return std::nullopt;

    std::array<char, 136> bytes {};
    input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    const auto size = static_cast<std::size_t>(input.gcount());
    if (size < 10U || std::string_view(bytes.data(), 4) != "ROLI")
        return std::nullopt;

    std::uint32_t version = 0;
    for (std::uint32_t shift = 0; shift < 32U; shift += 8U)
        version |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[4U + shift / 8U])) << shift;

    const auto begin = bytes.begin() + 8;
    const auto end = bytes.begin() + static_cast<std::ptrdiff_t>(size);
    const auto terminator = std::find(begin, end, '\0');
    if (terminator == end || terminator == begin || std::distance(begin, terminator) > 64)
        return std::nullopt;
    return std::pair<std::uint32_t, std::string> {
        version, std::string(begin, terminator)
    };
}

bool validHexUuid(std::string_view id)
{
    return id.size() == 32U && std::all_of(id.begin(), id.end(), [](const char value)
    {
        return (value >= '0' && value <= '9')
            || (value >= 'a' && value <= 'f')
            || (value >= 'A' && value <= 'F');
    });
}

std::string hyphenateUuid(std::string_view id)
{
    return std::string(id.substr(0, 8)) + "-" + std::string(id.substr(8, 4)) + "-"
        + std::string(id.substr(12, 4)) + "-" + std::string(id.substr(16, 4)) + "-"
        + std::string(id.substr(20));
}

std::optional<std::string> indexedId(const std::filesystem::path& file, AssetKind kind)
{
    const auto identity = readIdentity(file);
    if (!identity || !validHexUuid(identity->second))
        return std::nullopt;
    if (kind == AssetKind::Wavetable)
        return identity->first == 1U ? std::optional<std::string>(identity->second) : std::nullopt;
    if (identity->first != 1U && identity->first != 2U)
        return std::nullopt;
    return hyphenateUuid(identity->second);
}

void indexFile(std::unordered_map<std::string, IndexedFile>& index,
               std::string id, IndexedFile file)
{
    index.try_emplace(std::move(id), std::move(file));
}

void indexFile(std::unordered_map<std::string, std::vector<IndexedFile>>& index,
               std::string id, IndexedFile file)
{
    index[std::move(id)].push_back(std::move(file));
}

std::string lowercaseExtension(const std::filesystem::path& file)
{
    auto extension = file.extension().u8string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
        [](const unsigned char value)
        {
            return static_cast<char>(std::tolower(value));
        });
    return extension;
}

bool hasNoReparsePoint(const std::filesystem::path& path)
{
    const auto reparse = solstice::win::hasReparsePoint(path);
    return reparse.status.ok && !reparse.present;
}

bool confined(const std::filesystem::path& file, const std::filesystem::path& root)
{
    const auto relative = file.lexically_relative(root);
    return !relative.empty() && !relative.is_absolute()
        && (relative == "." || *relative.begin() != "..");
}

std::optional<std::filesystem::path> canonicalRoot(const std::filesystem::path& root)
{
    if (root.empty())
        return std::nullopt;
    std::error_code error;
    if (!std::filesystem::is_directory(root, error) || error || !hasNoReparsePoint(root))
        return std::nullopt;
    auto result = std::filesystem::weakly_canonical(root, error);
    if (error || result.empty() || !result.is_absolute())
        return std::nullopt;
    return result;
}

std::vector<std::filesystem::path> filesUnder(
    const std::filesystem::path& root, std::string_view extension)
{
    std::vector<std::filesystem::path> files;
    std::error_code error;
    constexpr auto options = std::filesystem::directory_options::skip_permission_denied;
    std::filesystem::recursive_directory_iterator iterator(root, options, error);
    const std::filesystem::recursive_directory_iterator end;
    while (iterator != end)
    {
        const auto path = iterator->path();
        std::error_code typeError;
        const auto directory = iterator->is_directory(typeError);
        const auto regular = iterator->is_regular_file(typeError);
        if (!typeError && directory)
        {
            if (!hasNoReparsePoint(path))
                iterator.disable_recursion_pending();
        }
        else if (!typeError && regular && lowercaseExtension(path) == extension
                 && hasNoReparsePoint(path))
        {
            files.push_back(path);
        }

        iterator.increment(error);
        if (error)
            error.clear();
    }
    std::sort(files.begin(), files.end(), [](const auto& left, const auto& right)
    {
        return left.generic_u8string() < right.generic_u8string();
    });
    return files;
}

// A Soundpack .sfz instrument keeps its UUID in the .uuid file next to it.
std::optional<std::string> sfzIndexedId(const std::filesystem::path& file)
{
    auto uuidFile = file;
    uuidFile.replace_extension(".uuid");
    if (!hasNoReparsePoint(uuidFile))
        return std::nullopt;
    std::ifstream input(uuidFile, std::ios::binary);
    std::string text(64, '\0');
    input.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<std::size_t>(input.gcount()));
    const auto first = text.find_first_not_of(std::string_view(" \t\r\n\0", 5));
    const auto last = text.find_last_not_of(std::string_view(" \t\r\n\0", 5));
    if (first == std::string::npos)
        return std::nullopt;
    const auto id = text.substr(first, last - first + 1U);
    return validHexUuid(id) ? std::optional<std::string>(hyphenateUuid(id)) : std::nullopt;
}

template <class Index>
void indexRoots(
    const std::vector<std::filesystem::path>& roots,
    AssetKind kind,
    Index& index,
    std::unordered_map<std::string, IndexedFile>* aliases = nullptr,
    std::unordered_map<std::string, std::vector<IndexedFile>>* names = nullptr)
{
    const std::vector<std::string_view> extensions = kind == AssetKind::Wavetable
        ? std::vector<std::string_view> {".equatorwavetable"}
        : std::vector<std::string_view> {".roliinstrument", ".sfz"};
    for (const auto& requestedRoot : roots)
    {
        const auto root = canonicalRoot(requestedRoot);
        if (!root)
            continue;
        for (const auto extension : extensions)
        for (const auto& file : filesUnder(*root, extension))
        {
            std::error_code error;
            const auto canonical = std::filesystem::weakly_canonical(file, error);
            if (error || !confined(canonical, *root) || !hasNoReparsePoint(file))
                continue;
            auto id = extension == ".sfz" ? sfzIndexedId(canonical) : indexedId(canonical, kind);
            if (! id)
                continue;
            indexFile(index, std::move(*id), IndexedFile {canonical, *root});
            if (names != nullptr)
                (*names)[canonical.stem().u8string()].push_back(IndexedFile {canonical, *root});
            if (kind == AssetKind::Wavetable && aliases != nullptr)
            {
                auto stem = canonical.stem().u8string();
                std::transform(stem.begin(), stem.end(), stem.begin(),
                    [] (const unsigned char value)
                    {
                        return static_cast<char> (std::tolower (value));
                    });
                if (stem == "digital")
                {
                    aliases->try_emplace(
                        "digital_1", IndexedFile {canonical, *root});
                    aliases->try_emplace(
                        "digital_11", IndexedFile {canonical, *root});
                }
            }
        }
    }
}

std::optional<IndexedFile> usableIndexEntry(
    const IndexedFile& entry)
{
    if (!hasNoReparsePoint(entry.file))
        return std::nullopt;
    std::error_code error;
    if (!std::filesystem::is_regular_file(entry.file, error) || error)
        return std::nullopt;
    const auto canonical = std::filesystem::weakly_canonical(entry.file, error);
    if (error || !confined(canonical, entry.root) || canonical != entry.file)
        return std::nullopt;
    return entry;
}

std::optional<IndexedFile> usableIndexEntry(
    const std::unordered_map<std::string, IndexedFile>& index,
    std::string_view id)
{
    const auto entry = index.find(std::string(id));
    return entry == index.end() ? std::nullopt : usableIndexEntry(entry->second);
}

InstalledRoots installedRoots()
{
    const auto documents = solstice::win::knownFolder(
        solstice::win::KnownFolder::PublicDocuments);
    if (!documents.status.ok)
        return {};

    const auto roli = documents.path / "ROLI";
    const auto factory = roli / "Equator2" / "Factory Library";
    const auto soundpacks = roli / "Soundpacks";
    InstalledRoots roots {
        {factory / "Wavetables"},
        {factory / "Samples"}};
    std::error_code error;
    const auto options = std::filesystem::directory_options::skip_permission_denied;
    std::filesystem::directory_iterator iterator(soundpacks, options, error);
    const std::filesystem::directory_iterator end;
    for (; iterator != end && !error; iterator.increment(error))
    {
        std::error_code typeError;
        if (!iterator->is_directory(typeError) || typeError)
            continue;
        const auto pack = iterator->path();
        roots.wavetable.push_back(pack / "Equator2" / "Samples");
        roots.instrument.push_back(pack / "Equator2" / "Samples");
        roots.instrument.push_back(pack / "Equator" / "Samples");
    }
    std::sort(roots.wavetable.begin() + 1, roots.wavetable.end(),
        [](const auto& left, const auto& right)
        {
            return left.generic_u8string() < right.generic_u8string();
        });
    std::sort(roots.instrument.begin() + 1, roots.instrument.end(),
        [](const auto& left, const auto& right)
        {
            return left.generic_u8string() < right.generic_u8string();
        });
    // The content browser adds user files under Documents\ROLI\Equator2\Samples. They come after the installed
    // content, so an installed copy of the same ID keeps priority.
    const auto user = solstice::win::knownFolder(solstice::win::KnownFolder::Documents);
    if (user.status.ok)
    {
        const auto samples = user.path / "ROLI" / "Equator2" / "Samples";
        roots.wavetable.push_back(samples / "Wavetables");
        roots.instrument.push_back(samples);
    }
    return roots;
}

// Equator2 and Studio Player store 44 numbered digital cycles in one block.
// Each table holds 16 cycles of 1025 floats. The first cycle has the full spectrum.
constexpr std::size_t digitalTableCount = 44;
constexpr std::size_t digitalCycleLength = 1024;
constexpr std::size_t digitalTableStride = 0x10040U / sizeof(float);

// Equator 1 code n plays digital_(n-4). Solstice has no formula for these cycles.
bool vendorDigitalCode(std::string_view id)
{
    constexpr std::array<std::string_view, 18> codes {
        "6", "15", "16", "17", "18", "19", "20", "21", "22",
        "40", "41", "42", "43", "44", "45", "46", "47", "48"};
    return std::find(codes.begin(), codes.end(), id) != codes.end();
}

// Returns the vendor table index of a digital_N ID with N from 1 to 44, or no value.
std::optional<std::size_t> vendorDigitalTable(std::string_view id)
{
    constexpr std::string_view prefix {"digital_"};
    if (id.substr(0, prefix.size()) != prefix || id.size() == prefix.size() || id.size() > prefix.size() + 2U)
        return std::nullopt;
    std::size_t number = 0;
    for (const auto digit : id.substr(prefix.size()))
    {
        if (digit < '0' || digit > '9')
            return std::nullopt;
        number = number * 10U + static_cast<std::size_t>(digit - '0');
    }
    if (number < 1U || number > digitalTableCount || id[prefix.size()] == '0')
        return std::nullopt;
    return number - 1U;
}

std::vector<std::filesystem::path> installedVendorPlugins()
{
    const auto common = solstice::win::knownFolder(
        solstice::win::KnownFolder::ProgramFilesCommon);
    if (!common.status.ok)
        return {};
    const auto vst3 = common.path / "VST3";
    return {vst3 / "ROLI" / "Equator2.vst3", vst3 / "Equator2.vst3",
            vst3 / "ROLI Studio Player.vst3"};
}

// Returns the 44 full-spectrum digital cycles, or an empty vector when the file has no
// block whose digital_19, digital_21, digital_22 and digital_23 cycles match the built-in
// formulas.
std::vector<float> readVendorDigitalTables(std::filesystem::path file)
{
    std::error_code error;
    if (std::filesystem::is_directory(file, error) && !error)
        file = file / "Contents" / "x86_64-win" / file.filename();
    if (!hasNoReparsePoint(file) || !std::filesystem::is_regular_file(file, error) || error)
        return {};
    const auto size = std::filesystem::file_size(file, error);
    if (error || size > 256U * 1024U * 1024U)
        return {};
    std::ifstream input(file, std::ios::binary);
    std::vector<float> floats(static_cast<std::size_t>(size) / sizeof(float));
    input.read(reinterpret_cast<char*>(floats.data()),
               static_cast<std::streamsize>(floats.size() * sizeof(float)));
    if (static_cast<std::size_t>(input.gcount()) != floats.size() * sizeof(float))
        return {};

    const auto matches = [&floats] (std::size_t start, std::string_view id)
    {
        const auto& formula = builtInWavetable(id)->samples;
        const auto step = formula.size() / digitalCycleLength;
        for (std::size_t index = 0; index < digitalCycleLength; ++index)
            if (!(std::abs(floats[start + index] - formula[index * step]) < 1.0e-4F))
                return false;
        return true;
    };
    constexpr std::size_t anchor = 18;
    const auto quarter = builtInWavetable("digital_19")->samples[512];
    const auto span = digitalTableCount * digitalTableStride;
    for (std::size_t start = anchor * digitalTableStride;
         start + span - anchor * digitalTableStride <= floats.size(); ++start)
    {
        if (!(std::abs(floats[start + 256] - quarter) < 1.0e-4F) || !matches(start, "digital_19"))
            continue;
        const auto base = start - anchor * digitalTableStride;
        if (!matches(base + 20 * digitalTableStride, "digital_21")
            || !matches(base + 21 * digitalTableStride, "digital_22")
            || !matches(base + 22 * digitalTableStride, "digital_23"))
        {
            continue;
        }
        std::vector<float> tables(digitalTableCount * digitalCycleLength);
        for (std::size_t table = 0; table < digitalTableCount; ++table)
            std::copy_n(floats.begin() + static_cast<std::ptrdiff_t>(base + table * digitalTableStride),
                        digitalCycleLength,
                        tables.begin() + static_cast<std::ptrdiff_t>(table * digitalCycleLength));
        if (std::all_of(tables.begin(), tables.end(),
                        [] (const float sample) { return std::abs(sample) <= 1.0F; }))
            return tables;
    }
    return {};
}

std::optional<std::filesystem::path> confinedSampleFile(
    const IndexedFile& instrument,
    const InstrumentRegion& region)
{
    const auto raw = instrument.file.parent_path() / region.sampleName;
    if (!hasNoReparsePoint(raw))
        return std::nullopt;
    std::error_code error;
    if (!std::filesystem::is_regular_file(raw, error) || error)
        return std::nullopt;
    const auto canonical = std::filesystem::weakly_canonical(raw, error);
    if (error || canonical != region.sampleFile
        || !confined(canonical, instrument.file.parent_path())
        || !confined(canonical, instrument.root))
    {
        return std::nullopt;
    }
    return canonical;
}
} // namespace

namespace
{
struct LoadedInstrument
{
    std::vector<std::unique_ptr<DecodedAudio>> audio;
    std::vector<SampleRegion> regions;
    std::size_t bytes = 0;
};

ResolvedSample resolvedSample(const LoadedInstrument& instrument) noexcept
{
    return { nullptr, instrument.regions.data(), instrument.regions.size() };
}
} // namespace

struct LocalAssetCatalog::Impl
{
    struct RetainedInstrument
    {
        std::shared_ptr<const LoadedInstrument> instrument;
        std::size_t bytes;
        std::list<std::string>::iterator recent;
    };

    std::unordered_map<std::string, IndexedFile> wavetableFiles;
    // Factory and Soundpack copies can share a UUID but use different instrument formats.
    std::unordered_map<std::string, std::vector<IndexedFile>> instrumentFiles;
    // Studio Player finds an Equator 1 instrument by its file name when no file has its UUID.
    std::unordered_map<std::string, std::vector<IndexedFile>> instrumentNames;
    std::unordered_map<std::string, IndexedFile> wavetableAliases;
    std::vector<std::filesystem::path> vendorPlugins;
    std::mutex mutex;
    bool vendorDigitalRead = false;
    std::vector<float> vendorDigital;
    std::unordered_map<std::string, std::weak_ptr<const DecodedWavetable>> wavetables;
    std::unordered_map<std::string, std::weak_ptr<const LoadedInstrument>> instruments;
    std::unordered_map<std::string, RetainedInstrument> retained;
    std::list<std::string> recent;
    std::size_t retainedBytes = 0;
    std::size_t retentionLimit = defaultRetainedInstrumentBytes;

    void retain(std::string key,
                const std::shared_ptr<const LoadedInstrument>& instrument)
    {
        const auto found = retained.find(key);
        if (found != retained.end())
        {
            recent.splice(recent.end(), recent, found->second.recent);
            return;
        }
        if (instrument->bytes > retentionLimit)
            return;
        recent.push_back(key);
        retained.emplace(std::move(key), RetainedInstrument {
            instrument, instrument->bytes, std::prev(recent.end())});
        retainedBytes += instrument->bytes;
        while (retainedBytes > retentionLimit && ! recent.empty())
        {
            const auto oldest = *recent.begin();
            const auto old = retained.find(oldest);
            recent.erase(recent.begin());
            if (old == retained.end())
                continue;
            retainedBytes -= old->second.bytes;
            retained.erase(old);
        }
    }
};

LocalAssetCatalog::LocalAssetCatalog()
    : impl_(std::make_unique<Impl>())
{
    const auto roots = installedRoots();
    indexRoots(roots.wavetable, AssetKind::Wavetable,
               impl_->wavetableFiles, &impl_->wavetableAliases);
    indexRoots(roots.instrument, AssetKind::Instrument, impl_->instrumentFiles,
               nullptr, &impl_->instrumentNames);
    impl_->vendorPlugins = installedVendorPlugins();
}

LocalAssetCatalog::LocalAssetCatalog(
    std::vector<std::filesystem::path> wavetableRoots,
    std::vector<std::filesystem::path> instrumentRoots,
    const std::size_t retainedInstrumentBytes,
    std::vector<std::filesystem::path> vendorPlugins)
    : impl_(std::make_unique<Impl>())
{
    impl_->retentionLimit = retainedInstrumentBytes;
    impl_->vendorPlugins = std::move(vendorPlugins);
    indexRoots(wavetableRoots, AssetKind::Wavetable,
               impl_->wavetableFiles, &impl_->wavetableAliases);
    indexRoots(instrumentRoots, AssetKind::Instrument, impl_->instrumentFiles,
               nullptr, &impl_->instrumentNames);
}

LocalAssetCatalog::~LocalAssetCatalog() = default;

struct LocalAssetResolver::Impl
{
    std::shared_ptr<LocalAssetCatalog> catalog;
    mutable std::unordered_map<std::string, std::shared_ptr<const DecodedWavetable>> wavetables;
    mutable std::unordered_map<std::string, std::shared_ptr<const LoadedInstrument>> instruments;
};

LocalAssetResolver::LocalAssetResolver()
    : LocalAssetResolver(std::make_shared<LocalAssetCatalog>())
{
}

LocalAssetResolver::LocalAssetResolver(
    std::vector<std::filesystem::path> wavetableRoots,
    std::vector<std::filesystem::path> instrumentRoots)
    : LocalAssetResolver(std::make_shared<LocalAssetCatalog>(
          std::move(wavetableRoots), std::move(instrumentRoots)))
{
}

LocalAssetResolver::LocalAssetResolver(std::shared_ptr<LocalAssetCatalog> catalog)
    : impl_(std::make_unique<Impl>())
{
    if (!catalog)
        throw std::invalid_argument("The local asset catalog is missing.");
    impl_->catalog = std::move(catalog);
}

LocalAssetResolver::~LocalAssetResolver() = default;

const DecodedWavetable* LocalAssetResolver::resolveWavetable(std::string_view id) const
{
    if (const auto* builtIn = builtInWavetable(id))
        return builtIn;
    const std::string key(id);
    const auto cached = impl_->wavetables.find(key);
    if (cached != impl_->wavetables.end())
        return cached->second.get();

    auto& catalog = *impl_->catalog->impl_;
    std::lock_guard lock(catalog.mutex);
    if (auto shared = catalog.wavetables[key].lock())
    {
        const auto* result = shared.get();
        impl_->wavetables.emplace(key, std::move(shared));
        return result;
    }

    const auto vendorTable = [&catalog, &key, this] (const std::size_t table) -> const DecodedWavetable*
    {
        if (!catalog.vendorDigitalRead)
        {
            catalog.vendorDigitalRead = true;
            for (const auto& plugin : catalog.vendorPlugins)
            {
                catalog.vendorDigital = readVendorDigitalTables(plugin);
                if (!catalog.vendorDigital.empty())
                    break;
            }
        }
        if (catalog.vendorDigital.empty())
            return nullptr;
        auto decoded = std::make_shared<DecodedWavetable>();
        decoded->id = key;
        decoded->cycleLength = digitalCycleLength;
        const auto first = catalog.vendorDigital.begin()
            + static_cast<std::ptrdiff_t>(table * digitalCycleLength);
        decoded->samples.assign(first, first + static_cast<std::ptrdiff_t>(digitalCycleLength));
        std::shared_ptr<const DecodedWavetable> owned = std::move(decoded);
        const auto* result = owned.get();
        catalog.wavetables[key] = owned;
        impl_->wavetables.emplace(key, std::move(owned));
        return result;
    };

    if (vendorDigitalCode(id))
        return vendorTable(static_cast<std::size_t>(std::stoi(key)) - 5U);

    const auto primary = usableIndexEntry(catalog.wavetableFiles, id);
    const auto legacy = primary ? std::optional<IndexedFile> {}
                                : usableIndexEntry(catalog.wavetableAliases, id);
    const auto file = primary ? primary : legacy;
    if (!file)
    {
        // The content browser offers each Equator1 cycle by its digital_N ID. A cycle with no built-in formula and no
        // installed file plays the vendor table.
        if (const auto table = vendorDigitalTable(id))
            return vendorTable(*table);
        return nullptr;
    }
    auto decoded = decodeEquatorWavetable(file->file);
    if (!decoded.ok() || (!legacy && decoded.value.id != id))
        return nullptr;

    auto owned = std::make_shared<const DecodedWavetable>(std::move(decoded.value));
    const auto* result = owned.get();
    catalog.wavetables[key] = owned;
    impl_->wavetables.emplace(key, std::move(owned));
    return result;
}
ResolvedSample LocalAssetResolver::resolveSampleByName(std::string_view name) const
{
    std::vector<IndexedFile> files;
    {
        auto& catalog = *impl_->catalog->impl_;
        std::lock_guard lock(catalog.mutex);
        const auto found = catalog.instrumentNames.find(std::string(name));
        if (found == catalog.instrumentNames.end())
            return {};
        files = found->second;
    }
    for (const auto& entry : files)
    {
        const auto file = usableIndexEntry(entry);
        if (!file)
            continue;
        const auto id = lowercaseExtension(file->file) == ".sfz"
            ? sfzIndexedId(file->file) : indexedId(file->file, AssetKind::Instrument);
        if (!id)
            continue;
        if (const auto result = resolveSample(*id); result.regionCount != 0)
            return result;
    }
    return {};
}

DecodedAudio LocalAssetResolver::previewSample(std::string_view id, std::optional<double> index) const
{
    const auto key = validHexUuid(id) ? hyphenateUuid(id) : std::string(id);
    const auto& catalog = *impl_->catalog->impl_;
    const auto files = catalog.instrumentFiles.find(key);
    if (files == catalog.instrumentFiles.end())
        return {};
    for (const auto& entry : files->second)
    {
        const auto file = usableIndexEntry(entry);
        if (!file)
            continue;
        const bool sfz = lowercaseExtension(file->file) == ".sfz";
        const auto decoded = sfz ? decodeSfzInstrument(file->file) : decodeRoliInstrument(file->file);
        const auto& regions = decoded.value.regions;
        if (!decoded.ok() || hyphenateUuid(decoded.value.uuid) != key || regions.empty())
            continue;
        auto selected = std::find_if(regions.begin(), regions.end(), [](const InstrumentRegion& region) {
            return region.lowKey <= 60 && region.highKey >= 60
                && region.lowVelocity <= 100 && region.highVelocity >= 100;
        });
        if (index && std::isfinite(*index))
            selected = regions.begin() + std::lround(std::clamp(*index, 0.0, 1.0) * static_cast<double>(regions.size() - 1));
        const auto& region = selected == regions.end() ? regions.front() : *selected;
        const auto path = confinedSampleFile(*file, region);
        if (!path)
            continue;
        auto audio = sfz ? decodeFlacFile(*path) : decodeRoliAudio(*path);
        if (audio.ok())
            return std::move(audio.value);
    }
    return {};
}

ResolvedSample LocalAssetResolver::resolveSample(std::string_view id) const
{
    const auto key = validHexUuid(id) ? hyphenateUuid(id) : std::string(id);
    const auto cached = impl_->instruments.find(key);
    if (cached != impl_->instruments.end())
        return resolvedSample(*cached->second);

    auto& catalog = *impl_->catalog->impl_;
    std::lock_guard lock(catalog.mutex);
    if (auto shared = catalog.instruments[key].lock())
    {
        const auto result = resolvedSample(*shared);
        catalog.retain(key, shared);
        impl_->instruments.emplace(key, std::move(shared));
        return result;
    }

    const auto files = catalog.instrumentFiles.find(key);
    if (files == catalog.instrumentFiles.end())
        return {};
    for (const auto& entry : files->second)
    {
        const auto file = usableIndexEntry(entry);
        if (!file)
            continue;
        const bool sfz = lowercaseExtension(file->file) == ".sfz";
        auto decoded = sfz ? decodeSfzInstrument(file->file) : decodeRoliInstrument(file->file);
        if (!decoded.ok() || hyphenateUuid(decoded.value.uuid) != key)
            continue;

        auto owned = std::make_shared<LoadedInstrument>();
        owned->audio.reserve(decoded.value.regions.size());
        owned->regions.reserve(decoded.value.regions.size());
        std::unordered_map<std::string, DecodedAudio*> decodedFiles;
        for (const auto& sourceRegion : decoded.value.regions)
        {
            const auto sampleFile = confinedSampleFile(*file, sourceRegion);
            if (!sampleFile)
                break;
            const auto pathKey = sampleFile->generic_u8string();
            auto audio = decodedFiles.find(pathKey);
            if (audio == decodedFiles.end())
            {
                auto sample = sfz ? decodeFlacFile(*sampleFile) : decodeRoliAudio(*sampleFile);
                if (!sample.ok())
                    break;
                auto sampleOwner = std::make_unique<DecodedAudio>(std::move(sample.value));
                audio = decodedFiles.emplace(pathKey, sampleOwner.get()).first;
                owned->audio.push_back(std::move(sampleOwner));
            }

            SampleRegion region;
            region.audio = audio->second;
            region.rootNote = sourceRegion.pitchKeyCenter;
            region.lowNote = sourceRegion.lowKey;
            region.highNote = sourceRegion.highKey;
            region.lowVelocity = sourceRegion.lowVelocity;
            region.highVelocity = sourceRegion.highVelocity;
            region.startFrame = static_cast<std::size_t>(sourceRegion.offset);
            // Attack - Pluck stores an end past the last frame of each sample.
            region.endFrame = static_cast<std::size_t>(std::min(sourceRegion.end, region.audio->frameCount()));
            region.loop = sourceRegion.loopMode != 0;
            region.loopStart = static_cast<std::size_t>(sourceRegion.loopStart);
            region.loopEnd = static_cast<std::size_t>(sourceRegion.loopEnd);
            region.tune = sourceRegion.tune;
            region.transpose = sourceRegion.transpose;
            region.volume = static_cast<float>(sourceRegion.volume);
            region.pan = static_cast<float>(sourceRegion.pan);
            region.granularInstrument = decoded.value.granular;
            region.sequencePosition = sourceRegion.sequenceLength > 1 ? sourceRegion.sequencePosition : 0;
            owned->regions.push_back(region);
        }
        if (owned->regions.size() != decoded.value.regions.size())
            continue;

        owned->bytes = sizeof(*owned)
            + owned->audio.capacity() * sizeof(decltype(owned->audio)::value_type)
            + owned->regions.capacity() * sizeof(SampleRegion);
        for (const auto& audio : owned->audio)
        {
            owned->bytes += sizeof(*audio)
                + audio->channels.capacity() * sizeof(std::vector<float>);
            for (const auto& channel : audio->channels)
                owned->bytes += channel.capacity() * sizeof(float);
        }
        const auto result = resolvedSample(*owned);
        catalog.instruments[key] = owned;
        catalog.retain(key, owned);
        impl_->instruments.emplace(key, std::move(owned));
        return result;
    }
    return {};
}
} // namespace solstice::synth
