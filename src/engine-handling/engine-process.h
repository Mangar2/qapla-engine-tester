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

#pragma once

#include <string>
#include <filesystem>
#include <chrono>
#include <deque>
#include <array>
#include <atomic>
#include <optional>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace QaplaTester {

struct EngineLine {
    enum class Error : std::uint8_t {
        NoError,
        EngineTerminated,
        IncompleteLine
    };
    std::string content;
    bool complete = false;
    uint64_t timestampMs = 0; 
    Error error = Error::NoError;
};

/**
 * @brief Parameters for starting an engine process.
 */
struct EngineStartupParams {
    std::filesystem::path executablePath;
    std::filesystem::path workingDirectory;
    std::string identifierStr;
    std::string executableArguments;
};

 /**
  * @brief Manages the lifecycle and communication of an external engine process.
  *
  * Responsible for starting the process, providing communication via stdin/stdout,
  * handling timeouts, and ensuring proper termination across platforms.
  */
class EngineProcess {
public:
    /**
     * @brief Constructs and starts the engine process.
     * @param params Engine startup parameters.
     * @throws std::runtime_error if the process cannot be started.
     */
    explicit EngineProcess(const EngineStartupParams& params);

    /**
     * @brief Tells why an engine could not be started from this path, without starting it.
     * @param executablePath Path to the engine executable.
     * @return The reason, as the constructor would throw it, or nothing if the path is usable.
     */
    static std::optional<std::string> executableProblem(const std::filesystem::path& executablePath);

    /**
     * @brief Destructor ensures the process is safely terminated.
     */
    ~EngineProcess();

    EngineProcess(const EngineProcess&) = delete;
    EngineProcess& operator=(const EngineProcess&) = delete;

    /**
	 * @brief Closes the engine process handles and releases resources.
     */
    void closeAllHandles();

    /**
     * @brief Sends a single line to the engine's stdin.
     * @param line Line to send (without newline).
     * @throws std::runtime_error if writing fails.
     * @returns timestamp when the data has been written
     */
    uint64_t writeLine(const std::string& line);

    /**
     * Blocks until a complete line from the engine has been read or a timeout occurs and returns it with timestamp.
     *
     * If no complete line is currently available, the method continues reading from the pipe
     * until one is. Lines are read and timestamped in readFromPipe().
     *
     * @return An EngineLine containing the line content, timestamp, and completeness flag.
     */
    EngineLine readLineBlocking();

    /**
     * @brief Waits for the engine process to exit within the given timeout.
     * @param timeout Timeout in milliseconds to wait.
     * @return true if the process exited within the timeout; false otherwise.
     */
    bool waitForExit(std::chrono::milliseconds timeout);

    /**
     * @brief Forcefully terminates the engine process.
     *        Can be called manually before destruction.
     */
    void terminate();

    /**
     * @brief Kills every engine process this program has started and not yet reaped.
     *
     * Meant for a program that is being ended by a signal: an engine searching without a
     * time limit (pondering, infinite analysis) does not read its input and would outlive it.
     * Async-signal-safe on POSIX, so it may be called from a signal handler. On Windows the
     * engines are kept in a job object that ends them with this program anyway.
     */
    static void killAllEngines() noexcept;

    /**
     * @brief Checks if the engine process is still running.
     * @return true if the process is alive.
     */
    [[nodiscard]] bool isRunning() const;

    /**
     * @brief Returns the current memory usage (in bytes) of the engine process.
     * @return Memory usage in bytes.
     */
    [[nodiscard]] std::size_t getMemoryUsage() const;

	/**
	 * @brief Returns the path to the engine executable.
	 * @return Path to the engine executable.
	 */
	[[nodiscard]] std::string getExecutablePath() const {
		return executablePath_.string();
	}

    #if defined(__linux__) || defined(__APPLE__)
        /**
         * @brief Returns the process ID of the engine process (Linux/macOS only).
         * @return The process ID.
         */
        [[nodiscard]] pid_t getProcessId() const {
            return childPid_;
        }
    #endif

    /**
     * @brief Enables debug tracing for this engine process.
     */
    void setDebugTrace(bool enable);

private:
	std::atomic<bool> reading_ = false;
    std::atomic<bool> terminating_ = false;
    std::atomic<bool> debugTrace_ = false;
    std::atomic<bool> inSystemRead_ = false;
    std::atomic<uint64_t> readStartTimeMs_ = 0;

    struct ReadResult {
        std::array<char, 1024> buffer;
        std::size_t bytesRead;
        std::uint32_t errorCode;
        bool success;
    };

    /**
     * @brief Starts the engine process.
     * @throws std::runtime_error if the process cannot be started.
     */
    void start();
#ifdef _WIN32
    void startWin32Overlapped();
    ReadResult readFromStdOutOverlapped();
    void writeLineOverlapped(const std::string& line);
#endif

    mutable std::string stdoutBuffer_;
    std::filesystem::path executablePath_;
    std::filesystem::path workingDirectory_;
    std::string executableArguments_;
    std::string identifier_;

    /**
     * @brief Appends a line or line fragment to the line queue with timestamp.
     *
     * If the last entry is incomplete and this is a continuation (lineTerminated = false),
     * the content is appended to the existing entry. Otherwise, a new entry is created.
     *
     * @param text The text to add.
     * @param lineTerminated True if the text ends with a line break (complete line).
     */
    void appendToLineQueue(const std::string& text, bool lineTerminated);

	/**
	 * Appends an error line to the line queue with timestamp.
	 *
	 * If the last entry is incomplete, it is marked as complete and a new entry is created.
	 *
	 * @param error The error type to append.
	 * @param text The text of the error message.
	 */
    void appendErrorToLineQueue(EngineLine::Error error, const std::string& text);

    /**
     * @brief Reads a block of raw bytes from the engine's stdout pipe and splits them into lines.
     *
     * Each complete line (ending with '\n') is stored in lineQueue_ with a timestamp.
     * The last partial line, if any, is also stored but marked as incomplete.
     * This method does not block if data is not immediately available.
     */
    void readFromPipeBlocking();
    std::deque<EngineLine> lineQueue_;

#ifdef _WIN32
    void* childProcess_ = nullptr;
    void* stdinWrite_ = nullptr;
    void* stdoutRead_ = nullptr;
    void* stderrRead_ = nullptr;

    struct Win32IoData;
    std::unique_ptr<Win32IoData> win32IoData_;
#else
    pid_t childPid_ = -1;
    int stdinWrite_ = -1;
    int stdoutRead_ = -1;
    int stderrRead_ = -1;
#endif
};

} // namespace QaplaTester
