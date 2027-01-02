#include "DraftStore.h"
#include "PackagePlan.h"
#include "SoundpackTypesInternal.h"

#include "Preset.h"
#include "Win.h"

#ifdef _WIN32
#include <Windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace solstice::soundpacks {
namespace {

using std::filesystem::path;

constexpr int recordFormatVersion = 1;

#ifdef _WIN32
struct Handle {
    HANDLE value = nullptr;
    ~Handle() { if (value != nullptr && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};
#endif

struct Json {
    enum class Type { Null, Bool, Integer, String, Array, Object };

    Type type = Type::Null;
    bool boolean = false;
    std::int64_t integer = 0;
    std::string string;
    std::vector<Json> array;
    std::map<std::string, Json> object;

    static Json null() { return {}; }
    static Json makeBool(bool value) { Json result; result.type = Type::Bool; result.boolean = value; return result; }
    static Json makeInteger(std::int64_t value) { Json result; result.type = Type::Integer; result.integer = value; return result; }
    static Json makeString(std::string value) { Json result; result.type = Type::String; result.string = std::move(value); return result; }
    static Json makeArray() { Json result; result.type = Type::Array; return result; }
    static Json makeObject() { Json result; result.type = Type::Object; return result; }
};

class JsonParser {
public:
    explicit JsonParser(std::string_view input) : input_(input) {}

    Json parse()
    {
        skipSpace();
        auto result = parseValue();
        skipSpace();
        if (position_ != input_.size())
            fail("Unexpected data follows the JSON value.");
        return result;
    }

private:
    Json parseValue()
    {
        if (position_ >= input_.size())
            fail("The JSON value is incomplete.");
        switch (input_[position_]) {
        case '"': return Json::makeString(parseString());
        case '{': return parseObject();
        case '[': return parseArray();
        case 't': consumeLiteral("true"); return Json::makeBool(true);
        case 'f': consumeLiteral("false"); return Json::makeBool(false);
        case 'n': consumeLiteral("null"); return Json::null();
        default: return Json::makeInteger(parseInteger());
        }
    }

    Json parseObject()
    {
        consume('{');
        Json result = Json::makeObject();
        skipSpace();
        if (take('}'))
            return result;
        for (;;) {
            skipSpace();
            if (position_ >= input_.size() || input_[position_] != '"')
                fail("A JSON object key is missing.");
            const auto key = parseString();
            skipSpace();
            consume(':');
            skipSpace();
            if (!result.object.emplace(key, parseValue()).second)
                fail("A JSON object key is duplicate.");
            skipSpace();
            if (take('}'))
                return result;
            consume(',');
        }
    }

    Json parseArray()
    {
        consume('[');
        Json result = Json::makeArray();
        skipSpace();
        if (take(']'))
            return result;
        for (;;) {
            result.array.push_back(parseValue());
            skipSpace();
            if (take(']'))
                return result;
            consume(',');
            skipSpace();
        }
    }

    std::string parseString()
    {
        consume('"');
        std::string result;
        while (position_ < input_.size()) {
            const unsigned char character = static_cast<unsigned char>(input_[position_++]);
            if (character == '"')
                return result;
            if (character < 0x20)
                fail("A JSON string contains a control character.");
            if (character != '\\') {
                result.push_back(static_cast<char>(character));
                continue;
            }
            if (position_ >= input_.size())
                fail("A JSON escape is incomplete.");
            switch (input_[position_++]) {
            case '"': result.push_back('"'); break;
            case '\\': result.push_back('\\'); break;
            case '/': result.push_back('/'); break;
            case 'b': result.push_back('\b'); break;
            case 'f': result.push_back('\f'); break;
            case 'n': result.push_back('\n'); break;
            case 'r': result.push_back('\r'); break;
            case 't': result.push_back('\t'); break;
            case 'u': appendUtf16(parseHex4(), result); break;
            default: fail("A JSON escape is unsupported.");
            }
        }
        fail("A JSON string is not closed.");
    }

    std::int64_t parseInteger()
    {
        const std::size_t start = position_;
        if (input_[position_] == '-')
            ++position_;
        if (position_ >= input_.size() || !std::isdigit(static_cast<unsigned char>(input_[position_])))
            fail("A JSON integer is invalid.");
        if (input_[position_] == '0')
            ++position_;
        else
            while (position_ < input_.size() && std::isdigit(static_cast<unsigned char>(input_[position_])))
                ++position_;
        if (position_ < input_.size() && (input_[position_] == '.' || input_[position_] == 'e' || input_[position_] == 'E'))
            fail("A JSON number is not an integer.");
        try {
            return std::stoll(std::string(input_.substr(start, position_ - start)));
        } catch (...) {
            fail("A JSON integer is out of range.");
            return 0;
        }
    }

    unsigned parseHex4()
    {
        unsigned value = 0;
        for (int index = 0; index != 4; ++index) {
            if (position_ >= input_.size())
                fail("A Unicode escape is incomplete.");
            const char character = input_[position_++];
            value <<= 4;
            if (character >= '0' && character <= '9')
                value += static_cast<unsigned>(character - '0');
            else if (character >= 'a' && character <= 'f')
                value += static_cast<unsigned>(character - 'a' + 10);
            else if (character >= 'A' && character <= 'F')
                value += static_cast<unsigned>(character - 'A' + 10);
            else
                fail("A Unicode escape is invalid.");
        }
        return value;
    }

    static void appendUtf16(unsigned value, std::string& output)
    {
        if (value <= 0x7f)
            output.push_back(static_cast<char>(value));
        else if (value <= 0x7ff) {
            output.push_back(static_cast<char>(0xc0 | (value >> 6)));
            output.push_back(static_cast<char>(0x80 | (value & 0x3f)));
        } else {
            output.push_back(static_cast<char>(0xe0 | (value >> 12)));
            output.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3f)));
            output.push_back(static_cast<char>(0x80 | (value & 0x3f)));
        }
    }

    void consumeLiteral(std::string_view literal)
    {
        if (input_.substr(position_, literal.size()) != literal)
            fail("A JSON literal is invalid.");
        position_ += literal.size();
    }

    void consume(char expected)
    {
        if (!take(expected))
            fail("A JSON separator is missing.");
    }

    bool take(char expected)
    {
        if (position_ < input_.size() && input_[position_] == expected) {
            ++position_;
            return true;
        }
        return false;
    }

