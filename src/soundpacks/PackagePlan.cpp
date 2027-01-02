#include "PackagePlan.h"
#include "SoundpackPaths.h"

#include "Preset.h"
#include "Win.h"

#ifdef _WIN32
#include <Windows.h>
#include <objidl.h>
#include <ole2.h>
#include <bcrypt.h>
#include <gdiplus.h>
#include <wrl/client.h>
#else
#include <csetjmp>
#include <cstdio>
#include <cstring>
#include <jpeglib.h>
#include <png.h>
#include <sys/stat.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

#ifdef _WIN32
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "gdiplus.lib")
#endif

namespace solstice::soundpacks {
namespace {

using path = std::filesystem::path;

constexpr std::size_t maxImportFileSize = 256 * 1024 * 1024;

std::string textOf(const std::vector<std::byte>& bytes)
{
    return { reinterpret_cast<const char*>(bytes.data()), bytes.size() };
}

std::vector<std::byte> bytesOf(std::string_view text)
{
    std::vector<std::byte> bytes(text.size());
    if (!text.empty())
        std::memcpy(bytes.data(), text.data(), text.size());
    return bytes;
}

std::vector<std::byte> readFileBytes(const path& file)
{
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input)
        throw std::runtime_error("The source file cannot be read.");
    const auto size = input.tellg();
    if (size < 0 || static_cast<unsigned long long>(size) > maxImportFileSize)
        throw std::runtime_error("The source file is too large.");
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    input.seekg(0);
    if (!bytes.empty())
        input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!input && !bytes.empty())
        throw std::runtime_error("The source file could not be read completely.");
    return bytes;
}

#ifdef _WIN32
std::string wideToUtf8(std::wstring_view text)
{
    if (text.empty())
        return {};
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (size <= 0)
        throw std::runtime_error("The XML text has invalid Unicode.");
    std::string output(static_cast<std::size_t>(size), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
            static_cast<int>(text.size()), output.data(), size, nullptr, nullptr) != size)
        throw std::runtime_error("The XML text has invalid Unicode.");
    return output;
}

std::string decodeXmlBytes(const std::vector<std::byte>& input)
{
    if (input.size() >= 2
        && input[0] == std::byte { 0xff } && input[1] == std::byte { 0xfe }) {
        const std::size_t size = (input.size() - 2) / 2;
        if ((input.size() - 2) % 2 != 0)
            throw std::runtime_error("The UTF-16 XML ends inside one character.");
        return wideToUtf8({ reinterpret_cast<const wchar_t*>(input.data() + 2), size });
    }
    std::size_t start = 0;
    if (input.size() >= 3 && input[0] == std::byte { 0xef }
        && input[1] == std::byte { 0xbb } && input[2] == std::byte { 0xbf })
        start = 3;
    const auto text = std::string(reinterpret_cast<const char*>(input.data() + start),
                                  input.size() - start);
    int wideSize = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), nullptr, 0);
    if (wideSize == 0 && !text.empty())
        throw std::runtime_error("The XML is not UTF-8 or UTF-16 LE.");
    std::wstring wide(static_cast<std::size_t>(wideSize), L'\0');
    if (wideSize != 0 && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
            text.data(), static_cast<int>(text.size()), wide.data(), wideSize) != wideSize)
        throw std::runtime_error("The XML is not valid UTF-8.");
    return text;
}
#else
void appendUtf8(std::string& out, std::uint32_t cp)
{
    if (cp < 0x80u) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800u) {
        out.push_back(static_cast<char>(0xc0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3fu)));
    } else if (cp < 0x10000u) {
        out.push_back(static_cast<char>(0xe0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3fu)));
    } else {
        out.push_back(static_cast<char>(0xf0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3fu)));
    }
}

bool isValidUtf8(std::string_view text)
{
    std::size_t i = 0;
    const std::size_t n = text.size();
    while (i < n) {
        const auto b0 = static_cast<unsigned char>(text[i]);
        if (b0 < 0x80u) {
            ++i;
        } else if (b0 >= 0xc2u && b0 <= 0xdfu) {
            if (i + 1 >= n || (static_cast<unsigned char>(text[i + 1]) & 0xc0u) != 0x80u)
                return false;
            i += 2;
        } else if (b0 >= 0xe0u && b0 <= 0xefu) {
            if (i + 2 >= n)
                return false;
            const auto b1 = static_cast<unsigned char>(text[i + 1]);
            const auto b2 = static_cast<unsigned char>(text[i + 2]);
            if ((b1 & 0xc0u) != 0x80u || (b2 & 0xc0u) != 0x80u)
                return false;
            if ((b0 == 0xe0u && b1 < 0xa0u) || (b0 == 0xedu && b1 >= 0xa0u))
                return false;
            i += 3;
        } else if (b0 >= 0xf0u && b0 <= 0xf4u) {
            if (i + 3 >= n)
                return false;
            const auto b1 = static_cast<unsigned char>(text[i + 1]);
            const auto b2 = static_cast<unsigned char>(text[i + 2]);
            const auto b3 = static_cast<unsigned char>(text[i + 3]);
            if ((b1 & 0xc0u) != 0x80u || (b2 & 0xc0u) != 0x80u || (b3 & 0xc0u) != 0x80u)
                return false;
            if ((b0 == 0xf0u && b1 < 0x90u) || (b0 == 0xf4u && b1 >= 0x90u))
                return false;
            i += 4;
        } else {
            return false;
        }
    }
    return true;
}

std::string decodeXmlBytes(const std::vector<std::byte>& input)
{
    if (input.size() >= 2
        && input[0] == std::byte { 0xff } && input[1] == std::byte { 0xfe }) {
        if ((input.size() - 2) % 2 != 0)
            throw std::runtime_error("The UTF-16 XML ends inside one character.");
        std::string out;
        const std::size_t units = (input.size() - 2) / 2;
        out.reserve(units);
        const auto* raw = reinterpret_cast<const unsigned char*>(input.data() + 2);
        for (std::size_t i = 0; i < units; ++i) {
            const std::uint32_t u = static_cast<std::uint32_t>(raw[i * 2])
                | (static_cast<std::uint32_t>(raw[i * 2 + 1]) << 8);
            if (u >= 0xd800u && u <= 0xdbffu) {
                if (i + 1 >= units)
                    throw std::runtime_error("The XML text has invalid Unicode.");
                const std::uint32_t lo = static_cast<std::uint32_t>(raw[(i + 1) * 2])
                    | (static_cast<std::uint32_t>(raw[(i + 1) * 2 + 1]) << 8);
                if (lo < 0xdc00u || lo > 0xdfffu)
                    throw std::runtime_error("The XML text has invalid Unicode.");
                ++i;
                appendUtf8(out, 0x10000u + (((u - 0xd800u) << 10) | (lo - 0xdc00u)));
            } else if (u >= 0xdc00u && u <= 0xdfffu) {
                throw std::runtime_error("The XML text has invalid Unicode.");
            } else {
                appendUtf8(out, u);
            }
        }
        return out;
    }
    std::size_t start = 0;
    if (input.size() >= 3 && input[0] == std::byte { 0xef }
        && input[1] == std::byte { 0xbb } && input[2] == std::byte { 0xbf })
        start = 3;
    const auto text = std::string(reinterpret_cast<const char*>(input.data() + start),
                                  input.size() - start);
    if (!isValidUtf8(text))
        throw std::runtime_error("The XML is not valid UTF-8.");
    return text;
}
#endif

std::string xmlEscape(std::string_view text, bool attribute)
{
    std::string output;
    for (const char character : text) {
        switch (character) {
        case '&': output += "&amp;"; break;
        case '<': output += "&lt;"; break;
        case '>': output += "&gt;"; break;
        case '"': output += attribute ? "&quot;" : "\""; break;
        default: output.push_back(character);
        }
    }
    return output;
}

bool validXmlText(std::string_view text)
{
    return std::all_of(text.begin(), text.end(), [](unsigned char character) {
        return character >= 0x20 || character == '\t' || character == '\n'
            || character == '\r';
    });
}

bool validUuid(std::string_view value)
{
    return value.size() == 32
        && std::all_of(value.begin(), value.end(), [](char character) {
               return (character >= '0' && character <= '9')
                   || (character >= 'a' && character <= 'f');
           });
}

bool validVersion(std::string_view value)
{
    int dots = 0;
    bool number = false;
    for (const char character : value) {
        if (character == '.') {
            if (!number)
                return false;
            ++dots;
            number = false;
        } else if (character >= '0' && character <= '9') {
            number = true;
        } else {
            return false;
        }
    }
    return dots == 2 && number;
}

bool validPackId(std::string_view value)
{
    int labels = 0;
    bool first = true;
    bool lastWasAlnum = false;
    for (const char character : value) {
        if (character == '.') {
            if (first || !lastWasAlnum)
                return false;
            ++labels;
            first = true;
            lastWasAlnum = false;
            continue;
        }
        const bool lower = character >= 'a' && character <= 'z';
        const bool digit = character >= '0' && character <= '9';
        const bool hyphen = character == '-';
        if ((!lower && !digit && !hyphen) || (first && hyphen))
            return false;
        first = false;
        lastWasAlnum = lower || digit;
    }
    return labels >= 1 && lastWasAlnum;
}

