#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::win {

// The enum owns no data. Code on any thread can use it. The value cannot fail
// and it performs no I/O.
enum class KnownFolder {
    LocalAppData,
    Documents,
    PublicDocuments,
    ProgramData,
    ProgramFiles,
    ProgramFilesCommon
};

// The caller owns the result. Code on any thread can read it. A false result
// carries a Win32 or HRESULT code and follows the disk contract of the operation.
struct WinResult {
    bool ok = false;
    unsigned long error = 0;
    std::string message;

    // Reads this result only. Code on any thread can call it. It has no failure state
    // and it leaves disk state unchanged.
    [[nodiscard]] bool busy() const;
    // Reads this result only. Code on any thread can call it. It has no failure state
    // and it leaves disk state unchanged. Returns true when the target already existed.
    [[nodiscard]] bool exists() const;
};

// The caller owns the string. Code on any thread can read it. Failure returns an
// empty hash and leaves the input file unchanged.
struct HashResult {
    WinResult status;
    std::string sha256;
};

// The caller owns the path. Code on any thread can read it. Failure returns an
// empty path after the producer removes a partial temp.
struct PathResult {
    WinResult status;
    std::filesystem::path path;
};

// The caller owns the flag. Code on any thread can read it. Failure means that
// the filesystem state is unknown and it does not report a reparse point.
struct ReparseResult {
    WinResult status;
    bool present = false;
};

// Resolves a process-independent Known Folder. The caller owns the returned path.
// Code on any thread can call. Failure returns the Windows error and an empty path.
PathResult knownFolder(KnownFolder folder);
// Returns an extended Windows path when the absolute path reaches MAX_PATH.
// The caller owns the path. Any thread can call. force extends DOS and UNC
// paths even when short, for traversal with long children. Empty and device
// paths stay unchanged. If absolute resolution fails, the original path stays unchanged.
[[nodiscard]] std::filesystem::path extendedPath(const std::filesystem::path& path, bool force = false);
// Reads one file with BCrypt SHA-256. The caller owns the hash. Code on any
// thread can call. Failure returns a Windows error and an empty hash.
// The input file stays unchanged.
HashResult sha256File(const std::filesystem::path& path);

// Holds one existing file open for reading. While the object lives, other
// handles can read the file, but Windows refuses to write, rename, or delete
// it. The caller owns the object and must not share it between threads at the
// same time. Any thread can create and destroy it. If the open fails, status
// gives the Windows error and sha256 returns that error. The file stays
// unchanged.
class HeldReadFile final {
public:
    explicit HeldReadFile(const std::filesystem::path& path);
    ~HeldReadFile();

    HeldReadFile(const HeldReadFile&) = delete;
    HeldReadFile& operator=(const HeldReadFile&) = delete;

    [[nodiscard]] const WinResult& status() const noexcept { return status_; }
    // Hashes the full file from its start with BCrypt SHA-256 as uppercase hex.
    [[nodiscard]] HashResult sha256() const;

private:
    void* handle_ = nullptr;
    WinResult status_;
};
// Hashes bytes in memory with BCrypt SHA-256 as uppercase hex. The caller owns
// the hash. Code on any thread can call. Failure returns an empty hash.
HashResult sha256Bytes(std::string_view bytes);

// The caller owns the bytes. Code on any thread can read them. Failure returns
// no bytes.
struct BytesResult {
    WinResult status;
    std::vector<std::byte> bytes;
};

// Encrypts bytes with DPAPI for the current Windows user. Only the same user on
// the same computer can decrypt the result. The caller owns both buffers. Any
// thread can call. Failure returns the Windows error and no bytes.
BytesResult protectForUser(std::string_view bytes);
// Decrypts bytes that protectForUser made for the current Windows user. The
// caller owns both buffers. Any thread can call. Failure, for example data of
// another user, returns the Windows error and no bytes.
BytesResult unprotectForUser(const std::vector<std::byte>& bytes);
// Asks the Restart Manager which processes have the files open. The caller owns
// the UTF-8 app names, one entry for each process. Code on any thread can call.
// Failure returns an empty list. The files stay unchanged.
std::vector<std::string> processesUsing(const std::vector<std::filesystem::path>& files);
// Examines each existing path component. The caller owns the result. Any thread
// can call. Failure reports that inspection stopped and makes no changes.
ReparseResult hasReparsePoint(const std::filesystem::path& path);
// Resolves an existing file or directory through all reparse points. The caller
// owns the path. Code on any thread can call. Failure returns an empty path and
// does not change the filesystem.
PathResult resolveFinalPath(const std::filesystem::path& path);

// Creates a flushed `.solstice-*.tmp` in the target directory. The caller owns the
// returned temp and must publish or remove it. Code on any thread can call. Failure removes
// a partial temp and returns its native error, operation, path, and path length.
PathResult writeTempFile(const std::filesystem::path& target,
                         const std::vector<std::byte>& bytes);
// Copies and flushes source to a new temp beside target. The caller owns the temp.
// Code on any thread can call. Failure leaves source unchanged and removes a partial temp.
PathResult copyFileToTemp(const std::filesystem::path& source,
                          const std::filesystem::path& target);
// Atomically replaces target with temp. The caller owns both paths until success.
// Elevated code calls this for protected targets. The function has no
// elevation contract. Failure leaves target in place and leaves temp for cleanup.
WinResult replaceFile(const std::filesystem::path& temp,
                      const std::filesystem::path& target);
// Atomically publishes a temp when target must not exist. The caller owns the
// paths. Elevated code uses this for protected backups. Failure leaves temp for
// cleanup and never replaces an existing target.
WinResult publishNewFile(const std::filesystem::path& temp,
                         const std::filesystem::path& target);
// Stages, flushes, and replaces target. The caller retains bytes. Any thread with
// required access can call. Failure removes the created temp and preserves target
// when replacement did not complete.
WinResult writeFileDurable(const std::filesystem::path& target,
                           const std::vector<std::byte>& bytes);
// Stages a flushed copy and replaces target. The caller owns both paths. Any
// thread with required access can call. Failure removes the temp and preserves
// target when replacement did not complete.
WinResult copyFileDurable(const std::filesystem::path& source,
                          const std::filesystem::path& target);
// Shows path in Windows File Explorer. The caller owns the path and calls this
// on the message thread. Failure returns the shell error and changes no file.
WinResult revealInFileManager(const std::filesystem::path& path);
// Opens one existing folder in Windows File Explorer and shows its contents. The
// caller owns the path and calls this on the message thread after a user action.
// Failure returns the shell error and changes no file.
WinResult openFolderInFileManager(const std::filesystem::path& folder);
// Removes only a temp returned by this module. The caller owns the path. Code on
// any thread can call. A missing file means success. Other deletion errors return.
WinResult removeCreatedTemp(const std::filesystem::path& temp);
// Returns true when the Windows setting "Show animations in Windows" is off.
// Code on any thread can call. A failed query returns false.
bool reducedMotion() noexcept;
// Returns true when Windows reports a touch screen with one or more contacts.
// Code on any thread can call. A failed query returns false.
bool touchScreen() noexcept;
// The Windows 11 Settings page with "Three and four-finger touch gestures".
inline constexpr const wchar_t* touchSettingsUri = L"ms-settings:devices-touch";
// Opens touchSettingsUri in Windows Settings. It changes no Windows setting.
// Call it on the message thread after a user action. Failure returns the shell error.
WinResult openTouchSettings();

} // namespace solstice::win
