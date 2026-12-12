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

#include "../base-elements/time-control.h"
#include "../chess-game/game-record.h"
#include "../engine-handling/engine-config.h"
#include "../game-manager/game-manager-pool.h"
#include "../game-manager/game-task.h"
#include "../opening/pgn-io.h"
#include "../opening/pgn-save.h"

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace QaplaTester {

/**
 * @brief Direction a game is recomputed in.
 */
enum class AnalysisDirection : std::uint8_t {
    Forward,   ///< From the first move to the last, the order the game was played in
    Backward   ///< From the last move to the first
};

/**
 * @brief Settings for an analysis run.
 */
struct AnalysisConfig {
    std::string pgnFile;                                          ///< PGN file holding the games
    AnalysisDirection direction = AnalysisDirection::Backward;    ///< Direction to recompute in
    uint32_t maxGames = 0;                                        ///< Games to analyse (0 = all)
    /// Leaves the opening book unsearched: the moves before the first one the PGN gives an
    /// evaluation, and games without any evaluation altogether.
    bool skipBook = false;
};

/**
 * @brief Hands out one game per task, to be recomputed move by move.
 *
 * One task is one whole game, which is what the backward direction lives on: the engine keeps its
 * transposition table over the whole walk and meets each position already knowing how the game
 * continued from it. Several games run at the same time, but each of them on an engine of its own
 * - the pool gives every game manager its own engine process.
 *
 * The search limit comes from the engine's time control and has to be a per-move limit; a game
 * clock has nothing to apply to here, since every position is given the same limit.
 */
class AnalysisManager : public GameTaskProvider {
public:
    AnalysisManager() = default;

    /**
     * @brief Takes the PGN file whose games are analysed and counts the games that can be.
     *
     * The games are not kept: every run reads the file again, one game at a time, and holds only
     * the games that are being analysed. A file of any size fits in memory that way. Counting
     * reads the file once beforehand and reports the games that do not play out, so a run is not
     * started on a file that has nothing in it.
     *
     * @param config The run's settings.
     * @return The number of games that can be analysed.
     */
    size_t initialize(const AnalysisConfig& config);

    /**
     * @brief Takes the games to analyse as they are, without reading a file.
     *
     * For a caller that already holds the games and has chosen among them -- a user interface
     * that has loaded a PGN, filtered it and wants the games that are left analysed. They go
     * through the same preparation as games read from a file, so a game that does not play out
     * is left out here as well.
     *
     * @param games The games to analyse.
     * @param direction Direction to recompute in.
     * @param skipBook Leaves the opening book unsearched, as AnalysisConfig::skipBook does: the
     *        moves before the first evaluated one are not searched, and a game without any
     *        evaluation is left out.
     * @return The number of games that can be analysed.
     */
    size_t initialize(std::vector<GameRecord> games, AnalysisDirection direction,
        bool skipBook = false);

    /**
     * @brief Chooses where the analysed games are written.
     *
     * Without this they go to the tournament's PGN output, which is what the command line wants:
     * one run, one output file, configured with everything else. A caller running an analysis
     * beside other things -- a user interface with its own output file and its own append mode --
     * hands in a writer of its own.
     *
     * @param sink The writer to save every finished game with. Must outlive the run.
     */
    void setPgnSink(PgnSave& sink) { pgnSink_ = &sink; }

    /**
     * @brief Returns the number of games this run was given.
     */
    [[nodiscard]] size_t getGameCount() const;

    /**
     * @brief Sets the engine of the current run and its search limit.
     *
     * Called once per engine: the games are analysed again for each engine given, and each run
     * writes its own copy of every game, marked with the engine that produced the evaluations.
     *
     * @param engine The engine that analyses the games in this run.
     */
    void startRun(const EngineConfig& engine);

    /**
     * @brief Registers this instance as a task provider and starts the run.
     * @param self Shared owner of this instance.
     * @param engine The engine that analyses the games.
     * @param pool Pool used for scheduling and concurrency control.
     */
    static void schedule(const std::shared_ptr<AnalysisManager>& self, const EngineConfig& engine,
        GameManagerPool& pool = GameManagerPool::getInstance());

    std::optional<GameTask> nextTask() override;

    void setGameRecord(const std::string& taskId, const GameRecord& record) override;

    /**
     * @brief Returns the number of games finished in the current run.
     */
    [[nodiscard]] size_t getFinishedCount() const { return finishedCount_.load(); }

    /**
     * @brief Checks that the engine's time control is a limit that applies to a single move.
     * @param engine The engine to check.
     * @throws AppError if the engine has no per-move limit, naming what to set instead.
     */
    static void requirePerMoveLimit(const EngineConfig& engine);

private:
    /**
     * @brief Reports one finished game and how much of it carries an evaluation.
     */
    void logGameResult(size_t index, const GameRecord& record) const;

    /**
     * @brief Reads on to the next game that plays out and returns it prepared for the analysis.
     * @param reader The file being read.
     * @param readCount Games read from the file so far, counted up here.
     * @param warn True to report every game that has to be left out, and to count those that
     *        are left out as book.
     * @return The game, or nullopt once the file or the configured number of games is used up.
     */
    [[nodiscard]] std::optional<GameRecord> readPlayableGame(PgnGameReader& reader,
        size_t& readCount, bool warn);

    /**
     * @brief Opens the configured PGN file for reading its games one by one.
     */
    [[nodiscard]] std::unique_ptr<PgnGameReader> openPgnFile() const;

    /**
     * @brief Returns the game handed out next in this run. Called with mutex_ held.
     */
    std::optional<GameRecord> takeNextGame();

    /**
     * @brief Prepares the games and makes them the ones this run analyses.
     * @param games The games as they were read or handed in.
     * @param direction Direction to recompute in.
     * @param skipBook Leaves the moves before the first evaluated one unsearched.
     * @param source Named in the warning about a game that had to be left out.
     * @return The number of games that can be analysed.
     */
    size_t adoptGames(std::vector<GameRecord> games, AnalysisDirection direction, bool skipBook,
        const std::string& source);

    /**
     * @brief The writer every finished game is saved with.
     */
    [[nodiscard]] PgnSave& pgnSink() const;

    mutable std::mutex mutex_;
    std::vector<GameRecord> games_;   ///< The games handed in, unchanged between runs
    std::string pgnFile_;             ///< The file the games are read from; empty if handed in
    uint32_t maxGames_ = 0;           ///< Games to read from the file (0 = all)
    bool skipBook_ = false;           ///< Search no move before the first evaluated one
    size_t unevaluatedCount_ = 0;     ///< Games left out for carrying no evaluation at all
    std::unique_ptr<PgnGameReader> reader_;   ///< The file as far as the current run has read it
    size_t gamesRead_ = 0;            ///< Games the current run has read from the file
    size_t gameCount_ = 0;            ///< Games that can be analysed
    size_t nextIndex_ = 0;            ///< Index of the game handed out next in this run
    /// The players of every game handed out and not yet back, by index: a game comes back with
    /// the engines as its players and gets its own back from here.
    std::map<size_t, std::pair<std::string, std::string>> playersInFlight_;
    std::atomic<size_t> finishedCount_ = 0;
    AnalysisDirection direction_ = AnalysisDirection::Backward;
    TimeControl timeControl_;         ///< The current engine's per-move limit
    std::string engineName_;          ///< The engine of the current run
    PgnSave* pgnSink_ = nullptr;      ///< Where finished games go; the tournament output if unset
};

} // namespace QaplaTester
