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

#include "player-context.h"
#include "engine-record.h"

#include "../chess-game/game-result.h"
#include "../chess-game/game-record.h"
#include "../chess-game/engine-event.h"

#include "../base-elements/time-control.h"

#include <memory>
#include <vector>
#include <functional>
#include <utility>

namespace QaplaTester {

/**
 * @brief Manages all player contexts and game configuration including time control,
 *        game record, engine wiring and side assignment.
 */
class GameContext
{
public:
    GameContext();
    ~GameContext();

    /**
     * @brief Initializes all players using the provided engine list.
     *
     * Does not start a game: the engines get their "ucinewgame" from newGame(), which the caller
     * runs before the first search. A game manager does so for every game it starts, so a call
     * here as well sent the first game of each pairing two of them.
     *
     * @param engines A list of engine instances.
     * @param rapid If true, no checklist logging is performed.
     */
    void initPlayers(std::vector<std::unique_ptr<EngineWorker>> engines, bool rapid = false);

    /**
     * @brief Restarts the player with the given identifier.
     * @param id The unique identifier of the player to restart.
     */
    void restartPlayer(const std::string &id);

    /**
     * @brief Stops the engine process for the player with the given identifier.
     *
     * This method searches for the player whose engine matches the provided ID
     * and terminates its engine process.
     *
     * @param id The unique identifier of the engine to stop.
     */
    void stopEngine(const std::string &id);

    /**
     * @brief Sets the time control for all players.
     * @param timeControl The time control.
     */
    void setTimeControl(const TimeControl &timeControl);

    /**
     * @brief Sets the time controls for each player based on the provided vector.
     * @param timeControls A vector of TimeControl objects for each player.
     * @param informEngines If true, informs each player's engine of the new time control.
     */
    void setTimeControls(const std::vector<TimeControl> &timeControls, bool informEngines = true);

    /**
     * @brief Sets the trace level to print on the terminal (std::out) for all players' engines.
     * @param traceLevel The trace level to set.
     */
    void setCliTraceLevel(TraceLevel traceLevel)
    {
        for (auto &player : players_)
        {
            player->getEngine()->setTraceLevel(traceLevel);
        }
    }

    /**
     * @brief Stops all engines and their processes.
     */
    void tearDown();

    /**
     * @brief Informs all players that a new game has started.
     */
    void newGame();

    /**
     * @brief Sets the game position and optionally applies a move history.
     * @param useStartPosition Use standard start position if true.
     * @param fen Optional FEN string.
     * @param playedMoves Optional move history.
     */
    void setPosition(bool useStartPosition, const std::string &fen = "",
                     const std::optional<std::vector<std::string>>& playedMoves = std::nullopt);

    /**
     * @brief Sets the game record and initializes players from it.
     * @param game The game record to adopt.
     */
    void setPosition(const GameRecord &gameRecord);

    /**
     * @brief Sets the current move index in the game.
     * @param moveIndex The move index to set (0 = before first move).
     */
    void setNextMoveIndex(uint32_t moveIndex);

    /**
     * @brief Executes a new move to the move record.
     * @param move The move to execute. Note: move.move must be set.
     */
    void doMove(const MoveRecord& move);

    /**
     * @brief Returns the number of players.
     */
    size_t getPlayerCount() const;

    /**
     * @brief Returns pointer to the player at index.
     */
    PlayerContext *player(size_t index);

    /**
     * @brief Returns the player acting as white.
     */
    PlayerContext *getWhite();
    const PlayerContext *getWhite() const;

    /**
     * @brief Returns the player acting as black.
     */
    PlayerContext *getBlack();
    const PlayerContext *getBlack() const;

    /**
     * @brief Sets whether white/black are logically switched.
     * @param switched If true, logical colors are flipped.
     */
    void setSideSwitched(bool switched);

    /**
     * @brief Returns true if white/black roles are currently switched.
     */
    bool isSideSwitched() const;

    /**
     * @brief Sets the event callback that is assigned to all engines.
     */
    void setEventCallback(std::function<void(EngineEvent &&)> callback);

