/**
 * @license
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * @author Volker Böhm
 * @copyright Copyright (c) 2025 Volker Böhm
 */

#include "engine-process.h"
#include "../base-elements/app-error.h"

#include "../base-elements/timer.h"

#include <stdexcept>
#include <cstring>
#include <chrono>
#include <thread>
#include <string>
#include <cassert>
#include <mutex>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <Psapi.h>
#include <io.h>
#else
#include <csignal>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <poll.h>
#include <fstream>
#include <sstream>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#ifdef __APPLE__
#include <libproc.h>
#include <mach/mach.h>
#endif
#endif


namespace QaplaTester {

using QaplaHelpers::Timer;

namespace {
#ifdef _WIN32
/**
 * @brief Returns the job object all engine processes are put in.
 *
 * The job ends its processes when its last handle is closed, which happens when this program
 * ends, however it ends. The handle is not inheritable, so no engine keeps the job alive.
 */
HANDLE engineJob() {
    static HANDLE job = [] {
        HANDLE handle = CreateJobObjectA(nullptr, nullptr);
        if (handle != nullptr) {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
            info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            if (SetInformationJobObject(handle, JobObjectExtendedLimitInformation, &info, sizeof(info)) == 0) {
                CloseHandle(handle);
                handle = nullptr;
            }
        }
        return handle;
    }();
    return job;
}
#else
/**
 * @brief Process ids of the engines started and not yet reaped; 0 marks a free slot.
 *
 * Lock-free atomics, so a signal handler can read them. A slot is freed when its process is
 * reaped, before the id can be given to another process.
 */
constexpr std::size_t MAX_TRACKED_ENGINES = 8192;
std::array<std::atomic<pid_t>, MAX_TRACKED_ENGINES> trackedEnginePids{};
static_assert(std::atomic<pid_t>::is_always_lock_free);

void trackEnginePid(pid_t pid) {
    for (auto& slot : trackedEnginePids) {
        pid_t expected = 0;
        if (slot.compare_exchange_strong(expected, pid)) {
            return;
        }
    }
}

void untrackEnginePid(pid_t pid) {
    if (pid <= 0) {
        return;
    }
    for (auto& slot : trackedEnginePids) {
        pid_t expected = pid;
        if (slot.compare_exchange_strong(expected, 0)) {
            return;
        }
    }
}
#endif
} // namespace

void EngineProcess::killAllEngines() noexcept {
#ifdef _WIN32
    HANDLE job = engineJob();
    if (job != nullptr) {
        TerminateJobObject(job, 1);
    }
#else
    for (const auto& slot : trackedEnginePids) {
        const pid_t pid = slot.load();
        if (pid > 0) {
            kill(pid, SIGKILL);
        }
    }
#endif
}

#ifndef _WIN32
namespace {

/**
 * @brief Splits a command-line argument string into individual arguments.
 * Supports:
 * - Double quotes: "hello world" â†’ hello world
 * - Single quotes: 'hello world' â†’ hello world
 * - Escaped quotes: "hello \"world\"" â†’ hello "world"
 * - Backslash escaping: hello\ world â†’ hello world
 * - Mixed quoting and escaping
 * @param argumentString The command-line argument string to split.
 * @return Vector of individual arguments.
 */
std::vector<std::string> splitCommandLineArguments(const std::string& argumentString) {
    std::vector<std::string> args;
    std::string currentArg;
    bool inDoubleQuotes = false;
    bool inSingleQuotes = false;
    bool nextCharEscaped = false;
    
    for (size_t idx = 0; idx < argumentString.length(); ++idx) {
        char chr = argumentString[idx];
        
        if (nextCharEscaped) {
            currentArg += chr;
            nextCharEscaped = false;
            continue;
        }
        
        if (chr == '\\') {
            nextCharEscaped = true;
            continue;
        }
        
        if (chr == '"' && !inSingleQuotes) {
            inDoubleQuotes = !inDoubleQuotes;
            continue;
        }
        
        if (chr == '\'' && !inDoubleQuotes) {
            inSingleQuotes = !inSingleQuotes;
            continue;
        }
        
        if (chr == ' ' && !inDoubleQuotes && !inSingleQuotes) {
            if (!currentArg.empty()) {
                args.push_back(currentArg);
                currentArg.clear();
            }
            continue;
        }
        
        currentArg += chr;
    }
    
    if (nextCharEscaped) {
        currentArg += '\\';
    }
    
    if (!currentArg.empty()) {
        args.push_back(currentArg);
    }
    
    return args;
}

} // anonymous namespace
#endif

#ifdef _WIN32
struct EngineProcess::Win32IoData {
    OVERLAPPED overlappedRead{};
    OVERLAPPED overlappedWrite{};
    HANDLE writeEvent = CreateEvent(nullptr, TRUE, FALSE, nullptr);
    HANDLE readEvent = CreateEvent(nullptr, TRUE, FALSE, nullptr);
    ~Win32IoData() { 
        if (readEvent != nullptr) {
            CloseHandle(readEvent);
        }
        if (writeEvent != nullptr) {
            CloseHandle(writeEvent);
        }
    }
};
#endif

std::optional<std::string> EngineProcess::executableProblem(const std::filesystem::path& executablePath) {
    std::string pathStr = executablePath.string();
    if (!std::filesystem::exists(executablePath))
    {
        std::string hint;
        if (pathStr.size() >= 2 &&
            ((pathStr.front() == '"' && pathStr.back() == '"') ||
             (pathStr.front() == '\'' && pathStr.back() == '\'')))
        {
            hint = "The path appears to have quotes at the beginning and end. Please remove them.";
        }
        return "Engine executable not found: " + pathStr + (hint.empty() ? "" : "\nHint: " + hint);
    }
    if (!std::filesystem::is_regular_file(executablePath))
    {
        return "Engine path is not a regular file: " + pathStr;
    }
    return std::nullopt;
}

EngineProcess::EngineProcess(const EngineStartupParams& params)
    : executablePath_(params.executablePath), 
      workingDirectory_(params.workingDirectory), 
      executableArguments_(params.executableArguments),
      identifier_(params.identifierStr)
{
    if (auto problem = executableProblem(params.executablePath)) {
        throw AppError::makeInvalidParameters(*problem);
    }
    if (!params.workingDirectory.empty() && !std::filesystem::exists(params.workingDirectory))
    {
        workingDirectory_ = ".";
    }
    start();
}

#ifdef _WIN32
void EngineProcess::startWin32Overlapped() {

    constexpr bool useStdErr = false;
    constexpr DWORD READ_PUFFER_SIZE = 64 * 1024;

    SECURITY_ATTRIBUTES saAttr{};
    saAttr.nLength = sizeof(SECURITY_ATTRIBUTES);
    saAttr.bInheritHandle = TRUE;
    saAttr.lpSecurityDescriptor = nullptr;

    HANDLE stdinReadTmp;
    HANDLE stdoutWriteTmp;
    HANDLE stderrWriteTmp;
    HANDLE nulHandle = nullptr;

    if (CreatePipe(&stdinReadTmp, &stdinWrite_, &saAttr, 0) == 0 ||
        SetHandleInformation(stdinWrite_, HANDLE_FLAG_INHERIT, 0) == 0)
    {
        throw std::runtime_error("Failed to create stdin pipe");
    }

    if (CreatePipe(&stdoutRead_, &stdoutWriteTmp, &saAttr, READ_PUFFER_SIZE) == 0 ||
        SetHandleInformation(stdoutRead_, HANDLE_FLAG_INHERIT, 0) == 0)
    {
        throw std::runtime_error("Failed to create stdout pipe");
    }

    if (useStdErr)
    {
        if (CreatePipe(&stderrRead_, &stderrWriteTmp, &saAttr, 0) == 0 ||
            SetHandleInformation(stderrRead_, HANDLE_FLAG_INHERIT, 0) == 0)
        {
            throw std::runtime_error("Failed to create stderr pipe");
        }
    }
    else
    {
        nulHandle = CreateFileA("NUL", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (nulHandle == INVALID_HANDLE_VALUE)
        {
            throw std::runtime_error("Failed to open NUL device for stderr redirection");
        }
    }

    PROCESS_INFORMATION piProcInfo{};
    STARTUPINFOA siStartInfo{};
    siStartInfo.cb = sizeof(STARTUPINFOA);
    siStartInfo.hStdInput = stdinReadTmp;
    siStartInfo.hStdOutput = stdoutWriteTmp;
    siStartInfo.hStdError = useStdErr ? stderrWriteTmp : nulHandle;
    siStartInfo.dwFlags |= STARTF_USESTDHANDLES;

    std::string cmd = executablePath_.string();
    if (!executableArguments_.empty()) {
        cmd += " " + executableArguments_;
    }

    BOOL success = CreateProcessA(
        nullptr,
        cmd.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        !workingDirectory_.empty() ? workingDirectory_.string().c_str() : nullptr,
        &siStartInfo,
        &piProcInfo);
    CloseHandle(stdinReadTmp);
    CloseHandle(stdoutWriteTmp);
    if (useStdErr)
    {
        CloseHandle(stderrWriteTmp);
    }
    else
    {
        CloseHandle(nulHandle);
    }

    if (success == 0)
    {
        throw std::runtime_error("Failed to create process");
    }

    childProcess_ = piProcInfo.hProcess;
    CloseHandle(piProcInfo.hThread);
    if (HANDLE job = engineJob(); job != nullptr) {
        // Without the job the engine would survive this program if it is killed
        AssignProcessToJobObject(job, childProcess_);
    }
    win32IoData_ = std::make_unique<Win32IoData>();

}
#endif


#ifndef _WIN32
namespace {
    /**
     * @brief Makes a write to a closed engine take the error path instead of killing the process.
     *
     * An engine that has exited leaves a pipe nobody reads, and writing to one raises SIGPIPE,
     * whose default is to end the process on the spot. That is a normal race at shutdown: the
     * last thing a worker does is send "quit", and the engine may be gone already. Ignored, the
     * write returns EPIPE, writeLine() throws, and the caller handles it -- which it is already
     * written to do.
     *
     * Set here, where the pipes are made, and set late on purpose: the ImGui test engine claims
     * SIGPIPE for its crash handler when it starts up, and that handler ran on a torn-down test
     * engine and turned a broken pipe into a segmentation fault. The first engine start takes the
     * signal back.
     */
    void ignoreBrokenPipes() {
        static std::once_flag once;
        std::call_once(once, [] { std::signal(SIGPIPE, SIG_IGN); });
    }
} // namespace
#endif

void EngineProcess::start()
{
#ifdef _WIN32
    startWin32Overlapped();
#else
    ignoreBrokenPipes();
    constexpr bool useStdErr = false;
    // NOLINTBEGIN(cppcoreguidelines-avoid-c-arrays, modernize-avoid-c-arrays)
    int inPipe[2];
    int outPipe[2];
    int errPipe[2];
    int execStatusPipe[2];
    // NOLINTEND(cppcoreguidelines-avoid-c-arrays, modernize-avoid-c-arrays)
    if (pipe(inPipe) != 0 || pipe(outPipe) != 0 || pipe(execStatusPipe) != 0)
    {
        throw std::runtime_error("Failed to create pipes");
    }
    fcntl(execStatusPipe[1], F_SETFD, FD_CLOEXEC);

    if (useStdErr && pipe(errPipe) != 0)
    {
        throw std::runtime_error("Failed to create stderr pipe");
    }

    childPid_ = fork();
    if (childPid_ == -1)
    {
        throw std::runtime_error("Failed to fork process");
    }
    
    if (childPid_ == 0)
    {
        #ifdef __linux__
        // Set the parent death signal to SIGKILL
        // This ensures the child process is killed if the parent dies unexpectedly
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        #endif
        if (!workingDirectory_.empty() && chdir(workingDirectory_.c_str()) == -1) {
            perror("chdir failed");
        }            

        dup2(inPipe[0], STDIN_FILENO);
        dup2(outPipe[1], STDOUT_FILENO);
        if (useStdErr)
        {
            dup2(errPipe[1], STDERR_FILENO);
            close(errPipe[0]);
        }
        else
        {
            int nulFd = open("/dev/null", O_WRONLY);
            if (nulFd != -1)
            {
                dup2(nulFd, STDERR_FILENO);
                close(nulFd);
            }
        }

        close(inPipe[1]);
        close(outPipe[0]);
        close(execStatusPipe[0]); // close unused read end
        // Signal exec error to parent if execl fails

        if (executableArguments_.empty()) {
            execl(executablePath_.c_str(), executablePath_.c_str(), nullptr);
        }
        else {
            // Parse arguments and use execv
            std::vector<std::string> args;
            args.push_back(executablePath_.string());
            
            auto parsedArgs = splitCommandLineArguments(executableArguments_);
            args.insert(args.end(), parsedArgs.begin(), parsedArgs.end());
            
            std::vector<char*> argv;
            for (auto& arg : args) {
                argv.push_back(arg.data());
            }
            argv.push_back(nullptr);
            
            execv(executablePath_.c_str(), argv.data());
        }

        // only on failure:
        int err = errno;
        ssize_t w = write(execStatusPipe[1], &err, sizeof(err));
        if (w != sizeof(err)) {
            // write failed, we can't do much about it
        }
        _exit(1);
    }

    // Parent
    close(inPipe[0]);
    close(outPipe[1]);
    stdinWrite_ = inPipe[1];
    stdoutRead_ = outPipe[0];
    if (useStdErr)
    {
        close(errPipe[1]);
        stderrRead_ = errPipe[0];
    }
    close(execStatusPipe[1]); // close unused write end

    int execError = 0;
    ssize_t n = read(execStatusPipe[0], &execError, sizeof(execError));
    close(execStatusPipe[0]);

    if (n > 0)
    {
        // Child reported exec failure
        std::string msg = "Failed to exec engine process: ";
        msg += strerror(execError);
        throw std::runtime_error(msg);
    }
    trackEnginePid(childPid_);
#endif
}

EngineProcess::~EngineProcess()
{
    try {
        terminate();
    } catch (const std::exception& ex) {
        // Log the error but do not throw from destructor
        std::cerr << "Error during EngineProcess destruction: " << ex.what() << std::endl;
    }
}

void EngineProcess::closeAllHandles()
{
#ifdef _WIN32
    if (stdinWrite_ != nullptr) {
        CloseHandle(stdinWrite_);
    }
    stdinWrite_ = nullptr;

    if (stdoutRead_ != nullptr) {
        CloseHandle(stdoutRead_);
    }
    stdoutRead_ = nullptr;

    if (stderrRead_ != nullptr) {
        CloseHandle(stderrRead_);
    }
    stderrRead_ = nullptr;

    if (childProcess_ != nullptr) {
        CloseHandle(childProcess_);
    }
    childProcess_ = nullptr;
#else
    if (debugTrace_) {
        std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                  << " closeAllHandles: ENTER (stdinWrite_=" << stdinWrite_ 
                  << ", stdoutRead_=" << stdoutRead_ << ")" << std::endl;
    }
    
    if (stdinWrite_ >= 0) {
        close(stdinWrite_);
    }
    stdinWrite_ = -1;

    if (stdoutRead_ >= 0) {
        if (debugTrace_) {
            std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                      << " closeAllHandles: Closing stdoutRead_ FD " << stdoutRead_ << std::endl;
        }
        close(stdoutRead_);
    }
    stdoutRead_ = -1;

    if (stderrRead_ >= 0) {
        close(stderrRead_);
    }
    stderrRead_ = -1;

    if (debugTrace_) {
        std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                  << " closeAllHandles: EXIT" << std::endl;
    }
#endif
}

#ifdef _WIN32
void EngineProcess::writeLineOverlapped(const std::string& withNewline)
{
    constexpr DWORD writeTimeoutMs = 500;
    auto& overlapped = win32IoData_->overlappedWrite;
    overlapped.Offset = 0;
    overlapped.OffsetHigh = 0;
    ResetEvent(win32IoData_->writeEvent);
    overlapped.hEvent = win32IoData_->writeEvent;

    if (WriteFile(stdinWrite_, withNewline.c_str(), static_cast<DWORD>(withNewline.size()), nullptr, &overlapped) == 0) {
        if (GetLastError() != ERROR_IO_PENDING) {
            throw std::runtime_error("Failed to initiate overlapped write");
        }

        DWORD bytesWritten = 0;
        if (WaitForSingleObject(win32IoData_->writeEvent, writeTimeoutMs) != WAIT_OBJECT_0 ||
            GetOverlappedResult(stdinWrite_, &overlapped, &bytesWritten, FALSE) == 0) {
            throw std::runtime_error("Failed to complete overlapped write");
        }
    }
}
#endif

uint64_t EngineProcess::writeLine(const std::string &line)
{
    
    uint64_t now = Timer::getCurrentTimeMs();
    std::string withNewline = line + '\n';
#ifdef _WIN32
    writeLineOverlapped(withNewline);
    /*
    DWORD written;
    if (!WriteFile(stdinWrite_, withNewline.c_str(), static_cast<DWORD>(withNewline.size()), &written, nullptr))
    {
        throw std::runtime_error("Failed to write to stdin");
    }
    */
#else
    ssize_t written = write(stdinWrite_, withNewline.c_str(), withNewline.size());
    if (written == -1)
    {
        throw std::runtime_error("Failed to write to stdin");
    }
#endif
    return now;
}

/**
 * Returns the current memory usage (in bytes) of the engine process.
 */
std::size_t EngineProcess::getMemoryUsage() const
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX pmc;
    if (GetProcessMemoryInfo(childProcess_, reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&pmc), sizeof(pmc)))
    {
        // return pmc.PrivateUsage; // Pages
        return pmc.WorkingSetSize; // RAM
    }
    return 0;
#elif defined(__APPLE__)
    // Asked of the kernel, not of a "ps" started for it: a GUI reads this for every engine in
    // every frame, and a process started each time cost it about 20 ms per engine.
    proc_taskinfo info{};
    const int size = proc_pidinfo(childPid_, PROC_PIDTASKINFO, 0, &info, sizeof(info));
    return size == static_cast<int>(sizeof(info)) ? static_cast<std::size_t>(info.pti_resident_size) : 0;
#else
    std::ifstream statusFile("/proc/" + std::to_string(childPid_) + "/status");
    std::string line;
    while (std::getline(statusFile, line))
    {
        if (line.rfind("VmRSS:", 0) == 0)
        {
            std::istringstream iss(line);
            std::string key;
            std::size_t valueKb;
            std::string unit;
            if (iss >> key >> valueKb >> unit)
            {
                return valueKb * 1024; // Convert KB to Bytes
            }
        }
    }
    return 0;
#endif
}