bool safeComponent(std::string_view name)
{
    if (name.empty() || name.size() > 240 || name.front() == ' ' || name.back() == ' '
        || name.back() == '.')
        return false;
    for (const unsigned char character : name)
        if (character < 0x20)
            return false;
    try {
        const auto text = std::string(name);
        const auto wide = std::filesystem::u8path(text).wstring();
        return detail::safeWindowsFileNameComponent(wide) && name != "."
            && name != "..";
    } catch (...) {
        return false;
    }
}

bool safeRelativePath(const path& relative)
{
    if (relative.empty() || relative.is_absolute() || relative.has_root_name())
        return false;
    const auto text = relative.generic_u8string();
    if (text.find('\\') != std::string::npos || text.find(':') != std::string::npos)
        return false;
    for (const auto& part : relative) {
        const auto name = part.generic_u8string();
        if (part == "." || part == ".." || !safeComponent(name))
            return false;
    }
    return true;
}

std::string safeFileStem(std::string_view input)
{
    std::string result;
    for (const unsigned char character : input) {
        if (character < 0x20 || std::string_view("<>:\"/\\|?*").find(
                static_cast<char>(character)) != std::string_view::npos)
            result.push_back('_');
        else
            result.push_back(static_cast<char>(character));
    }
    while (!result.empty() && (result.back() == ' ' || result.back() == '.'))
        result.pop_back();
    while (!result.empty() && result.front() == ' ')
        result.erase(result.begin());
    if (result.empty())
        result = "Preset";
    if (!safeComponent(result))
        result = "_" + result;
    if (result.size() > 180)
        result.resize(180);
    return result;
}

std::optional<std::string> sha256Bytes(const std::vector<std::byte>& bytes)
{
#ifdef _WIN32
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::array<unsigned char, 32> digest {};
    DWORD hashSize = 0;
    DWORD received = 0;
    long status = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    if (status >= 0)
        status = BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0);
    if (status >= 0)
        status = BCryptGetProperty(hash, BCRYPT_HASH_LENGTH,
            reinterpret_cast<PUCHAR>(&hashSize), sizeof(hashSize), &received, 0);
    if (status >= 0 && !bytes.empty())
        status = BCryptHashData(hash, reinterpret_cast<PUCHAR>(
            const_cast<std::byte*>(bytes.data())), static_cast<ULONG>(bytes.size()), 0);
    if (status >= 0)
        status = BCryptFinishHash(hash, digest.data(), hashSize, 0);
    if (hash)
        BCryptDestroyHash(hash);
    if (algorithm)
        BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0)
        return std::nullopt;
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string output;
    for (const unsigned char value : digest) {
        output.push_back(hex[value >> 4]);
        output.push_back(hex[value & 0xf]);
    }
    return output;
#else
    const auto result = win::sha256Bytes(
        { reinterpret_cast<const char*>(bytes.data()), bytes.size() });
    if (!result.status.ok)
        return std::nullopt;
    return result.sha256;
#endif
}

std::optional<std::string> directoryFileId(const path& directory)
{
#ifdef _WIN32
    const HANDLE handle = CreateFileW(directory.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return std::nullopt;
    FILE_ID_INFO id {};
    const bool read = GetFileInformationByHandleEx(handle, FileIdInfo, &id, sizeof(id)) != FALSE;
    CloseHandle(handle);
    if (!read)
        return std::nullopt;
    std::ostringstream output;
    output << std::hex << std::uppercase << std::setw(16) << std::setfill('0')
           << id.VolumeSerialNumber << ':';
    for (const BYTE byte : id.FileId.Identifier)
        output << std::setw(2) << static_cast<unsigned>(byte);
    return output.str();
#else
    struct stat st {};
    if (::stat(directory.c_str(), &st) != 0)
        return std::nullopt;
    std::ostringstream output;
    output << std::hex << std::uppercase << std::setw(16) << std::setfill('0')
           << static_cast<unsigned long long>(st.st_dev) << ':'
           << std::setw(16) << static_cast<unsigned long long>(st.st_ino);
    return output.str();
#endif
}

std::string readFileText(const path& file)
{
    return decodeXmlBytes(readFileBytes(file));
}

class Xml {
public:
    explicit Xml(std::string input) : input_(std::move(input)) {}

    void requireRoot(std::string_view name)
    {
        skip();
        if (consume("<?"))
            skipUntil("?>");
        skip();
        if (input_.find("!DOCTYPE") != std::string::npos
            || input_.find("<!ENTITY") != std::string::npos)
            fail("External XML declarations are not allowed.");
        if (!consume("<"))
            fail("The XML root is missing.");
        root_ = readName();
        if (root_ != name)
            fail("The SoundPack root is missing.");
        attributes_ = readAttributes(false);
        if (consumes("/>"))
            fail("The SoundPack root is empty.");
        consume(">");
        insideRoot_ = true;
    }

    bool next(std::string& name, std::map<std::string, std::string>& attributes,
              std::string& content, bool& selfClosing)
    {
        if (!insideRoot_)
            return false;
        skip();
        if (consume("</")) {
            const auto close = readName();
            if (close != root_ || !consumes(">"))
                fail("The SoundPack root is not closed.");
            insideRoot_ = false;
            skip();
            if (position_ != input_.size())
                fail("Data follows the SoundPack root.");
            return false;
        }
        if (!consume("<"))
            fail("A SoundPack child element is missing.");
        name = readName();
        attributes = readAttributes(false);
        selfClosing = consumes("/>");
        if (selfClosing)
            return true;
        if (!consume(">"))
            fail("An element is not closed.");
        const auto start = position_;
        while (position_ < input_.size() && input_[position_] != '<')
            ++position_;
        content = decodeEntities(input_.substr(start, position_ - start));
        if (!consume("</"))
            fail("An element closing tag is missing.");
        if (readName() != name || !consume(">"))
            fail("The element closing tag does not match.");
        return true;
    }

    const std::map<std::string, std::string>& rootAttributes() const { return attributes_; }

private:
    [[noreturn]] void fail(const char* message) const
    { throw std::invalid_argument(message); }

    void skip()
    {
        while (position_ < input_.size()
            && std::isspace(static_cast<unsigned char>(input_[position_])))
            ++position_;
    }

    bool consume(std::string_view expected)
    {
        skip();
        return consumes(expected);
    }

    bool consumes(std::string_view expected)
    {
        if (input_.substr(position_, expected.size()) != expected)
            return false;
        position_ += expected.size();
        return true;
    }

    void skipUntil(std::string_view value)
    {
        const auto found = input_.find(value, position_);
        if (found == std::string::npos)
            fail("The XML declaration is incomplete.");
        position_ = found + value.size();
    }

    std::string readName()
    {
        skip();
        const auto start = position_;
        while (position_ < input_.size()) {
            const unsigned char character = static_cast<unsigned char>(input_[position_]);
            if (!(std::isalnum(character) || character == '_' || character == ':' || character == '-'))
                break;
            ++position_;
        }
        if (position_ == start)
            fail("An XML name is missing.");
        return input_.substr(start, position_ - start);
    }

    std::map<std::string, std::string> readAttributes(bool)
    {
        std::map<std::string, std::string> values;
        for (;;) {
            skip();
            if (position_ >= input_.size() || input_[position_] == '>'
                || input_.compare(position_, 2, "/>") == 0)
                break;
            const auto name = readName();
            if (!consume("="))
                fail("An XML attribute has no equals sign.");
            skip();
            if (position_ >= input_.size()
                || (input_[position_] != '"' && input_[position_] != '\''))
                fail("An XML attribute is not quoted.");
            const char quote = input_[position_++];
            const auto start = position_;
            while (position_ < input_.size() && input_[position_] != quote)
                ++position_;
            if (position_ >= input_.size())
                fail("An XML attribute is not closed.");
            auto decoded = decodeEntities(input_.substr(start, position_ - start));
            ++position_;
            if (!values.emplace(std::move(name), std::move(decoded)).second)
                fail("An XML attribute is duplicate.");
        }
        return values;
    }

    static unsigned digitValue(char character)
    {
        if (character >= '0' && character <= '9')
            return static_cast<unsigned>(character - '0');
        if (character >= 'a' && character <= 'f')
            return static_cast<unsigned>(character - 'a' + 10);
        if (character >= 'A' && character <= 'F')
            return static_cast<unsigned>(character - 'A' + 10);
        return 16;
    }

    static void appendUtf8(unsigned code, std::string& text)
    {
        if (code == 0 || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff))
            throw std::invalid_argument("An XML character reference is invalid.");
        if (code < 0x80)
            text.push_back(static_cast<char>(code));
        else if (code < 0x800) {
            text.push_back(static_cast<char>(0xc0 | (code >> 6)));
            text.push_back(static_cast<char>(0x80 | (code & 0x3f)));
        } else if (code < 0x10000) {
            text.push_back(static_cast<char>(0xe0 | (code >> 12)));
            text.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
            text.push_back(static_cast<char>(0x80 | (code & 0x3f)));
        } else {
            text.push_back(static_cast<char>(0xf0 | (code >> 18)));
            text.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3f)));
            text.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
            text.push_back(static_cast<char>(0x80 | (code & 0x3f)));
        }
    }

    static std::string decodeEntities(std::string_view value)
    {
        std::string output;
        for (std::size_t index = 0; index < value.size();) {
            if (value[index] != '&') {
                output.push_back(value[index++]);
                continue;
            }
            const auto end = value.find(';', index);
            if (end == std::string_view::npos)
                throw std::invalid_argument("An XML entity is incomplete.");
            const auto entity = value.substr(index + 1, end - index - 1);
            if (entity == "amp") output.push_back('&');
            else if (entity == "lt") output.push_back('<');
            else if (entity == "gt") output.push_back('>');
            else if (entity == "quot") output.push_back('"');
            else if (entity == "apos") output.push_back('\'');
            else {
                if (entity.empty() || entity.front() != '#')
                    throw std::invalid_argument("An XML entity is unsupported.");
                unsigned code = 0;
                const bool hex = entity.size() > 1 && (entity[1] == 'x' || entity[1] == 'X');
                for (std::size_t digit = hex ? 2 : 1; digit < entity.size(); ++digit) {
                    const unsigned digitNumber = digitValue(entity[digit]);
                    const unsigned base = hex ? 16U : 10U;
                    if (digitNumber >= base || code > (0x10ffff - digitNumber) / base)
                        throw std::invalid_argument("An XML character reference is invalid.");
                    code = code * base + digitNumber;
                }
                appendUtf8(code, output);
            }
            index = end + 1;
        }
        return output;
    }

    std::string input_;
    std::size_t position_ = 0;
    std::string root_;
    std::map<std::string, std::string> attributes_;
    bool insideRoot_ = false;
};