    void skipSpace()
    {
        while (position_ < input_.size()
            && std::isspace(static_cast<unsigned char>(input_[position_])))
            ++position_;
    }

    [[noreturn]] static void fail(std::string message) { throw std::invalid_argument(std::move(message)); }

    std::string_view input_;
    std::size_t position_ = 0;
};

std::string jsonQuote(std::string_view text)
{
    static constexpr char hex[] = "0123456789abcdef";
    std::string result = "\"";
    for (const unsigned char character : text) {
        switch (character) {
        case '"': result += "\\\""; break;
        case '\\': result += "\\\\"; break;
        case '\b': result += "\\b"; break;
        case '\f': result += "\\f"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        case '\t': result += "\\t"; break;
        default:
            if (character < 0x20) {
                result += "\\u00";
                result.push_back(hex[character >> 4]);
                result.push_back(hex[character & 0xf]);
            } else {
                result.push_back(static_cast<char>(character));
            }
        }
    }
    result.push_back('"');
    return result;
}

const Json& member(const Json& value, std::string_view name)
{
    if (value.type != Json::Type::Object)
        throw std::invalid_argument("A JSON object was expected.");
    const auto found = value.object.find(std::string(name));
    if (found == value.object.end())
        throw std::invalid_argument("A JSON object field is missing.");
    return found->second;
}

std::string stringMember(const Json& value, std::string_view name)
{
    const auto& field = member(value, name);
    if (field.type != Json::Type::String)
        throw std::invalid_argument("A JSON string was expected.");
    return field.string;
}

std::int64_t integerMember(const Json& value, std::string_view name)
{
    const auto& field = member(value, name);
    if (field.type != Json::Type::Integer || field.integer < 0)
        throw std::invalid_argument("A non-negative JSON integer was expected.");
    return field.integer;
}

bool boolMember(const Json& value, std::string_view name)
{
    const auto& field = member(value, name);
    if (field.type != Json::Type::Bool)
        throw std::invalid_argument("A JSON boolean was expected.");
    return field.boolean;
}

std::string_view policyName(CollisionPolicy policy)
{
    switch (policy) {
    case CollisionPolicy::Reject: return "reject";
    case CollisionPolicy::Replace: return "replace";
    case CollisionPolicy::Skip: return "skip";
    }
    return "reject";
}

CollisionPolicy parsePolicy(const Json& value)
{
    const auto name = stringMember(value, "collisionPolicy");
    if (name == "reject") return CollisionPolicy::Reject;
    if (name == "replace") return CollisionPolicy::Replace;
    if (name == "skip") return CollisionPolicy::Skip;
    throw std::invalid_argument("The collision policy is unsupported.");
}

std::string_view typeName(PresetType type)
{
    return type == PresetType::Mpe ? "mpe" : "standard";
}

PresetType parseType(const Json& value)
{
    const auto name = stringMember(value, "type");
    if (name == "mpe") return PresetType::Mpe;
    if (name == "standard") return PresetType::Standard;
    throw std::invalid_argument("The preset type is unsupported.");
}

std::string_view statusName(PackStatus status)
{
    switch (status) {
    case PackStatus::Installed: return "installed";
    case PackStatus::Skipped: return "skipped";
    case PackStatus::InvalidInput: return "invalid-input";
    case PackStatus::PreviewChanged: return "preview-changed";
    case PackStatus::StageError: return "stage-error";
    case PackStatus::RolledBack: return "rolled-back";
    case PackStatus::RecoveryRequired: return "recovery-required";
    }
    return "invalid-input";
}

PackStatus parseStatus(std::string_view name)
{
    if (name == "installed") return PackStatus::Installed;
    if (name == "skipped") return PackStatus::Skipped;
    if (name == "invalid-input") return PackStatus::InvalidInput;
    if (name == "preview-changed") return PackStatus::PreviewChanged;
    if (name == "stage-error") return PackStatus::StageError;
    if (name == "rolled-back") return PackStatus::RolledBack;
    if (name == "recovery-required") return PackStatus::RecoveryRequired;
    throw std::invalid_argument("The install status is unsupported.");
}

bool validId(const std::string& value)
{
    return value.size() == 32
        && std::all_of(value.begin(), value.end(), [](char character) {
               return (character >= '0' && character <= '9')
                   || (character >= 'a' && character <= 'f');
           });
}

std::string newId()
{
    return preset::newPresetUuid();
}

std::string slugFromPackName(std::string_view name)
{
    std::string slug;
    bool pendingHyphen = false;
    for (const unsigned char character : name) {
        if (character >= 'A' && character <= 'Z') {
            if (pendingHyphen && !slug.empty())
                slug.push_back('-');
            pendingHyphen = false;
            slug.push_back(static_cast<char>(character - 'A' + 'a'));
        } else if ((character >= 'a' && character <= 'z')
                   || (character >= '0' && character <= '9')) {
            if (pendingHyphen && !slug.empty())
                slug.push_back('-');
            pendingHyphen = false;
            slug.push_back(static_cast<char>(character));
        } else if (!slug.empty()) {
            pendingHyphen = true;
        }
    }
    return slug.empty() ? std::string("untitled-pack") : slug;
}

bool safeRelativePath(const path& relative)
{
    if (relative.empty() || relative.is_absolute() || relative.has_root_name())
        return false;
    const auto text = relative.generic_u8string();
    if (text.find(':') != std::string::npos || text.find('\\') != std::string::npos)
        return false;
    for (const auto& part : relative)
        if (part == ".." || part == "." || part.empty())
            return false;
    return true;
}

std::vector<std::byte> readBytes(const path& file, std::size_t limit)
{
    std::ifstream stream(file, std::ios::binary | std::ios::ate);
    if (!stream)
        throw std::runtime_error("The source file cannot be read.");
    const auto size = stream.tellg();
    if (size < 0 || static_cast<unsigned long long>(size) > limit)
        throw std::runtime_error("The source file is too large.");
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    stream.seekg(0);
    if (!bytes.empty())
        stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!stream && !bytes.empty())
        throw std::runtime_error("The source file could not be read completely.");
    return bytes;
}