void EngineProcess::appendErrorToLineQueue(EngineLine::Error error, const std::string &text)
{
    uint64_t now = Timer::getCurrentTimeMs();
    if (error == EngineLine::Error::NoError)
    {
        assert(error != EngineLine::Error::NoError && "appendErrorToLineQueue called with NoError");
        return;
    }

    if (!lineQueue_.empty() && !lineQueue_.back().complete)
    {
        lineQueue_.back().complete = true;
        lineQueue_.back().error = EngineLine::Error::IncompleteLine;
    }
    lineQueue_.emplace_back(EngineLine{.content = text, .complete = true, .timestampMs = now, .error = error});
}

void EngineProcess::appendToLineQueue(const std::string &text, bool lineTerminated)
{
    uint64_t now = Timer::getCurrentTimeMs();

    if (!lineQueue_.empty() && !lineQueue_.back().complete)
    {
        lineQueue_.back().content += text;
        lineQueue_.back().complete = lineTerminated;
        return;
    }

    lineQueue_.emplace_back(EngineLine{.content = text, .complete = lineTerminated, .timestampMs = now, .error = EngineLine::Error::NoError});
}

#ifdef _WIN32
EngineProcess::ReadResult EngineProcess::readFromStdOutOverlapped() {
    constexpr DWORD readTimeoutMs = 500;

    ReadResult result{};
    result.errorCode = 0;
    result.success = false;

    auto& overlapped = win32IoData_->overlappedRead;
    overlapped.Offset = 0;
    overlapped.OffsetHigh = 0;
    ResetEvent(win32IoData_->readEvent);
    overlapped.hEvent = win32IoData_->readEvent;

    BOOL readResult = ReadFile(stdoutRead_, result.buffer.data(), static_cast<DWORD>(result.buffer.size()), nullptr, &overlapped);
    if (readResult == 0 && GetLastError() != ERROR_IO_PENDING) {
        result.errorCode = GetLastError();
        return result;
    }

    DWORD waitResult = WaitForSingleObject(win32IoData_->readEvent, readTimeoutMs); 
    if (waitResult != WAIT_OBJECT_0) {
        CancelIoEx(stdoutRead_, &overlapped);
        result.errorCode = WAIT_TIMEOUT;
        return result;
    }

    DWORD bytesTransferred = 0;
    if (GetOverlappedResult(stdoutRead_, &overlapped, &bytesTransferred, FALSE) == 0) {
        result.errorCode = GetLastError();
        return result;
    }

    result.bytesRead = bytesTransferred;
    result.success = true;
    return result;
    return {};
}
#endif



