#include "PrismDeFormer.h"

#include "PrismModelCache.h"
#include "SafeProcess.h"
#include "Win.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <system_error>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach/mach.h>
#include <sys/sysctl.h>
#endif
#endif

namespace solstice::app {
namespace {

constexpr std::uintmax_t kMaximumManifestBytes = 64 * 1024;
constexpr std::size_t kDeFormerStems = 12;
constexpr std::uint64_t kGiB = 1024ULL * 1024ULL * 1024ULL;
constexpr std::uint64_t kRequiredAvailableMemory = 18 * kGiB;
constexpr std::uint64_t kMemoryLimit = 24 * kGiB;

struct RuntimePins
{
    std::string id;
    std::string text;
    PrismModelPin checkpoint;
    PrismModelPin python;
    std::vector<PrismModelPin> wheels;
    std::vector<std::pair<std::string, PrismModelPin>> sources;
};

PrismSeparationResult failure(PrismSeparationStatus status, std::string error = {})
{
    return { status, std::move(error), {}, {} };
}

bool cancelled(const std::function<bool()>& cancellation)
{
    return cancellation && cancellation();
}

std::string lower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](const unsigned char part) { return static_cast<char>(std::tolower(part)); });
    return value;
}

std::string text(const juce::var& value, const char* name)
{
    return value.getProperty(name, {}).toString().toStdString();
}

std::uint64_t size(const juce::var& value)
{
    const auto number = value.getProperty("sizeBytes", 0);
    return number.isInt() || number.isInt64() ? static_cast<std::uint64_t>(static_cast<juce::int64>(number)) : 0;
}

// A source path has only lowercase names, digits, dots, and underscores between slashes, so it stays in its folder.
bool validSourcePath(std::string_view path)
{
    if (path.empty() || path.front() == '/' || path.back() == '/' || path.find("..") != std::string_view::npos)
        return false;
    return std::all_of(path.begin(), path.end(), [](const char part) {
        return std::isalnum(static_cast<unsigned char>(part)) || part == '_' || part == '.' || part == '/';
    });
}

