#include "PresetSession.h"

#include "Win.h"

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace solstice::editor
{
namespace
{

std::string basename(const std::filesystem::path& file)
{
    return file.filename().u8string();
}

std::string accessName(const PresetAccess access)
{
    switch (access)
    {
    case PresetAccess::Editable: return "editable";
    case PresetAccess::PlayOnly: return "play-only";
    case PresetAccess::Unreadable: return "unreadable";
    }
    return "unknown";
}

std::vector<solstice::win::LogField> fileFields(
    const std::filesystem::path& file,
    const std::string& outcome)
{
    return {{ "basename", basename(file) }, { "outcome", outcome }};
}

void logFileResult(
    solstice::win::RuntimeLog* log,
    const char* event,
    const std::filesystem::path& file,
    const std::shared_ptr<const preset::PresetDocument>& document,
    const std::string& outcome)
{
    if (log == nullptr)
        return;
    auto fields = fileFields(file, outcome);
    if (document != nullptr)
    {
        fields.emplace_back("version", document->version().value);
        fields.emplace_back("access", accessName(presetAccess(*document)));
    }
    log->write(event, fields);
}

PresetSessionResult failure(std::string error)
{
    return { false, std::move(error), {} };
}

PresetSessionResult diagnosticsFailure(std::vector<preset::Diagnostic> diagnostics)
{
    return { false, "The preset operation failed.", std::move(diagnostics) };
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

std::filesystem::path resolvedDestinationParent(const std::filesystem::path& parent)
{
    auto existing = parent;
    std::vector<std::filesystem::path> missing;
    std::error_code existsError;
    while (!std::filesystem::exists(existing, existsError) && !existsError && !existing.empty())
    {
        missing.push_back(existing.filename());
        const auto next = existing.parent_path();
        if (next == existing)
            break;
        existing = next;
    }
    const auto resolved = win::resolveFinalPath(existing);
    if (!resolved.status.ok)
        return {};
    auto output = resolved.path;
    for (auto part = missing.rbegin(); part != missing.rend(); ++part)
        output /= *part;
    return output;
}

std::string readBytes(const std::filesystem::path& path, bool& ok)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
    {
        ok = false;
        return {};
    }
    std::string bytes((std::istreambuf_iterator<char>(input)),
                      std::istreambuf_iterator<char>());
    ok = !input.bad();
    return bytes;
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

bool samePath(const std::filesystem::path& left,
              const std::filesystem::path& right)
{
    const auto leftNormal = left.lexically_normal();
    const auto rightNormal = right.lexically_normal();
    auto leftPart = leftNormal.begin();
    auto rightPart = rightNormal.begin();
    for (; leftPart != leftNormal.end() && rightPart != rightNormal.end();
         ++leftPart, ++rightPart)
        if (!equalPathPart(leftPart->native(), rightPart->native()))
            return false;
    return leftPart == leftNormal.end()
        && rightPart == rightNormal.end();
}

std::vector<std::byte> textBytes(const std::string& text)
{
    std::vector<std::byte> bytes(text.size());
    std::transform(text.begin(), text.end(), bytes.begin(), [](char value) {
        return static_cast<std::byte>(static_cast<unsigned char>(value));
    });
    return bytes;
}

std::optional<std::vector<std::byte>> documentBytes(
    const std::shared_ptr<const preset::PresetDocument>& document)
{
    return textBytes(*document->bytes());
}

struct WritableDestination
{
    std::filesystem::path path;
    PresetSessionResult error;
};

WritableDestination resolveDestination(
    const std::filesystem::path& destination,
    const std::filesystem::path& factoryRoot,
    const std::optional<std::filesystem::path>& openFactoryFile = std::nullopt)
{
    std::error_code error;
    const auto absolute = std::filesystem::absolute(destination, error);
    if (error || absolute.empty() || absolute.filename().empty())
        return { {}, failure("The destination path is invalid.") };

    const auto parent = resolvedDestinationParent(absolute.parent_path());
    if (parent.empty())
        return { {}, failure("The destination folder did not resolve.") };
    const auto finalPath = parent / absolute.filename();
    // Save can replace the open factory preset. No operation adds a file to the Factory Library.
    const bool replacesOpenFactoryFile = openFactoryFile
        && samePath(finalPath, *openFactoryFile);
    if (within(resolvedFactoryRoot(factoryRoot), finalPath) && !replacesOpenFactoryFile)
        return { {}, failure("Solstice does not add files to the Factory Library.") };
    return { finalPath, { true, {}, {} } };
}

PresetSessionResult publish(
    const std::filesystem::path& destination,
    const std::vector<std::byte>& bytes,
    bool replaceExisting)
{
    if (!replaceExisting)
    {
        const auto temp = win::writeTempFile(destination, bytes);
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

    const auto status = win::writeFileDurable(destination, bytes);
    return status.ok ? PresetSessionResult { true, {}, {} } : failure(status.message);
}

PresetSessionResult publish(
    const std::filesystem::path& destination,
    const std::shared_ptr<const preset::PresetDocument>& document,
    bool replaceExisting)
{
    const auto bytes = documentBytes(document);
    if (!bytes)
        return failure("The preset bytes are unavailable.");
    return publish(destination, *bytes, replaceExisting);
}

preset::PlanResult saveAsPlan(
    const preset::PresetDocument& source,
    const std::optional<PresetMetadata>& metadata,
    const bool updateOpenFile)
{
    preset::EditPlan plan;
    plan.sourceRevision = source.revision();

    const auto append = [&plan](const preset::PlanResult& next) {
        if (next.valid())
            plan.edits.insert(
                plan.edits.end(), next.plan.edits.begin(), next.plan.edits.end());
        return next;
    };
    if (metadata)
    {
        if (metadata->tags != source.tags().value)
        {
            const auto tags = preset::planRootTags(source, metadata->tags);
            if (!tags.valid())
                return tags;
            append(tags);
        }
        if (metadata->description != source.description().value)
        {
            const auto description =
                preset::planRootDescription(source, metadata->description);
            if (!description.valid())
                return description;
            append(description);
        }
    }
    if (!updateOpenFile)
    {
        const auto uuid = preset::planRootUuid(source, preset::newPresetUuid());
        if (!uuid.valid())
            return uuid;
        append(uuid);
    }
    return { std::move(plan), {} };
}

preset::PlanResult blocked(const char* code, std::string message)
{
    return { {}, { { code, std::move(message), 0 } } };
}

} // namespace

std::vector<PresetTemplate> findPresetTemplates(const std::filesystem::path& factoryRoot)
{
    std::vector<PresetTemplate> result;
    const auto folder = factoryRoot / "Preset Templates";
    std::error_code error;
    if (factoryRoot.empty() || !std::filesystem::is_directory(folder, error))
        return result;

    for (std::filesystem::recursive_directory_iterator entry(folder, error), end; !error && entry != end;
         entry.increment(error))
    {
        std::error_code fileError;
        if (!entry->is_regular_file(fileError) || entry->path().extension() != ".equatorpreset")
            continue;
        const auto parent = entry->path().parent_path();
        result.push_back({ entry->path(), entry->path().stem().u8string(),
                           parent == folder ? std::string() : parent.filename().u8string() });
    }

    std::sort(result.begin(), result.end(), [](const PresetTemplate& left, const PresetTemplate& right) {
        return std::tie(left.type, left.name) < std::tie(right.type, right.name);
    });
    return result;
}

PresetAccess presetAccess(const preset::PresetDocument& document)
{
    if (! preset::playable(document))
        return PresetAccess::Unreadable;
    if (document.valid() || preset::canUpgradeTo2011(document))
        return PresetAccess::Editable;
    return PresetAccess::PlayOnly;
}

namespace
{
// The session edits the 2.0.11 copy of a supported older preset, so each planner reads one format.
std::shared_ptr<const preset::PresetDocument> editableForm(
    std::shared_ptr<const preset::PresetDocument> document)
{
    if (! document || document->valid())
        return document;
    auto upgraded = preset::upgradeTo2011(*document);
    return upgraded.valid() ? upgraded.document : document;
}
} // namespace

PresetSession::PresetSession()
    : factoryRoot_(resolvedFactoryRoot(defaultFactoryRoot()))
{
    loadInitialDocument();
}

PresetSession::PresetSession(std::filesystem::path factoryRoot)
    : factoryRoot_(resolvedFactoryRoot(std::move(factoryRoot)))
{
    loadInitialDocument();
}

PresetSession::PresetSession(solstice::win::RuntimeLog* log)
    : PresetSession({}, log)
{
}

PresetSession::PresetSession(
    std::filesystem::path factoryRoot,
    solstice::win::RuntimeLog* log)
    : factoryRoot_(factoryRoot.empty()
        ? resolvedFactoryRoot(defaultFactoryRoot())
        : resolvedFactoryRoot(std::move(factoryRoot))),
      log_(log)
{
    loadInitialDocument();
}

void PresetSession::loadInitialDocument()
{
    const auto bytes = preset::emitInitMpe(preset::newPresetUuid());
    const auto parsed = preset::parse(bytes);
    if (!parsed.valid())
        throw std::runtime_error("The canonical preset did not parse.");
    document_ = parsed.document;
    markSaved(bytes);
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

const std::filesystem::path& PresetSession::factoryRoot() const
{
    return factoryRoot_;
}

std::uint64_t PresetSession::revision() const
{
    return revision_;
}

std::uint64_t PresetSession::documentGeneration() const noexcept
{
    return documentGeneration_;
}

const std::optional<std::string>& PresetSession::savedBytes() const
{
    return savedBytes_;
}

const std::string& PresetSession::savedDigest() const
{
    return fileDigest_ ? *fileDigest_ : savedDigest_;
}

const std::optional<std::string>& PresetSession::originalBytes() const
{
    return originalBytes_;
}

const std::string& PresetSession::upgradedFrom() const
{
    return upgradedFrom_;
}

bool PresetSession::unsaved() const
{
    if (savedBytes_)
        return *document_->bytes() != *savedBytes_;
    if (savedDigest_.empty())
        return true;
    if (!digestCheck_ || digestCheck_->first != documentGeneration_)
    {
        const auto current = solstice::win::sha256Bytes(*document_->bytes());
        digestCheck_ = std::pair {documentGeneration_, current.sha256 == savedDigest_};
    }
    return !digestCheck_->second;
}

PresetSessionResult PresetSession::restoreDocument(
    std::shared_ptr<const preset::PresetDocument> document,
    std::optional<std::filesystem::path> path,
    const PresetSource source,
    std::string savedDigest)
{
    if (!document || presetAccess(*document) == PresetAccess::Unreadable)
        return failure("The restored preset is not readable.");
    if (source != PresetSource::Draft && !path)
        return failure("The restored preset has no path.");
    const auto original = document;
    document_ = editableForm(std::move(document));
    path_ = std::move(path);
    source_ = source;
    if (!savedDigest.empty()
        && solstice::win::sha256Bytes(*original->bytes()).sha256 == savedDigest)
    {
        markSaved(*document_->bytes());
        markUpgraded(*original, std::move(savedDigest));
    }
    else
    {
        markSaved(std::nullopt);
        savedDigest_ = std::move(savedDigest);
        digestCheck_.reset();
    }
    ++revision_;
    ++documentGeneration_;
    return { true, {}, {} };
}

PresetSessionSnapshot PresetSession::snapshot() const
{
    PresetSessionSnapshot copy;
    copy.document_ = document_;
    copy.path_ = path_;
    copy.source_ = source_;
    copy.savedBytes_ = savedBytes_;
    copy.savedDigest_ = savedDigest_;
    copy.fileDigest_ = fileDigest_;
    copy.originalBytes_ = originalBytes_;
    copy.upgradedFrom_ = upgradedFrom_;
    return copy;
}

PresetSessionResult PresetSession::restoreSnapshot(const PresetSessionSnapshot& snapshot)
{
    if (!snapshot.document_)
        return failure("The earlier preset has no document.");
    document_ = snapshot.document_;
    path_ = snapshot.path_;
    source_ = snapshot.source_;
    savedBytes_ = snapshot.savedBytes_;
    savedDigest_ = snapshot.savedDigest_;
    fileDigest_ = snapshot.fileDigest_;
    originalBytes_ = snapshot.originalBytes_;
    upgradedFrom_ = snapshot.upgradedFrom_;
    digestCheck_.reset();
    ++revision_;
    ++documentGeneration_;
    return { true, {}, {} };
}

void PresetSession::markSaved(std::optional<std::string> bytes)
{
    savedBytes_ = std::move(bytes);
    savedDigest_ = savedBytes_ ? solstice::win::sha256Bytes(*savedBytes_).sha256 : std::string {};
    digestCheck_.reset();
    fileDigest_.reset();
    originalBytes_.reset();
    upgradedFrom_.clear();
}

void PresetSession::markUpgraded(const preset::PresetDocument& original, std::string fileDigest)
{
    if (original.valid())
        return;
    fileDigest_ = std::move(fileDigest);
    originalBytes_ = *original.bytes();
    upgradedFrom_ = original.version().value;
}

bool PresetSession::editable() const
{
    return presetAccess(*document_) == PresetAccess::Editable;
}

bool PresetSession::canSave() const
{
    return editable();
}

bool PresetSession::canSaveAs() const
{
    return editable();
}

PresetSessionResult PresetSession::newDocument()
{
    const auto bytes = preset::emitInitMpe(preset::newPresetUuid());
    const auto parsed = preset::parse(bytes);
    if (!parsed.valid())
        return diagnosticsFailure(parsed.document->diagnostics());
    document_ = parsed.document;
    path_.reset();
    source_ = PresetSource::Draft;
    markSaved(std::nullopt);
    ++revision_;
    ++documentGeneration_;
    return { true, {}, {} };
}

PresetSessionResult PresetSession::newFromTemplate(const std::filesystem::path& file)
{
    auto read = readTemplate(file);
    if (!read.result.ok)
        return read.result;
    return newFromTemplate(std::move(read.document));
}

PresetTemplateResult PresetSession::readTemplate(const std::filesystem::path& file)
{
    bool ok = false;
    auto bytes = readBytes(file, ok);
    if (!ok)
        return { failure("The template file did not open."), nullptr };

    const auto parsed = preset::parse(std::move(bytes));
    const auto access = presetAccess(*parsed.document);
    if (access == PresetAccess::Unreadable)
        return { diagnosticsFailure(parsed.diagnostics()), nullptr };

    auto document = editableForm(parsed.document);
    // A copy of an editable template is a new preset, so it gets its own UUID.
    if (access == PresetAccess::Editable)
    {
        const auto plan = preset::planRootUuid(*document, preset::newPresetUuid());
        if (!plan.valid())
            return { diagnosticsFailure(plan.diagnostics), nullptr };
        const auto copy = preset::apply(*document, plan.plan);
        if (!copy.valid())
            return { diagnosticsFailure(copy.diagnostics), nullptr };
        document = copy.document;
    }
    return { { true, {}, {} }, document };
}

PresetSessionResult PresetSession::newFromTemplate(std::shared_ptr<const preset::PresetDocument> document)
{
    if (!document)
        return failure("The template has no document.");
    document_ = editableForm(std::move(document));
    path_.reset();
    source_ = PresetSource::Draft;
    markSaved(std::nullopt);
    ++revision_;
    ++documentGeneration_;
    return { true, {}, {} };
}

PresetSessionResult PresetSession::open(const std::filesystem::path& file)
{
    if (log_ != nullptr)
        log_->write("preset_open", fileFields(file, "start"));
    std::ifstream input(file, std::ios::binary);
    if (!input)
    {
        logFileResult(log_, "preset_open", file, nullptr, "file-open-error");
        return failure("The preset file did not open.");
    }
    std::string bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    if (input.bad())
    {
        logFileResult(log_, "preset_open", file, nullptr, "file-read-error");
        return failure("The preset file did not read.");
    }

    const auto parsed = preset::parse(std::move(bytes));
    const auto finalPath = resolvedExistingPath(file);
    const auto source = within(resolvedFactoryRoot(factoryRoot_), finalPath)
        ? PresetSource::FactoryLibrary
        : PresetSource::UserFile;
    if (presetAccess(*parsed.document) == PresetAccess::Unreadable)
    {
        logFileResult(log_, "preset_open", file, parsed.document, "unreadable");
        auto result = diagnosticsFailure(parsed.diagnostics());
        const auto& diagnostics = result.diagnostics;
        const auto noRoot = std::any_of(diagnostics.begin(), diagnostics.end(),
            [](const preset::Diagnostic& item) { return item.code == "missing-root"; });
        if (noRoot)
            result.error = "Solstice cannot open this file because it is not an Equator2 preset.";
        else if (!diagnostics.empty())
            result.error = "Solstice cannot open this preset because the file is damaged. " + diagnostics.front().message;
        else
            result.error = "Solstice cannot open this preset because its version or UUID is missing.";
        return result;
    }

    document_ = editableForm(parsed.document);
    path_ = finalPath;
    source_ = source;
    markSaved(*document_->bytes());
    markUpgraded(*parsed.document, solstice::win::sha256Bytes(*parsed.document->bytes()).sha256);
    ++revision_;
    ++documentGeneration_;
    logFileResult(log_, "preset_open", file, document_, "success");
    return { true, {}, {} };
}

PresetSessionResult PresetSession::save(const bool replaceChangedFile)
{
    if (!path_)
    {
        if (log_ != nullptr)
            log_->write("preset_save", {{ "outcome", "need-path" }});
        return failure("need-path");
    }
    return save(*path_, true, replaceChangedFile);
}

PresetSessionResult PresetSession::save(
    const std::filesystem::path& file,
    const bool replaceExisting,
    const bool replaceChangedFile)
{
    if (log_ != nullptr)
        log_->write("preset_save", fileFields(file, "start"));
    const auto failed = [this, &file](PresetSessionResult result) {
        logFileResult(log_, "preset_save", file, document_, "error");
        return result;
    };
    if (!canSave())
        return failed(failure("The current preset is read-only."));
    if (path_ && file != *path_)
        return failed(failure("Save keeps the current path."));
    const auto openFactoryFile = source_ == PresetSource::FactoryLibrary
        ? path_
        : std::optional<std::filesystem::path> {};
    const auto destination = resolveDestination(file, factoryRoot_, openFactoryFile);
    if (!destination.error.ok)
        return failed(destination.error);

    std::error_code error;
    const bool exists = std::filesystem::exists(destination.path, error);
    if (error)
        return failed(failure(error.message()));
    if (exists && !replaceExisting)
        return failed(failure("The destination exists."));
    if (exists && path_
        && samePath(destination.path, *path_)
        && !replaceChangedFile)
    {
        bool readOk = false;
        const auto diskBytes = readBytes(destination.path, readOk);
        if (!readOk)
            return failed(failure("The preset file did not read."));
        const bool changed = fileDigest_
            ? solstice::win::sha256Bytes(diskBytes).sha256 != *fileDigest_
            : savedBytes_
            ? diskBytes != *savedBytes_
            : !savedDigest_.empty()
                && solstice::win::sha256Bytes(diskBytes).sha256 != savedDigest_;
        if (changed)
        {
            return failed(failure(
                "The file changed outside Solstice. Use SAVE AS to replace it or to keep both versions."));
        }
    }

    const bool exactOlderSave = originalBytes_ && fileDigest_ && !unsaved();
    if (exists && exactOlderSave)
    {
        logFileResult(log_, "preset_save", destination.path, document_, "unchanged");
        return { true, {}, {} };
    }

    // Save of a file whose folder was deleted makes the folder again.
    std::error_code directoryError;
    std::filesystem::create_directories(destination.path.parent_path(), directoryError);
    if (directoryError)
        return failed(failure(directoryError.message()));
    const auto result = exactOlderSave
        ? publish(destination.path, textBytes(*originalBytes_), exists)
        : publish(destination.path, document_, exists);
    if (!result.ok)
        return failed(result);
    path_ = destination.path;
    if (source_ != PresetSource::FactoryLibrary)
        source_ = PresetSource::UserFile;
    if (exactOlderSave)
    {
        const auto original = *originalBytes_;
        const auto digest = *fileDigest_;
        const auto version = upgradedFrom_;
        savedBytes_ = *document_->bytes();
        savedDigest_ = digest;
        fileDigest_ = digest;
        originalBytes_ = original;
        upgradedFrom_ = version;
        digestCheck_.reset();
    }
    else
        markSaved(*document_->bytes());
    logFileResult(log_, "preset_save", destination.path, document_, "success");
    return result;
}

PresetSessionResult PresetSession::saveAs(
    const std::filesystem::path& file,
    const bool replaceExisting,
    const std::optional<PresetMetadata>& metadata)
{
    if (log_ != nullptr)
        log_->write("preset_save_as", fileFields(file, "start"));
    const auto failed = [this, &file](PresetSessionResult result) {
        logFileResult(log_, "preset_save_as", file, document_, "error");
        return result;
    };
    if (!canSaveAs())
        return failed(failure("Save As is unavailable for this version."));
    const auto destination = resolveDestination(file, factoryRoot_);
    if (!destination.error.ok)
        return failed(destination.error);
    const bool updateOpenFile = path_ && samePath(*path_, destination.path);

    std::error_code error;
    const bool exists = std::filesystem::exists(destination.path, error);
    if (error)
        return failed(failure(error.message()));
    if (exists && !replaceExisting)
        return failed(failure("The destination exists."));

    const auto plan = saveAsPlan(*document_, metadata, updateOpenFile);
    if (!plan.valid())
        return failed(diagnosticsFailure(plan.diagnostics));
    const auto copy = preset::apply(*document_, plan.plan);
    if (!copy.valid())
        return failed(diagnosticsFailure(copy.diagnostics));

    std::error_code directoryError;
    std::filesystem::create_directories(destination.path.parent_path(), directoryError);
    if (directoryError)
        return failed(failure(directoryError.message()));
    const auto result = publish(destination.path, copy.document, exists);
    if (!result.ok)
        return failed(result);
    document_ = copy.document;
    path_ = destination.path;
    source_ = PresetSource::UserFile;
    markSaved(*document_->bytes());
    ++revision_;
    ++documentGeneration_;
    logFileResult(log_, "preset_save_as", destination.path, document_, "success");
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

preset::PlanResult PresetSession::planEffectType(
    std::uint64_t revision, std::size_t slot, preset::EffectType type) const
{
    if (revision != revision_)
        return blocked("stale-revision", "The edit belongs to another document.");
    if (!editable())
        return blocked("read-only", "The current preset is read-only.");
    return preset::planEffectType(*document_, slot, type);
}

preset::PlanResult PresetSession::planEffectMove(
    std::uint64_t revision, std::size_t fromSlot, std::size_t toSlot) const
{
    if (revision != revision_)
        return blocked("stale-revision", "The edit belongs to another document.");
    if (!editable())
        return blocked("read-only", "The current preset is read-only.");
    return preset::planEffectMove(*document_, fromSlot, toSlot);
}

preset::PlanResult PresetSession::planModMatrixAdd(
    std::uint64_t revision, std::string source, std::string destination, std::string weight) const
{
    if (revision != revision_)
        return blocked("stale-revision", "The edit belongs to another document.");
    if (!editable())
        return blocked("read-only", "The current preset is read-only.");
    return preset::planModMatrixAdd(
        *document_, std::move(source), std::move(destination), std::move(weight));
}

preset::PlanResult PresetSession::planModMatrixRemove(
    std::uint64_t revision, std::size_t connectionIndex) const
{
    if (revision != revision_)
        return blocked("stale-revision", "The edit belongs to another document.");
    if (!editable())
        return blocked("read-only", "The current preset is read-only.");
    return preset::planModMatrixRemove(*document_, connectionIndex);
}

preset::PlanResult PresetSession::planSourceType(
    std::uint64_t revision, std::size_t source, preset::SourceType type) const
{
    if (revision != revision_)
        return blocked("stale-revision", "The edit belongs to another document.");
    if (!editable())
        return blocked("read-only", "The current preset is read-only.");
    return preset::planSourceType(*document_, source, type);
}

preset::PlanResult PresetSession::planWavetableChoice(
    std::uint64_t revision, std::size_t source,
    std::string id, std::optional<std::string> name) const
{
    if (revision != revision_)
        return blocked("stale-revision", "The edit belongs to another document.");
    if (!editable())
        return blocked("read-only", "The current preset is read-only.");
    return preset::planWavetableChoice(*document_, source, std::move(id), std::move(name));
}

preset::PlanResult PresetSession::planSamplerInstrumentChoice(
    std::uint64_t revision, std::size_t source,
    std::string uuid, std::string name) const
{
    if (revision != revision_)
        return blocked("stale-revision", "The edit belongs to another document.");
    if (!editable())
        return blocked("read-only", "The current preset is read-only.");
    return preset::planSamplerInstrumentChoice(*document_, source, std::move(uuid), std::move(name));
}

preset::PlanResult PresetSession::planExpressionPointAdd(
    std::uint64_t revision, std::string curve, std::string x, std::string y) const
{
    if (revision != revision_)
        return blocked("stale-revision", "The edit belongs to another document.");
    if (!editable())
        return blocked("read-only", "The current preset is read-only.");
    return preset::planExpressionPointAdd(*document_, std::move(curve), std::move(x), std::move(y));
}

preset::PlanResult PresetSession::planExpressionPointMove(
    std::uint64_t revision, std::string curve, std::size_t point,
    std::string x, std::string y) const
{
    if (revision != revision_)
        return blocked("stale-revision", "The edit belongs to another document.");
    if (!editable())
        return blocked("read-only", "The current preset is read-only.");
    return preset::planExpressionPointMove(*document_, std::move(curve), point, std::move(x), std::move(y));
}

preset::PlanResult PresetSession::planExpressionPointRemove(
    std::uint64_t revision, std::string curve, std::size_t point) const
{
    if (revision != revision_)
        return blocked("stale-revision", "The edit belongs to another document.");
    if (!editable())
        return blocked("read-only", "The current preset is read-only.");
    return preset::planExpressionPointRemove(*document_, std::move(curve), point);
}

preset::PlanResult PresetSession::planExpressionPointCoef(
    std::uint64_t revision, std::string curve, std::size_t point, std::string coef) const
{
    if (revision != revision_)
        return blocked("stale-revision", "The edit belongs to another document.");
    if (!editable())
        return blocked("read-only", "The current preset is read-only.");
    return preset::planExpressionPointCoef(*document_, std::move(curve), point, std::move(coef));
}

preset::PlanResult PresetSession::planKeytrackingPointAdd(
    std::uint64_t revision, std::size_t curve,
    std::string pitch, std::string amount) const
{
    if (revision != revision_)
        return blocked("stale-revision", "The edit belongs to another document.");
    if (!editable())
        return blocked("read-only", "The current preset is read-only.");
    return preset::planKeytrackingPointAdd(*document_, curve, std::move(pitch), std::move(amount));
}

preset::PlanResult PresetSession::planKeytrackingPointMove(
    std::uint64_t revision, std::size_t curve, std::size_t point,
    std::string pitch, std::string amount) const
{
    if (revision != revision_)
        return blocked("stale-revision", "The edit belongs to another document.");
    if (!editable())
        return blocked("read-only", "The current preset is read-only.");
    return preset::planKeytrackingPointMove(*document_, curve, point, std::move(pitch), std::move(amount));
}

preset::PlanResult PresetSession::planKeytrackingPointRemove(
    std::uint64_t revision, std::size_t curve, std::size_t point) const
{
    if (revision != revision_)
        return blocked("stale-revision", "The edit belongs to another document.");
    if (!editable())
        return blocked("read-only", "The current preset is read-only.");
    return preset::planKeytrackingPointRemove(*document_, curve, point);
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
    ++documentGeneration_;
    return { true, {}, {} };
}

PresetSessionResult PresetSession::applyEdit(std::uint64_t revision, const preset::PlanResult& plan)
{
    if (!plan.valid())
        return diagnosticsFailure(plan.diagnostics);
    auto result = applyEdit(revision, plan.plan);
    if (result.ok)
        result.warnings = plan.warnings;
    return result;
}

PresetSessionResult PresetSession::restore(
    std::uint64_t revision, std::shared_ptr<const preset::PresetDocument> document)
{
    if (revision != revision_)
        return diagnosticsFailure({ { "stale-revision", "The history belongs to another document.", revision } });
    if (!editable())
        return failure("The current preset is read-only.");
    if (document == nullptr)
        return failure("The history document is missing.");
    document_ = std::move(document);
    ++documentGeneration_;
    return { true, {}, {} };
}

} // namespace solstice::editor
