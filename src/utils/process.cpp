#include "utils/process.h"

#include <algorithm>
#include <stdexcept>

#include "utils/file_util.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#endif

namespace hc::util {
namespace { constexpr std::size_t kMaxOutput = 8u * 1024 * 1024; }
#ifdef _WIN32
namespace {
struct Handle {
    HANDLE h = nullptr;
    ~Handle() { close(); }
    void close() { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); h = nullptr; }
};
/// Virgolette secondo le regole di CommandLineToArgvW.
std::wstring quote(const std::wstring& a) {
    if (!a.empty() && a.find_first_of(L" \t\"") == std::wstring::npos) return a;
    std::wstring out = L"\"";
    std::size_t slashes = 0;
    for (const wchar_t c : a) {
        if (c == L'\\') { ++slashes; continue; }
        out.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        out += c;
    }
    out.append(slashes * 2, L'\\');
    return out + L'"';
}
std::wstring commandLine(const std::vector<std::string>& args) {
    std::wstring cmd;
    for (const auto& a : args) { if (!cmd.empty()) cmd += L' '; cmd += quote(toPath(a).native()); }
    return cmd;
}
/// Il job termina anche gli eventuali processi figli quando viene chiuso.
HANDLE killOnCloseJob() {
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
    li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li);
    return job;
}
} // namespace

struct ChildProcess::Impl { Handle process, job; };

ChildProcess::ChildProcess(const std::vector<std::string>& args, const std::filesystem::path& logFile) : impl_(std::make_unique<Impl>()) {
    auto cmd = commandLine(args);
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    Handle nul, out, thread;
    nul.h = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    out.h = CreateFileW(logFile.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (nul.h == INVALID_HANDLE_VALUE || out.h == INVALID_HANDLE_VALUE) throw std::runtime_error("impossibile scrivere " + fromPath(logFile));
    // Solo questi handle passano al programma: altrimenti terrebbe aperti anche i socket di HelpCoderCpp.
    HANDLE inherited[2] = {nul.h, out.h};
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<unsigned char> storage(size);
    const auto attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (!InitializeProcThreadAttributeList(attributes, 1, 0, &size)) throw std::runtime_error("impossibile avviare " + args.front());
    UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, sizeof inherited, nullptr, nullptr);
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = nul.h;
    si.StartupInfo.hStdOutput = si.StartupInfo.hStdError = out.h;
    si.lpAttributeList = attributes;
    PROCESS_INFORMATION pi{};
    const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE,
                                   CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &si.StartupInfo, &pi);
    DeleteProcThreadAttributeList(attributes);
    if (!ok) throw std::runtime_error("impossibile avviare " + args.front());
    impl_->process.h = pi.hProcess;
    thread.h = pi.hThread;
    impl_->job.h = killOnCloseJob();
    AssignProcessToJobObject(impl_->job.h, impl_->process.h);
    ResumeThread(thread.h);
}
ChildProcess::~ChildProcess() { TerminateProcess(impl_->process.h, 1); }
bool ChildProcess::running() const { return WaitForSingleObject(impl_->process.h, 0) == WAIT_TIMEOUT; }
int ChildProcess::exitCode() const {
    DWORD code = 0;
    return !running() && GetExitCodeProcess(impl_->process.h, &code) ? static_cast<int>(code) : -1;
}

ProcessResult runProcess(const std::vector<std::string>& args, const std::filesystem::path& dir, std::chrono::milliseconds timeout, std::stop_token st) {
    auto cmd = commandLine(args);
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    Handle rd, wr, nul, process, thread, job;
    if (!CreatePipe(&rd.h, &wr.h, &sa, 0)) throw std::runtime_error("pipe non disponibile");
    SetHandleInformation(rd.h, HANDLE_FLAG_INHERIT, 0);
    nul.h = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul.h;
    si.hStdOutput = si.hStdError = wr.h;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS, nullptr,
                        dir.empty() ? nullptr : dir.c_str(), &si, &pi))
        throw std::runtime_error("impossibile avviare " + args.front());
    process.h = pi.hProcess;
    thread.h = pi.hThread;
    job.h = killOnCloseJob();
    AssignProcessToJobObject(job.h, process.h);
    ResumeThread(thread.h);
    wr.close();
    ProcessResult r;
    const auto end = std::chrono::steady_clock::now() + timeout;
    for (;;) {
        DWORD available = 0;
        const bool open = PeekNamedPipe(rd.h, nullptr, 0, nullptr, &available, nullptr) != FALSE;
        if (available) {
            char buf[8192];
            DWORD n = 0;
            if (ReadFile(rd.h, buf, static_cast<DWORD>(std::min<std::size_t>(sizeof buf, available)), &n, nullptr) && r.output.size() < kMaxOutput) r.output.append(buf, n);
            continue;
        }
        if (!open || WaitForSingleObject(process.h, 15) == WAIT_OBJECT_0) {
            if (open && PeekNamedPipe(rd.h, nullptr, 0, nullptr, &available, nullptr) && available) continue;
            break;
        }
        if (st.stop_requested()) { r.cancelled = true; break; }
        if (std::chrono::steady_clock::now() > end) { r.timedOut = true; break; }
    }
    if (r.cancelled || r.timedOut) { TerminateJobObject(job.h, 1); return r; }
    WaitForSingleObject(process.h, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.h, &code);
    r.exitCode = static_cast<int>(code);
    return r;
}
#else
struct ChildProcess::Impl { pid_t pid = -1; int status = 0; bool ended = false; };