void EngineProcess::readFromPipeBlocking()
{

    size_t bytesRead = 0;

#ifdef _WIN32
    if (stdoutRead_ == nullptr)
    {
        return;
    }
    // DWORD winBytesRead = 0;
    //if (!ReadFile(stdoutRead_, temp, sizeof(temp), &winBytesRead, nullptr) || winBytesRead == 0)
    auto result = readFromStdOutOverlapped();
    if (!result.success || result.bytesRead == 0)
    {
        //DWORD lastError = GetLastError();
		DWORD lastError = result.errorCode;
        // std::cout << "[" << now << "] " << "lastError: " << lastError << " winBytesRead: " << winBytesRead << std::endl;
        switch (lastError)
        {
        case ERROR_BROKEN_PIPE:
            appendErrorToLineQueue(EngineLine::Error::EngineTerminated, identifier_ + " ReadFile: Broken pipe - engine terminated or closed");
            break;
        case ERROR_NO_DATA:
            appendErrorToLineQueue(EngineLine::Error::EngineTerminated, identifier_ + " ReadFile: No data - end of file");
            break;
        case ERROR_INVALID_HANDLE:
            appendErrorToLineQueue(EngineLine::Error::EngineTerminated, identifier_ + " ReadFile: Invalid handle");
            break;
        default:
            appendErrorToLineQueue(EngineLine::Error::EngineTerminated, identifier_ + " ReadFile: Unknown error code " + std::to_string(lastError));
            break;
        }
        return;
    }
    //bytesRead = static_cast<size_t>(winBytesRead);
	bytesRead = result.bytesRead;
    const char* temp = result.buffer.data();
    // std::cout << "[" << now << "] " << incoming << std::endl;
#else
    if (stdoutRead_ < 0)
    {
        return;
    }
    char temp[1024]; // NOLINT(cppcoreguidelines-avoid-c-arrays, modernize-avoid-c-arrays)

    inSystemRead_ = true;
    readStartTimeMs_ = Timer::getCurrentTimeMs();
    ssize_t linuxBytesRead = read(stdoutRead_, temp, sizeof(temp));
    inSystemRead_ = false;
    readStartTimeMs_ = 0;

    if (stdoutRead_ < 0 && debugTrace_)
    { 
        std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ << " read: file closed" << std::endl;
    } 
    if (linuxBytesRead == 0)
    {
        // Check if process is really dead or just closed stdout
        int status = 0;
        pid_t waitResult = waitpid(childPid_, &status, WNOHANG);
        if (waitResult > 0) {
            untrackEnginePid(childPid_);
        }

        std::string errorMsg = std::format(
            "{} EOF detected: PID={} waitpid={} WIFEXITED={} WEXITSTATUS={} WIFSIGNALED={} WTERMSIG={}",
            identifier_,
            childPid_,
            waitResult,
            WIFEXITED(status),
            WIFEXITED(status) ? WEXITSTATUS(status) : -1,
            WIFSIGNALED(status),
            WIFSIGNALED(status) ? WTERMSIG(status) : -1
        );
        appendErrorToLineQueue(EngineLine::Error::EngineTerminated, errorMsg);
        return;
    }
    if (linuxBytesRead < 0)
    {
        if (errno == EBADF)
        {
            appendErrorToLineQueue(EngineLine::Error::EngineTerminated, identifier_ + " read: Invalid file descriptor");
        }
        else
        {
            appendErrorToLineQueue(EngineLine::Error::EngineTerminated, identifier_ + " read: error " + strerror(errno));
        }
        return;
    }
    bytesRead = static_cast<size_t>(linuxBytesRead);
#endif

    size_t start = 0;
    for (size_t i = 0; i < bytesRead; ++i)
    {
        if (temp[i] == '\n')
        {
            size_t len = i - start;
            if (len > 0 && temp[i - 1] == '\r')
            {
                --len;
            }
            std::string line(temp + start, len);
            appendToLineQueue(line, true);
            start = i + 1;
        }
    }

    if (start < bytesRead)
    {
        std::string fragment(temp + start, bytesRead - start);
        appendToLineQueue(fragment, false);
    }
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity)
EngineLine EngineProcess::readLineBlocking()
{
    bool read = false;
    while (true)
    {
        if (debugTrace_) {
            std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                      << " readLineBlocking: queue size=" << lineQueue_.size() 
                      << " read=" << read 
                      << " stdoutRead_=" << stdoutRead_ 
                      << " terminating_=" << terminating_ << std::endl;
        }

        if (!lineQueue_.empty() && lineQueue_.front().complete)
        {
            auto line = std::move(lineQueue_.front());
            lineQueue_.pop_front();
            if (std::ranges::find_if_not(
                line.content,
                [](unsigned char ch) { return std::isspace(ch); }) != line.content.end())
            {
                if (debugTrace_) {
                    std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                              << " readLineBlocking: returning line='" << line.content << "'" << std::endl;
                }
                return line;
            }
            continue;
        }
#ifdef _WIN32
        const bool pipeClosed = stdoutRead_ == nullptr;
#else
        const bool pipeClosed = stdoutRead_ < 0;
#endif
        if (pipeClosed) {
            // The handles are closed only once the engine has been terminated. Reported as
            // "no data", a reader would ask again and again and never end.
            if (debugTrace_) {
                std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                          << " readLineBlocking: pipe closed, engine terminated" << std::endl;
            }
            return EngineLine{.content = identifier_ + " pipe closed, engine terminated", .complete = true,
                .timestampMs = Timer::getCurrentTimeMs(), .error = EngineLine::Error::EngineTerminated};
        }
        if (read) {
            if (debugTrace_) {
                std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                          << " readLineBlocking: returning empty (no data)" << std::endl;
            }
            return EngineLine{.content = "", .complete = false, .timestampMs = Timer::getCurrentTimeMs()};
        }
        reading_ = true;
        if (!terminating_)
        {
            if (debugTrace_) {
                std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                          << " readLineBlocking: calling readFromPipeBlocking" << std::endl;
            }
            readFromPipeBlocking();
            if (debugTrace_) {
                std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                          << " readLineBlocking: returned from readFromPipeBlocking" << std::endl;
            }
        }
        reading_ = false;

        read = true;
    }
}