    /**
     * @brief sets the game record.
     * @param record The game record to set.
     */
    void setGameRecord(const GameRecord &record)
    {
        std::scoped_lock lock(gameRecordMutex_);
        gameRecord_ = record;
    }

    /**
     * @brief Adds a move to the game record.
     * @param move The move to add.
     */
    void addMove(const MoveRecord &move)
    {
        std::scoped_lock lock(gameRecordMutex_);
        gameRecord_.addMove(move);
    }

    /**
     * @brief Updates the move statistics at the current ply index in the game record.
     * The move is only updated, if the chess move itself (move.move) is not changed.
     * @param move The move to update.
     */
    void updateMove(const MoveRecord &move)
    {
        std::scoped_lock lock(gameRecordMutex_);
        gameRecord_.updateMove(move);
    }

    /**
    * @brief Updates the move statisticsat the specified ply index in the game record.
    * The move is only updated, if the chess move itself (move.move) is not changed.
    *
    * @param ply The ply index to update.
    * @param move The move to update.
    */
    void updateMove(uint32_t ply, const MoveRecord &move)
    {
        std::scoped_lock lock(gameRecordMutex_);
        gameRecord_.updateMove(ply, move);
    }

    /**
     * @brief Advances to the next move in the game record.
     */
    void advance();

    /**
     * @brief Sets the end state of the current game.
     *
     * @param cause The reason why the game ended (e.g. checkmate, draw, resignation).
     * @param result The result of the game (e.g. win, loss, draw).
     */
    void setGameEnd(GameEndCause cause, GameResult result)
    {
        std::scoped_lock lock(gameRecordMutex_);
        gameRecord_.setGameEnd(cause, result);
    }

    /**
     * @brief Returns the current game record (const).
     * Note it is not thread-safe to get the game record. Use withGameRecord() instead.
     */
    const GameRecord &gameRecord() const;

    /**
     * Executes the given callable with thread-safe access to the game record.
     * The callable receives a const reference to the game record.
     *
     * @param accessFn A callable that takes a const GameRecord&.
     */
    void withGameRecord(const std::function<void(const GameRecord &)> &accessFn) const;

    /**
     * @brief Same, but gives up rather than waiting when the record is being written to.
     *
     * For a reader that must not be held up: the user interface redraws forty times a second, so
     * a read it skips costs it a fortieth of a second of freshness -- while waiting for the lock
     * costs it the frame, and everything else the interface would have done in it.
     *
     * @param accessFn Called with the record if it was free; not called at all otherwise.
     * @return True if the record was read, false if it was busy.
     */
    bool tryWithGameRecord(const std::function<void(const GameRecord &)> &accessFn) const;

    /**
     * @brief Returns the result of the game.
     */
    std::tuple<GameEndCause, GameResult> checkGameResult();

    /**
     * @brief Checks all players for engine timeout and restarts them if necessary.
     * @return True if at least one engine was restarted.
     */
    bool checkForTimeoutsAndRestart();

    /**
     * @brief Returns the player at the specified index.
     * @param index The index of the player to return.
     * @return Pointer to the PlayerContext at the given index, or nullptr if no players exist.
     */
    EngineWorker *getEngine(uint32_t index = 0)
    {
        return players_.empty() ? nullptr : players_[index]->getEngine();
    }

    /**
     * @brief Finds the player matching the given engine identifier.
     * @param identifier The engine identifier to match.
     * @return Pointer to the matching PlayerContext, or nullptr if not found.
     */
    PlayerContext *findPlayerByEngineId(const std::string &identifier);

    /**
     * @brief Restarts players whose engine configuration requires restart.
     */
    void restartIfConfigured();

    /**
     * @brief Notes in the engine log of every player why its engine is about to be closed.
     * @param reason Why the engines are closed; logged directly before the quit commands.
     */
    void logEnginesClosed(const std::string& reason) const;

    /**
     * @brief Cancels any running computation on all players.
     * @param keepPondering If true, keeps pondering engines in pondering state.
     */
    void cancelCompute(bool keepPondering = false);

    /**
     * @brief Returns list of information about all engines.
     * @return A vector of EngineRecords containing engine information for each player.
     */
    EngineRecords getEngineRecords() const {
        std::scoped_lock lock(engineMutex_);
        return mkEngineRecords();
    }