std::string readText(const path& file)
{
    const auto bytes = readBytes(file, 4 * 1024 * 1024);
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

template <typename T>
WorkspaceResult<T> failed(WorkspaceError error, std::string message)
{
    return { error, std::move(message), {} };
}

WorkspaceResult<PackDraft> faultResult()
{
    return failed<PackDraft>(WorkspaceError::FaultInjected, "The workspace operation stopped.");
}

std::string pathText(const path& value)
{
    return value.generic_u8string();
}

path pathFromUtf8(std::string_view text)
{
    return std::filesystem::u8path(text.data(), text.data() + text.size());
}

PackResult parseResult(const Json& value)
{
    PackResult result;
    result.workspaceId = stringMember(value, "workspaceId");
    result.revision = static_cast<std::uint64_t>(integerMember(value, "revision"));
    result.status = parseStatus(stringMember(value, "status"));
    const auto& details = member(value, "details");
    if (details.type != Json::Type::Array)
        throw std::invalid_argument("Install result details must be an array.");
    for (const auto& item : details.array) {
        PackErrorDetail detail;
        detail.code = stringMember(item, "code");
        detail.message = stringMember(item, "message");
        detail.path = pathFromUtf8(stringMember(item, "path"));
        detail.field = stringMember(item, "field");
        result.details.push_back(std::move(detail));
    }
    return result;
}

PackDraft parseDraft(const std::string& text, const WorkspaceId& expectedWorkspace)
{
    const auto json = JsonParser(text).parse();
    if (integerMember(json, "formatVersion") != recordFormatVersion)
        throw std::invalid_argument("The draft record version is unsupported.");
    PackDraft draft;
    draft.workspaceId = stringMember(json, "workspaceId");
    if (draft.workspaceId != expectedWorkspace || !validId(draft.workspaceId))
        throw std::invalid_argument("The workspace identity is invalid.");
    draft.draftRevision = static_cast<std::uint64_t>(integerMember(json, "draftRevision"));
    draft.savedRevision = static_cast<std::uint64_t>(integerMember(json, "savedRevision"));
    draft.name = stringMember(json, "name");
    draft.manifestId = stringMember(json, "manifestId");
    draft.version = stringMember(json, "version");
    draft.author = stringMember(json, "author");
    draft.description = stringMember(json, "description");
    draft.collisionPolicy = parsePolicy(json);
    const auto& presets = member(json, "presets");
    if (presets.type != Json::Type::Array)
        throw std::invalid_argument("The preset list must be an array.");
    for (const auto& item : presets.array) {
        PresetEntry entry;
        entry.entryId = stringMember(item, "entryId");
        entry.displayName = stringMember(item, "displayName");
        entry.relativePath = stringMember(item, "relativePath");
        entry.uuid = stringMember(item, "uuid");
        entry.digest = stringMember(item, "digest");
        entry.type = parseType(item);
        entry.selected = boolMember(item, "selected");
        if (!validId(entry.entryId) || !validId(entry.uuid)
            || !safeRelativePath(pathFromUtf8(entry.relativePath)))
            throw std::invalid_argument("A preset entry is invalid.");
        draft.presets.push_back(std::move(entry));
    }
    const auto& cover = member(json, "cover");
    if (cover.type != Json::Type::Null) {
        CoverAsset asset;
        asset.displayName = stringMember(cover, "displayName");
        asset.relativePath = stringMember(cover, "relativePath");
        asset.digest = stringMember(cover, "digest");
        if (!safeRelativePath(pathFromUtf8(asset.relativePath)))
            throw std::invalid_argument("The cover path is invalid.");
        const auto& crop = member(cover, "crop");
        if (crop.type != Json::Type::Null) {
            CoverCrop value;
            value.x = static_cast<int>(integerMember(crop, "x"));
            value.y = static_cast<int>(integerMember(crop, "y"));
            if (crop.type == Json::Type::Object && crop.object.count("size") != 0) {
                // A draft from an earlier version has a square crop. The largest 13:20 crop at its
                // centre keeps the part of the image that the user chose.
                const auto size = static_cast<int>(integerMember(crop, "size"));
                value.width = std::max(1, size * coverAspectWidth / coverAspectHeight);
                value.height = coverCropHeight(value.width);
                value.x += (size - value.width) / 2;
                value.y += (size - value.height) / 2;
            } else {
                value.width = static_cast<int>(integerMember(crop, "width"));
                value.height = static_cast<int>(integerMember(crop, "height"));
            }
            asset.crop = value;
        }
        draft.cover = std::move(asset);
    }
    const auto& lastResult = member(json, "lastInstallResult");
    if (lastResult.type != Json::Type::Null)
        draft.lastInstallResult = parseResult(lastResult);
    if (draft.savedRevision > draft.draftRevision)
        throw std::invalid_argument("The saved revision is newer than the draft.");
    return draft;
}

void appendResult(std::ostringstream& out, const PackResult& result)
{
    out << "{\"workspaceId\":" << jsonQuote(result.workspaceId)
        << ",\"revision\":" << result.revision
        << ",\"status\":" << jsonQuote(statusName(result.status)) << ",\"details\":[";
    for (std::size_t index = 0; index != result.details.size(); ++index) {
        if (index != 0) out << ',';
        const auto& detail = result.details[index];
        out << "{\"code\":" << jsonQuote(detail.code)
            << ",\"message\":" << jsonQuote(detail.message)
            << ",\"path\":" << jsonQuote(pathText(detail.path))
            << ",\"field\":" << jsonQuote(detail.field) << '}';
    }
    out << "]}";
}

std::string serializeDraft(const PackDraft& draft)
{
    std::ostringstream out;
    out << "{\"formatVersion\":" << recordFormatVersion
        << ",\"workspaceId\":" << jsonQuote(draft.workspaceId)
        << ",\"draftRevision\":" << draft.draftRevision
        << ",\"savedRevision\":" << draft.savedRevision
        << ",\"name\":" << jsonQuote(draft.name)
        << ",\"manifestId\":" << jsonQuote(draft.manifestId)
        << ",\"version\":" << jsonQuote(draft.version)
        << ",\"author\":" << jsonQuote(draft.author)
        << ",\"description\":" << jsonQuote(draft.description)
        << ",\"collisionPolicy\":" << jsonQuote(policyName(draft.collisionPolicy))
        << ",\"presets\":[";
    for (std::size_t index = 0; index != draft.presets.size(); ++index) {
        if (index != 0) out << ',';
        const auto& entry = draft.presets[index];
        out << "{\"entryId\":" << jsonQuote(entry.entryId)
            << ",\"displayName\":" << jsonQuote(entry.displayName)
            << ",\"relativePath\":" << jsonQuote(entry.relativePath)
            << ",\"uuid\":" << jsonQuote(entry.uuid)
            << ",\"digest\":" << jsonQuote(entry.digest)
            << ",\"type\":" << jsonQuote(typeName(entry.type))
            << ",\"selected\":" << (entry.selected ? "true" : "false") << '}';
    }
    out << "],\"cover\":";
    if (!draft.cover) {
        out << "null";
    } else {
        out << "{\"displayName\":" << jsonQuote(draft.cover->displayName)
            << ",\"relativePath\":" << jsonQuote(draft.cover->relativePath)
            << ",\"digest\":" << jsonQuote(draft.cover->digest)
            << ",\"crop\":";
        if (!draft.cover->crop) {
            out << "null";
        } else {
            out << "{\"x\":" << draft.cover->crop->x
                << ",\"y\":" << draft.cover->crop->y
                << ",\"width\":" << draft.cover->crop->width
                << ",\"height\":" << draft.cover->crop->height << '}';
        }
        out << '}';
    }
    out << ",\"lastInstallResult\":";
    if (draft.lastInstallResult)
        appendResult(out, *draft.lastInstallResult);
    else
        out << "null";
    out << "}\n";
    return out.str();
}

std::vector<std::byte> textBytes(const std::string& text)
{
    std::vector<std::byte> bytes(text.size());
    if (!text.empty())
        std::memcpy(bytes.data(), text.data(), text.size());
    return bytes;
}

struct PinLifetime {
    path packDirectory;
    std::atomic<bool> deleted { false };
    ~PinLifetime()
    {
        if (deleted.load()) {
            std::error_code ignored;
            std::filesystem::remove_all(packDirectory, ignored);
        }
    }
};

bool errorIsMissing(const std::error_code& error)
{
    return error == std::errc::no_such_file_or_directory;
}

} // namespace