struct ImportedManifest {
    std::map<std::string, std::string> root;
    std::string author;
    std::string description;
    std::string descriptionLanguage;
    std::vector<ManifestPreset> presets;
    bool cover = false;
};

const std::string& attribute(const std::map<std::string, std::string>& values,
                             std::string_view name)
{
    const auto found = values.find(std::string(name));
    if (found == values.end())
        throw std::invalid_argument("A required XML attribute is missing.");
    return found->second;
}

ImportedManifest parseManifest(const path& file)
{
    Xml xml(readFileText(file));
    xml.requireRoot("SoundPack");
    ImportedManifest result;
    result.root = xml.rootAttributes();
    std::string name;
    std::map<std::string, std::string> attributes;
    std::string content;
    bool selfClosing = false;
    while (xml.next(name, attributes, content, selfClosing)) {
        if (name == "CoverArt") {
            if (!selfClosing)
                throw std::invalid_argument("CoverArt is not an empty element.");
            result.cover = true;
        } else if (name == "Author") {
            if (selfClosing)
                throw std::invalid_argument("Author is empty.");
            result.author = content;
        } else if (name == "Description") {
            if (selfClosing)
                throw std::invalid_argument("Description is empty.");
            result.description = content;
            result.descriptionLanguage = attribute(attributes, "lang");
        } else if (name == "Preset") {
            if (!selfClosing)
                throw std::invalid_argument("Preset is not an empty element.");
            result.presets.push_back({attribute(attributes, "name"),
                                      attribute(attributes, "path"),
                                      attribute(attributes, "uuid")});
            const auto engine = attribute(attributes, "engine");
            if (engine != "Equator2")
                throw std::invalid_argument("A preset engine is unsupported.");
        } else if (name != "Dimension" && name != "Colour1" && name != "Colour2") {
            throw std::invalid_argument("A manifest element is unsupported.");
        }
    }
    return result;
}

PackErrorDetail error(std::string code, std::string message, const path& file = {},
                      std::string field = {})
{
    return { std::move(code), std::move(message), file, std::move(field) };
}

PackResult packError(const PinnedDraft& draft, std::vector<PackErrorDetail> details)
{
    return { draft.draft.workspaceId, draft.draft.draftRevision,
             PackStatus::InvalidInput, std::move(details) };
}

std::string packField(std::string_view name, std::string_view field)
{
    return "pack:" + std::string(name) + ":" + std::string(field);
}

std::string presetField(const PresetEntry& entry, std::string_view field)
{
    return "preset:" + entry.entryId + ":" + entry.displayName + ":" + std::string(field);
}

std::vector<PackErrorDetail> errorsForPack(
    const PackDraft& draft, const std::vector<PackErrorDetail>& source)
{
    std::vector<PackErrorDetail> output;
    for (const auto& detail : source) {
        output.push_back({
            detail.code,
            "Pack \"" + draft.name + "\", pack row: " + detail.message,
            detail.path,
            packField(draft.name, detail.field.empty() ? "pack" : detail.field)
        });
    }
    return output;
}

#ifdef _WIN32
struct GdiPlus {
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    GdiPlus()
    {
        if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok)
            throw std::runtime_error("The image system did not start.");
    }
    ~GdiPlus() { Gdiplus::GdiplusShutdown(token); }
};

bool jpegEncoder(CLSID& clsid)
{
    UINT size = 0;
    UINT count = 0;
    if (Gdiplus::GetImageEncodersSize(&count, &size) != Gdiplus::Ok || size == 0)
        return false;
    auto buffer = std::make_unique<std::byte[]>(size);
    auto* encoders = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buffer.get());
    if (Gdiplus::GetImageEncoders(count, size, encoders) != Gdiplus::Ok)
        return false;
    for (UINT index = 0; index < count; ++index)
        if (std::wstring(encoders[index].MimeType) == L"image/jpeg") {
            clsid = encoders[index].Clsid;
            return true;
        }
    return false;
}

std::vector<std::byte> encodeJpeg(Gdiplus::Bitmap& source, Gdiplus::Rect region, int width, int height,
                                  CLSID encoder)
{
    Gdiplus::Bitmap output(width, height, PixelFormat24bppRGB);
    Gdiplus::Graphics graphics(&output);
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    if (graphics.DrawImage(&source, Gdiplus::Rect(0, 0, width, height),
            region.X, region.Y, region.Width, region.Height, Gdiplus::UnitPixel) != Gdiplus::Ok)
        throw std::runtime_error("The cover image did not resize.");
    IStream* rawStream = nullptr;
    if (CreateStreamOnHGlobal(nullptr, TRUE, &rawStream) != S_OK)
        throw std::runtime_error("The cover output stream did not open.");
    Microsoft::WRL::ComPtr<IStream> stream;
    stream.Attach(rawStream);
    Gdiplus::EncoderParameters parameters {};
    parameters.Count = 1;
    parameters.Parameter[0].Guid = Gdiplus::EncoderQuality;
    parameters.Parameter[0].Type = Gdiplus::EncoderParameterValueTypeLong;
    parameters.Parameter[0].NumberOfValues = 1;
    ULONG quality = 92;
    parameters.Parameter[0].Value = &quality;
    if (output.Save(stream.Get(), &encoder, &parameters) != Gdiplus::Ok)
        throw std::runtime_error("The cover JPEG did not save.");
    STATSTG stat {};
    if (stream->Stat(&stat, STATFLAG_NONAME) != S_OK
        || stat.cbSize.QuadPart <= 0
        || stat.cbSize.QuadPart > maxImportFileSize)
        throw std::runtime_error("The cover JPEG has an invalid size.");
    LARGE_INTEGER zero {};
    ULARGE_INTEGER ignored {};
    if (stream->Seek(zero, STREAM_SEEK_SET, &ignored) != S_OK)
        throw std::runtime_error("The cover output did not rewind.");
    std::vector<std::byte> bytes(static_cast<std::size_t>(stat.cbSize.QuadPart));
    ULONG read = 0;
    if (stream->Read(bytes.data(), static_cast<ULONG>(bytes.size()), &read) != S_OK
        || read != bytes.size())
        throw std::runtime_error("The cover JPEG could not be read.");
    return bytes;
}
#else
struct RgbImage {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> pixels; // RGB24
};

struct JpegErrorMgr {
    jpeg_error_mgr pub;
    std::jmp_buf jump;
};

void jpegErrorExit(j_common_ptr info)
{
    auto* mgr = reinterpret_cast<JpegErrorMgr*>(info->err);
    std::longjmp(mgr->jump, 1);
}