    /**
     * @brief Executes the given callable with thread-safe access to the engine records.
     * @param accessFn A callable that takes a const EngineRecords&.
     */
    void withEngineRecords(const std::function<void(const EngineRecords&)>& accessFn) const
    {
        std::scoped_lock lock(engineMutex_);
        accessFn(mkEngineRecords());
    }

    /**
     * @brief Same, but gives up rather than waiting while the engines are busy.
     *
     * The engine lock is held across things that take their time -- telling an engine to stop,
     * restarting one, which on Windows means creating a process. A reader that draws a window
     * forty times a second cannot wait for that; it shows the previous state and asks again next
     * frame. See tryWithGameRecord for the same reasoning on the game record.
     *
     * @return True if the records were read.
     */
    bool tryWithEngineRecords(const std::function<void(const EngineRecords&)>& accessFn) const
    {
        std::unique_lock lock(engineMutex_, std::try_to_lock);
        if (!lock.owns_lock())
        {
            return false;
        }
        accessFn(mkEngineRecords());
        return true;
    }

    std::pair<std::string, std::string> getEngineNames() const
    {
        std::scoped_lock lock(engineMutex_);
        if (getWhite() == nullptr || getBlack() == nullptr)
        {
            return {"", ""};
        }
        return {
            getWhite()->getEngine()->getConfig().getName(),
            getBlack()->getEngine()->getConfig().getName()};
    }

    /**
     * @brief Returns the current move information for all players.
     * @return A vector of MoveInfos containing move information for each player.
     */
    MoreRecords getMoveInfos() const;

    /**
     * @brief Executes the given callable with thread-safe access to the current move records of all players.
     * @param accessFn A callable that takes a const MoveRecord&.
     */
    void withMoveRecord(std::function<void(const MoveRecord&, uint32_t)> accessFn) const;

    /**
     * @brief Same, but gives up rather than waiting while the engines are busy.
     * @return True if the moves were read.
     */
    bool tryWithMoveRecord(std::function<void(const MoveRecord&, uint32_t)> accessFn) const;

    /**
     * @brief Ensures all engines are started and ready for the next command.
     */
    void ensureStarted();

    /**
     * @brief Names the two players of the game being recorded.
     *
     * Starting a game names them after the engines playing it, which is right for a game and
     * wrong for a replay: there the players are part of what is being looked at, and the engine
     * recomputing their moves is not one of them.
     *
     * @param whiteName Name to record for white.
     * @param blackName Name to record for black.
     */
    void setEngineNames(const std::string& whiteName, const std::string& blackName)
    {
        std::scoped_lock lock(gameRecordMutex_);
        gameRecord_.setWhiteEngineName(whiteName);
        gameRecord_.setBlackEngineName(blackName);
    }

private:
    void updateEngineNames();
    /**
     * @brief Restarts the engine for the given player.
     *
     * @param player The player whose engine should be restarted.
     * @param reason Why the engine is restarted; logged to the engine log before quit is sent.
     * @param differentThread If true, the restart is triggered from a different thread.
     * @param traceLevel Log level for the reason message.
     */
    void playerRestartEngine(PlayerContext* player, const std::string& reason,
        bool differentThread = true, TraceLevel traceLevel = TraceLevel::info);

    /**
     * @brief Sets the current position for all players based on the game record.
     */
    void setCurrentPosition();

    mutable std::mutex engineMutex_;
    std::vector<std::unique_ptr<PlayerContext>> players_;

    mutable std::mutex gameRecordMutex_;
    GameRecord gameRecord_;
    /**
     * @brief Returns list of information about all engines.
     * @return A vector of EngineRecords containing engine information for each player.
     */
    EngineRecords mkEngineRecords() const;

    /**
     * @brief The place a player has in a list ordered by side: switched sides exchange the first
     * two. A single player stays where it is, since it plays both sides.
     * @param index The player's index in players_.
     */
    [[nodiscard]] uint32_t sidePlace(uint32_t index) const;


    std::function<void(EngineEvent &&)> eventCallback_;
    bool switchedSide_ = false;
};

} // namespace QaplaTester
