// Windows implementation of core/child_process.hpp.

#include "core/child_process.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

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

[[nodiscard]] std::string narrow(const std::wstring& wide) {
    const int size = static_cast<int>(wide.size());
    const int length =
        ::WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), size, nullptr, 0, nullptr, nullptr);
    std::string utf8(static_cast<std::size_t>(length), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), size, utf8.data(), length, nullptr, nullptr);
    return utf8;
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
        storage_.resize(size);
        auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage_.data());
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
               ::UpdateProcThreadAttribute(list_, 0, attribute, static_cast<void*>(handles.data()),
                                           handles.size_bytes(), nullptr, nullptr) != 0;
    }
    [[nodiscard]] LPPROC_THREAD_ATTRIBUTE_LIST list() const noexcept { return list_; }

private:
    static constexpr DWORD kCount = 2;
    std::vector<std::byte> storage_;
    LPPROC_THREAD_ATTRIBUTE_LIST list_{nullptr};
};

// Both ends of a pipe; the program gets the one that is inheritable.
struct Pipe {
    Handle read;
    Handle write;
};
[[nodiscard]] bool createPipe(Pipe& pipe, bool programReads, std::size_t size) {
    SECURITY_ATTRIBUTES inheritable{
        .nLength = sizeof(inheritable), .lpSecurityDescriptor = nullptr, .bInheritHandle = TRUE};
    HANDLE read = nullptr;
    HANDLE write = nullptr;
    if (::CreatePipe(&read, &write, &inheritable, static_cast<DWORD>(size)) == 0) {
        return false;
    }
    pipe.read.reset(read);
    pipe.write.reset(write);
    return ::SetHandleInformation(programReads ? write : read, HANDLE_FLAG_INHERIT, 0) != 0;
}

// The names in the order of their code units and an empty string at the end.
[[nodiscard]] std::wstring environmentBlock(std::vector<std::string> variables) {
    std::ranges::sort(variables);
    std::wstring block;
    for (const std::string& variable : variables) {
        block += widen(variable);
        block += L'\0';
    }
    block += L'\0';
    return block;
}

}  // namespace