struct DraftStore::Impl {
    path root;
    path packs;
#ifdef _WIN32
    HANDLE lock = INVALID_HANDLE_VALUE;
#else
    int lock = -1;
#endif
    WorkspaceFaultHook faultHook;
    std::map<WorkspaceId, std::weak_ptr<PinLifetime>> pinLifetimes;

    ~Impl()
    {
#ifdef _WIN32
        if (lock != INVALID_HANDLE_VALUE)
            CloseHandle(lock);
#else
        if (lock >= 0)
            ::close(lock);
#endif
    }

    path packDirectory(const WorkspaceId& workspaceId) const
    {
        return packs / path(workspaceId);
    }

    std::string newManifestId(std::string_view name) const
    {
        std::set<std::string> existingIds;
        std::error_code error;
        for (const auto& item : std::filesystem::directory_iterator(packs, error)) {
            if (!item.is_directory(error))
                continue;
            const auto workspaceId = item.path().filename().generic_u8string();
            if (!validId(workspaceId))
                continue;
            const auto loaded = load(workspaceId);
            if (loaded.ok() && !loaded.value.manifestId.empty())
                existingIds.insert(loaded.value.manifestId);
        }
        const std::string base = "com.solstice." + slugFromPackName(name);
        if (existingIds.find(base) == existingIds.end())
            return base;
        for (int suffix = 2;; ++suffix) {
            auto candidate = base + "-" + std::to_string(suffix);
            if (existingIds.find(candidate) == existingIds.end())
                return candidate;
        }
    }

    path recordPath(const WorkspaceId& workspaceId) const
    {
        return packDirectory(workspaceId) / "pack.json";
    }

    bool fault(WorkspaceFault point) const
    {
        return faultHook && faultHook(point);
    }

    WorkspaceResult<PackDraft> load(const WorkspaceId& workspaceId) const
    {
        if (!validId(workspaceId))
            return failed<PackDraft>(WorkspaceError::InvalidInput, "The workspace identity is invalid.");
        if (!std::filesystem::exists(recordPath(workspaceId)))
            return failed<PackDraft>(WorkspaceError::NotFound, "The workspace draft does not exist.");
        try {
            const auto draft = parseDraft(readText(recordPath(workspaceId)), workspaceId);
            return { WorkspaceError::None, {}, draft };
        } catch (const std::invalid_argument& error) {
            return failed<PackDraft>(WorkspaceError::UnsupportedRecord, error.what());
        } catch (const std::exception& error) {
            return failed<PackDraft>(WorkspaceError::Io, error.what());
        }
    }

    WorkspaceResult<PackDraft> verifyAssets(const PackDraft& draft) const
    {
        try {
            for (const auto& entry : draft.presets) {
                const path relative = pathFromUtf8(entry.relativePath);
                if (!safeRelativePath(relative))
                    return failed<PackDraft>(WorkspaceError::InvalidInput, "A preset path is invalid.");
                const path file = packDirectory(draft.workspaceId) / relative;
                const auto hash = win::sha256File(file);
                if (!hash.status.ok)
                    return failed<PackDraft>(WorkspaceError::Io, hash.status.message);
                if (hash.sha256 != entry.digest)
                    return failed<PackDraft>(WorkspaceError::InvalidInput, "A preset copy changed after publication.");
                const auto bytes = readBytes(file, 256 * 1024 * 1024);
                const std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
                const auto parsed = preset::parse(text);
                if (!parsed.valid() || parsed.document->uuid().value != entry.uuid)
                    return failed<PackDraft>(WorkspaceError::InvalidInput, "A preset copy is invalid.");
            }
            if (draft.cover) {
                const path relative = pathFromUtf8(draft.cover->relativePath);
                if (!safeRelativePath(relative))
                    return failed<PackDraft>(WorkspaceError::InvalidInput, "The cover path is invalid.");
                const auto hash = win::sha256File(packDirectory(draft.workspaceId) / relative);
                if (!hash.status.ok)
                    return failed<PackDraft>(WorkspaceError::Io, hash.status.message);
                if (hash.sha256 != draft.cover->digest)
                    return failed<PackDraft>(WorkspaceError::InvalidInput, "The cover copy changed after publication.");
            }
            return { WorkspaceError::None, {}, draft };
        } catch (const std::exception& error) {
            return failed<PackDraft>(WorkspaceError::Io, error.what());
        }
    }