bool EngineProcess::waitForExit(std::chrono::milliseconds timeout)
{
#ifdef _WIN32
    if (childProcess_ == nullptr) {
        return true;
    }
    DWORD waitResult = WaitForSingleObject(childProcess_, static_cast<DWORD>(timeout.count()));
    if (waitResult == WAIT_OBJECT_0)
    {
        return true; // Process has exited
    }
    if (waitResult == WAIT_TIMEOUT)
    {
        return false; // Still running
    }
    throw std::runtime_error("WaitForSingleObject failed");
#else
    if (childPid_ <= 0) { 
        if (debugTrace_) {
            std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                      << " waitForExit: childPid_ <= 0, already terminated" << std::endl;
        }
        return true;
    } 

    if (debugTrace_) {
        std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                  << " waitForExit: Waiting for PID " << childPid_ << std::endl;
    }

    int status = 0;
    auto deadline = std::chrono::steady_clock::now() + timeout;

    while (true)
    {
        pid_t result = waitpid(childPid_, &status, WNOHANG);
        if (result > 0)
        {
            if (debugTrace_) {
                std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                          << " waitForExit: PID " << childPid_ << " exited" << std::endl;
            }
            untrackEnginePid(childPid_);
            childPid_ = -1; // Mark process as terminated
            return true; 
        }
        if (result == 0)
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                if (debugTrace_) {
                    std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                              << " waitForExit: TIMEOUT waiting for PID " << childPid_ << std::endl;
                }
                return false; 
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        else
        {
            if (errno == ECHILD)
            {
                if (debugTrace_) {
                    std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                              << " waitForExit: PID " << childPid_ << " - no child (ECHILD)" << std::endl;
                }
                untrackEnginePid(childPid_);
                childPid_ = -1; // Mark process as terminated
                return true;    // No child process, considered as exited
            }
            if (errno == EINTR) {
                continue;
            } 

            throw std::runtime_error("waitpid() failed with errno: " + std::string(std::strerror(errno)));
        }
    }
#endif
}