std::expected<ChildProcess, Error> ChildProcess::start(const std::filesystem::path& program,
                                                       std::span<const std::string> arguments,
                                                       const StartOptions& options) {
    const auto failed = [&] {
        return makeError(ErrorCode::Process,
                         std::format("Cannot start {}: {}", program.string(), lastError()));
    };
    if (options.input.size() > kLongestInput) {
        return makeError(ErrorCode::Process, "The input for a program is too long");
    }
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
    Pipe in;
    Pipe out;
    std::vector<HANDLE> inherited;
    const bool redirected = !options.output.empty() || options.readOutput || !options.input.empty();
    if (redirected) {
        SECURITY_ATTRIBUTES inheritable{.nLength = sizeof(inheritable),
                                        .lpSecurityDescriptor = nullptr,
                                        .bInheritHandle = TRUE};
        const std::wstring path = options.output.empty() ? L"NUL" : options.output.wstring();
        HANDLE opened = ::CreateFileW(
            path.c_str(), GENERIC_WRITE,
            FILE_SHARE_READ | (options.output.empty() ? FILE_SHARE_WRITE : 0), &inheritable,
            options.output.empty() ? OPEN_EXISTING : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (opened == INVALID_HANDLE_VALUE) {
            return failed();
        }
        file.reset(opened);
        inherited.push_back(opened);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdOutput = opened;
        startup.StartupInfo.hStdError = opened;
        if (options.readOutput) {
            constexpr std::size_t kBuffer = 65536;
            if (!createPipe(out, false, kBuffer)) {
                return failed();
            }
            inherited.push_back(out.write.get());
            startup.StartupInfo.hStdOutput = out.write.get();
        }
        if (!options.input.empty()) {
            DWORD written = 0;
            if (!createPipe(in, true, options.input.size() + 1) ||
                ::WriteFile(in.write.get(), options.input.data(),
                            static_cast<DWORD>(options.input.size()), &written, nullptr) == 0) {
                return failed();
            }
            in.write.reset();  // the program sees the end of its input
            inherited.push_back(in.read.get());
            startup.StartupInfo.hStdInput = in.read.get();
        }
        // Only these handles, whatever else in the viewer is inheritable.
        if (!attributes.set(PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited)) {
            return failed();
        }
    }
    std::wstring variables;
    if (options.environment) {
        variables = environmentBlock(*options.environment);
    }
    PROCESS_INFORMATION process{};
    if (::CreateProcessW(
            program.c_str(), line.data(), nullptr, nullptr, redirected ? TRUE : FALSE,
            CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT,
            options.environment ? variables.data() : nullptr,
            options.workingDirectory.empty() ? nullptr : options.workingDirectory.c_str(),
            &startup.StartupInfo, &process) == 0) {
        return failed();
    }
    ::CloseHandle(process.hThread);
    return ChildProcess{reinterpret_cast<std::intptr_t>(process.hProcess),
                        options.readOutput ? reinterpret_cast<std::intptr_t>(out.read.release())
                                           : kNone};
}

ChildProcess::ChildProcess(ChildProcess&& other) noexcept
    : id_(std::exchange(other.id_, kNone)), pipe_(std::exchange(other.pipe_, kNone)),
      exitCode_(other.exitCode_) {}

ChildProcess& ChildProcess::operator=(ChildProcess&& other) noexcept {
    if (this != &other) {
        terminate();
        closePipe();
        id_ = std::exchange(other.id_, kNone);
        pipe_ = std::exchange(other.pipe_, kNone);
        exitCode_ = other.exitCode_;
    }
    return *this;
}

ChildProcess::~ChildProcess() {
    terminate();
    closePipe();
}

void ChildProcess::closePipe() noexcept {
    if (pipe_ != kNone) {
        ::CloseHandle(toHandle(pipe_));
        pipe_ = kNone;
    }
}

std::expected<std::size_t, Error> ChildProcess::read(std::span<char> buffer,
                                                     const Patience& patience) const {
    constexpr DWORD kPollMilliseconds = 10;
    while (pipe_ != kNone) {
        DWORD available = 0;
        if (::PeekNamedPipe(toHandle(pipe_), nullptr, 0, nullptr, &available, nullptr) == 0) {
            break;  // the program has closed its end
        }
        if (available > 0) {
            DWORD size = 0;
            const auto wanted = static_cast<DWORD>(std::min<std::size_t>(buffer.size(), available));
            if (::ReadFile(toHandle(pipe_), buffer.data(), wanted, &size, nullptr) == 0) {
                break;
            }
            return size;
        }
        if (patience.over()) {
            return makeError(ErrorCode::Process, patience.stop.stop_requested()
                                                     ? "Stopped"
                                                     : "The program gave no output in time");
        }
        ::Sleep(kPollMilliseconds);
    }
    return 0;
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

std::optional<std::filesystem::path> findProgram(std::string_view name) {
    std::vector<std::filesystem::path> folders;
    if (const char* path = std::getenv("PATH"); path != nullptr) {
        std::string_view rest = path;
        while (!rest.empty()) {
            const std::size_t end = rest.find(';');
            std::filesystem::path folder{widen(std::string{rest.substr(0, end)})};
            rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
            if (folder.is_absolute()) {  // others depend on the current directory
                folders.push_back(std::move(folder));
            }
        }
    }
    if (const char* home = std::getenv("USERPROFILE"); home != nullptr) {
        folders.push_back(std::filesystem::path{widen(home)} / ".local" / "bin");
    }
    for (const std::filesystem::path& folder : folders) {
        std::filesystem::path program = folder / (widen(std::string{name}) + L".exe");
        std::error_code ec;
        if (std::filesystem::is_regular_file(program, ec)) {
            return program;
        }
    }
    return std::nullopt;
}

std::vector<std::string> environment() {
    std::vector<std::string> variables;
    wchar_t* const block = ::GetEnvironmentStringsW();
    if (block == nullptr) {
        return variables;
    }
    for (const wchar_t* at = block; *at != L'\0';) {
        const std::wstring variable{at};
        if (variable.front() != L'=') {  // the current directories of the drives
            variables.push_back(narrow(variable));
        }
        at += variable.size() + 1;
    }
    ::FreeEnvironmentStringsW(block);
    return variables;
}

}  // namespace rtx::core