bool decodePng(const path& file, RgbImage& out)
{
    FILE* fp = std::fopen(file.c_str(), "rb");
    if (fp == nullptr)
        return false;
    unsigned char sig[8] {};
    if (std::fread(sig, 1, 8, fp) != 8 || png_sig_cmp(sig, 0, 8) != 0) {
        std::fclose(fp);
        return false;
    }
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    if (png == nullptr) {
        std::fclose(fp);
        return false;
    }
    png_infop info = png_create_info_struct(png);
    if (info == nullptr) {
        png_destroy_read_struct(&png, nullptr, nullptr);
        std::fclose(fp);
        return false;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, nullptr);
        std::fclose(fp);
        return false;
    }
    png_init_io(png, fp);
    png_set_sig_bytes(png, 8);
    png_read_info(png, info);
    const auto width = png_get_image_width(png, info);
    const auto height = png_get_image_height(png, info);
    if (width == 0 || height == 0 || width > 10000 || height > 10000) {
        png_destroy_read_struct(&png, &info, nullptr);
        std::fclose(fp);
        return false;
    }
    const auto colorType = png_get_color_type(png, info);
    const auto bitDepth = png_get_bit_depth(png, info);
    if (bitDepth == 16)
        png_set_strip_16(png);
    if (colorType == PNG_COLOR_TYPE_PALETTE)
        png_set_palette_to_rgb(png);
    if (colorType == PNG_COLOR_TYPE_GRAY && bitDepth < 8)
        png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS))
        png_set_tRNS_to_alpha(png);
    if (colorType == PNG_COLOR_TYPE_GRAY || colorType == PNG_COLOR_TYPE_GRAY_ALPHA)
        png_set_gray_to_rgb(png);
    if (colorType & PNG_COLOR_MASK_ALPHA)
        png_set_strip_alpha(png);
    png_set_filler(png, 0xff, PNG_FILLER_AFTER);
    png_read_update_info(png, info);

    out.width = static_cast<int>(width);
    out.height = static_cast<int>(height);
    std::vector<unsigned char> rgba(static_cast<std::size_t>(width) * height * 4);
    std::vector<png_bytep> rows(height);
    for (png_uint_32 y = 0; y < height; ++y)
        rows[y] = rgba.data() + static_cast<std::size_t>(y) * width * 4;
    png_read_image(png, rows.data());
    png_destroy_read_struct(&png, &info, nullptr);
    std::fclose(fp);

    out.pixels.resize(static_cast<std::size_t>(width) * height * 3);
    for (std::size_t i = 0, n = static_cast<std::size_t>(width) * height; i < n; ++i) {
        out.pixels[i * 3 + 0] = rgba[i * 4 + 0];
        out.pixels[i * 3 + 1] = rgba[i * 4 + 1];
        out.pixels[i * 3 + 2] = rgba[i * 4 + 2];
    }
    return true;
}

bool decodeJpeg(const path& file, RgbImage& out)
{
    FILE* fp = std::fopen(file.c_str(), "rb");
    if (fp == nullptr)
        return false;
    jpeg_decompress_struct cinfo {};
    JpegErrorMgr jerr {};
    cinfo.err = jpeg_std_error(&jerr.pub);
    jerr.pub.error_exit = jpegErrorExit;
    if (setjmp(jerr.jump)) {
        jpeg_destroy_decompress(&cinfo);
        std::fclose(fp);
        return false;
    }
    jpeg_create_decompress(&cinfo);
    jpeg_stdio_src(&cinfo, fp);
    jpeg_read_header(&cinfo, TRUE);
    cinfo.out_color_space = JCS_RGB;
    jpeg_start_decompress(&cinfo);
    if (cinfo.output_width == 0 || cinfo.output_height == 0
        || cinfo.output_width > 10000 || cinfo.output_height > 10000) {
        jpeg_destroy_decompress(&cinfo);
        std::fclose(fp);
        return false;
    }
    out.width = static_cast<int>(cinfo.output_width);
    out.height = static_cast<int>(cinfo.output_height);
    out.pixels.resize(static_cast<std::size_t>(out.width) * out.height * 3);
    while (cinfo.output_scanline < cinfo.output_height) {
        unsigned char* row = out.pixels.data()
            + static_cast<std::size_t>(cinfo.output_scanline) * out.width * 3;
        jpeg_read_scanlines(&cinfo, &row, 1);
    }
    jpeg_finish_decompress(&cinfo);
    jpeg_destroy_decompress(&cinfo);
    std::fclose(fp);
    return true;
}

RgbImage cropAndResizeBilinear(const RgbImage& src, int rx, int ry, int rw, int rh,
                               int outW, int outH)
{
    RgbImage dst;
    dst.width = outW;
    dst.height = outH;
    dst.pixels.resize(static_cast<std::size_t>(outW) * outH * 3);
    for (int y = 0; y < outH; ++y) {
        const double sy = ry + (static_cast<double>(y) + 0.5) * rh / outH - 0.5;
        const int y0 = std::clamp(static_cast<int>(std::floor(sy)), ry, ry + rh - 1);
        const int y1 = std::min(y0 + 1, ry + rh - 1);
        const double fy = std::clamp(sy - y0, 0.0, 1.0);
        for (int x = 0; x < outW; ++x) {
            const double sx = rx + (static_cast<double>(x) + 0.5) * rw / outW - 0.5;
            const int x0 = std::clamp(static_cast<int>(std::floor(sx)), rx, rx + rw - 1);
            const int x1 = std::min(x0 + 1, rx + rw - 1);
            const double fx = std::clamp(sx - x0, 0.0, 1.0);
            for (int c = 0; c < 3; ++c) {
                const double p00 = src.pixels[(static_cast<std::size_t>(y0) * src.width + x0) * 3 + c];
                const double p10 = src.pixels[(static_cast<std::size_t>(y0) * src.width + x1) * 3 + c];
                const double p01 = src.pixels[(static_cast<std::size_t>(y1) * src.width + x0) * 3 + c];
                const double p11 = src.pixels[(static_cast<std::size_t>(y1) * src.width + x1) * 3 + c];
                const double top = p00 + (p10 - p00) * fx;
                const double bot = p01 + (p11 - p01) * fx;
                const double val = top + (bot - top) * fy;
                dst.pixels[(static_cast<std::size_t>(y) * outW + x) * 3 + c] =
                    static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(val)), 0, 255));
            }
        }
    }
    return dst;
}

std::vector<std::byte> encodeRgbJpeg(const RgbImage& img, int quality = 92)
{
    jpeg_compress_struct cinfo {};
    JpegErrorMgr jerr {};
    unsigned char* mem = nullptr;
    unsigned long memSize = 0;
    cinfo.err = jpeg_std_error(&jerr.pub);
    jerr.pub.error_exit = jpegErrorExit;
    if (setjmp(jerr.jump)) {
        jpeg_destroy_compress(&cinfo);
        if (mem != nullptr)
            std::free(mem);
        throw std::runtime_error("The cover JPEG did not save.");
    }
    jpeg_create_compress(&cinfo);
    jpeg_mem_dest(&cinfo, &mem, &memSize);
    cinfo.image_width = static_cast<JDIMENSION>(img.width);
    cinfo.image_height = static_cast<JDIMENSION>(img.height);
    cinfo.input_components = 3;
    cinfo.in_color_space = JCS_RGB;
    jpeg_set_defaults(&cinfo);
    jpeg_set_quality(&cinfo, quality, TRUE);
    jpeg_start_compress(&cinfo, TRUE);
    while (cinfo.next_scanline < cinfo.image_height) {
        auto* row = const_cast<unsigned char*>(img.pixels.data()
            + static_cast<std::size_t>(cinfo.next_scanline) * img.width * 3);
        jpeg_write_scanlines(&cinfo, &row, 1);
    }
    jpeg_finish_compress(&cinfo);
    jpeg_destroy_compress(&cinfo);
    std::vector<std::byte> bytes(memSize);
    if (memSize > 0)
        std::memcpy(bytes.data(), mem, memSize);
    std::free(mem);
    return bytes;
}
#endif

} // namespace

bool BatchPlanResult::valid() const
{
    return !snapshot.plans.empty() && results.empty();
}

ManifestWriteResult writeManifest(const ManifestInput& input)
{
    if (!safeComponent(input.name))
        return { false, "The pack name is not a safe Windows path component.", "name", {} };
    if (!validVersion(input.version))
        return { false, "The pack version must contain three numeric parts.", "version", {} };
    if (!validPackId(input.manifestId))
        return { false, "The pack ID must use reverse-DNS labels.", "manifestId", {} };
    if (!validXmlText(input.author) || !validXmlText(input.description))
        return { false, "Pack metadata contains an invalid XML character.", "metadata", {} };
    if (input.presets.empty())
        return { false, "The pack needs one preset.", "presets", {} };
    for (const auto& preset : input.presets) {
        if (!validXmlText(preset.displayName))
            return { false, "The preset name contains an invalid XML character.",
                     "preset:" + preset.displayName + ":name", {} };
        try {
            const auto wideName = std::filesystem::u8path(preset.displayName).wstring();
            if (detail::isReservedWindowsFileName(wideName))
                return { false, "The preset name is a reserved Windows name.",
                         "preset:" + preset.displayName + ":name", {} };
        } catch (...) {
            return { false, "The preset name is not valid UTF-8.",
                     "preset:" + preset.displayName + ":name", {} };
        }
        if (!safeRelativePath(std::filesystem::u8path(preset.relativePath)))
            return { false, "The preset path is unsafe.", "preset:" + preset.displayName + ":path", {} };
        if (!validUuid(preset.uuid))
            return { false, "The preset UUID must use 32 lowercase hexadecimal characters.",
                     "preset:" + preset.displayName + ":uuid", {} };
    }
    const std::string escapedName = xmlEscape(input.name, true);
    std::ostringstream out;
    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n"
        << "<SoundPack name=\"" << escapedName
        << "\" version=\"" << xmlEscape(input.version, true)
        << "\" roliSoundpacksVersion=\"1.0.2\" id=\"" << xmlEscape(input.manifestId, true)
        << "\" publicId=\"" << xmlEscape(input.manifestId, true) << "\">\n"
        << "<CoverArt mainPath=\"CoverArt/" << escapedName
        << ".jpg\" thumbnailPath=\"CoverArt/" << escapedName << " Thumbnail.jpg\"/>\n"
        << "<Author>" << xmlEscape(input.author, false) << "</Author>\n"
        << "<Dimension>Both</Dimension>\n"
        << "<Colour1>FF9f62cc</Colour1>\n"
        << "<Colour2>FF9f62cc</Colour2>\n"
        << "<Description lang=\"en\">" << xmlEscape(input.description, false)
        << "</Description>\n";
    for (const auto& preset : input.presets)
        out << "<Preset engine=\"Equator2\" name=\""
            << xmlEscape(preset.displayName, true) << "\" path=\""
            << xmlEscape(preset.relativePath, true) << "\" uuid=\""
            << preset.uuid << "\"/>\n";
    out << "</SoundPack>";
    return { true, {}, {}, bytesOf(out.str()) };
}

