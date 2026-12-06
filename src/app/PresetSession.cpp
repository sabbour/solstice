#include "PresetSession.h"

#include "Win.h"

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace solstice::app
{
namespace
{

constexpr const char* supportedVersion = "2.0.11";

PresetSessionResult failure(std::string error)
{
    return { false, std::move(error), {} };
}

PresetSessionResult diagnosticsFailure(std::vector<preset::Diagnostic> diagnostics)
{
    return { false, "The preset operation failed.", std::move(diagnostics) };
}

bool hasDiagnostic(const std::vector<preset::Diagnostic>& diagnostics, const char* code)
{
    return std::any_of(diagnostics.begin(), diagnostics.end(), [code](const auto& item) {
        return item.code == code;
    });
}

std::filesystem::path defaultFactoryRoot()
{
    const auto folder = win::knownFolder(win::KnownFolder::PublicDocuments);
    if (!folder.status.ok)
        return {};
    return folder.path / "ROLI" / "Equator2" / "Factory Library";
}

std::filesystem::path resolvedExistingPath(const std::filesystem::path& path)
{
    std::filesystem::path absolute = std::filesystem::absolute(path);
    const auto parent = win::resolveFinalPath(absolute.parent_path());
    return parent.status.ok ? parent.path / absolute.filename() : absolute;
}

std::filesystem::path resolvedFactoryRoot(const std::filesystem::path& root)
{
    if (root.empty())
        return {};
    const auto result = win::resolveFinalPath(std::filesystem::absolute(root));
    return result.status.ok ? result.path : std::filesystem::absolute(root);
}

bool equalPathPart(const std::filesystem::path::string_type& left,
                   const std::filesystem::path::string_type& right)
{
    if (left.size() != right.size())
        return false;
    return std::equal(left.begin(), left.end(), right.begin(), [](auto a, auto b) {
        return std::towupper(a) == std::towupper(b);
    });
}

bool within(const std::filesystem::path& root, const std::filesystem::path& path)
{
    if (root.empty())
        return false;
    auto rootPart = root.begin();
    auto pathPart = path.begin();
    for (; rootPart != root.end(); ++rootPart, ++pathPart)
    {
        if (pathPart == path.end() || !equalPathPart(rootPart->native(), pathPart->native()))
            return false;
    }
    return true;
}

std::optional<std::vector<std::byte>> documentBytes(
    const std::shared_ptr<const preset::PresetDocument>& document)
{
    const std::string& text = *document->bytes();
    std::vector<std::byte> bytes(text.size());
    std::transform(text.begin(), text.end(), bytes.begin(), [](char value) {
        return static_cast<std::byte>(static_cast<unsigned char>(value));
    });
    return bytes;
}

struct WritableDestination
{
    std::filesystem::path path;
    PresetSessionResult error;
};

WritableDestination resolveDestination(
    const std::filesystem::path& destination, const std::filesystem::path& factoryRoot)
{
    std::error_code error;
    const auto absolute = std::filesystem::absolute(destination, error);
    if (error || absolute.empty() || absolute.filename().empty())
        return { {}, failure("The destination path is invalid.") };

    const auto parent = win::resolveFinalPath(absolute.parent_path());
    if (!parent.status.ok)
        return { {}, failure(parent.status.message) };
    const auto finalPath = parent.path / absolute.filename();
    if (within(resolvedFactoryRoot(factoryRoot), finalPath))
        return { {}, failure("The Factory Library is read-only.") };
    return { finalPath, { true, {}, {} } };
}

PresetSessionResult publish(
    const std::filesystem::path& destination,
    const std::shared_ptr<const preset::PresetDocument>& document,
    bool replaceExisting)
{
    const auto bytes = documentBytes(document);
    if (!bytes)
        return failure("The preset bytes are unavailable.");

    if (!replaceExisting)
    {
        const auto temp = win::writeTempFile(destination, *bytes);
        if (!temp.status.ok)
            return failure(temp.status.message);
        const auto status = win::publishNewFile(temp.path, destination);
        if (!status.ok)
        {
            win::removeCreatedTemp(temp.path);
            return failure(status.message);
        }
        return { true, {}, {} };
    }

    const auto status = win::writeFileDurable(destination, *bytes);
    return status.ok ? PresetSessionResult { true, {}, {} } : failure(status.message);
}

bool validForOpen(const preset::ParseResult& parsed)
{
    if (parsed.valid())
        return true;
    const auto& diagnostics = parsed.diagnostics();
    return parsed.document
        && parsed.document->version().value != supportedVersion
        && hasDiagnostic(diagnostics, "invalid-version")
        && !parsed.document->version().value.empty()
        && !hasDiagnostic(diagnostics, "missing-root")
        && !hasDiagnostic(diagnostics, "unbalanced-root")
        && !hasDiagnostic(diagnostics, "invalid-uuid");
}

preset::PlanResult blocked(const char* code, std::string message)
{
    return { {}, { { code, std::move(message), 0 } } };
}

} // namespace

PresetSession::PresetSession()
    : factoryRoot_(defaultFactoryRoot())
{
    loadInitialDocument();
}

PresetSession::PresetSession(std::filesystem::path factoryRoot)
    : factoryRoot_(std::move(factoryRoot))
{
    loadInitialDocument();
}

void PresetSession::loadInitialDocument()
{
    const auto bytes = preset::emitCanonical(preset::baseline(), preset::newPresetUuid());
    const auto parsed = preset::parse(bytes);
    if (!parsed.valid())
        throw std::runtime_error("The canonical preset did not parse.");
    document_ = parsed.document;
    savedBytes_ = bytes;
}

std::shared_ptr<const preset::PresetDocument> PresetSession::document() const
{
    return document_;
}

const std::optional<std::filesystem::path>& PresetSession::path() const
{
    return path_;
}

PresetSource PresetSession::source() const
{
    return source_;
}

std::uint64_t PresetSession::revision() const
{
    return revision_;
}

const std::optional<std::string>& PresetSession::savedBytes() const
{
    return savedBytes_;
}

bool PresetSession::unsaved() const
{
    return !savedBytes_ || *document_->bytes() != *savedBytes_;
}

bool PresetSession::editable() const
{
    return document_->version().value == supportedVersion && source_ != PresetSource::FactoryLibrary;
}

bool PresetSession::canSave() const
{
    return editable();
}

bool PresetSession::canSaveAs() const
{
    return document_->version().value == supportedVersion;
}

PresetSessionResult PresetSession::newDocument()
{
    const auto bytes = preset::emitCanonical(preset::baseline(), preset::newPresetUuid());
    const auto parsed = preset::parse(bytes);
    if (!parsed.valid())
        return diagnosticsFailure(parsed.document->diagnostics());
    document_ = parsed.document;
    path_.reset();
    source_ = PresetSource::Draft;
    savedBytes_.reset();
    ++revision_;
    return { true, {}, {} };
}

PresetSessionResult PresetSession::open(const std::filesystem::path& file)
{
    std::ifstream input(file, std::ios::binary);
    if (!input)
        return failure("The preset file did not open.");
    std::string bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    if (input.bad())
        return failure("The preset file did not read.");

    const auto parsed = preset::parse(std::move(bytes));
    if (!validForOpen(parsed))
        return diagnosticsFailure(parsed.diagnostics());

    const auto finalPath = resolvedExistingPath(file);
    document_ = parsed.document;
    path_ = finalPath;
    source_ = within(resolvedFactoryRoot(factoryRoot_), finalPath)
        ? PresetSource::FactoryLibrary
        : PresetSource::UserFile;
    savedBytes_ = *document_->bytes();
    ++revision_;
    return { true, {}, {} };
}

PresetSessionResult PresetSession::save()
{
    if (!path_)
        return failure("need-path");
    return save(*path_, true);
}

PresetSessionResult PresetSession::save(const std::filesystem::path& file, bool replaceExisting)
{
    if (!canSave())
        return failure("The current preset is read-only.");
    if (path_ && file != *path_)
        return failure("Save keeps the current path.");
    const auto destination = resolveDestination(file, factoryRoot_);
    if (!destination.error.ok)
        return destination.error;

    std::error_code error;
    const bool exists = std::filesystem::exists(destination.path, error);
    if (error)
        return failure(error.message());
    if (exists && !replaceExisting)
        return failure("The destination exists.");

    const auto result = publish(destination.path, document_, exists);
    if (!result.ok)
        return result;
    path_ = destination.path;
    source_ = PresetSource::UserFile;
    savedBytes_ = *document_->bytes();
    return result;
}

PresetSessionResult PresetSession::saveAs(const std::filesystem::path& file, bool replaceExisting)
{
    if (!canSaveAs())
        return failure("Save As is unavailable for this version.");
    const auto destination = resolveDestination(file, factoryRoot_);
    if (!destination.error.ok)
        return destination.error;
    if (path_ && within(*path_, destination.path) && within(destination.path, *path_))
        return failure("Save As needs a different path.");

    std::error_code error;
    const bool exists = std::filesystem::exists(destination.path, error);
    if (error)
        return failure(error.message());
    if (exists && !replaceExisting)
        return failure("The destination exists.");

    const auto plan = preset::planRootUuid(*document_, preset::newPresetUuid());
    if (!plan.valid())
        return diagnosticsFailure(plan.diagnostics);
    const auto copy = preset::apply(*document_, plan.plan);
    if (!copy.valid())
        return diagnosticsFailure(copy.diagnostics);

    const auto result = publish(destination.path, copy.document, exists);
    if (!result.ok)
        return result;
    document_ = copy.document;
    path_ = destination.path;
    source_ = PresetSource::UserFile;
    savedBytes_ = *document_->bytes();
    ++revision_;
    return result;
}

preset::PlanResult PresetSession::planParamValue(
    std::uint64_t revision, const std::string& id, std::string replacement) const
{
    if (revision != revision_)
        return blocked("stale-revision", "The edit belongs to another document.");
    if (!editable())
        return blocked("read-only", "The current preset is read-only.");
    return preset::planParamValue(*document_, id, std::move(replacement));
}

PresetSessionResult PresetSession::applyEdit(std::uint64_t revision, const preset::EditPlan& plan)
{
    if (revision != revision_)
        return diagnosticsFailure({ { "stale-revision", "The edit belongs to another document.", revision } });
    if (!editable())
        return failure("The current preset is read-only.");
    const auto applied = preset::apply(*document_, plan);
    if (!applied.valid())
        return diagnosticsFailure(applied.diagnostics);
    document_ = applied.document;
    return { true, {}, {} };
}

PresetSessionResult PresetSession::applyEdit(std::uint64_t revision, const preset::PlanResult& plan)
{
    if (!plan.valid())
        return diagnosticsFailure(plan.diagnostics);
    return applyEdit(revision, plan.plan);
}

} // namespace solstice::app