    WorkspaceResult<PackDraft> publish(const PackDraft& draft)
    {
        const auto target = recordPath(draft.workspaceId);
        const auto temp = win::writeTempFile(target, textBytes(serializeDraft(draft)));
        if (!temp.status.ok)
            return failed<PackDraft>(WorkspaceError::Io, temp.status.message);
        if (fault(WorkspaceFault::BeforeRecordPublish)) {
            win::removeCreatedTemp(temp.path);
            return failed<PackDraft>(WorkspaceError::FaultInjected, "The workspace operation stopped.");
        }
        const auto status = win::replaceFile(temp.path, target);
        if (!status.ok) {
            win::removeCreatedTemp(temp.path);
            return failed<PackDraft>(WorkspaceError::Io, status.message);
        }
        return { WorkspaceError::None, {}, draft };
    }

    WorkspaceResult<PackDraft> copyAsset(const WorkspaceId& workspaceId,
                                         const path& source,
                                         bool cover)
    {
        auto loaded = load(workspaceId);
        if (!loaded.ok())
            return loaded;
        try {
            const auto reparse = win::hasReparsePoint(source);
            if (!reparse.status.ok)
                return failed<PackDraft>(WorkspaceError::Io, reparse.status.message);
            if (reparse.present)
                return failed<PackDraft>(WorkspaceError::InvalidInput, "The source uses a reparse point.");
            const auto sizeLimit = cover ? 64 * 1024 * 1024 : 256 * 1024 * 1024;
            auto bytes = readBytes(source, sizeLimit);
            std::string uuid;
            PresetType presetType = PresetType::Mpe;
            if (!cover) {
                const std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
                const auto parsed = preset::parse(text);
                if (!parsed.valid()) {
                    const auto& diagnostic = parsed.diagnostics().front();
                    return failed<PackDraft>(WorkspaceError::InvalidInput, diagnostic.message);
                }
                uuid = parsed.document->uuid().value;
                const auto type = preset::rootPresetType(*parsed.document);
                if (type)
                    presetType = *type == preset::PresetType::Mpe
                        ? PresetType::Mpe : PresetType::Standard;
                else {
                    const auto plan = preset::planRootPresetType(
                        *parsed.document, preset::PresetType::Mpe);
                    if (!plan.valid())
                        return failed<PackDraft>(WorkspaceError::InvalidInput,
                                                 "The preset type could not be added.");
                    const auto applied = preset::apply(*parsed.document, plan.plan);
                    if (!applied.valid())
                        return failed<PackDraft>(WorkspaceError::InvalidInput,
                                                 "The preset type edit failed.");
                    bytes = textBytes(*applied.document->bytes());
                }
                if (std::any_of(loaded.value.presets.begin(), loaded.value.presets.end(),
                                [&uuid](const PresetEntry& entry) { return entry.uuid == uuid; }))
                    return loaded;
            }

            const path relative = path(cover ? "cover" : "presets")
                / (newId() + (cover ? source.extension().generic_u8string() : ".equatorpreset"));
            const path target = packDirectory(workspaceId) / relative;
            std::error_code directoryError;
            std::filesystem::create_directories(target.parent_path(), directoryError);
            if (directoryError)
                return failed<PackDraft>(WorkspaceError::Io, directoryError.message());
            auto temp = win::writeTempFile(target, bytes);
            if (!temp.status.ok)
                return failed<PackDraft>(WorkspaceError::Io, temp.status.message);
            auto status = win::publishNewFile(temp.path, target);
            if (!status.ok) {
                win::removeCreatedTemp(temp.path);
                return failed<PackDraft>(WorkspaceError::Io, status.message);
            }
            if (fault(WorkspaceFault::AfterAssetPublish))
                return faultResult();

            const auto hash = win::sha256File(target);
            if (!hash.status.ok)
                return failed<PackDraft>(WorkspaceError::Io, hash.status.message);
            auto next = std::move(loaded.value);
            ++next.draftRevision;
            if (cover) {
                next.cover = CoverAsset { source.filename().generic_u8string(),
                    relative.generic_u8string(), hash.sha256, std::nullopt };
            } else {
                next.presets.push_back(PresetEntry { newId(), source.stem().generic_u8string(),
                    relative.generic_u8string(), std::move(uuid), hash.sha256,
                    presetType, true });
            }
            return publish(next);
        } catch (const std::exception& error) {
            return failed<PackDraft>(WorkspaceError::Io, error.what());
        }
    }
};

bool DraftStoreOpenResult::ok() const
{
    return store != nullptr && error == WorkspaceError::None;
}