CoverOutput renderCover(const path& source, std::optional<CoverCrop> crop)
{
    try {
        const auto reparse = win::hasReparsePoint(source);
        if (!reparse.status.ok || reparse.present)
            return { false, reparse.status.ok
                         ? "The cover source uses a reparse point."
                         : reparse.status.message, {}, {} };
#ifdef _WIN32
        GdiPlus gdiplus;
        Gdiplus::Bitmap input(source.c_str());
        if (input.GetLastStatus() != Gdiplus::Ok)
            return { false, "The cover source is not a supported image.", {}, {} };
        const int width = static_cast<int>(input.GetWidth());
        const int height = static_cast<int>(input.GetHeight());
        if (width <= 0 || height <= 0 || width > 10000 || height > 10000)
            return { false, "The cover dimensions are invalid.", {}, {} };
        if (!crop)
            crop = largestCoverCrop(width, height);
        if (!coverCropShape(*crop))
            return { false, "The cover crop does not have the 13:20 cover shape.", {}, {} };
        if (crop->x < 0 || crop->y < 0
            || crop->x > width - crop->width || crop->y > height - crop->height)
            return { false, "The cover crop is outside the source image.", {}, {} };
        Gdiplus::Bitmap cropped(crop->width, crop->height, PixelFormat24bppRGB);
        Gdiplus::Graphics graphics(&cropped);
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        if (graphics.DrawImage(&input, Gdiplus::Rect(0, 0, crop->width, crop->height),
                crop->x, crop->y, crop->width, crop->height, Gdiplus::UnitPixel) != Gdiplus::Ok)
            return { false, "The cover crop could not be read.", {}, {} };
        CLSID encoder {};
        if (!jpegEncoder(encoder))
            return { false, "The JPEG image encoder is unavailable.", {}, {} };
        // The factory thumbnails show the square at the centre of the portrait cover.
        const Gdiplus::Rect all(0, 0, crop->width, crop->height);
        const Gdiplus::Rect square(0, (crop->height - crop->width) / 2, crop->width, crop->width);
        return { true, {}, encodeJpeg(cropped, all, coverMainWidth, coverMainHeight, encoder),
                 encodeJpeg(cropped, square, coverThumbnailSize, coverThumbnailSize, encoder) };
#else
        RgbImage input;
        if (!decodePng(source, input) && !decodeJpeg(source, input))
            return { false, "The cover source is not a supported image.", {}, {} };
        const int width = input.width;
        const int height = input.height;
        if (width <= 0 || height <= 0 || width > 10000 || height > 10000)
            return { false, "The cover dimensions are invalid.", {}, {} };
        if (!crop)
            crop = largestCoverCrop(width, height);
        if (!coverCropShape(*crop))
            return { false, "The cover crop does not have the 13:20 cover shape.", {}, {} };
        if (crop->x < 0 || crop->y < 0
            || crop->x > width - crop->width || crop->y > height - crop->height)
            return { false, "The cover crop is outside the source image.", {}, {} };
        const auto mainImg = cropAndResizeBilinear(
            input, crop->x, crop->y, crop->width, crop->height,
            coverMainWidth, coverMainHeight);
        const auto thumbImg = cropAndResizeBilinear(
            input, crop->x, crop->y + (crop->height - crop->width) / 2,
            crop->width, crop->width, coverThumbnailSize, coverThumbnailSize);
        return { true, {}, encodeRgbJpeg(mainImg, 92), encodeRgbJpeg(thumbImg, 92) };
#endif
    } catch (const std::exception& exception) {
        return { false, exception.what(), {}, {} };
    }
}

PreparedImportResult prepareImport(const path& source)
{
    try {
        const auto reparse = win::hasReparsePoint(source);
        if (!reparse.status.ok)
            return { false, reparse.status.message, "source", std::nullopt };
        if (reparse.present)
            return { false, "The import source uses a reparse point.", "source", std::nullopt };
        if (!std::filesystem::is_directory(source))
            return { false, "The import source is not a directory.", "source", std::nullopt };
        std::vector<path> manifests;
        for (const auto& item : std::filesystem::directory_iterator(source))
            if (item.is_regular_file()
                && detail::sameSoundpackPath(item.path().extension(), path(".manifest")))
                manifests.push_back(item.path());
        if (manifests.size() != 1)
            return { false, "The pack folder must contain one manifest.", "manifest", std::nullopt };
        const auto manifestReparse = win::hasReparsePoint(manifests[0]);
        if (!manifestReparse.status.ok)
            return { false, manifestReparse.status.message, "manifest", std::nullopt };
        if (manifestReparse.present)
            return { false, "The import manifest uses a reparse point.",
                     "manifest", std::nullopt };
        const auto manifest = parseManifest(manifests[0]);
        const auto name = attribute(manifest.root, "name");
        const auto version = attribute(manifest.root, "version");
        const auto id = attribute(manifest.root, "id");
        const auto publicId = attribute(manifest.root, "publicId");
        if (!safeComponent(name))
            return { false, "The pack name is not a safe Windows path component.", "name", std::nullopt };
        if (!validVersion(version))
            return { false, "The pack version must contain three numeric parts.", "version", std::nullopt };
        if (!validPackId(id) || publicId != id)
            return { false, "The pack IDs must match and use reverse-DNS labels.", "manifestId", std::nullopt };
        if (manifest.descriptionLanguage != "en")
            return { false, "The description language must be en.", "description", std::nullopt };
        if (!manifest.cover)
            return { false, "The manifest has no cover element.", "cover", std::nullopt };
        const path coverFile = source / "CoverArt"
            / std::filesystem::u8path(name + ".jpg");
        const auto coverReparse = win::hasReparsePoint(coverFile);
        if (!coverReparse.status.ok)
            return { false, coverReparse.status.message, "cover", std::nullopt };
        if (coverReparse.present || !std::filesystem::is_regular_file(coverFile))
            return { false, "The main cover JPEG is missing or unsafe.", "cover", std::nullopt };
        const auto validatedCover = renderCover(coverFile, std::nullopt);
        if (!validatedCover.ok)
            return { false, validatedCover.message, "cover", std::nullopt };
        PreparedImport prepared;
        prepared.name = name;
        prepared.manifestId = id;
        prepared.version = version;
        prepared.author = manifest.author;
        prepared.description = manifest.description;
        prepared.coverMain = readFileBytes(coverFile);
        std::set<std::string> uuids;
        for (std::size_t index = 0; index != manifest.presets.size(); ++index) {
            const auto& row = manifest.presets[index];
            const auto field = "preset:" + std::to_string(index) + ":" + row.displayName;
            const auto relative = std::filesystem::u8path(row.relativePath);
            auto component = relative.begin();
            const bool presetRoot = component != relative.end()
                && detail::sameSoundpackPath(*component, path("Equator2"))
                && ++component != relative.end()
                && detail::sameSoundpackPath(*component, path("Presets"));
            if (!safeRelativePath(relative) || !presetRoot)
                return { false, "The preset path is unsafe or outside a type folder.",
                         field + ":path", std::nullopt };
            if (!validUuid(row.uuid) || !uuids.insert(row.uuid).second)
                return { false, "The preset UUID is invalid or duplicate.",
                         field + ":uuid", std::nullopt };
            const auto file = source / relative;
            const auto presetReparse = win::hasReparsePoint(file);
            if (!presetReparse.status.ok)
                return { false, presetReparse.status.message, field + ":path", std::nullopt };
            if (presetReparse.present || !std::filesystem::is_regular_file(file))
                return { false, "The preset file is missing or unsafe.",
                         field + ":path", std::nullopt };
            const auto bytes = readFileBytes(file);
            const auto parsed = preset::parse(textOf(bytes));
            if (!parsed.valid())
                return { false, parsed.diagnostics().front().message,
                         field + ":preset", std::nullopt };
            if (parsed.document->uuid().value != row.uuid)
                return { false, "The manifest UUID does not match the preset bytes.",
                         field + ":uuid", std::nullopt };
            const auto type = preset::rootPresetType(*parsed.document);
            if (!type)
                return { false, "The preset has no type in its last root tag.",
                         field + ":type", std::nullopt };
            const bool mpePath = detail::sameSoundpackPath(
                relative.parent_path().filename(), path("MPE"));
            const bool standardPath = detail::sameSoundpackPath(
                relative.parent_path().filename(), path("Standard"));
            if ((!mpePath && !standardPath)
                || (mpePath != (*type == preset::PresetType::Mpe)))
                return { false, "The preset folder does not match its root type.",
                         field + ":type", std::nullopt };
            prepared.presets.push_back({
                row.displayName, row.uuid,
                *type == preset::PresetType::Mpe ? PresetType::Mpe : PresetType::Standard,
                bytes
            });
        }
        if (prepared.presets.empty())
            return { false, "The pack has no presets.", "presets", std::nullopt };
        return { true, {}, {}, std::move(prepared) };
    } catch (const std::exception& exception) {
        return { false, exception.what(), "manifest", std::nullopt };
    }
}

