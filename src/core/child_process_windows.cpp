// Windows implementation of core/child_process.hpp.

#include "core/child_process.hpp"

#include <windows.h>

#include <array>
#include <cstddef>
#include <format>
#include <memory>
#include <string>
#include <system_error>
#include <utility>

namespace rtx::core {

namespace {

[[nodiscard]] HANDLE toHandle(std::intptr_t id) noexcept {
    return reinterpret_cast<HANDLE>(id);  // NOLINT(performance-no-int-to-ptr)
}

// Quotes one argument so that the C runtime of the program reads it back unchanged.
void appendArgument(std::wstring& line, const std::wstring& argument) {
    line += L" \"";
    std::size_t backslashes = 0;
    for (const wchar_t c : argument) {
        if (c == L'\\') {
            ++backslashes;
            continue;
        }
        // Backslashes are special only in front of a quote.
        line.append(c == L'"' ? (backslashes * 2) + 1 : backslashes, L'\\');
        backslashes = 0;
        line += c;
    }
    line.append(backslashes * 2, L'\\');
    line += L'"';
}

[[nodiscard]] std::wstring widen(const std::string& utf8) {
    const int size = static_cast<int>(utf8.size());
    const int length = ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(length), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, wide.data(), length);
    return wide;
}

struct CloseHandleLater {
    void operator()(HANDLE handle) const noexcept { ::CloseHandle(handle); }
};
using Handle = std::unique_ptr<void, CloseHandleLater>;

[[nodiscard]] std::string lastError() {
    return std::error_code{static_cast<int>(::GetLastError()), std::system_category()}.message();
}

// A job whose processes are ended by the system when its last handle is closed. The only handle is
// held by this process until its very end, whatever ends it. Null when it cannot be created.
[[nodiscard]] HANDLE jobOfViewer() {
    static const HANDLE kJob = [] {
        HANDLE job = ::CreateJobObjectW(nullptr, nullptr);  // not inheritable
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (job != nullptr && ::SetInformationJobObject(job, JobObjectExtendedLimitInformation,
                                                        &limits, sizeof(limits)) == 0) {
            ::CloseHandle(job);
            job = nullptr;
        }
        return job;
    }();
    return kJob;
}

// Options of CreateProcessW beyond STARTUPINFOW. What the pointers refer to must outlive the call.
class Attributes {
public:
    Attributes() {
        SIZE_T size = 0;
        ::InitializeProcThreadAttributeList(nullptr, kCount, 0, &size);
        storage_ = std::make_unique<std::byte[]>(size);  // NOLINT(modernize-avoid-c-arrays)
        auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage_.get());
        if (::InitializeProcThreadAttributeList(list, kCount, 0, &size) != 0) {
            list_ = list;
        }
    }
    Attributes(const Attributes&) = delete;
    Attributes& operator=(const Attributes&) = delete;
    Attributes(Attributes&&) = delete;
    Attributes& operator=(Attributes&&) = delete;
    ~Attributes() {
        if (list_ != nullptr) {
            ::DeleteProcThreadAttributeList(list_);
        }
    }

    [[nodiscard]] bool set(DWORD_PTR attribute, std::span<HANDLE> handles) {
        return list_ != nullptr &&
               ::UpdateProcThreadAttribute(list_, 0, attribute, handles.data(),
                                           handles.size_bytes(), nullptr, nullptr) != 0;
    }
    [[nodiscard]] LPPROC_THREAD_ATTRIBUTE_LIST list() const noexcept { return list_; }

private:
    static constexpr DWORD kCount = 2;
    std::unique_ptr<std::byte[]> storage_;  // NOLINT(modernize-avoid-c-arrays)
    LPPROC_THREAD_ATTRIBUTE_LIST list_{nullptr};
};

}  // namespace

std::expected<ChildProcess, Error> ChildProcess::start(const std::filesystem::path& program,
                                                       std::span<const std::string> arguments,
                                                       const std::filesystem::path& output) {
    const auto failed = [&] {
        return makeError(ErrorCode::Process,
                         std::format("Cannot start {}: {}", program.string(), lastError()));
    };
    std::wstring line = L"\"" + program.wstring() + L"\"";
    for (const std::string& argument : arguments) {
        appendArgument(line, widen(argument));
    }
    // Part of the job from its first moment: no time in which a crash of the viewer leaves it.
    std::array job{jobOfViewer()};
    Attributes attributes;
    if (job[0] == nullptr || !attributes.set(PROC_THREAD_ATTRIBUTE_JOB_LIST, job)) {
        return failed();
    }
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.lpAttributeList = attributes.list();
    Handle file;
    std::array<HANDLE, 1> inherited{};
    if (!output.empty()) {
        SECURITY_ATTRIBUTES inheritable{.nLength = sizeof(inheritable),
                                        .lpSecurityDescriptor = nullptr,
                                        .bInheritHandle = TRUE};
        HANDLE opened = ::CreateFileW(output.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inheritable,
                                      CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (opened == INVALID_HANDLE_VALUE) {
            return failed();
        }
        file.reset(opened);
        inherited[0] = opened;
        // Only this handle, whatever else in the viewer is inheritable.
        if (!attributes.set(PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited)) {
            return failed();
        }
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdOutput = opened;
        startup.StartupInfo.hStdError = opened;
    }
    PROCESS_INFORMATION process{};
    if (::CreateProcessW(program.c_str(), line.data(), nullptr, nullptr,
                         output.empty() ? FALSE : TRUE,
                         CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
                         &startup.StartupInfo, &process) == 0) {
        return failed();
    }
    ::CloseHandle(process.hThread);
    return ChildProcess{reinterpret_cast<std::intptr_t>(process.hProcess)};
}

ChildProcess::ChildProcess(ChildProcess&& other) noexcept
    : id_(std::exchange(other.id_, kNone)), exitCode_(other.exitCode_) {}

ChildProcess& ChildProcess::operator=(ChildProcess&& other) noexcept {
    if (this != &other) {
        terminate();
        id_ = std::exchange(other.id_, kNone);
        exitCode_ = other.exitCode_;
    }
    return *this;
}

ChildProcess::~ChildProcess() {
    terminate();
}

std::optional<int> ChildProcess::exitCode() {
    if (id_ != kNone && ::WaitForSingleObject(toHandle(id_), 0) == WAIT_OBJECT_0) {
        DWORD code = 1;
        ::GetExitCodeProcess(toHandle(id_), &code);
        exitCode_ = static_cast<int>(code);
        ::CloseHandle(toHandle(id_));
        id_ = kNone;
    }
    return exitCode_;
}

void ChildProcess::terminate() noexcept {
    if (id_ == kNone) {
        return;
    }
    ::TerminateProcess(toHandle(id_), 1);
    ::WaitForSingleObject(toHandle(id_), INFINITE);
    ::CloseHandle(toHandle(id_));
    id_ = kNone;
    exitCode_ = 1;
}

std::optional<std::filesystem::path> findSystemTool(std::string_view name) {
    std::wstring directory(MAX_PATH, L'\0');
    const UINT length =
        ::GetSystemDirectoryW(directory.data(), static_cast<UINT>(directory.size()));
    if (length == 0 || length > directory.size()) {
        return std::nullopt;
    }
    directory.resize(length);
    std::filesystem::path tool =
        std::filesystem::path{directory} / (widen(std::string{name}) + L".exe");
    std::error_code ec;
    if (!std::filesystem::is_regular_file(tool, ec)) {
        return std::nullopt;
    }
    return tool;
}

}  // namespace rtx::core
