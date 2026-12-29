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
 * @copyright Copyright (c) 2026 Volker Böhm
 */
#pragma once

#include <string>
#include <vector>

namespace QaplaTester {

/**
 * @brief One deviation of an engine's option declarations from the UCI protocol.
 */
struct UciOptionFinding {
    enum class Severity {
        Violation, ///< Contradicts the protocol; a GUI may misread or drop the option
        Note       ///< Usable, but not as the protocol describes or recommends it
    };
    Severity severity = Severity::Violation;
    std::string text; ///< What is wrong, followed by the line it was found in

    bool operator==(const UciOptionFinding&) const = default;
};

/**
 * @brief Checks the option declarations of an engine against the UCI protocol.
 *
 * Checks the lines as the engine sent them, because the parser used for playing is tolerant and
 * drops what it cannot use. Checked are the form of every line, the fields each of the five types
 * needs and allows, whether the default is a possible value, the spelling, type and default of the
 * options whose meaning the protocol fixes (Hash, Ponder, MultiPV, UCI_...), and options declared
 * twice. Such an option is recognized in any case, but noted if it is not spelled as in the
 * protocol: a GUI that compares exactly does not find it. Only the names in "setoption" are
 * independent of the case.
 * @param lines All "option ..." lines sent between "uci" and "uciok", in their order.
 * @return The deviations found, empty if there are none.
 */
[[nodiscard]] std::vector<UciOptionFinding> checkUciOptions(const std::vector<std::string>& lines);

} // namespace QaplaTester