namespace {

struct InstalledPack {
    path directory;
    std::string id;
    std::string version;
    std::vector<std::string> uuids;
    std::string manifestError;
};

std::optional<std::string> rawAttribute(std::string_view tag, std::string_view name)
{
    std::size_t position = 0;
    while ((position = tag.find(name, position)) != std::string_view::npos) {
        const bool starts = position == 0
            || std::isspace(static_cast<unsigned char>(tag[position - 1]));
        std::size_t end = position + name.size();
        if (starts && end < tag.size()) {
            while (end < tag.size()
                && std::isspace(static_cast<unsigned char>(tag[end])))
                ++end;
            if (end < tag.size() && tag[end] == '=') {
                ++end;
                while (end < tag.size()
                    && std::isspace(static_cast<unsigned char>(tag[end])))
                    ++end;
                if (end < tag.size() && (tag[end] == '"' || tag[end] == '\'')) {
                    const char quote = tag[end++];
                    const auto close = tag.find(quote, end);
                    if (close == std::string_view::npos)
                        return std::nullopt;
                    return std::string(tag.substr(end, close - end));
                }
            }
        }
        position += name.size();
    }
    return std::nullopt;
}

InstalledPack scanInstalledManifest(const path& file, path directory)
{
    InstalledPack result { std::move(directory), {}, {}, {}, {} };
    const auto text = readFileText(file);
    if (text.find("<!DOCTYPE") != std::string::npos
        || text.find("<!ENTITY") != std::string::npos)
        throw std::invalid_argument("External XML declarations are not allowed.");
    if (text.find("</SoundPack") == std::string::npos)
        throw std::invalid_argument("The installed manifest has no closing root.");
    bool rootSeen = false;
    int depth = 0;
    std::size_t position = 0;
    while ((position = text.find('<', position)) != std::string::npos) {
        const std::size_t nameStart = position + 1;
        if (nameStart >= text.size() || text[nameStart] == '/'
            || text[nameStart] == '?' || text[nameStart] == '!') {
            const auto end = text.find('>', nameStart);
            if (end == std::string::npos)
                throw std::invalid_argument("The installed manifest has an incomplete tag.");
            if (rootSeen && text[nameStart] == '/' && depth > 0)
                --depth;
            position = end + 1;
            continue;
        }
        std::size_t nameEnd = nameStart;
        while (nameEnd < text.size()
            && (std::isalnum(static_cast<unsigned char>(text[nameEnd]))
                || text[nameEnd] == ':' || text[nameEnd] == '_' || text[nameEnd] == '-'))
            ++nameEnd;
        std::size_t tagEnd = nameEnd;
        char quote = 0;
        while (tagEnd < text.size()) {
            const char character = text[tagEnd++];
            if (quote != 0) {
                if (character == quote)
                    quote = 0;
            } else if (character == '"' || character == '\'') {
                quote = character;
            } else if (character == '>') {
                break;
            }
        }
        if (tagEnd > text.size() || text[tagEnd - 1] != '>')
            throw std::invalid_argument("The installed manifest has an incomplete tag.");
        const auto tagName = std::string_view(text).substr(nameStart, nameEnd - nameStart);
        const auto tag = std::string_view(text).substr(nameEnd, tagEnd - nameEnd - 1);
        if (tagName == "SoundPack") {
            if (rootSeen)
                throw std::invalid_argument("The installed manifest has two roots.");
            rootSeen = true;
            const auto id = rawAttribute(tag, "publicId");
            if (!id)
                throw std::invalid_argument("The installed manifest has no publicId.");
            result.id = *id;
            result.version = rawAttribute(tag, "version").value_or(std::string());
        } else if (rootSeen && depth == 1 && tagName == "Preset") {
            const auto engine = rawAttribute(tag, "engine");
            const auto uuid = rawAttribute(tag, "uuid");
            if (engine && *engine == "Equator2" && uuid && validUuid(*uuid))
                result.uuids.push_back(*uuid);
        }
        std::size_t last = tag.size();
        while (last != 0 && std::isspace(static_cast<unsigned char>(tag[last - 1])))
            --last;
        if (rootSeen && (last == 0 || tag[last - 1] != '/'))
            ++depth;
        position = tagEnd;
    }
    if (!rootSeen || result.id.empty() || depth != 0)
        throw std::invalid_argument("The installed manifest has no SoundPack root.");
    return result;
}

std::optional<TargetIdentity> treeIdentity(const path& directory)
{
    const auto id = directoryFileId(directory);
    if (!id)
        return std::nullopt;
    const auto reparse = win::hasReparsePoint(directory);
    if (!reparse.status.ok || reparse.present)
        return std::nullopt;
    std::error_code filesystemError;
    std::vector<path> files;
    for (std::filesystem::recursive_directory_iterator item(directory, filesystemError), end;
         item != end; item.increment(filesystemError)) {
        if (filesystemError)
            return std::nullopt;
        const auto status = item->symlink_status(filesystemError);
        if (filesystemError || std::filesystem::is_symlink(status))
            return std::nullopt;
        if (std::filesystem::is_regular_file(status))
            files.push_back(item->path());
        else if (!std::filesystem::is_directory(status))
            return std::nullopt;
    }
    std::sort(files.begin(), files.end(), [](const path& left, const path& right) {
        return detail::soundpackPathKey(left) < detail::soundpackPathKey(right);
    });
    std::vector<std::byte> combined;
    for (const auto& file : files) {
        const auto relative = std::filesystem::relative(file, directory, filesystemError);
        if (filesystemError)
            return std::nullopt;
        const auto name = relative.generic_wstring();
        const auto* begin = reinterpret_cast<const std::byte*>(name.data());
        combined.insert(combined.end(), begin, begin + name.size() * sizeof(wchar_t));
        combined.push_back(std::byte { 0 });
        combined.push_back(std::byte { 0 });
        const auto digest = win::sha256File(file);
        if (!digest.status.ok)
            return std::nullopt;
        const auto digestBytes = bytesOf(digest.sha256);
        combined.insert(combined.end(), digestBytes.begin(), digestBytes.end());
    }
    const auto digest = sha256Bytes(combined);
    if (!digest)
        return std::nullopt;
    return TargetIdentity { *id + ";" + *digest };
}

std::vector<InstalledPack> installedPacks(const path& root,
                                          std::vector<PackErrorDetail>& rootErrors)
{
    std::vector<InstalledPack> packs;
    std::error_code filesystemError;
    if (!std::filesystem::exists(root, filesystemError)) {
        if (filesystemError)
            rootErrors.push_back(error("target-read", filesystemError.message(), root, "target"));
        return packs;
    }
    const auto rootReparse = win::hasReparsePoint(root);
    if (!rootReparse.status.ok || rootReparse.present) {
        rootErrors.push_back(error("unsafe-target",
            "The install root is unreadable or uses a reparse point.", root, "target"));
        return packs;
    }
    for (const auto& item : std::filesystem::directory_iterator(root, filesystemError)) {
        if (filesystemError)
            break;
        if (!item.is_directory())
            continue;
        const auto reparse = win::hasReparsePoint(item.path());
        if (!reparse.status.ok || reparse.present) {
            InstalledPack installed { item.path(), {}, {}, {},
                "The installed pack uses an unreadable path or a reparse point." };
            if (!reparse.status.ok)
                installed.manifestError = reparse.status.message;
            packs.push_back(std::move(installed));
            continue;
        }
        try {
            std::vector<path> manifests;
            for (const auto& file : std::filesystem::directory_iterator(item.path()))
                if (file.is_regular_file()
                    && detail::sameSoundpackPath(
                        file.path().extension(), path(".manifest")))
                    manifests.push_back(file.path());
            if (manifests.size() != 1) {
                packs.push_back({item.path(), {}, {}, {},
                    "The installed pack must contain one manifest."});
                continue;
            }
            packs.push_back(scanInstalledManifest(manifests[0], item.path()));
        } catch (const std::exception& exception) {
            packs.push_back({item.path(), {}, {}, {}, exception.what()});
        }
    }
    if (filesystemError)
        rootErrors.push_back(error("target-read", filesystemError.message(), root, "target"));
    return packs;
}

std::string targetBackupName(const PackDraft& draft)
{
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    const auto ticks = std::chrono::duration_cast<std::chrono::seconds>(now).count();
    return safeFileStem(draft.name) + "-" + std::to_string(ticks) + "-"
        + draft.workspaceId.substr(0, 12) + ".bak";
}

bool equalDigest(const std::string& left, const std::string& right)
{
    return left.size() == right.size()
        && std::equal(left.begin(), left.end(), right.begin(),
            [](char a, char b) { return std::toupper(static_cast<unsigned char>(a))
                == std::toupper(static_cast<unsigned char>(b)); });
}

struct PlannedPreset {
    const PresetEntry* entry = nullptr;
    FrozenFile file;
};

bool addUniquePath(const path& candidate, std::set<std::wstring>& paths)
{
    return paths.insert(detail::soundpackPathKey(candidate)).second;
}

} // namespace