/**
 * Terminates the engine process if it is still running.
 * If the process is already terminated, this is considered a successful outcome.
 * If termination fails, an exception is thrown.
 */
void EngineProcess::terminate()
{
#ifdef _WIN32
    if (childProcess_ == nullptr)
    {
        closeAllHandles();
        return; // Already terminated (positive case)
    }
    // Ensures that the read thread will not continue to start reading.
    terminating_ = true;
    // Loop until we are sure reading is stopped.    
    while (reading_)
    {
        CancelIoEx(stdoutRead_, &win32IoData_->overlappedRead);
        CancelIoEx(stdinWrite_, &win32IoData_->overlappedWrite);
        SetEvent(win32IoData_->readEvent);
        SetEvent(win32IoData_->writeEvent);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    DWORD exitCode;
    if (GetExitCodeProcess(childProcess_, &exitCode) != 0)
    {
        if (exitCode != STILL_ACTIVE)
        {
            closeAllHandles();
            return; // Process already exited
        }

        if (TerminateProcess(childProcess_, 1) == 0)
        {
            DWORD error = GetLastError();
            // A process already on its way out refuses TerminateProcess with ERROR_ACCESS_DENIED.
            // It ends by itself, so it is waited for below like a terminated one.
            if (error != ERROR_ACCESS_DENIED)
            {
                closeAllHandles();
                throw std::runtime_error("TerminateProcess failed with error code: " + std::to_string(error));
            }
        }
    }
    else
    {
        DWORD error = GetLastError();
        closeAllHandles();
        throw std::runtime_error("GetExitCodeProcess failed with error code: " + std::to_string(error));
    }
    bool exited = waitForExit(std::chrono::seconds(5)); 
    closeAllHandles();
    // Should never be reached unless TerminateProcess succeeds but the process remains active (unexpected)
    if (!exited) {
        throw std::runtime_error("Engine did not end by itself");
    }
#else
    if (debugTrace_) {
        std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                  << " terminate: ENTER (PID=" << childPid_ << ")" << std::endl;
    }
    
    if (childPid_ <= 0)
    {
        if (debugTrace_) {
            std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                      << " terminate: childPid_ <= 0, already terminated" << std::endl;
        }
        closeAllHandles();
        return; // Already terminated (positive case)
    }
    
    if (kill(childPid_, 0) == -1 && errno == ESRCH)
    {
        if (debugTrace_) {
            std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                      << " terminate: Process no longer exists (ESRCH)" << std::endl;
        }
        closeAllHandles();
        return; // Process no longer exists (positive case)
    }

    if (debugTrace_) {
        std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                  << " terminate: Sending SIGKILL to PID " << childPid_ << std::endl;
    }
    
    if (kill(childPid_, SIGKILL) == -1)
    {
        throw std::runtime_error("kill(SIGKILL) failed");
    }

    if (debugTrace_) {
        std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                  << " terminate: SIGKILL sent, calling waitForExit" << std::endl;
    }

    bool exited = waitForExit(std::chrono::seconds(5)); // Wait for process to exit

    if (debugTrace_) {
        std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                  << " terminate: waitForExit returned " << exited 
                  << ", calling closeAllHandles" << std::endl;
    }

    closeAllHandles();
    
    if (debugTrace_) {
        std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                  << " terminate: closeAllHandles completed" << std::endl;
    }
    
    if (!exited)
    {
        throw std::runtime_error("Engine did not end by itself after kill(0)");
    }
    
    if (debugTrace_) {
        std::cout << "[" << Timer::getCurrentTimeMs() << "] " << identifier_ 
                  << " terminate: EXIT" << std::endl;
    }
#endif
}

void EngineProcess::setDebugTrace(bool enable) 
{
    debugTrace_ = enable;
    if (enable) {
        uint64_t now = Timer::getCurrentTimeMs();
        std::cout << "[" << now << "] " << identifier_ 
#ifndef _WIN32        
                  << " DEBUG ENABLED: PID=" << childPid_ 
#endif
                  << " inSystemRead_=" << inSystemRead_
                  << " readStartTimeMs_=" << readStartTimeMs_
                  << " (elapsed=" << (readStartTimeMs_ > 0 ? now - readStartTimeMs_ : 0) << "ms)"
                  << " reading_=" << reading_
                  << " terminating_=" << terminating_
                  << " stdoutRead_=" << stdoutRead_ << std::endl;
    }
}

bool EngineProcess::isRunning() const
{
#ifdef _WIN32
    DWORD status;
    if (GetExitCodeProcess(childProcess_, &status) == 0) {
        return false;
    }
    return status == STILL_ACTIVE;
#else
    int status;
    const pid_t result = waitpid(childPid_, &status, WNOHANG);
    if (result > 0) {
        untrackEnginePid(childPid_);
    }
    return result == 0;
#endif
}

} // namespace QaplaTester