std::optional<RuntimePins> parsePins(const std::filesystem::path& path, bool notes = false)
{
    std::error_code error;
    const auto bytes = std::filesystem::file_size(path, error);
    if (error || bytes == 0 || bytes > kMaximumManifestBytes)
        return std::nullopt;
    std::ifstream stream(path, std::ios::binary);
    std::string content((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    if (! stream.good() && ! stream.eof())
        return std::nullopt;
    const auto json = juce::JSON::parse(juce::String::fromUTF8(content.data(), static_cast<int>(content.size())));
    if (static_cast<int>(json.getProperty("schemaVersion", 0)) != 1)
        return std::nullopt;
    RuntimePins pins;
    pins.id = text(json, "id");
    pins.text = std::move(content);
    const auto pin = [&pins](const juce::var& value, std::string version, std::string fileName) {
        return PrismModelPin { pins.id, std::move(version), std::move(fileName), text(value, "url"),
                               lower(text(value, "sha256")), size(value) };
    };
    const auto checkpoint = json.getProperty("checkpoint", {});
    pins.checkpoint = pin(checkpoint, "checkpoint", text(checkpoint, "fileName"));
#ifdef _WIN32
    // An x64 Solstice process on ARM64 still needs the native CPU worker.
    USHORT processMachine = 0, nativeMachine = 0;
    const bool arm = notes && IsWow64Process2(GetCurrentProcess(), &processMachine, &nativeMachine)
        && nativeMachine == IMAGE_FILE_MACHINE_ARM64;
#else
    const bool arm = false;
#endif
    const auto native = arm ? json.getProperty("arm64", {}) : json;
    if (notes && pins.id != "muscriptor-small-cpu-x64-1")
        return std::nullopt;
    if (arm)
        pins.id = "muscriptor-small-cpu-arm64-1";
    const auto python = native.getProperty("python", {});
    pins.python = pin(python, "python", text(python, "fileName"));
    const auto packages = [&](const juce::var& platform, bool common) {
        const auto* wheels = platform["wheels"].getArray();
        if (!wheels)
            return;
        for (const auto& wheel : *wheels) {
            auto value = pin(wheel, "wheels", text(wheel, "fileName"));
            if (common && value.fileName.find("win_amd64") != std::string::npos)
                continue;
            value.packageName = text(wheel, "name");
            pins.wheels.push_back(std::move(value));
        }
    };
    packages(json, arm);
    if (arm)
        packages(native, false);
    const auto base = text(json, "sourceBaseUrl");
    if (const auto* sources = json.getProperty("sourceFiles", {}).getArray()) {
        for (const auto& source : *sources) {
            const auto relative = text(source, "path");
            if (! validSourcePath(relative))
                return std::nullopt;
            auto leaf = relative;
            std::replace(leaf.begin(), leaf.end(), '/', '_');
            auto value = pin(source, "source", leaf);
            value.url = base + relative;
            pins.sources.emplace_back(relative, std::move(value));
        }
    }
    const auto valid = [](const PrismModelPin& value) {
        return value.sha256.size() == 64 && value.sizeBytes > 0 && value.url.rfind("https://", 0) == 0
            && ! value.fileName.empty();
    };
    if (pins.id.empty() || pins.wheels.empty()
        || (!notes && (pins.sources.empty() || !valid(pins.checkpoint)))
        || ! valid(pins.python)
        || ! std::all_of(pins.wheels.begin(), pins.wheels.end(), valid)
        || ! std::all_of(pins.sources.begin(), pins.sources.end(), [&](const auto& item) { return valid(item.second); }))
        return std::nullopt;
    return pins;
}

std::filesystem::path runtimeFolder(const PrismCache& cache, const RuntimePins& pins)
{
    return cache.path(std::filesystem::path(pins.checkpoint.fileName.empty() ? "models" : "deformer") / pins.id);
}

std::string withoutWheelUrls(std::string_view text)
{
    const auto json = juce::JSON::parse(juce::String::fromUTF8(text.data(), static_cast<int>(text.size())));
    if (! json.isObject() || ! json.getProperty("wheels", {}).isArray())
        return {};
    auto wheels = json.getProperty("wheels", {});
    for (auto& wheel : *wheels.getArray())
        if (auto* object = wheel.getDynamicObject())
            object->removeProperty("url");
    return juce::JSON::toString(json, false).toStdString();
}

// active.json names the installed folder on its first line and holds the manifest bytes after it. On ARM64 Windows,
// the x64 translation cache can hold an x64 file that ran for minutes, so each install gets a new folder and the old
// folder is removed later.
std::filesystem::path activeRuntime(const std::filesystem::path& folder, const RuntimePins& pins)
{
    std::ifstream stream(folder / "active.json", std::ios::binary);
    const std::string marker((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    const auto line = marker.find('\n');
    if (line == std::string::npos)
        return {};
    const std::string_view installed(marker.data() + line + 1, marker.size() - line - 1);
    if (installed != std::string_view(pins.text)) {
        // A new wheel host does not change unpacked files; every other manifest field still invalidates the runtime.
        const auto old = withoutWheelUrls(installed);
        if (old.empty() || old != withoutWheelUrls(pins.text))
            return {};
    }
    const auto name = marker.substr(0, line);
    if (name.empty() || name.find_first_not_of("0123456789abcdef") != std::string::npos)
        return {};
    std::error_code error;
    const auto runtime = folder / name;
#ifdef _WIN32
    return std::filesystem::is_regular_file(runtime / "python" / "python.exe", error) ? runtime : std::filesystem::path();
#else
    return std::filesystem::is_regular_file(runtime / "python" / "python3", error) ? runtime : std::filesystem::path();
#endif
}

PrismSeparationResult installFailure(PrismModelInstallResult result, const PrismModelPin& pin, const std::string& model)
{
    switch (result.status) {
    case PrismModelInstallStatus::Cancelled:
        return failure(PrismSeparationStatus::Cancelled);
    case PrismModelInstallStatus::HashMismatch:
        return failure(PrismSeparationStatus::ModelHashMismatch, "A " + model + " download does not match its pinned hash.");
    case PrismModelInstallStatus::InvalidPin:
        return failure(PrismSeparationStatus::InvalidManifest, "The " + model + " runtime manifest is invalid.");
    case PrismModelInstallStatus::Unavailable:
        return failure(PrismSeparationStatus::ModelUnavailable,
                       model + " needs " + pin.fileName + ". " + result.error);
    default:
        return failure(PrismSeparationStatus::IoError, result.error);
    }
}

// Inference needs no C++ headers and no package tests. They also have the deepest paths, and a long Windows user
// name can push them past the 260-character path limit.
// Returns an empty string when the archive unpacks, or the reason.
std::string unzip(const std::filesystem::path& archive, const std::filesystem::path& folder,
                  const std::function<bool()>& cancellation)
{
    juce::ZipFile zip(juce::File(archive.wstring().c_str()));
    const juce::File target(win::extendedPath(folder, true).wstring().c_str());
    for (int index = 0; index < zip.getNumEntries(); ++index) {
        if (cancelled(cancellation))
            return "Cancelled";
        const auto name = zip.getEntry(index)->filename;
        // SciPy imports numpy.testing, which imports this module at startup.
        if (name.startsWith("torch/include/") || (name.contains("/tests/") && name != "numpy/_core/tests/_natype.py"))
            continue;
        if (const auto result = zip.uncompressEntry(index, target, true); result.failed())
            return name.toStdString() + ": " + result.getErrorMessage().toStdString();
    }
    return zip.getNumEntries() > 0 ? std::string() : archive.filename().u8string() + " is empty.";
}

win::ProcessResult run(const PrismProcessRunner& runner, const win::ProcessRequest& request,
                       const std::function<bool()>& cancellation)
{
    return runner ? runner(request, cancellation) : win::runProcess(request, cancellation);
}

std::string lastLines(const std::string& value)
{
    constexpr std::size_t kTail = 600;
    auto tail = value.size() > kTail ? value.substr(value.size() - kTail) : value;
    while (! tail.empty() && std::isspace(static_cast<unsigned char>(tail.back())))
        tail.pop_back();
    return tail;
}

std::filesystem::path python(const std::filesystem::path& runtime)
{
#ifdef _WIN32
    return runtime / "python" / "python.exe";
#else
    return runtime / "python" / "python3";
#endif
}

#ifndef _WIN32
std::filesystem::path findLinuxPython()
{
    auto usable = [](const std::filesystem::path& candidate) {
        return !candidate.empty() && ::access(candidate.c_str(), X_OK) == 0;
    };
    if (const char* envPy = std::getenv("SOLSTICE_PRISM_PYTHON"); envPy != nullptr && *envPy != '\0') {
        std::filesystem::path candidate(envPy);
        if (usable(candidate))
            return candidate;
    }
    if (const char* home = std::getenv("HOME"); home != nullptr && *home != '\0') {
        for (const char* rel : { "miniconda3/bin/python3", "anaconda3/bin/python3" }) {
            std::filesystem::path candidate = std::filesystem::path(home) / rel;
            if (usable(candidate))
                return candidate;
        }
    }
    for (const char* abs : { "/usr/bin/python3", "/usr/local/bin/python3" }) {
        std::filesystem::path candidate(abs);
        if (usable(candidate))
            return candidate;
    }
    return {};
}

std::string shellQuote(const std::string& text)
{
    std::string out = "'";
    for (char ch : text) {
        if (ch == '\'')
            out += "'\\''";
        else
            out.push_back(ch);
    }
    out.push_back('\'');
    return out;
}

std::uint64_t linuxAvailableMemoryBytes()
{
#ifdef __APPLE__
    mach_port_t host = mach_host_self();
    vm_size_t pageSize = 0;
    if (host_page_size(host, &pageSize) == KERN_SUCCESS && pageSize > 0) {
        vm_statistics64_data_t vmStats {};
        mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
        if (host_statistics64(host, HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&vmStats), &count) == KERN_SUCCESS) {
            const std::uint64_t availablePages = static_cast<std::uint64_t>(vmStats.free_count)
                + static_cast<std::uint64_t>(vmStats.inactive_count);
            return availablePages * static_cast<std::uint64_t>(pageSize);
        }
    }
    std::uint64_t memSize = 0;
    std::size_t size = sizeof(memSize);
    if (::sysctlbyname("hw.memsize", &memSize, &size, nullptr, 0) == 0)
        return memSize;
    return 0;
#else
    std::ifstream meminfo("/proc/meminfo");
    std::string key;
    std::uint64_t value = 0;
    std::string unit;
    while (meminfo >> key >> value >> unit) {
        if (key == "MemAvailable:")
            return value * 1024ULL;
    }
    return 0;
#endif
}
#endif

} // namespace

std::string prismDeFormerModelId(const std::filesystem::path& manifestPath)
{
    const auto pins = parsePins(manifestPath);
    return pins ? pins->checkpoint.sha256 : std::string();
}

std::uint64_t prismDeFormerWindowStart(std::uint64_t frames, std::uint64_t clipStart, std::uint64_t clipEnd) noexcept
{
    if (frames <= prismDeFormerWindowFrames)
        return 0;
    const auto center = clipStart + (clipEnd - clipStart) / 2;
    const auto half = prismDeFormerWindowFrames / 2;
    const auto start = center > half ? center - half : 0;
    return std::min(start, frames - prismDeFormerWindowFrames);
}

bool placePrismDeFormerStems(const float* stems, std::uint64_t windowFrames, std::uint64_t windowStart,
                             std::uint64_t frames, std::vector<juce::AudioBuffer<float>>& output)
{
    if (stems == nullptr || windowFrames == 0 || windowStart + windowFrames > frames
        || frames > static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
        return false;
    output.resize(kDeFormerStems);
    for (auto& stem : output) {
        stem.setSize(2, static_cast<int>(frames));
        stem.clear();
    }
    for (std::size_t stem = 0; stem < kDeFormerStems; ++stem) {
        for (int channel = 0; channel < 2; ++channel) {
            const auto* source = stems + (stem * 2 + static_cast<std::size_t>(channel)) * windowFrames;
            if (! std::all_of(source, source + windowFrames, [](const float sample) { return std::isfinite(sample); }))
                return false;
            output[stem].copyFrom(channel, static_cast<int>(windowStart), source, static_cast<int>(windowFrames));
        }
    }
    return true;
}

static PrismSeparationResult installRuntime(
    PrismCache& cache,
    const std::filesystem::path& manifestPath,
    const std::function<bool()>& cancellation,
    PrismModelDownload download,
    PrismProcessRunner runner,
    const PrismProgress& progress,
    bool notes)
{
    if (cancelled(cancellation))
        return failure(PrismSeparationStatus::Cancelled);
    const auto pins = parsePins(manifestPath, notes);
    const std::string model = notes ? "MuScriptor" : "DeFormer";
    if (! pins || cache.root().empty())
        return failure(PrismSeparationStatus::InvalidManifest, "The " + model + " runtime manifest is invalid.");
    const auto folder = runtimeFolder(cache, *pins);
    if (const auto runtime = activeRuntime(folder, *pins); ! runtime.empty())
        return { PrismSeparationStatus::Ready, {}, runtime, {} };
    if (download == PrismModelDownload::Refused)
        return failure(PrismSeparationStatus::ModelUnavailable,
                       model + " is not in the cache, and the download is refused.");

#ifndef _WIN32
    const auto systemPython = findLinuxPython();
    if (systemPython.empty())
        return failure(PrismSeparationStatus::ModelUnavailable,
                       "Set SOLSTICE_PRISM_PYTHON to a Python 3 executable with torch, numpy, scipy, safetensors, einops, mido, yaml, and huggingface_hub.");

    std::vector<std::filesystem::path> archivePaths;
    if (notes) {
        for (const auto& pin : pins->wheels) {
            if (pin.fileName != "muscriptor.zip")
                continue;
            auto installed = ensurePrismModel(cache, pin, cancellation, download, {}, progress,
                                              model + " " + pin.fileName);
            if (installed.status != PrismModelInstallStatus::Ready)
                return installFailure(std::move(installed), pin, model);
            archivePaths.push_back(installed.path);
        }
        if (archivePaths.empty())
            return failure(PrismSeparationStatus::InvalidManifest,
                           "The MuScriptor runtime manifest is missing muscriptor.zip.");
    }

    std::vector<std::pair<std::string, std::filesystem::path>> sources;
    for (const auto& [relative, pin] : pins->sources) {
        auto installed = ensurePrismModel(cache, pin, cancellation, download, {}, progress,
                                          model + " " + pin.fileName);
        if (installed.status != PrismModelInstallStatus::Ready)
            return installFailure(std::move(installed), pin, model);
        sources.emplace_back(relative, installed.path);
    }
    if (!notes) {
        auto installed = ensurePrismModel(cache, pins->checkpoint, cancellation, download, {}, progress, model);
        if (installed.status != PrismModelInstallStatus::Ready)
            return installFailure(std::move(installed), pins->checkpoint, model);
    }
    if (progress)
        progress({ "Installing " + model });

    std::error_code error;
    const auto name = juce::Uuid().toString().substring(0, 8).toStdString();
    const auto staging = folder / name;
    const auto sitePackages = staging / "site-packages";
    const auto sourceDir = staging / "source";
    std::filesystem::create_directories(staging / "python", error);
    std::filesystem::create_directories(sitePackages, error);
    std::filesystem::create_directories(sourceDir, error);
    if (error)
        return failure(PrismSeparationStatus::IoError, "The " + model + " staging folder cannot be created.");
    const auto stagingFailure = [&](std::string message) {
        std::error_code ignored;
        std::filesystem::remove_all(staging, ignored);
        if (cancelled(cancellation))
            return failure(PrismSeparationStatus::Cancelled);
        return failure(PrismSeparationStatus::IoError, std::move(message));
    };
    if (notes) {
        if (const auto unpacked = unzip(archivePaths.front(), sitePackages, cancellation); !unpacked.empty())
            return stagingFailure("The MuScriptor source archive cannot be unpacked. " + unpacked);
        const auto extracted = sitePackages / "muscriptor-7f213afecf23bd6a1b8672aa223690ee9807cefb";
        std::filesystem::rename(extracted / "muscriptor", sitePackages / "muscriptor", error);
        if (error)
            return stagingFailure("The MuScriptor source files cannot be installed.");
        std::filesystem::remove_all(extracted, error);
    }
    for (const auto& [relative, path] : sources) {
        const auto target = sourceDir / std::filesystem::u8path(relative);
        std::filesystem::create_directories(target.parent_path(), error);
        if (error || !std::filesystem::copy_file(path, target, std::filesystem::copy_options::overwrite_existing, error))
            return stagingFailure("The DeFormer source files cannot be copied.");
    }
    const auto wrapper = staging / "python" / "python3";
    {
        std::ofstream script(wrapper, std::ios::binary | std::ios::trunc);
        const std::string pyPath = sitePackages.string() + ":" + sourceDir.string();
        script << "#!/bin/sh\n"
               << "export PYTHONPATH=" << shellQuote(pyPath) << "${PYTHONPATH:+:$PYTHONPATH}\n"
               << "exec " << shellQuote(systemPython.string()) << " \"$@\"\n";
        if (!script.good())
            return stagingFailure("The " + model + " Python wrapper cannot be written.");
    }
    if (::chmod(wrapper.c_str(), 0755) != 0)
        return stagingFailure("The " + model + " Python wrapper cannot be marked executable.");

    win::ProcessRequest smoke;
    smoke.executable = wrapper;
    smoke.arguments = { L"-B", L"-c", notes ? L"from muscriptor import TranscriptionModel; import scipy.signal"
                                            : L"import torch, numpy, deformer" };
    smoke.timeout = std::chrono::minutes(5);
    const auto started = run(runner, smoke, cancellation);
    if (started.status == win::ProcessStatus::Cancelled) {
        stagingFailure({});
        return failure(PrismSeparationStatus::Cancelled);
    }
    if (started.status != win::ProcessStatus::Completed || started.exitCode != 0) {
        std::error_code ignored;
        std::filesystem::remove_all(staging, ignored);
        return failure(PrismSeparationStatus::RuntimeError,
                       "The " + model + " Python runtime does not start. " + lastLines(started.errorOutput));
    }
    {
        std::ofstream marker(folder / "active.json.partial", std::ios::binary | std::ios::trunc);
        marker << name << '\n' << pins->text;
        if (!marker.good())
            return stagingFailure("The " + model + " runtime marker cannot be written.");
    }
    std::filesystem::rename(folder / "active.json.partial", folder / "active.json", error);
    if (error)
        return stagingFailure("The " + model + " runtime cannot be activated. " + error.message());
    for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
        if (entry.is_directory() && entry.path().filename() != name
            && (!notes || std::filesystem::is_regular_file(entry.path() / "python" / "python3", error))) {
            std::error_code ignored;
            std::filesystem::remove_all(entry.path(), ignored);
        }
    }
    for (const auto& archive : archivePaths)
        std::filesystem::remove(archive, error);
    return { PrismSeparationStatus::Ready, {}, staging, {} };
#else
    std::vector<PrismModelPin> archives { pins->python };
    archives.insert(archives.end(), pins->wheels.begin(), pins->wheels.end());
    const auto fetch = [&](const PrismModelPin& pin) {
        const auto item = pin.version == "checkpoint" ? model
            : model + " " + (pin.packageName.empty() ? pin.fileName : pin.packageName);
        return ensurePrismModel(cache, pin, cancellation, download, {}, progress, item);
    };
    std::vector<std::filesystem::path> archivePaths;
    for (const auto& pin : archives) {
        auto installed = fetch(pin);
        if (installed.status != PrismModelInstallStatus::Ready)
            return installFailure(std::move(installed), pin, model);
        archivePaths.push_back(installed.path);
    }
    std::vector<std::pair<std::string, std::filesystem::path>> sources;
    for (const auto& [relative, pin] : pins->sources) {
        auto installed = fetch(pin);
        if (installed.status != PrismModelInstallStatus::Ready)
            return installFailure(std::move(installed), pin, model);
        sources.emplace_back(relative, installed.path);
    }
    if (!notes) {
        if (auto installed = fetch(pins->checkpoint); installed.status != PrismModelInstallStatus::Ready)
            return installFailure(std::move(installed), pins->checkpoint, model);
    }
    if (progress)
        progress({ "Installing " + model });

    std::error_code error;
    // A short name keeps the deepest package path below the Windows path limit.
    const auto name = juce::Uuid().toString().substring(0, 8).toStdString();
    const auto staging = folder / name;
    const auto sitePackages = staging / "python" / "Lib" / "site-packages";
    std::filesystem::create_directories(sitePackages, error);
    if (error)
        return failure(PrismSeparationStatus::IoError, "The " + model + " staging folder cannot be created.");
    const auto stagingFailure = [&](std::string message) {
        std::error_code ignored;
        std::filesystem::remove_all(win::extendedPath(staging, true), ignored);
        if (cancelled(cancellation))
            return failure(PrismSeparationStatus::Cancelled);
        return failure(PrismSeparationStatus::IoError, std::move(message));
    };
    if (const auto unpacked = unzip(archivePaths.front(), staging / "python", cancellation); ! unpacked.empty())
        return stagingFailure("The " + model + " Python runtime cannot be unpacked. " + unpacked);
    for (std::size_t index = 1; index < archivePaths.size(); ++index) {
        if (cancelled(cancellation)) {
            stagingFailure({});
            return failure(PrismSeparationStatus::Cancelled);
        }
        if (const auto unpacked = unzip(archivePaths[index], sitePackages, cancellation); ! unpacked.empty())
            return stagingFailure("A " + model + " Python package cannot be unpacked. " + unpacked);
    }
    for (const auto& [relative, path] : sources) {
        const auto target = staging / "source" / std::filesystem::u8path(relative);
        std::filesystem::create_directories(target.parent_path(), error);
        if (error || ! std::filesystem::copy_file(path, target, std::filesystem::copy_options::overwrite_existing, error))
            return stagingFailure("The DeFormer source files cannot be copied.");
    }
    if (notes) {
        const auto source = sitePackages / "muscriptor-7f213afecf23bd6a1b8672aa223690ee9807cefb";
        std::filesystem::rename(source / "muscriptor", sitePackages / "muscriptor", error);
        if (error)
            return stagingFailure("The MuScriptor source files cannot be installed.");
        std::filesystem::remove_all(source, error);
    }
    // The embedded Python reads its module path only from this file, so another Python installation cannot change it.
    std::filesystem::path pth;
    for (const auto& entry : std::filesystem::directory_iterator(staging / "python", error)) {
        if (entry.path().extension() == "._pth")
            pth = entry.path();
    }
    if (pth.empty())
        return stagingFailure("The " + model + " Python runtime has no module path file.");
    {
        std::ofstream file(pth, std::ios::binary | std::ios::trunc);
        file << pth.stem().string() << ".zip\r\n.\r\nLib\\site-packages\r\n..\\source\r\n";
        if (! file.good())
            return stagingFailure("The " + model + " module path file cannot be written.");
    }

    win::ProcessRequest smoke;
    smoke.executable = python(staging);
    smoke.arguments = { L"-I", L"-B", L"-c", notes ? L"from muscriptor import TranscriptionModel; import scipy.signal"
                                                   : L"import torch, numpy, deformer" };
    smoke.timeout = std::chrono::minutes(5);
    const auto started = run(runner, smoke, cancellation);
    if (started.status == win::ProcessStatus::Cancelled) {
        stagingFailure({});
        return failure(PrismSeparationStatus::Cancelled);
    }
    if (started.status != win::ProcessStatus::Completed || started.exitCode != 0) {
        std::error_code ignored;
        std::filesystem::remove_all(win::extendedPath(staging, true), ignored);
        return failure(PrismSeparationStatus::RuntimeError,
                       "The " + model + " Python runtime does not start. " + lastLines(started.errorOutput));
    }

    {
        std::ofstream marker(folder / "active.json.partial", std::ios::binary | std::ios::trunc);
        marker << name << '\n' << pins->text;
        if (! marker.good())
            return stagingFailure("The " + model + " runtime marker cannot be written.");
    }
    std::filesystem::rename(folder / "active.json.partial", folder / "active.json", error);
    if (error)
        return stagingFailure("The " + model + " runtime cannot be activated. " + error.message());
    // An older install stays until no process holds its files.
    for (const auto& entry : std::filesystem::directory_iterator(folder, error))
        if (entry.is_directory() && entry.path().filename() != name
            && (!notes || std::filesystem::is_regular_file(entry.path() / "python" / "python.exe", error))) {
            std::error_code ignored;
            std::filesystem::remove_all(win::extendedPath(entry.path(), true), ignored);
        }
    // The runtime now holds the unpacked files, so the archives only use disk space.
    for (const auto& archive : archivePaths)
        std::filesystem::remove(archive, error);
    return { PrismSeparationStatus::Ready, {}, staging, {} };
#endif
}

PrismSeparationResult ensurePrismDeFormerRuntime(
    PrismCache& cache, const std::filesystem::path& manifestPath, const std::function<bool()>& cancellation,
    PrismModelDownload download, PrismProcessRunner runner, const PrismProgress& progress)
{
    return installRuntime(cache, manifestPath, cancellation, download, std::move(runner), progress, false);
}

PrismSeparationResult ensurePrismNoteRuntime(
    PrismCache& cache, const std::filesystem::path& manifestPath,
    const std::function<bool()>& cancellation, PrismModelDownload download, const PrismProgress& progress)
{
    return installRuntime(cache, manifestPath, cancellation, download, {}, progress, true);
}

PrismSeparationResult separatePrismClipWithDeFormer(
    PrismCache& cache,
    const std::filesystem::path& manifestPath,
    const std::filesystem::path& workerScript,
    std::string_view sourceId,
    PrismSeparationClip clip,
    const std::function<bool()>& cancellation,
    PrismModelDownload download,
    PrismProcessRunner runner,
    const PrismProgress& progress)
{
    const auto pins = parsePins(manifestPath);
    if (! pins)
        return failure(PrismSeparationStatus::InvalidManifest, "The DeFormer runtime manifest is invalid.");
    const auto prepare = [&](const std::function<bool()>& cancel) {
        return ensurePrismDeFormerRuntime(cache, manifestPath, cancel, download, runner, progress);
    };
    const auto infer = [&](const std::filesystem::path& runtime, const PrismSeparationInput& input,
                           std::vector<juce::AudioBuffer<float>>& stems,
                           const std::function<bool()>& cancel) -> PrismSeparationResult {
        // A test runner starts no process, so the test needs no free memory.
        if (! runner) {
#ifdef _WIN32
            MEMORYSTATUSEX memory {};
            memory.dwLength = sizeof(memory);
            if (GlobalMemoryStatusEx(&memory) && memory.ullAvailPhys < kRequiredAvailableMemory)
                return failure(PrismSeparationStatus::RuntimeError,
                               "DeFormer needs 18 GB of free memory, and this computer has "
                                   + std::to_string(memory.ullAvailPhys / kGiB)
                                   + " GB free. Close other apps or use HTDemucs.");
#else
            const auto available = linuxAvailableMemoryBytes();
            if (available > 0 && available < kRequiredAvailableMemory)
                return failure(PrismSeparationStatus::RuntimeError,
                               "DeFormer needs 18 GB of free memory, and this computer has "
                                   + std::to_string(available / kGiB)
                                   + " GB free. Close other apps or use HTDemucs.");
#endif
        }
        const auto frames = static_cast<std::uint64_t>(input.audio.getNumSamples());
        const auto start = prismDeFormerWindowStart(frames, input.clipStartFrame, input.clipEndFrame);
        const auto length = std::min(frames, prismDeFormerWindowFrames);

        auto work = cache.path(std::filesystem::path("staging") / ("deformer-" + juce::Uuid().toString().toStdString()));
        std::error_code error;
        std::filesystem::create_directories(work, error);
        if (error)
            return failure(PrismSeparationStatus::IoError, "The DeFormer work folder cannot be created.");
        struct RemoveOnExit {
            std::filesystem::path path;
            ~RemoveOnExit() { std::error_code ignored; std::filesystem::remove_all(path, ignored); }
        } cleanup { work };
        {
            std::ofstream file(work / "input.f32", std::ios::binary | std::ios::trunc);
            for (int channel = 0; channel < 2; ++channel)
                file.write(reinterpret_cast<const char*>(input.audio.getReadPointer(channel, static_cast<int>(start))),
                           static_cast<std::streamsize>(length * sizeof(float)));
            if (! file.good())
                return failure(PrismSeparationStatus::IoError, "The DeFormer input cannot be written.");
        }

        win::ProcessRequest request;
        request.executable = python(runtime);
        request.arguments = {
#ifdef _WIN32
            L"-I",
#endif
            L"-B", workerScript.wstring(),
            L"--checkpoint", cache.path(std::filesystem::path("models") / pins->checkpoint.id / pins->checkpoint.version
                                        / pins->checkpoint.fileName).wstring(),
            L"--input", (work / "input.f32").wstring(),
            L"--frames", std::to_wstring(length),
            L"--output", (work / "output.f32").wstring(),
            L"--progress", (work / "progress.txt").wstring(),
            L"--threads", std::to_wstring(std::max(1u, std::thread::hardware_concurrency()) > 2
                                              ? std::thread::hardware_concurrency() - 2 : 1u)
        };
        request.timeout = std::chrono::hours(2);
        request.maximumOutputBytes = 64 * 1024;
        request.belowNormalPriority = true;
        request.memoryLimitBytes = kMemoryLimit;
        if (progress)
            progress({ "Separating with DeFormer" });
        // runProcess polls the cancellation between its waits, so the same poll reads the progress of the worker.
        double reported = 0.0;
        auto nextRead = std::chrono::steady_clock::now();
        const auto poll = [&]() {
            // runProcess polls every 10 ms. One read each second is enough for a job that takes minutes.
            if (progress && std::chrono::steady_clock::now() >= nextRead) {
                nextRead = std::chrono::steady_clock::now() + std::chrono::seconds(1);
                std::ifstream file(work / "progress.txt");
                double fraction = -1.0;
                if (file >> fraction && std::isfinite(fraction) && fraction > reported && fraction <= 1.0) {
                    reported = fraction;
                    progress({ "Separating with DeFormer", fraction });
                }
            }
            return cancelled(cancel);
        };
        const auto result = run(runner, request, poll);
        if (result.status == win::ProcessStatus::Cancelled || cancelled(cancel))
            return failure(PrismSeparationStatus::Cancelled);
        if (result.status == win::ProcessStatus::TimedOut)
            return failure(PrismSeparationStatus::RuntimeError, "DeFormer did not finish in two hours.");
        if (result.status != win::ProcessStatus::Completed)
            return failure(PrismSeparationStatus::RuntimeError, "DeFormer cannot start. " + result.error);
        if (result.exitCode == 0xC0000005U)
            return failure(PrismSeparationStatus::RuntimeError, "DeFormer stopped with a crash in PyTorch.");
        if (result.exitCode != 0)
            return failure(PrismSeparationStatus::RuntimeError,
                           "DeFormer stopped with an error. " + lastLines(result.errorOutput));

        const auto expected = kDeFormerStems * 2 * length;
        std::vector<float> samples(expected);
        std::ifstream file(work / "output.f32", std::ios::binary);
        file.read(reinterpret_cast<char*>(samples.data()), static_cast<std::streamsize>(expected * sizeof(float)));
        if (! file || file.peek() != std::char_traits<char>::eof()
            || ! placePrismDeFormerStems(samples.data(), length, start, frames, stems))
            return failure(PrismSeparationStatus::RuntimeError, "DeFormer returned stems of an unexpected size.");
        if (progress)
            progress({ "Separating with DeFormer", 1.0 });
        return { PrismSeparationStatus::Ready, {}, {}, {} };
    };
    const std::vector<std::string> stemIds(prismDeFormerStemIds.begin(), prismDeFormerStemIds.end());
    return separatePrismClipWith(cache, pins->checkpoint.sha256, stemIds, sourceId, clip, prepare, infer, cancellation);
}

} // namespace solstice::app