BatchPlanResult planPackageBatch(const std::vector<PinnedDraft>& drafts,
                                 const path& installRoot,
                                 const path&)
{
    BatchPlanResult result;
    std::vector<PackErrorDetail> rootErrors;
    const auto installed = installedPacks(installRoot, rootErrors);
    std::map<std::string, std::size_t> batchIds;
    std::map<std::wstring, std::size_t> batchNames;
    std::map<std::string, std::size_t> batchUuids;
    std::set<std::wstring> batchTargets;
    std::set<std::wstring> batchManifests;
    for (const auto& draft : drafts) {
        ++batchIds[draft.draft.manifestId];
        ++batchNames[detail::soundpackPathKey(std::filesystem::u8path(draft.draft.name))];
        for (const auto& entry : draft.draft.presets)
            if (entry.selected)
                ++batchUuids[entry.uuid];
    }
    for (const auto& draft : drafts) {
        std::vector<PackErrorDetail> problems;
        const auto& pack = draft.draft;
        const auto packRootErrors = errorsForPack(pack, rootErrors);
        problems.insert(problems.end(), packRootErrors.begin(), packRootErrors.end());
        if (pack.presets.empty())
            problems.push_back(error("empty-pack",
                "Pack \"" + pack.name + "\" has no presets.", {}, packField(pack.name, "presets")));
        if (!safeComponent(pack.name))
            problems.push_back(error("invalid-name",
                "Pack \"" + pack.name + "\" has an unsafe name.", {},
                packField(pack.name, "name")));
        if (!validPackId(pack.manifestId))
            problems.push_back(error("invalid-id",
                "Pack \"" + pack.name + "\" has an invalid reverse-DNS ID.", {},
                packField(pack.name, "manifestId")));
        if (!validVersion(pack.version))
            problems.push_back(error("invalid-version",
                "Pack \"" + pack.name + "\" has an invalid version.", {},
                packField(pack.name, "version")));
        if (batchIds[pack.manifestId] > 1)
            problems.push_back(error("duplicate-pack-id",
                "Pack \"" + pack.name + "\" repeats a pack ID in the batch.", {},
                packField(pack.name, "manifestId")));
        const auto nameKey =
            detail::soundpackPathKey(std::filesystem::u8path(pack.name));
        if (batchNames[nameKey] > 1)
            problems.push_back(error("name-alias",
                "Pack \"" + pack.name + "\" repeats a name or case alias in the batch.", {},
                packField(pack.name, "name")));
        const auto relativeTarget = std::filesystem::u8path(pack.name);
        const auto targetKey = detail::soundpackPathKey(relativeTarget);
        if (!batchTargets.insert(targetKey).second)
            problems.push_back(error("target-alias",
                "Pack \"" + pack.name + "\" repeats an install target in the batch.", {},
                packField(pack.name, "target")));
        const auto manifestKey = detail::soundpackPathKey(
            relativeTarget / std::filesystem::u8path(pack.name + ".manifest"));
        if (!batchManifests.insert(manifestKey).second)
            problems.push_back(error("manifest-alias",
                "Pack \"" + pack.name + "\" repeats a manifest path in the batch.", {},
                packField(pack.name, "manifest")));

        FrozenPackPlan plan;
        plan.workspaceId = pack.workspaceId;
        plan.revision = pack.draftRevision;
        plan.collisionPolicy = pack.collisionPolicy;
        plan.relativeTargetPath = relativeTarget;
        ManifestInput manifest;
        manifest.name = pack.name;
        manifest.version = pack.version;
        manifest.manifestId = pack.manifestId;
        manifest.author = pack.author;
        manifest.description = pack.description;

        std::set<std::wstring> filePaths;
        std::set<std::string> selectedIds;
        for (const auto& entry : pack.presets) {
            if (!entry.selected)
                continue;
            try {
                const auto wideName = std::filesystem::u8path(entry.displayName).wstring();
                if (detail::isReservedWindowsFileName(wideName))
                    problems.push_back(error("invalid-preset-name",
                        "Pack \"" + pack.name + "\", preset row \"" + entry.displayName
                        + "\" has a reserved Windows name.", {},
                        presetField(entry, "name")));
            } catch (...) {
                problems.push_back(error("invalid-preset-name",
                    "Pack \"" + pack.name + "\", preset row \"" + entry.displayName
                    + "\" has an invalid name.", {},
                    presetField(entry, "name")));
            }
            if (!validUuid(entry.uuid)) {
                problems.push_back(error("invalid-uuid",
                    "Pack \"" + pack.name + "\", preset row \"" + entry.displayName
                    + "\" has an invalid UUID.", {},
                    presetField(entry, "uuid")));
                continue;
            }
            if (!selectedIds.insert(entry.uuid).second) {
                problems.push_back(error("duplicate-uuid",
                    "Pack \"" + pack.name + "\", preset row \"" + entry.displayName
                    + "\" repeats a UUID in this pack.", {},
                    presetField(entry, "uuid")));
            }
            if (batchUuids[entry.uuid] > 1) {
                problems.push_back(error("batch-uuid",
                    "Pack \"" + pack.name + "\", preset row \"" + entry.displayName
                    + "\" repeats a UUID from another row in the batch.", {},
                    presetField(entry, "uuid")));
            }
            PinnedAssetReference pin;
            for (const auto& candidate : draft.pins)
                if (detail::sameSoundpackPath(
                        candidate.path().filename(),
                        std::filesystem::u8path(entry.relativePath).filename())) {
                    pin = candidate;
                    break;
                }
            if (!pin.valid()) {
                problems.push_back(error("missing-asset",
                    "Pack \"" + pack.name + "\", preset row \"" + entry.displayName
                    + "\" has no pinned asset.", {},
                    presetField(entry, "asset")));
                continue;
            }
            const auto pinReparse = win::hasReparsePoint(pin.path());
            if (!pinReparse.status.ok || pinReparse.present) {
                problems.push_back(error("unsafe-asset",
                    "Pack \"" + pack.name + "\", preset row \"" + entry.displayName
                    + "\" uses an unsafe workspace path.", pin.path(),
                    presetField(entry, "asset")));
                continue;
            }
            const auto digest = win::sha256File(pin.path());
            if (!digest.status.ok || !equalDigest(digest.sha256, entry.digest)) {
                problems.push_back(error("input-changed",
                    "Pack \"" + pack.name + "\", preset row \"" + entry.displayName
                    + "\" changed after preview.", pin.path(),
                    presetField(entry, "digest")));
                continue;
            }
            std::vector<std::byte> bytes;
            try {
                bytes = readFileBytes(pin.path());
            } catch (const std::exception& exception) {
                problems.push_back(error("input-unreadable",
                    "Pack \"" + pack.name + "\", preset row \"" + entry.displayName
                    + "\" cannot be read: " + exception.what(), pin.path(),
                    presetField(entry, "asset")));
                continue;
            }
            const auto parsed = preset::parse(textOf(bytes));
            if (!parsed.valid() || parsed.document->uuid().value != entry.uuid) {
                problems.push_back(error("invalid-preset",
                    "Pack \"" + pack.name + "\", preset row \"" + entry.displayName
                    + "\" does not contain the declared UUID.", pin.path(),
                    presetField(entry, "preset")));
                continue;
            }
            const auto actualType = preset::rootPresetType(*parsed.document);
            const bool expectedMpe = entry.type == PresetType::Mpe;
            if (!actualType || ((*actualType == preset::PresetType::Mpe) != expectedMpe)) {
                problems.push_back(error("type-mismatch",
                    "Pack \"" + pack.name + "\", preset row \"" + entry.displayName
                    + "\" does not match the row type.", pin.path(),
                    presetField(entry, "type")));
            }
            const path typeFolder = entry.type == PresetType::Mpe ? "MPE" : "Standard";
            std::string stem = safeFileStem(entry.displayName);
            path output = path("Equator2") / "Presets" / typeFolder
                / std::filesystem::u8path(stem + ".equatorpreset");
            if (!addUniquePath(output, filePaths)) {
                output = path("Equator2") / "Presets" / typeFolder
                    / std::filesystem::u8path(
                        stem + "-" + entry.uuid.substr(0, 12) + ".equatorpreset");
                if (!addUniquePath(output, filePaths))
                    problems.push_back(error("path-alias",
                        "Pack \"" + pack.name + "\", preset row \"" + entry.displayName
                        + "\" collides with another output file.", output,
                        presetField(entry, "path")));
            }
            const auto outputText = output.generic_u8string();
            manifest.presets.push_back({entry.displayName, outputText, entry.uuid});
            plan.files.push_back({outputText, digest.sha256, std::nullopt, pin});
        }
        if (!pack.cover) {
            problems.push_back(error("missing-cover",
                "Pack \"" + pack.name + "\" has no cover image.", {},
                packField(pack.name, "cover")));
        } else {
            PinnedAssetReference coverPin;
            for (const auto& pin : draft.pins)
                if (detail::sameSoundpackPath(
                        pin.path().filename(),
                        std::filesystem::u8path(
                            pack.cover->relativePath).filename())) {
                    coverPin = pin;
                    break;
                }
            if (!coverPin.valid())
                problems.push_back(error("missing-cover",
                    "Pack \"" + pack.name + "\" has no pinned cover asset.", {},
                    packField(pack.name, "cover")));
            else {
                const auto pinReparse = win::hasReparsePoint(coverPin.path());
                if (!pinReparse.status.ok || pinReparse.present) {
                    problems.push_back(error("unsafe-cover",
                        "Pack \"" + pack.name + "\" uses an unsafe cover path.",
                        coverPin.path(), packField(pack.name, "cover")));
                } else {
                    const auto digest = win::sha256File(coverPin.path());
                    if (!digest.status.ok || !equalDigest(digest.sha256, pack.cover->digest))
                        problems.push_back(error("cover-changed",
                            "Pack \"" + pack.name + "\" changed its cover after preview.",
                            coverPin.path(), packField(pack.name, "cover")));
                    else {
                        const auto cover = renderCover(coverPin.path(), pack.cover->crop);
                        if (!cover.ok)
                            problems.push_back(error("invalid-cover",
                                "Pack \"" + pack.name + "\" has invalid cover art: " + cover.message,
                                coverPin.path(), packField(pack.name, "cover")));
                        else {
                            const auto mainPath = "CoverArt/" + pack.name + ".jpg";
                            const auto thumbPath = "CoverArt/" + pack.name + " Thumbnail.jpg";
                            const auto mainDigest = sha256Bytes(cover.main);
                            const auto thumbDigest = sha256Bytes(cover.thumbnail);
                            if (!mainDigest || !thumbDigest)
                                problems.push_back(error("cover-hash",
                                    "Pack \"" + pack.name + "\" cover bytes could not be hashed.",
                                    {}, packField(pack.name, "cover")));
                            else {
                                plan.files.push_back({mainPath, *mainDigest, cover.main, {}});
                                plan.files.push_back({thumbPath, *thumbDigest, cover.thumbnail, {}});
                            }
                        }
                    }
                }
            }
        }

        for (const auto& item : installed) {
            const bool sameTarget = detail::sameSoundpackPath(
                item.directory, installRoot / relativeTarget);
            if (sameTarget && !item.manifestError.empty())
                problems.push_back(error("installed-manifest",
                    "Pack \"" + pack.name + "\" has an invalid installed manifest: "
                    + item.manifestError, item.directory,
                    packField(pack.name, "manifest")));
            if (item.id == pack.manifestId && !sameTarget)
                problems.push_back(error("installed-id",
                    "Pack \"" + pack.name + "\" uses an ID at another install target.",
                    item.directory, packField(pack.name, "manifestId")));
            for (const auto& uuid : item.uuids) {
                if (selectedIds.count(uuid) != 0 && !sameTarget)
                    problems.push_back(error("installed-uuid",
                        "Pack \"" + pack.name + "\" repeats an installed preset UUID at another target.",
                        item.directory, packField(pack.name, "presets")));
            }
        }

        const path target = installRoot / relativeTarget;
        std::error_code targetError;
        const bool targetExists = std::filesystem::exists(target, targetError);
        if (targetError) {
            problems.push_back(error("target-read", "Pack \"" + pack.name
                + "\" target cannot be read.", target, packField(pack.name, "target")));
        } else if (targetExists) {
            const auto identity = treeIdentity(target);
            if (!identity) {
                problems.push_back(error("target-read", "Pack \"" + pack.name
                    + "\" target cannot be safely identified.", target,
                    packField(pack.name, "target")));
            } else if (pack.collisionPolicy == CollisionPolicy::Replace) {
                plan.expectedTargetIdentity = identity;
                plan.plannedBackupPath =
                    std::filesystem::u8path(targetBackupName(pack));
            } else if (pack.collisionPolicy == CollisionPolicy::Reject) {
                problems.push_back(error("target-collision", "Pack \"" + pack.name
                    + "\" already exists at the target.", target, packField(pack.name, "target")));
            }
        }

        const auto written = writeManifest(manifest);
        if (!written.ok)
            problems.push_back(error("manifest", "Pack \"" + pack.name + "\": " + written.message,
                                     {}, written.field));
        else {
            const auto digest = sha256Bytes(written.bytes);
            if (digest)
                plan.files.push_back({
                    std::filesystem::u8path(pack.name + ".manifest").generic_u8string(),
                    *digest, written.bytes, {}});
        }
        if (!problems.empty()) {
            result.results.push_back(packError(draft, std::move(problems)));
            continue;
        }
        result.snapshot.pins.insert(result.snapshot.pins.end(),
                                    draft.pins.begin(), draft.pins.end());
        result.snapshot.plans.push_back(std::move(plan));
    }
    return result;
}