ChildProcess::ChildProcess(const std::vector<std::string>& args, const std::filesystem::path& logFile) : impl_(std::make_unique<Impl>()) {
    int err[2];
    if (pipe2(err, O_CLOEXEC) != 0) throw std::runtime_error("pipe non disponibile");
    const int out = open(logFile.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (out < 0) { close(err[0]); close(err[1]); throw std::runtime_error("impossibile scrivere " + fromPath(logFile)); }
    std::vector<char*> argv;
    for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    const pid_t pid = fork();
    if (pid == 0) {
        setpgid(0, 0);
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        dup2(open("/dev/null", O_RDONLY), 0);
        dup2(out, 1);
        dup2(out, 2);
        execvp(argv[0], argv.data());
        const int e = errno;
        [[maybe_unused]] const auto n = write(err[1], &e, sizeof e);
        _exit(127);
    }
    close(out);
    close(err[1]);
    int failure = 0;
    const bool failed = pid < 0 || read(err[0], &failure, sizeof failure) == static_cast<ssize_t>(sizeof failure);
    close(err[0]);
    if (failed) {
        if (pid > 0) waitpid(pid, nullptr, 0);
        throw std::runtime_error("impossibile avviare " + args.front() + ": " + std::strerror(failure));
    }
    impl_->pid = pid;
}
ChildProcess::~ChildProcess() {
    if (impl_->ended) return;
    kill(-impl_->pid, SIGKILL);
    waitpid(impl_->pid, nullptr, 0);
}
bool ChildProcess::running() const {
    if (!impl_->ended && waitpid(impl_->pid, &impl_->status, WNOHANG) != 0) impl_->ended = true;
    return !impl_->ended;
}
int ChildProcess::exitCode() const { return !running() && WIFEXITED(impl_->status) ? WEXITSTATUS(impl_->status) : -1; }

ProcessResult runProcess(const std::vector<std::string>& args, const std::filesystem::path& dir, std::chrono::milliseconds timeout, std::stop_token st) {
    int out[2], err[2];
    if (pipe2(out, O_CLOEXEC) != 0) throw std::runtime_error("pipe non disponibile");
    if (pipe2(err, O_CLOEXEC) != 0) { close(out[0]); close(out[1]); throw std::runtime_error("pipe non disponibile"); }
    std::vector<char*> argv;
    for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    const pid_t pid = fork();
    if (pid == 0) {
        setpgid(0, 0);
        dup2(open("/dev/null", O_RDONLY), 0);
        dup2(out[1], 1);
        dup2(out[1], 2);
        if (dir.empty() || chdir(dir.c_str()) == 0) execvp(argv[0], argv.data());
        const int e = errno;
        [[maybe_unused]] const auto n = write(err[1], &e, sizeof e);  // comunica al padre che l'avvio è fallito
        _exit(127);
    }
    close(out[1]);
    close(err[1]);
    int failure = 0;
    const bool failed = pid < 0 || read(err[0], &failure, sizeof failure) == static_cast<ssize_t>(sizeof failure);
    close(err[0]);
    if (failed) {
        close(out[0]);
        if (pid > 0) waitpid(pid, nullptr, 0);
        throw std::runtime_error("impossibile avviare " + args.front() + ": " + std::strerror(failure));
    }
    ProcessResult r;
    const auto end = std::chrono::steady_clock::now() + timeout;
    for (;;) {
        pollfd p{out[0], POLLIN, 0};
        if (poll(&p, 1, 20) > 0) {
            char buf[8192];
            const auto n = read(out[0], buf, sizeof buf);
            if (n <= 0) break;
            if (r.output.size() < kMaxOutput) r.output.append(buf, static_cast<std::size_t>(n));
        }
        if (st.stop_requested()) { r.cancelled = true; break; }
        if (std::chrono::steady_clock::now() > end) { r.timedOut = true; break; }
    }
    close(out[0]);
    if (r.cancelled || r.timedOut) kill(-pid, SIGKILL);
    int status = 0;
    waitpid(pid, &status, 0);
    if (!r.cancelled && !r.timedOut) r.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return r;
}
#endif
} // namespace hc::util
