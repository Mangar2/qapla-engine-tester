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

 /**
  * GameManager executes tasks such as playing games or calculating moves. Upon task completion, 
  * it queries its assigned TaskProvider (if any) for a new task.
  * If no task is available, it requests a new TaskProvider from GameManagerPool.
  *
  * The pool manages all GameManagers and a list of active TaskProviders. 
  * When providing a new TaskProvider, it also returns the first available task.
  * This ensures that a parallel GameManager cannot intercept the next task before the requesting 
  * GameManager can retrieve it.
  *
  * This coordination avoids race conditions where a new TaskProvider would otherwise appear empty. 
  * Providers receive result updates to support
  * dynamic control (e.g., stopping ongoing tasks when target results are achieved).
  */

#include "game-manager.h"
#include "game-manager-pool.h"
#include "adjudication-manager.h"

#include "../engine-tester/engine-report.h"
#include "../engine-handling/engine-worker-factory.h"

#include <iostream>
#include <atomic>
#include <format>

namespace QaplaTester {

namespace {

/**
 * Starts one engine of the given configuration. An engine that cannot be started - its
 * executable is missing, say - comes back as an empty list, not as an exception.
 */
EngineList createEnginesOrNone(const EngineConfig& config) {
    try {
        return EngineWorkerFactory::createEngines(config, 1);
    }
    catch (const std::exception& e) {
        Logger::reportLogger().log(std::format("Could not create engine {}: {}", config.getName(), e.what()),
            TraceLevel::error);
    }
    return {};
}

} // namespace

GameManager::GameManager(GameManagerPool* pool)
    : taskProvider_(nullptr), pool_(pool)
{
    eventThread_ = std::thread(&GameManager::processQueue, this);
    gameContext_.setEventCallback([this](EngineEvent&& event) {
        enqueueEvent(std::move(event));
        });
}

GameManager::~GameManager() {
    stopThread_ = true;
    queueCondition_.notify_all();
    if (eventThread_.joinable()) {
        eventThread_.join();
    }
}

void GameManager::initUniqueEngine(std::unique_ptr<EngineWorker> engine) {
    std::vector<std::unique_ptr<EngineWorker>> list;
    list.emplace_back(std::move(engine));
    gameContext_.initPlayers(std::move(list), pool_ != nullptr ? pool_->isRapid() : false);
}

void GameManager::initEngines(std::unique_ptr<EngineWorker> white, std::unique_ptr<EngineWorker> black) {
    std::vector<std::unique_ptr<EngineWorker>> list;
    list.emplace_back(std::move(white));
    list.emplace_back(std::move(black));
    gameContext_.initPlayers(std::move(list), pool_ != nullptr ? pool_->isRapid() : false);
}

void GameManager::enqueueEvent(EngineEvent&& event) {
	if (managerState_ == ManagerState::None) {
		// No task to process, ignore the event
		return;
	}
    // Type::None is an empty event (uninitialized) or dedicately set to noop. Shouldnt happen but we ignore it here.
    // Type::NoData is an event from the engine, produced by a read with no relevant data (infos, ...).
    // we could ignore it at engine level but we decided that it is the responsibility of the GameManager to ignore such events.
    if (event.type == EngineEvent::Type::None || event.type == EngineEvent::Type::NoData) {
        return;
    }
    {
        std::scoped_lock lock(queueMutex_);
        eventQueue_.push(std::move(event));
    }
    queueCondition_.notify_one();
}

bool GameManager::processNextEvent() {
    EngineEvent event;
    {
        std::scoped_lock lock(queueMutex_);
        if (eventQueue_.empty()) {
            return false;
        }
        event = std::move(eventQueue_.front());
        eventQueue_.pop();
    }
    // Handles start/stop events not provided by engines
    if (event.type == EngineEvent::Type::StopRunning) {
        tearDown("processNextEvent/StopRunning");
        return true;
    }
    if (event.type == EngineEvent::Type::StartTask) {
        auto task = assignNewProviderAndTask();
        if (task) {
            executeTask(std::move(task));
            return true;
        }
        tearDown("processNextEvent/StartTask no task");
        return true;
    }
    processEvent(event);
    return true;
}

void GameManager::processQueue() {
    constexpr std::chrono::seconds timeoutInterval(1);
    auto nextTimeoutCheck = std::chrono::steady_clock::now() + timeoutInterval;
    // thread local flag used for debugging purposes, checks if we have any other thread
    // restarting the engine than this here. As it is thread local it is also GameManager local.
    isEventQueueThread = true;

    while (!stopThread_) {
        {
            std::unique_lock<std::mutex> lock(queueMutex_);
            queueCondition_.wait_until(lock, nextTimeoutCheck, [this] {
                return !eventQueue_.empty() || stopThread_;
                });
        }

        while (processNextEvent()) {
            // Process all pending events
        }

        if (std::chrono::steady_clock::now() >= nextTimeoutCheck) {
            if (debug_) {
                std::cout << "Timeout check\n";
            }
            nextTimeoutCheck = std::chrono::steady_clock::now() + timeoutInterval;

            const auto state = managerState_.load();

            // Only check for timeouts during move/game/replay processing.
            if (state != ManagerState::ComputeMove && state != ManagerState::PlayGame && !isReplayState(state)) {
                continue;
            }

			bool engineRestarted = gameContext_.checkForTimeoutsAndRestart();
            const bool checkGameEndRequired = state == ManagerState::PlayGame;
            const bool gameEnded = checkGameEndRequired ? checkForGameEnd() : false;
            const bool restartRequiresFinalize = engineRestarted
                && state != ManagerState::PlayGame
                && !isReplayState(state);

            if (gameEnded || restartRequiresFinalize) {
                finalizeTaskAndContinue();
            }
        }
    }
}

void GameManager::tearDown([[maybe_unused]] const char* who) {
    // who is used for tracing that is currently not active
    if (!isRunning()) {
        return;
    }
    taskProvider_ = nullptr;
    // Terminates and deletes all engines
	gameContext_.tearDown();
    managerState_ = ManagerState::NotRunning;
	signalFinished();
}

void GameManager::signalFinished() {
    if (finishedPromiseValid_) {
        try {
            finishedPromise_.set_value();
        }
        catch (...) { // NOLINT(bugprone-empty-catch)
            // already satisfied -> ignore or log
        }
        finishedPromiseValid_ = false;
    }
}

void GameManager::initializeFinishedFuture() {
	if (!finishedPromiseValid_) {
		finishedPromise_ = std::promise<void>();
		finishedFuture_ = finishedPromise_.get_future();
		finishedPromiseValid_ = true;
	}
}

void GameManager::handleEngineDisconnect(PlayerContext* player, bool isWhitePlayer) {
    player->handleDisconnect(isWhitePlayer);
    player->getEngine()->setEventSink([this](EngineEvent&& curEvent) {
        enqueueEvent(std::move(curEvent));
    });
}

void GameManager::handlePersistentEventsAndClearQueue() {
    // Process disconnect and stop events even when clearing the queue.
    // StopRunning must be preserved to ensure the manager terminates correctly.
    std::queue<EngineEvent> retainedEvents;
    while (!eventQueue_.empty()) {
        auto event = std::move(eventQueue_.front());
        eventQueue_.pop();

        if (event.type == EngineEvent::Type::StopRunning) {
            retainedEvents.push(std::move(event));
        }
        else if (event.type == EngineEvent::Type::EngineDisconnected) {
            PlayerContext* player = gameContext_.findPlayerByEngineId(event.engineIdentifier);
            if (player != nullptr) {
                bool isWhitePlayer = player == gameContext_.getWhite();
                handleEngineDisconnect(player, isWhitePlayer);
            }
        }
    }
    eventQueue_ = std::move(retainedEvents);
}

void GameManager::processEvent(const EngineEvent& event) {
    try {
		PlayerContext* player = gameContext_.findPlayerByEngineId(event.engineIdentifier);
		bool isWhitePlayer = player == gameContext_.getWhite();

        if (player == nullptr) {
            // Usally from an engine in termination process. E.g. we stop an engine not reacting and already
            // Started new engines but the old engine still sends data.
            return;
        }

        // Error reporting
        if (!event.errors.empty()) {
            const auto& name = player->getEngine()->getConfig().getName();
            auto checklist = EngineReport::getChecklist(name);
            for (const auto& error : event.errors) {
                checklist->logReport(error.name, false, error.detail, error.level);
            }
        }


        if (event.type == EngineEvent::Type::EngineDisconnected) {
            handleEngineDisconnect(player, isWhitePlayer);
            if (managerState_ != ManagerState::PlayGame && !isReplayState()) {
                finalizeTaskAndContinue();
                return;
            }
		}

        if (event.type == EngineEvent::Type::ComputeMoveSent) {
            // We get the start calculating move timestamp directly from the EngineProcess after sending the compute move string
            // to the engine. This prevents loosing time for own synchronization tasks on the engines clock.
            player->setComputeMoveStartTimestamp(event.timestampMs);
            return;
        }
        if (event.type == EngineEvent::Type::SendingComputeMove) {
            player->setComputingMove();
            return;
        }

        if (event.type == EngineEvent::Type::PonderMove) {
           handlePonderMove(event);
           return;
        }

        if (event.type == EngineEvent::Type::Info) {
            informTask(event, player);
            player->handleInfo(event);
            return;
        }

        if (event.type == EngineEvent::Type::BestMove) {

            if (managerState_ == ManagerState::ComputeMove) {
                handleBestMove(event);
                finalizeTaskAndContinue();
                return;
            }

            if (managerState_ == ManagerState::PlayGame) {
                handlePlayGame(event);
                return;
            }

            if (isReplayState()) {
                handleReplayFollowUp(event);
                return;
            }
        }

    }
	catch (const std::exception& e) {
		Logger::reportLogger().log(std::format("Exception in GameManager::processEvent: {}", e.what()), TraceLevel::error);
	}
	catch (...) {
		Logger::reportLogger().log("Unknown exception in GameManager::processEvent", TraceLevel::error);
	}
}

void GameManager::handleBestMove(const EngineEvent& event) {
    QaplaBasics::Move move;
	MoveRecord moveRecord;
	PlayerContext* player = gameContext_.findPlayerByEngineId(event.engineIdentifier);

    if (player != nullptr) {
        move = player->handleBestMove(event);
        moveRecord = player->getCurrentMove();
    }
	if (!move.isEmpty()) {
        gameContext_.addMove(moveRecord);
        PlayerContext* opponent = player == gameContext_.getWhite() ? gameContext_.getBlack() : gameContext_.getWhite();

		if (player != opponent) {
            opponent->doMove(move);
		}
	}

}

bool GameManager::isReplayState() const {
    return isReplayState(managerState_.load());
}

bool GameManager::isReplayState(ManagerState state) {
    return state == ManagerState::ReplayForward || state == ManagerState::ReplayBackward;
}

bool GameManager::isReplayTaskType(GameTask::Type taskType) {
    return taskType == GameTask::Type::ReplayForward || taskType == GameTask::Type::ReplayBackward;
}

void GameManager::handleReplayBestMove(const EngineEvent& event) {
    auto* player = gameContext_.findPlayerByEngineId(event.engineIdentifier);

    if (player == nullptr || !isReplayState()) {
        return;
    }

    (void)player->handleBestMove(event);
    auto moveCopy = player->getCurrentMoveCopy();

    const auto computedMoveIndex = referenceRecord_.nextMoveIndex();
    const auto& referenceMove = referenceRecord_.getMove(computedMoveIndex);
    moveCopy.replaceMove(referenceMove);
    // The engine that played the move is part of what is being looked at, not of the answer: the
    // analysing engine has written its own name into the move it just searched.
    moveCopy.engineId_ = referenceMove.engineId_;
    moveCopy.engineName_ = referenceMove.engineName_;
    moveCopy.book = referenceMove.book;
    moveCopy.endCause_ = referenceMove.endCause_;
    moveCopy.result_ = referenceMove.result_;
    gameContext_.updateMove(computedMoveIndex, moveCopy);

    if (managerState_ == ManagerState::ReplayForward) {
        if (referenceRecord_.advance()) {
            gameContext_.advance();
        }
    }
    else if (managerState_ == ManagerState::ReplayBackward) {
        referenceRecord_.rewind();
        gameContext_.setNextMoveIndex(referenceRecord_.nextMoveIndex());
    }

}

void GameManager::handlePlayGame(const EngineEvent& event) {
    handleBestMove(event);

    if (checkForGameEnd()) {
        finalizeTaskAndContinue();
        return;
    }

    computeNextMove(event);
}

void GameManager::handleReplayFollowUp(const EngineEvent& event) {

    // Backward is finished once the first move to recompute has been computed; the rewind
    // afterwards cannot distinguish "index 0 still to do" from "index 0 done" - both read as 0.
    const bool backwardDone = managerState_ == ManagerState::ReplayBackward
        && referenceRecord_.nextMoveIndex() <= replayFrom_;

    handleReplayBestMove(event);

    // The game ends once we have recomputed all moves of the reference record.
    const auto nextMoveIndex = referenceRecord_.nextMoveIndex();
    const auto moveCount = referenceRecord_.history().size();
    const bool forwardDone = managerState_ == ManagerState::ReplayForward
        && nextMoveIndex >= moveCount;

    if (forwardDone || backwardDone) {
        finalizeTaskAndContinue();
        return;
    }

    computeNextMove(event);
}

void GameManager::handlePonderMove(const EngineEvent& event) {
    // XBoard engines send hint (ponder move) via "Hint: <move>" to tell on what move it will ponder
    PlayerContext* sendingPlayer = gameContext_.findPlayerByEngineId(event.engineIdentifier);
    if (sendingPlayer != nullptr) {
        sendingPlayer->handlePonderMove(event);
    }
}

void GameManager::informTask(const EngineEvent& event, const PlayerContext* player) {
	if (!taskProvider_) {
		return; // No task provider set, nothing to inform
	}
	if (event.type != EngineEvent::Type::Info || !event.searchInfo) {
		return; // Only interested in info events
	}
	const auto& pv = event.searchInfo->pv;
	if (pv.empty()) {
		return; // No principal variation to set
	}
    auto start = player->getComputeMoveStartTimestamp();
	bool stopRequired = taskProvider_->setPV(taskId_, pv, 
        event.timestampMs < start ? 0 : event.timestampMs - start, 
        event.searchInfo->depth, event.searchInfo->nodes, event.searchInfo->multipv);
    if (stopRequired) {
        moveNow();
    }
}

std::tuple<GameEndCause, GameResult> GameManager::getGameResult() {
	auto [cause, result] = gameContext_.checkGameResult();
    
    // If any player detects a game  - end return it. 
    if (result != GameResult::Unterminated) {
        return { cause, result };
    }

	const auto& gameRecord = gameContext_.gameRecord();

	pool_->getAdjudicationManager().testAdjudicate(gameRecord);

	auto [dcause, dresult] = pool_->getAdjudicationManager().adjudicateDraw(gameRecord);
    if (dresult != GameResult::Unterminated) {
        return { dcause, dresult };
    }

	auto [rcause, rresult] = pool_->getAdjudicationManager().adjudicateResign(gameRecord);
	if (rresult != GameResult::Unterminated) {
        return { rcause, rresult };
    }

	return { GameEndCause::Ongoing, GameResult::Unterminated };
}

bool GameManager::checkForGameEnd(bool verbose) {
    // Both player should have the right result but the player not to move is still passive
    auto [cause, result] = getGameResult();

    if (result == GameResult::Unterminated) {
        return false;
    }
    gameContext_.setGameEnd(cause, result);
    if (verbose) {
    	Logger::reportLogger().log("[Result: " + gameResultToPgnResult(result) + "]", TraceLevel::info);
	    Logger::reportLogger().log("[Termination: " + gameEndCauseToPgnTermination(cause) + "]", TraceLevel::info);
    }

    return true;
}

bool GameManager::adjudicateFailedEngineStart(
    const ExtendedTask& extendedTask,
    const std::vector<std::unique_ptr<EngineWorker>>& whiteEngines,
    const std::vector<std::unique_ptr<EngineWorker>>& blackEngines)
{
    bool whiteEngineFailed = whiteEngines.empty();
    bool blackEngineFailed = extendedTask.blackConfig && blackEngines.empty();
    
    if (!whiteEngineFailed && !blackEngineFailed) {
        return false;
    }

    GameRecord adjudicatedRecord = extendedTask.task.gameRecord;
    bool switchedSide = extendedTask.task.switchSide;
    
    if (whiteEngineFailed && blackEngineFailed) {
        adjudicatedRecord.setGameEnd(GameEndCause::Forfeit, GameResult::Draw);
        Logger::reportLogger().log(
            std::format("Both engines failed to start for task {}, adjudicating as draw", extendedTask.task.taskId), 
            TraceLevel::error);
    } else if (whiteEngineFailed) {
        adjudicatedRecord.setGameEnd(GameEndCause::Forfeit, 
            switchedSide ? GameResult::WhiteWins : GameResult::BlackWins);
        Logger::reportLogger().log(
            std::format("White engine {} failed to start for task {}, adjudicating as {} win", 
                extendedTask.whiteConfig->getName(), extendedTask.task.taskId, switchedSide ? "white" : "black"), 
            TraceLevel::error);
    } else {
        adjudicatedRecord.setGameEnd(GameEndCause::Forfeit, 
            switchedSide ? GameResult::BlackWins : GameResult::WhiteWins);
        Logger::reportLogger().log(
            std::format("Black engine {} failed to start for task {}, adjudicating as {} win", 
                extendedTask.blackConfig->getName(), extendedTask.task.taskId, switchedSide ? "black" : "white"  ), 
            TraceLevel::error);
    }
    
    extendedTask.provider->setGameRecord(taskId_, adjudicatedRecord);
    return true;
}

void GameManager::moveNow() {
    if (gameContext_.getPlayerCount() == 0) {
        return;
    }

    const auto& gameRecord = gameContext_.gameRecord();

    if (gameRecord.isWhiteToMove()) {
        gameContext_.getWhite()->getEngine()->moveNow();
    }
    else {
        gameContext_.getBlack()->getEngine()->moveNow();
    }
}

void GameManager::computeNextMove(const std::optional<EngineEvent>& event) {
    const auto& gameRecord = gameContext_.gameRecord();
	auto* white = gameContext_.getWhite();
	auto* black = gameContext_.getBlack();
    // In a replay the moves come from the reference record, so the engine's own move is only
    // an opinion. How long it may search is decided by the time control, not by this flag.
    const bool engineMoveIsAdvisory = isReplayState();
    auto [whiteTime, blackTime] = gameRecord.timeUsed();
    GoLimits goLimits = createGoLimits(
		white->getTimeControl(), black->getTimeControl(),
        gameRecord.nextMoveIndex(), whiteTime, blackTime, gameRecord.isWhiteToMove());
    GoLimits ponderLimits = createPonderGoLimits(
		white->getTimeControl(), black->getTimeControl(),
        gameRecord.nextMoveIndex(), whiteTime, blackTime, gameRecord.isWhiteToMove());
	if (gameRecord.isWhiteToMove()) {
        white->computeMove(gameRecord, goLimits, engineMoveIsAdvisory);
        black->allowPonder(gameRecord, ponderLimits, event);
    } else {
		black->computeMove(gameRecord, goLimits, engineMoveIsAdvisory);
        white->allowPonder(gameRecord, ponderLimits, event);
    }
    if (engineMoveIsAdvisory) {
        nameReplayMoveAfterItsPlayer();
    }
}

void GameManager::nameReplayMoveAfterItsPlayer() {
    const auto moveIndex = referenceRecord_.nextMoveIndex();
    if (moveIndex >= referenceRecord_.history().size()) {
        return;
    }
    const auto& referenceMove = referenceRecord_.getMove(moveIndex);
    auto* player = gameContext_.gameRecord().isWhiteToMove()
        ? gameContext_.getWhite() : gameContext_.getBlack();
    if (player != nullptr) {
        player->setCurrentMoveEngine(referenceMove.engineId_, referenceMove.engineName_);
    }
}

QaplaHelpers::TaskTicketPtr GameManager::stop() {
    auto [ticket, holder] = QaplaHelpers::makeTicket();
    enqueueEvent(EngineEvent::createStopTask(std::move(holder)));
    return ticket;
}

void GameManager::executeTask(std::optional<GameTask> task) {
    if (!task) {
        tearDown("executeTask");
        return;
    }
    // The tasks contains information how to play the next game including side switch
    gameContext_.setSideSwitched(task->switchSide);
    referenceRecord_ = task->gameRecord;

    if (isReplayTaskType(task->taskType)) {
        auto size = referenceRecord_.history().size();
        replayFrom_ = task->replayFrom;
        if (size == 0 || replayFrom_ >= size) {
            // Replay tasks require predefined moves
            finalizeTaskAndContinue();
            return;
        } 
        if (task->taskType == GameTask::Type::ReplayForward) {
            referenceRecord_.setNextMoveIndex(replayFrom_);
        }
        else {
            referenceRecord_.setNextMoveIndex(static_cast<uint32_t>(size - 1));
        }
    }

    // Also sets the engines names, Switched side must be set before to have the correct names.
    setFromGameRecord(referenceRecord_);

    // We need to inform engines about time controls, if they are changed directly from the gui,
    // but not as part of a new game as then newGame() will inform the engines about time controls.
    bool informEngines = false;
    gameContext_.setTimeControls(
        { referenceRecord_.getWhiteTimeControl(), referenceRecord_.getBlackTimeControl() }, informEngines);

    managerState_ = static_cast<ManagerState>(task->taskType);
    taskId_ = task->taskId;

    // Notify engines that a new game or task is starting to allow reset of internal state (e.g., memory, hash tables)
    gameContext_.newGame();
    if (isReplayTaskType(task->taskType)) {
        // newGame() has just named the players after the engine that will do the recomputing.
        // In a replay they are the two who played the game, and they stay - on screen while the
        // walk runs, and in the game that comes back at its end.
        gameContext_.setEngineNames(referenceRecord_.getWhiteEngineName(),
            referenceRecord_.getBlackEngineName());
    }
    computeNextMove();
}

std::optional<GameTask> GameManager::assignNewProviderAndTask() {
    // Returning std::nullopt results in a teardown of the GameManager stopping further processing.
    // We dont want to stop a GameManager just because engines cannot be startet so we loop.
    if (pool_ == nullptr) {
        return std::nullopt;
    }
    if (managerState_ == ManagerState::NotRunning) {
        return std::nullopt;
    }

    std::optional<GameTask> task;
    managerState_ = ManagerState::FetchNextTask;

    while (!task) {
        auto extendedTask = pool_->tryAssignNewTask();
        if (!extendedTask) {
            return std::nullopt;
        }

        if (extendedTask->whiteConfig && extendedTask->blackConfig) {
            // Each engine is started on its own: if one cannot be created, the other still has
            // to be, or both would count as failed and the game would be scored as a draw.
            QaplaTester::EngineList whiteEngines = createEnginesOrNone(*extendedTask->whiteConfig);
            QaplaTester::EngineList blackEngines = createEnginesOrNone(*extendedTask->blackConfig);

            if (adjudicateFailedEngineStart(*extendedTask, whiteEngines, blackEngines))
            {
                continue;
            }

            initEngines(std::move(whiteEngines.front()), std::move(blackEngines.front()));
        }
        else if (extendedTask->whiteConfig) {
            QaplaTester::EngineList engines = createEnginesOrNone(*extendedTask->whiteConfig);

            if (adjudicateFailedEngineStart(*extendedTask, engines, {}))
            {
                continue;
            }
            
            initUniqueEngine(std::move(engines.front()));
        }

        taskProvider_ = extendedTask->provider;
        task = extendedTask->task;
    }

    return task;
}

std::optional<GameTask> GameManager::nextAssignment() {
    if (!taskProvider_) {
        // No taskProvider_ means no task assignment. And a GameManager without assignment is inactive.
        // Therefore, no attempt is made to request a new TaskProvider.
        return std::nullopt;
    }
    // The GameManagerPool may reduce the number of active GameManagers (e.g. from 10 to 8).
    // To do this, it checks how many GameManagers are currently active,
    // where "active" is defined as having a non-null taskProvider_.
    // If there are too many, the pool deactivates individual GameManagers by setting their
    // taskProvider_ to nullptr.
    //
    // This deactivation is performed via GameManagerPool::clearIfNecessary(), which ensures
    // that the counting of active GameManagers and the selection of those to be cleared
    // is done atomically. A mutex guards this process to prevent multiple GameManagers from
    // being deactivated concurrently due to a race in active-count evaluation.
    //
    // Note: taskProvider_ itself is only accessed by the owning GameManager and does not
    // require internal synchronization. However, the pool must synchronize the decision-making
    // process across GameManagers to avoid clearing more instances than intended.
    try {
        if (pool_ == nullptr || !taskProvider_ || pool_->maybeDeactivateManager(taskProvider_)) {
            return std::nullopt;
        }

        std::optional<GameTask> task = taskProvider_->nextTask();
        if (task) {
            gameContext_.restartIfConfigured();
            return task;
        }

        // assignNewProviderAndTask already provides new engine instances so restarting is not needed.
        return assignNewProviderAndTask();
    }
    catch (const std::exception& e) {
        Logger::reportLogger().log("Exception in GameManager::nextAssignment " + std::string(e.what()), TraceLevel::error);
    }
    catch (...) {
        Logger::reportLogger().log("Unknown exception in GameManager::nextAssignment", TraceLevel::error);
    }
    return std::nullopt;
}

void GameManager::finalizeTaskAndContinue() {
    if (!isRunning()) {
        // Already processed to end
        return;
    }
    
    try {
        managerState_ = ManagerState::FetchNextTask;
        
        // Cancel any ongoing compute operations
        gameContext_.cancelCompute();

        // The current game is finished - we ignore all remaining engine events except disconnects
        {
            std::scoped_lock lock(queueMutex_);
            handlePersistentEventsAndClearQueue();
        }
        
        // Inform the task provider about the finished game
        const auto& gameRecord = gameContext_.gameRecord();
        try {
            taskProvider_->setGameRecord(taskId_, gameRecord);
        }
        catch (const std::exception& e) {
            Logger::reportLogger().log(std::format("Error in setGameRecord for task {}: {}", taskId_, e.what()), TraceLevel::error);
        }

        if (!isReplayState()) {
            try {
                pool_->getAdjudicationManager().onGameFinished(gameRecord);
            }
            catch (const std::exception& e) {
                Logger::reportLogger().log(std::format("Error in adjudication manager for task {}: {}", taskId_, e.what()), TraceLevel::error);
            }
        }

        // Check if we are requested to pause
        {
            std::scoped_lock lock(pauseMutex_);
            if (pauseRequested_) {
                paused_ = true;
                return;
            }
        }

        auto task = nextAssignment();
        executeTask(std::move(task));
    } catch (const std::exception& e) {
        Logger::reportLogger().log(std::format("Unexpected exception in finalizeTaskAndContinue: {}", e.what()), TraceLevel::error);
        tearDown("finalizeTaskAndContinue failed");
    } catch (...) {
        Logger::reportLogger().log("Unknown unexpected exception in finalizeTaskAndContinue", TraceLevel::error);
        tearDown("finalizeTaskAndContinue failed");
    }
}

bool GameManager::awaitPreviousRunFinished() {
    // The finished promise of the previous run belongs to whoever is waiting on it, and
    // initializeFinishedFuture() below replaces both objects. Replacing them while a teardown is
    // still on its way leaves that waiter holding a promise nobody will ever fulfil -- a game
    // manager pool waiting for a manager that is already done, and with it every thread waiting
    // for the pool.
    //
    // So a start waits for the previous run to have reported itself finished, and gives up rather
    // than block: 50 milliseconds is long enough for a teardown that is nearly done and short
    // enough not to be felt by the caller, which can be the UI thread. A start that gives up
    // changes nothing at all; the next occasion starts this manager instead.
    if (!finishedPromiseValid_) {
        return true;
    }
    if (!finishedFuture_.valid()) {
        return true;
    }
    constexpr auto giveUpAfter = std::chrono::milliseconds(50);
    return finishedFuture_.wait_for(giveUpAfter) == std::future_status::ready;
}

bool GameManager::start(std::shared_ptr<GameTaskProvider> taskProvider) {
    // We start by playing an event to the queue to decouple any access to engines from 
    // the calling thread.
    // This also ensures, that any engine thread is child of the game-manager thread (important for linux).
    if (!awaitPreviousRunFinished()) {
        return false; // Still shutting down; starting now would strand whoever waits for it
    }
    ManagerState expected = ManagerState::NotRunning;
    if (!managerState_.compare_exchange_strong(expected, ManagerState::FetchNextTask)) {
        return false; // Already running
    }
    {
        // The manager was NotRunning, so every event still queued belongs to a previous
        // run (e.g. a StopRunning enqueued by stop() on an already stopped manager).
        // Processing it after the state switch above would tear down this fresh start.
        std::scoped_lock lock(queueMutex_);
        eventQueue_ = {};
    }
    initializeFinishedFuture();
    // We do not need a lock for taskProvider_ because compare_exchange ensures 
    // only one thread proceeds past this point and managerState (NotRunning) transition 
    // prevents any concurrent access.
    taskProvider_ = std::move(taskProvider);
    enqueueEvent(EngineEvent::createStartTask());
    return true;
}

void GameManager::resume() {
    // Resume from paused state. The status is still "running" and we have a taskprovider_
    {
        std::scoped_lock lock(pauseMutex_);
        pauseRequested_ = false;
        if (!paused_) {
            return;
        }
        paused_ = false;
    }
    managerState_ = ManagerState::FetchNextTask;
    enqueueEvent(EngineEvent::createStartTask());
}

} // namespace QaplaTester