DraftStore::DraftStore(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
DraftStore::~DraftStore() = default;
DraftStore::DraftStore(DraftStore&& other) noexcept = default;
DraftStore& DraftStore::operator=(DraftStore&& other) noexcept = default;

DraftStoreOpenResult DraftStore::open(const path& root, WorkspaceFaultHook faultHook)
{
    try {
        std::error_code error;
        std::filesystem::create_directories(root / "packs", error);
        if (error)
            return { {}, WorkspaceError::Io, error.message() };
        auto impl = std::make_unique<Impl>();
        impl->root = root;
        impl->packs = root / "packs";
        impl->faultHook = std::move(faultHook);
#ifdef _WIN32
        impl->lock = CreateFileW((root / "workspace.lock").c_str(),
            GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (impl->lock == INVALID_HANDLE_VALUE) {
            const DWORD code = GetLastError();
            return { {}, code == ERROR_SHARING_VIOLATION ? WorkspaceError::Busy : WorkspaceError::Io,
                std::system_category().message(static_cast<int>(code)) };
        }
#else
        impl->lock = ::open((root / "workspace.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        if (impl->lock < 0) {
            const int code = errno;
            return { {}, WorkspaceError::Io, std::generic_category().message(code) };
        }
        if (::flock(impl->lock, LOCK_EX | LOCK_NB) != 0) {
            const int code = errno;
            ::close(impl->lock);
            impl->lock = -1;
            return { {}, (code == EWOULDBLOCK || code == EAGAIN) ? WorkspaceError::Busy : WorkspaceError::Io,
                std::generic_category().message(code) };
        }
#endif
        return { std::unique_ptr<DraftStore>(new DraftStore(std::move(impl))), WorkspaceError::None, {} };
    } catch (const std::exception& exception) {
        return { {}, WorkspaceError::Io, exception.what() };
    }
}

DraftStoreOpenResult DraftStore::openDefault(WorkspaceFaultHook faultHook)
{
    const auto local = win::knownFolder(win::KnownFolder::LocalAppData);
    if (!local.status.ok)
        return { {}, WorkspaceError::Io, local.status.message };
    return open(local.path / "Solstice" / "Soundpacks", std::move(faultHook));
}

WorkspaceResult<std::vector<DraftLoadEntry>> DraftStore::list() const
{
    std::vector<DraftLoadEntry> entries;
    std::error_code error;
    for (const auto& directory : std::filesystem::directory_iterator(impl_->packs, error)) {
        if (!directory.is_directory())
            continue;
        const WorkspaceId workspaceId = directory.path().filename().generic_u8string();
        if (std::filesystem::exists(directory.path() / "deleted.json"))
            continue;
        if (!std::filesystem::exists(directory.path() / "pack.json"))
            continue;
        auto loaded = impl_->load(workspaceId);
        DraftLoadEntry entry;
        entry.workspaceId = workspaceId;
        entry.error = loaded.error;
        entry.message = loaded.message;
        if (loaded.ok())
            entry.draft = std::move(loaded.value);
        entries.push_back(std::move(entry));
    }
    if (error)
        return failed<std::vector<DraftLoadEntry>>(WorkspaceError::Io, error.message());
    std::sort(entries.begin(), entries.end(), [](const auto& left, const auto& right) {
        return left.workspaceId < right.workspaceId;
    });
    return { WorkspaceError::None, {}, std::move(entries) };
}

WorkspaceResult<PackDraft> DraftStore::create(std::string name)
{
    const auto workspaceId = newId();
    const path directory = impl_->packDirectory(workspaceId);
    std::error_code error;
    if (!std::filesystem::create_directories(directory / "presets", error) || error)
        return failed<PackDraft>(WorkspaceError::Io, error.message());
    if (!std::filesystem::create_directories(directory / "cover", error) || error)
        return failed<PackDraft>(WorkspaceError::Io, error.message());
    PackDraft draft;
    draft.workspaceId = workspaceId;
    draft.draftRevision = 1;
    draft.name = std::move(name);
    draft.manifestId = impl_->newManifestId(draft.name);
    draft.version = "1.0.0";
    // INSTALL shows "Back up existing pack and replace" first. The batch confirmation still asks for each replacement.
    draft.collisionPolicy = CollisionPolicy::Replace;
    return impl_->publish(draft);
}

WorkspaceResult<PackDraft> DraftStore::createWithCover(std::string name,
                                                       std::string coverName,
                                                       const std::vector<std::byte>& coverBytes)
{
    const WorkspaceId workspaceId = newId();
    const path directory = impl_->packDirectory(workspaceId);
    bool keep = false;
    struct CreateCleanup {
        const path& directory;
        bool& keep;
        ~CreateCleanup()
        {
            if (!keep) {
                std::error_code ignored;
                std::filesystem::remove_all(directory, ignored);
            }
        }
    } cleanup { directory, keep };
    try {
        std::error_code error;
        if (!std::filesystem::create_directories(directory / "presets", error) || error)
            return failed<PackDraft>(WorkspaceError::Io, error.message());
        if (!std::filesystem::create_directories(directory / "cover", error) || error)
            return failed<PackDraft>(WorkspaceError::Io, error.message());

        const auto relative = path("cover")
            / (newId() + pathFromUtf8(coverName).extension().generic_u8string());
        const auto target = directory / relative;
        const auto temp = win::writeTempFile(target, coverBytes);
        if (!temp.status.ok)
            return failed<PackDraft>(WorkspaceError::Io, temp.status.message);
        const auto published = win::publishNewFile(temp.path, target);
        if (!published.ok) {
            win::removeCreatedTemp(temp.path);
            return failed<PackDraft>(WorkspaceError::Io, published.message);
        }
        if (impl_->fault(WorkspaceFault::AfterAssetPublish))
            return faultResult();
        const auto hash = win::sha256File(target);
        if (!hash.status.ok)
            return failed<PackDraft>(WorkspaceError::Io, hash.status.message);

        PackDraft draft;
        draft.workspaceId = workspaceId;
        draft.draftRevision = 1;
        draft.name = std::move(name);
        draft.manifestId = impl_->newManifestId(draft.name);
        draft.version = "1.0.0";
        draft.collisionPolicy = CollisionPolicy::Replace;
        draft.cover = CoverAsset { std::move(coverName), pathText(relative), hash.sha256, std::nullopt };
        const auto result = impl_->publish(draft);
        if (result.ok())
            keep = true;
        return result;
    } catch (const std::exception& exception) {
        return failed<PackDraft>(WorkspaceError::Io, exception.what());
    }
}

WorkspaceResult<PackDraft> DraftStore::copyPreset(const WorkspaceId& workspaceId,
                                                  const path& source)
{
    return impl_->copyAsset(workspaceId, source, false);
}

WorkspaceResult<PackDraft> DraftStore::copyCover(const WorkspaceId& workspaceId,
                                                 const path& source)
{
    return impl_->copyAsset(workspaceId, source, true);
}

WorkspaceResult<PackDraft> DraftStore::importPack(const path& source)
{
    const auto prepared = prepareImport(source);
    if (!prepared.ok || !prepared.value)
        return failed<PackDraft>(WorkspaceError::InvalidInput, prepared.message);
    const WorkspaceId workspaceId = newId();
    const path directory = impl_->packDirectory(workspaceId);
    bool keep = false;
    struct ImportCleanup {
        const path& directory;
        bool& keep;
        ~ImportCleanup()
        {
            if (!keep) {
                std::error_code ignored;
                std::filesystem::remove_all(directory, ignored);
            }
        }
    } cleanup { directory, keep };
    try {
        std::error_code filesystemError;
        std::filesystem::create_directories(directory / "presets", filesystemError);
        if (filesystemError)
            return failed<PackDraft>(WorkspaceError::Io, filesystemError.message());
        std::filesystem::create_directories(directory / "cover", filesystemError);
        if (filesystemError) {
            std::filesystem::remove_all(directory, filesystemError);
            return failed<PackDraft>(WorkspaceError::Io, filesystemError.message());
        }

        PackDraft draft;
        draft.workspaceId = workspaceId;
        draft.draftRevision = 1;
        draft.name = prepared.value->name;
        draft.manifestId = prepared.value->manifestId;
        draft.version = prepared.value->version;
        draft.author = prepared.value->author;
        draft.description = prepared.value->description;
        draft.collisionPolicy = CollisionPolicy::Replace;
        for (const auto& sourcePreset : prepared.value->presets) {
            const auto relative = path("presets") / (newId() + ".equatorpreset");
            const auto target = directory / relative;
            const auto temp = win::writeTempFile(target, sourcePreset.bytes);
            if (!temp.status.ok)
                return failed<PackDraft>(WorkspaceError::Io, temp.status.message);
            const auto published = win::publishNewFile(temp.path, target);
            if (!published.ok) {
                win::removeCreatedTemp(temp.path);
                return failed<PackDraft>(WorkspaceError::Io, published.message);
            }
            const auto hash = win::sha256File(target);
            if (!hash.status.ok)
                return failed<PackDraft>(WorkspaceError::Io, hash.status.message);
            draft.presets.push_back({newId(), sourcePreset.displayName,
                pathText(relative), sourcePreset.uuid, hash.sha256,
                sourcePreset.type, true});
        }
        const auto relative = path("cover") / (newId() + ".jpg");
        const auto target = directory / relative;
        const auto temp = win::writeTempFile(target, prepared.value->coverMain);
        if (!temp.status.ok)
            return failed<PackDraft>(WorkspaceError::Io, temp.status.message);
        const auto published = win::publishNewFile(temp.path, target);
        if (!published.ok) {
            win::removeCreatedTemp(temp.path);
            return failed<PackDraft>(WorkspaceError::Io, published.message);
        }
        const auto hash = win::sha256File(target);
        if (!hash.status.ok)
            return failed<PackDraft>(WorkspaceError::Io, hash.status.message);
        draft.cover = CoverAsset { prepared.value->name + ".jpg",
            pathText(relative), hash.sha256, std::nullopt };
        const auto result = impl_->publish(draft);
        if (result.ok())
            keep = true;
        return result;
    } catch (const std::exception& exception) {
        return failed<PackDraft>(WorkspaceError::Io, exception.what());
    }
}

WorkspaceResult<PackDraft> DraftStore::update(PackDraft draft)
{
    auto current = impl_->load(draft.workspaceId);
    if (!current.ok())
        return current;
    if (current.value.draftRevision != draft.draftRevision)
        return failed<PackDraft>(WorkspaceError::StaleRevision, "The draft revision changed.");
    try {
        draft.savedRevision = current.value.savedRevision;
        for (auto& entry : draft.presets) {
            if (!validId(entry.entryId) || !validId(entry.uuid))
                return failed<PackDraft>(WorkspaceError::InvalidInput, "A preset entry is invalid.");
            const auto old = std::find_if(current.value.presets.begin(),
                current.value.presets.end(), [&](const auto& value) {
                    return value.entryId == entry.entryId;
                });
            if (old != current.value.presets.end() && old->type != entry.type) {
                const auto oldPath = impl_->packDirectory(draft.workspaceId)
                    / pathFromUtf8(old->relativePath);
                const auto bytes = readBytes(oldPath, 256 * 1024 * 1024);
                const std::string original(reinterpret_cast<const char*>(bytes.data()), bytes.size());
                const auto parsed = preset::parse(original);
                if (!parsed.valid())
                    return failed<PackDraft>(WorkspaceError::InvalidInput,
                                             "A copied preset is invalid.");
                const auto plan = preset::planRootPresetType(*parsed.document,
                    entry.type == PresetType::Mpe
                        ? preset::PresetType::Mpe : preset::PresetType::Standard);
                if (!plan.valid())
                    return failed<PackDraft>(WorkspaceError::InvalidInput,
                                             "The preset type edit is invalid.");
                const auto applied = preset::apply(*parsed.document, plan.plan);
                if (!applied.valid())
                    return failed<PackDraft>(WorkspaceError::InvalidInput,
                                             "The preset type edit failed.");
                const path relative = path("presets") / (newId() + ".equatorpreset");
                const path target = impl_->packDirectory(draft.workspaceId) / relative;
                auto temp = win::writeTempFile(target, textBytes(*applied.document->bytes()));
                if (!temp.status.ok)
                    return failed<PackDraft>(WorkspaceError::Io, temp.status.message);
                const auto published = win::publishNewFile(temp.path, target);
                if (!published.ok) {
                    win::removeCreatedTemp(temp.path);
                    return failed<PackDraft>(WorkspaceError::Io, published.message);
                }
                const auto hash = win::sha256File(target);
                if (!hash.status.ok)
                    return failed<PackDraft>(WorkspaceError::Io, hash.status.message);
                entry.relativePath = pathText(relative);
                entry.digest = hash.sha256;
            }
        }
        const auto verified = impl_->verifyAssets(draft);
        if (!verified.ok())
            return verified;
        if (draft.cover && !safeRelativePath(pathFromUtf8(draft.cover->relativePath)))
            return failed<PackDraft>(WorkspaceError::InvalidInput, "The cover path is invalid.");
        ++draft.draftRevision;
        return impl_->publish(draft);
    } catch (const std::exception& error) {
        return failed<PackDraft>(WorkspaceError::Io, error.what());
    }
}

WorkspaceResult<PackDraft> DraftStore::save(const WorkspaceId& workspaceId,
                                             std::uint64_t expectedRevision)
{
    auto loaded = impl_->load(workspaceId);
    if (!loaded.ok())
        return loaded;
    if (loaded.value.draftRevision != expectedRevision)
        return failed<PackDraft>(WorkspaceError::StaleRevision, "The draft revision changed.");
    loaded.value.savedRevision = loaded.value.draftRevision;
    return impl_->publish(loaded.value);
}

WorkspaceResult<PackDraft> DraftStore::duplicate(const WorkspaceId& source)
{
    auto loaded = impl_->load(source);
    if (!loaded.ok())
        return loaded;
    const auto verified = impl_->verifyAssets(loaded.value);
    if (!verified.ok())
        return verified;
    const auto targetId = newId();
    const path directory = impl_->packDirectory(targetId);
    try {
        std::error_code error;
        std::filesystem::create_directories(directory / "presets", error);
        if (error) return failed<PackDraft>(WorkspaceError::Io, error.message());
        std::filesystem::create_directories(directory / "cover", error);
        if (error) return failed<PackDraft>(WorkspaceError::Io, error.message());

        PackDraft copy = loaded.value;
        copy.workspaceId = targetId;
        copy.manifestId = impl_->newManifestId(copy.name);
        copy.draftRevision = 1;
        copy.savedRevision = 0;
        copy.lastInstallResult.reset();
        for (auto& entry : copy.presets) {
            const auto bytes = readBytes(impl_->packDirectory(source)
                / pathFromUtf8(entry.relativePath), 256 * 1024 * 1024);
            const std::string original(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            const auto parsed = preset::parse(original);
            if (!parsed.valid())
                return failed<PackDraft>(WorkspaceError::InvalidInput, "A copied preset is invalid.");
            entry.uuid = newId();
            const auto plan = preset::planRootUuid(*parsed.document, entry.uuid);
            if (!plan.valid())
                return failed<PackDraft>(WorkspaceError::InvalidInput, "A copied preset UUID is invalid.");
            const auto applied = preset::apply(*parsed.document, plan.plan);
            if (!applied.valid())
                return failed<PackDraft>(WorkspaceError::InvalidInput, "A copied preset UUID edit failed.");
            const auto& text = *applied.document->bytes();
            entry.relativePath = pathText(path("presets") / (newId() + ".equatorpreset"));
            entry.entryId = newId();
            const path asset = directory / pathFromUtf8(entry.relativePath);
            const auto temp = win::writeTempFile(asset, textBytes(text));
            if (!temp.status.ok)
                return failed<PackDraft>(WorkspaceError::Io, temp.status.message);
            const auto published = win::publishNewFile(temp.path, asset);
            if (!published.ok) {
                win::removeCreatedTemp(temp.path);
                return failed<PackDraft>(WorkspaceError::Io, published.message);
            }
            if (impl_->fault(WorkspaceFault::AfterAssetPublish))
                return faultResult();
            const auto hash = win::sha256File(asset);
            if (!hash.status.ok)
                return failed<PackDraft>(WorkspaceError::Io, hash.status.message);
            entry.digest = hash.sha256;
        }
        if (copy.cover) {
            const auto sourceRelativePath = pathFromUtf8(copy.cover->relativePath);
            const auto bytes = readBytes(impl_->packDirectory(source) / sourceRelativePath,
                                         64 * 1024 * 1024);
            const auto relative = path("cover")
                / (newId() + sourceRelativePath.extension().generic_u8string());
            const path asset = directory / relative;
            const auto temp = win::writeTempFile(asset, bytes);
            if (!temp.status.ok)
                return failed<PackDraft>(WorkspaceError::Io, temp.status.message);
            const auto published = win::publishNewFile(temp.path, asset);
            if (!published.ok) {
                win::removeCreatedTemp(temp.path);
                return failed<PackDraft>(WorkspaceError::Io, published.message);
            }
            if (impl_->fault(WorkspaceFault::AfterAssetPublish))
                return faultResult();
            const auto hash = win::sha256File(asset);
            if (!hash.status.ok)
                return failed<PackDraft>(WorkspaceError::Io, hash.status.message);
            copy.cover->relativePath = pathText(relative);
            copy.cover->digest = hash.sha256;
        }
        return impl_->publish(copy);
    } catch (const std::exception& error) {
        return failed<PackDraft>(WorkspaceError::Io, error.what());
    }
}

WorkspaceResult<PackDraft> DraftStore::remove(const WorkspaceId& workspaceId)
{
    auto loaded = impl_->load(workspaceId);
    if (!loaded.ok())
        return loaded;
    const path directory = impl_->packDirectory(workspaceId);
#ifdef _WIN32
    if (!MoveFileExW(impl_->recordPath(workspaceId).c_str(), (directory / "deleted.json").c_str(),
                     MOVEFILE_WRITE_THROUGH)) {
        const DWORD code = GetLastError();
        return failed<PackDraft>(WorkspaceError::Io,
                                 std::system_category().message(static_cast<int>(code)));
    }
#else
    const auto moved = win::publishNewFile(impl_->recordPath(workspaceId), directory / "deleted.json");
    if (!moved.ok)
        return failed<PackDraft>(WorkspaceError::Io, moved.message);
#endif
    const auto pinned = impl_->pinLifetimes.find(workspaceId);
    if (pinned != impl_->pinLifetimes.end()) {
        if (auto lifetime = pinned->second.lock()) {
            lifetime->deleted.store(true);
            return loaded;
        }
    }
    std::error_code error;
    std::filesystem::remove_all(directory, error);
    if (error)
        return failed<PackDraft>(WorkspaceError::Io, error.message());
    return loaded;
}

WorkspaceResult<PinnedDraft> DraftStore::pin(const WorkspaceId& workspaceId,
                                             std::uint64_t expectedRevision)
{
    auto loaded = impl_->load(workspaceId);
    if (!loaded.ok())
        return failed<PinnedDraft>(loaded.error, loaded.message);
    if (loaded.value.draftRevision != expectedRevision)
        return failed<PinnedDraft>(WorkspaceError::StaleRevision, "The draft revision changed.");
    const auto verified = impl_->verifyAssets(loaded.value);
    if (!verified.ok())
        return failed<PinnedDraft>(verified.error, verified.message);
    auto lifetime = impl_->pinLifetimes[workspaceId].lock();
    if (!lifetime) {
        lifetime = std::make_shared<PinLifetime>();
        lifetime->packDirectory = impl_->packDirectory(workspaceId);
        impl_->pinLifetimes[workspaceId] = lifetime;
    }
    PinnedDraft result;
    result.draft = std::move(loaded.value);
    for (const auto& entry : result.draft.presets)
        result.pins.push_back(detail::pinAsset(
            lifetime->packDirectory / pathFromUtf8(entry.relativePath), lifetime));
    if (result.draft.cover)
        result.pins.push_back(detail::pinAsset(
            lifetime->packDirectory / pathFromUtf8(result.draft.cover->relativePath), lifetime));
    return { WorkspaceError::None, {}, std::move(result) };
}

WorkspaceResult<PackDraft> DraftStore::recordInstallResult(const PackResult& result)
{
    auto loaded = impl_->load(result.workspaceId);
    if (!loaded.ok())
        return loaded;
    loaded.value.lastInstallResult = result;
    return impl_->publish(loaded.value);
}

path DraftStore::assetPath(const WorkspaceId& workspaceId, const path& relativePath) const
{
    if (!validId(workspaceId) || !safeRelativePath(relativePath))
        return {};
    const auto loaded = impl_->load(workspaceId);
    if (!loaded.ok())
        return {};
    const auto value = relativePath.generic_u8string();
    for (const auto& entry : loaded.value.presets)
        if (entry.relativePath == value)
            return impl_->packDirectory(workspaceId) / relativePath;
    if (loaded.value.cover && loaded.value.cover->relativePath == value)
        return impl_->packDirectory(workspaceId) / relativePath;
    return {};
}

} // namespace solstice::soundpacks
