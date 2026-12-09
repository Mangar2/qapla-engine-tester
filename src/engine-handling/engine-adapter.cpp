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


#include "engine-adapter.h"

#include "../base-elements/logger.h"

namespace QaplaTester {

EngineAdapter::EngineAdapter(const EngineStartupParams& params)
    : process_(params), 
      identifier_(params.identifierStr) {
}

EngineAdapter::~EngineAdapter() {
    EngineLogger::engineLogger({.engineId = identifier_}).engineTerminated({.engineId = identifier_});
}

uint64_t EngineAdapter::writeCommand(const std::string& command) {
    if (terminating_) {
		// The engine is probably not running anymore, so we cannot write commands.
        return 0; 
    }
    std::scoped_lock lock(commandMutex_);
    logToEngine(command, TraceLevel::command);
    return process_.writeLine(command);
}

uint64_t EngineAdapter::writeCommands(const std::vector<std::string>& commands) {
    if (terminating_ || commands.empty()) {
        return 0;
    }
    std::scoped_lock lock(commandMutex_);
    std::string joined;
    for (const auto& command : commands) {
        logToEngine(command, TraceLevel::command);
        if (!joined.empty()) {
            joined += '\n';
        }
        joined += command;
    }
    // writeLine emits the whole string, newlines included, in one write and appends the last newline.
    return process_.writeLine(joined);
}

} // namespace QaplaTester
