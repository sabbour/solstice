#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace solstice::win
{

using LogField = std::pair<std::string, std::string>;

/**
 * Owns one process log and serializes all normal log writes.
 *
 * The app owns this value until all workers stop. The message thread and
 * worker threads can write. Destruction closes the log. The audio thread must
 * not call this type. A filesystem failure disables a write and a later write
 * tries again.
 */
class RuntimeLog final
{
public:
    /**
     * Creates one session log under the Local AppData diagnostics folder.
     *
     * The app owns the result. Construction runs on the message thread. A
     * missing known folder returns a disabled sink and application operations
     * continue.
     */
    static std::unique_ptr<RuntimeLog> forApplication();
    /**
     * Creates one session log under directory.
     *
     * The caller owns directory for the call. Tests use this overload to set
     * a private folder. The constructor does not throw on filesystem failure.
     */
    explicit RuntimeLog(std::filesystem::path directory,
                        std::size_t maximumBytes = 2U * 1024U * 1024U);
    ~RuntimeLog();

    RuntimeLog(const RuntimeLog&) = delete;
    RuntimeLog& operator=(const RuntimeLog&) = delete;

    /**
     * Writes one privacy-safe structured event.
     *
     * Any non-audio thread can call it. The function returns false after an
     * I/O failure and leaves the caller's operation unchanged.
     */
    bool write(std::string_view event, const std::vector<LogField>& fields = {}) noexcept;
    /** Returns the session ID. Any thread can copy it. It cannot fail. */
    [[nodiscard]] const std::string& sessionId() const noexcept;
    /** Returns the current log path. Any thread can copy it. It cannot fail. */
    [[nodiscard]] const std::filesystem::path& path() const noexcept;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

/**
 * Returns the Local AppData diagnostics folder.
 *
 * The caller owns the path. Any thread can call it. Failure returns an empty
 * path after the known folder lookup fails.
 */
[[nodiscard]] std::filesystem::path diagnosticsDirectory();

} // namespace solstice::win
