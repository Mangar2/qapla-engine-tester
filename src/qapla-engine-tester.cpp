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

#include "sprt/sprt-tournament-file.h"
#include "spsa/spsa-optimizer.h"
#include "tournament/tournament-file.h"

#include "cli/input-handler.h"
#include "cli/settings-manager.h"
#include "cli/qapla-settings.h"
#include "cli/app-runner.h"

#include "game-manager/game-manager-pool.h"
#include "engine-handling/engine-process.h"

#include "base-elements/app-error.h"
#include "base-elements/timer.h"
#include "base-elements/logger.h"
#include "mcp/mcp-server.h"

#include <string>
#include <vector>
#include <format>

#ifndef _WIN32
#include <signal.h>
#endif

using namespace QaplaTester;
using QaplaHelpers::Timer;

#ifndef _WIN32
/**
 * @brief Ends the engines before this program ends by the signal.
 *
 * An engine that searches without a time limit does not read its input, so it would not notice
 * that this program is gone and keep running. The signal is then raised again with its default
 * action, so the program ends exactly as it would have without the handler.
 */
extern "C" void endEnginesOnSignal(int signalNumber) {
    EngineProcess::killAllEngines();
    signal(signalNumber, SIG_DFL);
    raise(signalNumber);
}

static void installSignalHandlers() {
    signal(SIGPIPE, SIG_IGN);
    struct sigaction action {};
    action.sa_handler = endEnginesOnSignal;
    sigemptyset(&action.sa_mask);
    for (int signalNumber : { SIGTERM, SIGINT, SIGHUP }) {
        sigaction(signalNumber, &action, nullptr);
    }
}
#endif

static AppReturnCode run() {
    if (Settings::Manager::instance().get<bool>("mcp")) {
        return Mcp::McpServer::run();
    }

    InputHandler::inputLoop(
        Settings::QaplaSettings::instance().getArguments().size() == 1 
        || Settings::Manager::instance().get<bool>("interactive"));

    return AppRunner::instance().runDispatcher();
}

int main(int argc, char** argv) {
    #ifndef _WIN32
    installSignalHandlers();
    #endif
    Timer timer;
    timer.start();
    

    AppReturnCode returnCode = AppReturnCode::NoError;
    try {
        // Initialize settings
        Settings::QaplaSettings::init();
        
        // Convert and store arguments
        std::vector<std::string> args;
        args.reserve(static_cast<size_t>(argc));
        for (int i = 0; i < argc; ++i) {
            args.emplace_back(argv[i]);
        }
        Settings::QaplaSettings::instance().initializeConfigs(args);

        if (!Settings::Manager::instance().get<bool>("mcp")) {
            Logger::reportLogger().logCli(Logger::getWelcomeMessage());
        }
        Settings::QaplaSettings::instance().logEngineSource();

        returnCode = run();
			
    }
    catch (const AppError& ex) {
		Logger::reportLogger().log(std::format("Error: {}", ex.what()), TraceLevel::error);
        returnCode = ex.getReturnCode();
    }
	catch (const std::exception& e) {
		Logger::reportLogger().log(std::format("{}", e.what()), TraceLevel::error);
        returnCode = AppReturnCode::GeneralError;
	}
	catch (...) {
		Logger::reportLogger().log("Unknown exception, program terminated.", TraceLevel::error);
		returnCode = AppReturnCode::GeneralError;
	}
	Logger::reportLogger().log(timer.getElapsedString("Total runtime"));
	
    // Unregisters the input handler callback before destruction of the input handler
    GameManagerPool::getInstance().shutdown(); 
	GameManagerPool::resetInstance();
    
    return static_cast<int>(returnCode);
}