std::vector<PackResult> validateInstallSnapshot(const InstallSnapshot& snapshot,
                                                 const path& installRoot,
                                                 const path& holdingRoot)
{
    std::vector<PackResult> results;
    for (const auto& plan : snapshot.plans) {
        const auto packName = plan.relativeTargetPath.filename().generic_u8string();
        std::vector<PackErrorDetail> problems;
        for (const auto& file : plan.files) {
            std::string digest;
            if (file.generatedBytes) {
                const auto value = sha256Bytes(*file.generatedBytes);
                if (!value) {
                    problems.push_back(error("digest-read",
                        "Pack \"" + packName + "\", file row \"" + file.relativePath
                        + "\" cannot be hashed.",
                        std::filesystem::u8path(file.relativePath), file.relativePath));
                    continue;
                }
                digest = *value;
            } else if (file.pinnedAsset.valid()) {
                const auto reparse = win::hasReparsePoint(file.pinnedAsset.path());
                if (!reparse.status.ok || reparse.present) {
                    problems.push_back(error("input-unsafe",
                        "Pack \"" + packName + "\", file row \"" + file.relativePath
                        + "\" uses an unsafe path.", file.pinnedAsset.path(),
                        file.relativePath));
                    continue;
                }
                const auto value = win::sha256File(file.pinnedAsset.path());
                if (!value.status.ok) {
                    problems.push_back(error("input-missing",
                        "Pack \"" + packName + "\", file row \"" + file.relativePath
                        + "\" cannot be read.", file.pinnedAsset.path(), file.relativePath));
                    continue;
                }
                digest = value.sha256;
            } else {
                problems.push_back(error("invalid-file",
                    "Pack \"" + packName + "\", file row \"" + file.relativePath
                    + "\" has no input.",
                    std::filesystem::u8path(file.relativePath), file.relativePath));
                continue;
            }
            if (!equalDigest(digest, file.digest))
                problems.push_back(error("digest-changed",
                    "Pack \"" + packName + "\", file row \"" + file.relativePath
                    + "\" changed after package preview.",
                    std::filesystem::u8path(file.relativePath),
                    file.relativePath));
        }
        const path target = installRoot / plan.relativeTargetPath;
        std::error_code filesystemError;
        const bool exists = std::filesystem::exists(target, filesystemError);
        if (filesystemError) {
            problems.push_back(error("target-read",
                "Pack \"" + packName + "\", pack row: the target cannot be read.",
                target, "target"));
        } else if (plan.expectedTargetIdentity) {
            const auto identity = treeIdentity(target);
            if (!exists || !identity || identity->value != plan.expectedTargetIdentity->value)
                problems.push_back(error("target-changed",
                    "Pack \"" + packName
                    + "\", pack row: the target changed after package preview.",
                    target, "target"));
        } else if (exists && plan.collisionPolicy != CollisionPolicy::Skip) {
            problems.push_back(error("target-created",
                "Pack \"" + packName
                + "\", pack row: a target appeared after package preview.",
                target, "target"));
        }
        if (plan.plannedBackupPath) {
            const auto backup = holdingRoot / "backups" / *plan.plannedBackupPath;
            std::error_code backupError;
            if (std::filesystem::exists(backup, backupError))
                problems.push_back(error("backup-exists",
                    "Pack \"" + packName
                    + "\", pack row: the planned backup path appeared after package preview.",
                    backup, "backup"));
            else if (backupError)
                problems.push_back(error("backup-read",
                    "Pack \"" + packName
                    + "\", pack row: the planned backup path cannot be read.",
                    backup, "backup"));
        }
        if (!problems.empty())
            results.push_back({plan.workspaceId, plan.revision,
                PackStatus::PreviewChanged, std::move(problems)});
    }
    return results;
}

InstalledPackSummary inspectInstalledPack(const path& directory)
{
    InstalledPackSummary summary;
    try {
        std::error_code filesystemError;
        summary.exists = std::filesystem::exists(directory, filesystemError);
        if (filesystemError) {
            summary.exists = true;
            summary.message = filesystemError.message();
            return summary;
        }
        if (!summary.exists)
            return summary;
        const auto reparse = win::hasReparsePoint(directory);
        if (!reparse.status.ok || reparse.present) {
            summary.message = reparse.status.ok
                ? "The installed pack uses a reparse point." : reparse.status.message;
            return summary;
        }
        std::vector<path> manifests;
        for (const auto& file : std::filesystem::directory_iterator(directory))
            if (file.is_regular_file()
                && detail::sameSoundpackPath(file.path().extension(), path(".manifest")))
                manifests.push_back(file.path());
        if (manifests.size() != 1) {
            summary.message = "The installed pack must contain one manifest.";
            return summary;
        }
        const auto installed = scanInstalledManifest(manifests[0], directory);
        summary.readable = true;
        summary.manifestId = installed.id;
        summary.version = installed.version;
    } catch (const std::exception& exception) {
        summary.readable = false;
        summary.message = exception.what();
    }
    return summary;
}

} // namespace solstice::soundpacks
