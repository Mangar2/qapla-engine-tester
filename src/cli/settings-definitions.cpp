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

#include "settings-definitions.h"

namespace QaplaTester::Settings {

namespace {

    /**
     * The restart option means the same thing for --each and for --engine, so both take their
     * long description from here.
     */
    std::string restartLongDescription() {
        return "Controls whether the engine process is restarted between the games of one pairing. "
            "'auto' restarts the engine only if it asks for that itself: an XBoard engine reporting "
            "'feature reuse=0' states that it cannot play a second game in the same process. UCI has "
            "no equivalent, so 'auto' never restarts a UCI engine. 'on' restarts before every game, "
            "'off' before none. The setting does not reach beyond a single pairing: when a pairing "
            "ends - and every round creates its own pairings - its engines are ended, and the next "
            "pairing starts engine processes of its own. Restarts forced by an error, such as a "
            "crashed engine or one that stops answering, happen regardless of this setting as well.";
    }

}

void initSettings() {
    // Global settings
    Manager::instance().registerSetting({
        .name = "interactive", 
        .description = "Enables interactive mode", 
        .isRequired = false, 
        .defaultValue = false, 
        .type = ValueType::Bool
    });

    Manager::instance().registerSetting({
        .name = "concurrency", 
        .description = "Max parallel engines (0 = auto: physical cores - 1)", 
        .longDescription = "Maximum number of concurrently running engines. Use 0 for automatic detection based on physical CPU cores. In auto mode the runtime uses max(1, physical cores - 1). If core detection fails, it falls back to 1.",
        .isRequired = true, 
        .defaultValue = 0,
        .type = ValueType::UInt
    });
    
    Manager::instance().registerSetting({
        .name = "rapid", 
        .description = "Enables rapid mode (suppresses engine info lines)",
        .isRequired = false, 
        .defaultValue = false, 
        .type = ValueType::Bool
    });

    Manager::instance().registerSetting({
        .name = "enginesfile", 
        .description = "Path to an ini file with engine configurations", 
        .isRequired = false, 
        .defaultValue = "",
        .type = ValueType::PathExists
    });

    Manager::instance().registerSetting({
        .name = "settingsfile", 
        .description = "Path to a settings file in INI-style format", 
        .isRequired = false, 
        .defaultValue = std::string(""),
        .type = ValueType::PathExists
    });

    Manager::instance().registerGroup({
        .name = "mcp",
        .description = "Model Context Protocol (MCP) server mode settings",
        .longDescription = "Enables MCP mode and optional tool-name prefixing for parallel local/remote MCP server usage.",
        .unique = true,
        .keys = Settings::getMcpKeys()
    });

    Manager::instance().registerGroup({
        .name = "engine", 
        .description = "Defines an engine configuration", 
        .unique = false, 
        .primaryKey = {"id", "name"},
        .keys = Settings::getEngineKeys()}
    );

    // Logging group
    Manager::instance().registerGroup({
        .name = "logging", 
        .description = "Logger configuration", 
        .unique = true, 
        .primaryKey = {"id"},
        .keys = Settings::getLoggingKeys()
    });

    // Each group
    Manager::instance().registerGroup({
        .name = "each", 
        .description = "Defines configuration options for all engines", 
        .unique = true, 
        .primaryKey = {"id"},
        .keys = Settings::getEachKeys()
    });

    // EPD group
    Manager::instance().registerGroup({
        .name = "epd", 
        .description = "Configuration to run an epd testset against engines", 
        .longDescription = R"(Runs an EPD (Extended Position Description) testset.
Each engine analyzes a set of positions and its performance is measured by how many 'best moves' it finds within the configured search limits.
You can run time-limited analysis (maxtime/mintime/seenplies) or fixed search limits (depth or nodes).
Results are reported as a success rate and compared against a minimum threshold.)",
        .unique = true, 
        .keys = Settings::getEpdKeys()
    });

    // Analysis group
    Manager::instance().registerGroup({
        .name = "analysis",
        .description = "Recomputes the games of a PGN file with an engine, move by move",
        .longDescription = R"(Analyses the games of a PGN file and writes them out again with the
evaluations the engine produced. Every position is searched with the same limit, taken from the
engine's time control, which has to be a per-move limit (movetime, depth or nodes).
direction=reverse recomputes a game from its last move to its first: the engine keeps what it
learns in its transposition table, so it meets an early position already knowing how the game
ended, and the move that allowed a loss is scored badly there - where the engine at the time may
have seen nothing wrong with it. direction=forward recomputes the game in playing order.
Each game is analysed by one engine from start to end; the concurrency setting decides how many
games run at the same time. Given several engines, every engine analyses the whole file in turn,
and each writes its games marked with its own name.)",
        .unique = true,
        .keys = Settings::getAnalysisKeys()
    });

    // Book evaluation group
    Manager::instance().registerGroup({
        .name = "bookeval",
        .description = "Searches every position of a 9 bit book once and writes the scores into a new book",
        .longDescription = R"(Evaluates the positions of a 9 bit book of Qapla: every position is
searched once with the engine, with the limit of its time control (movetime, depth or nodes), and
the scores go into the payload of a new book, in centipawns. version=2, the default: every node
carries the score of the position after its move, from the side that played it, and the start
position's is a record of the header - every node and the start position are searched.
version=1: every node carries the score of the position its move is played from, from the side to
move there, the evaluation a pgn comment gives the move - the positions a move is played from are
searched. Each search starts with a new game, so a score is that of a cold engine, whatever was
searched before and however many engines run; it equals the score --analysis gives the last move of
a game ending in that move. A book evaluated before with the same engine and limit, in either
version, brings its scores: a version 2 run of a version 1 book only searches the leaves.
The output book is the state of the run: it is written every saveintervalS seconds and at the end,
and a run with the same out continues where the last one stopped - quit in interactive mode, a
crash, or maxpositions.)",
        .unique = true,
        .keys = Settings::getBookEvalKeys()
    });

    // SPRT group
    Manager::instance().registerGroup({
        .name = "sprt", 
        .description = "Sequential Probability Ratio Test configuration", 
        .longDescription = R"(Runs SPRT (Sequential Probability Ratio Test).
Determines if Challenger is stronger than Baseline.
Roles:
- Challenger: Engine with 'gauntlet=true', or first engine if no gauntlet flag.
- Baseline: The other engine.
Hypotheses:
- H0 (Null): Challenger Elo <= Baseline + eloH0
- H1 (Alt):  Challenger Elo >= Baseline + eloH1
Configs:
- Improvement: eloH0=0, eloH1=5
- Regression: eloH0=-5, eloH1=0)",
        .unique = true, 
        .keys = Settings::getSprtKeys()
    });
    // Openings group
    Manager::instance().registerGroup({
        .name = "openings", 
        .description = "Defines how start positions are selected", 
        .unique = true, 
        .keys = Settings::getOpeningsKeys()
    });

    // Test group
    Manager::instance().registerGroup({
        .name = "test", 
        .description = "Test the engine", 
        .longDescription = "Runs an extended test to evaluate engine stability and performance.         "
            "The test involves granular steps designed to trigger potential issues,      "
            "including crashes with invalid parameters. Each test type can be disabled;  "
            "all tests are on by default. Disable specific tests if a fast result is     "
            "more important than comprehensive coverage.",
        .unique = true, 
        .keys = Settings::getTestKeys()
    });

    // Perft group
    Manager::instance().registerGroup({
        .name = "perft",
        .description = "Counts leaf nodes reached from a position by exhaustive move enumeration",
        .longDescription = R"(Runs perft (performance test), counting the number of leaf nodes reached
after playing out all legal move sequences to a fixed depth. Used to verify move generator correctness
and speed. With 'divide' enabled (default), the node count is broken down per root move.
Root moves are distributed across up to 'concurrency' threads.)",
        .unique = true,
        .keys = Settings::getPerftKeys()
    });

    // System test group
    Manager::instance().registerGroup({
        .name = "systemtest",
        .description = "Evaluates platform stability for parallel engine games",
        .longDescription = "Evaluates how stable a platform allocates computation time to engines when running multiple games in parallel. Replays identical games at increasing concurrency levels and measures per-move NPS standard deviation. Helps determine the optimal number of concurrent games for tournament play on a given system.",
        .unique = true,
        .keys = Settings::getSystemTestKeys()
    });

    // PGN output group
    Manager::instance().registerGroup({
        .name = "pgnoutput", 
        .description = "PGN output settings", 
        .unique = true, 
        .primaryKey = {"id"},
        .keys = Settings::getPgnOutputKeys()
    });

    // Tournament group
    Manager::instance().registerGroup({
        .name = "tournament", 
        .description = "Tournament setup and general parameters", 
        .longDescription = R"(Runs a tournament between multiple engines.
Pairings are generated based on the tournament type (e.g., round-robin or gauntlet).
Engines play against each other with color swapping and opening variations.)",
        .unique = true, 
        .keys = Settings::getTournamentKeys()
    });

    // Draw adjudication group
    Manager::instance().registerGroup({
        .name = "draw", 
        .description = "Draw adjudication settings", 
        .longDescription = "Configures global draw adjudication rules. These settings apply to all tournament modes (SPRT, Tournament, SPSA) unless explicitly overridden.",
        .unique = true, 
        .primaryKey = {"id"},
        .keys = Settings::getDrawAdjudicationKeys()
    });

    // Resign adjudication group
    Manager::instance().registerGroup({
        .name = "resign", 
        .description = "Resign adjudication settings", 
        .longDescription = "Configures global resignation adjudication rules. These settings apply to all tournament modes (SPRT, Tournament, SPSA) unless explicitly overridden.",
        .unique = true, 
        .primaryKey = {"id"},
        .keys = Settings::getResignAdjudicationKeys()
    });

    // SPSA optimization group
    Manager::instance().registerGroup({
        .name = "spsa", 
        .description = "SPSA parameter optimization configuration", 
        .longDescription = R"(Optimizes engine parameters using the Simultaneous Perturbation Stochastic Approximation (SPSA) algorithm.
Parameters are perturbed in multiple iterations to find the optimal values that maximize playing strength.
The process requires two engines; the second engine will be automatically configured with the perturbed parameters.
Each iteration involves running a set of games with slightly different parameter values to estimate the gradient of the performance.
IMPORTANT: You MUST define ALL parameters you want to optimize using the 'spsavalue' group. 
Each 'spsavalue' must be fully defined with name, default, min, max, and step.)",
        .unique = true, 
        .keys = Settings::getSpsaKeys()
    });

    // SPSA parameter value group
    Manager::instance().registerGroup({
        .name = "spsavalue", 
        .description = "Defines a single parameter to optimize with SPSA", 
        .longDescription = R"(Defines a parameter for SPSA optimization.
All fields (name, default, min, max, step) are mandatory for the optimization process.
Multiple 'spsavalue' groups can be defined to optimize several parameters simultaneously.)",
        .unique = false, 
        .keys = Settings::getSpsaValueKeys()
    });

    // CLOP optimization group
    Manager::instance().registerGroup({
        .name = "clop",
        .description = "CLOP parameter optimization configuration",
        .longDescription = R"(Runs CLOP (Confident Local Optimization) with weighted quadratic logistic regression.
The optimizer fits a local quadratic win model over sampled parameter vectors and updates a local design weight function.
New samples are drawn according to this weight function and evaluated against configured opponent engines.
IMPORTANT: You MUST define all optimized parameters using the 'clopvalue' group.)",
        .unique = true,
        .keys = Settings::getClopKeys()
    });

    // CLOP parameter value group
    Manager::instance().registerGroup({
        .name = "clopvalue",
        .description = "Defines a single parameter to optimize with CLOP",
        .longDescription = R"(Defines a parameter for CLOP optimization.
All fields (name, min, max) are mandatory.
Choose min/max so the search space contains only meaningful test values.
If you have a known baseline value (previous default/start value), set min/max so this value is approximately centered in the range.
Multiple 'clopvalue' groups can be defined to optimize several parameters simultaneously.)",
        .unique = false,
        .keys = Settings::getClopValueKeys()
    });

    // Round Group
    Manager::instance().registerGroup({
        .name = "round", 
        .description = "Information about played rounds", 
        .longDescription = "",
        .unique = false, 
        .keys = {},
        .ignore = true
    });
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getEngineKeys() {
    return {
        { "id",        { .description = "Identifier for the configuration", 
                        .isRequired = false, 
                        .defaultValue = "all", 
                        .type = ValueType::String,
                        .isHidden = true } },
        { "conf",      { .description = "Name of an engine from the configuration file", 
                        .longDescription = "Selects a pre-configured engine from the registry. You can see available engines via the 'manage_engines' tool.",
                        .isRequired = false, 
                        .defaultValue = "", 
                        .type = ValueType::String } },
        { "name",      { .description = "Name of the engine", 
                        .isRequired = false, 
                        .defaultValue = "", 
                        .type = ValueType::String } },
        { "originalName", { .description = "Original name of the engine before modification",
                        .isRequired = false,
                        .defaultValue = "",
                        .type = ValueType::String,
                        .isHidden = true,
                        .isInternal = true } },
        // GUI-only key, accepted for compatibility but never evaluated here. An engine is active
        // for this run because its [engine] section exists and its id is not "config" - see
        // Helper::applyEngineSettings(). Must stay defaultless: injecting a default would stamp
        // the key onto every engine written to a tournament/SPRT state file and thereby tell the
        // GUI that the engines of a CLI run are deselected.
        { "selected",  { .description = "Deprecated, ignored. Engines are selected by being configured",
                        .isRequired = false,
                        .defaultValue = std::nullopt,
                        .type = ValueType::Bool,
                        .isHidden = true,
                        .isInternal = true } },
        { "author",    { .description = "Author of the engine",
                        .isRequired = false,
                        .defaultValue = "",
                        .type = ValueType::String,
                        .isHidden = true } },
        { "cmd",       { .description = "Path to executable", 
                        .longDescription = "Directly specify the path to the engine executable. Use this if the engine is not in the registry.",
                        .isRequired = false, 
                        .defaultValue = "", 
                        .type = ValueType::PathExists } },
        { "dir",       { .description = "Working directory",
                        .isRequired = false,
                        .defaultValue = std::nullopt,
                        .type = ValueType::PathExists}},
        { "args",      { .description = "Command line arguments passed to the engine executable",
                        .isRequired = false,
                        .defaultValue = std::nullopt,
                        .type = ValueType::String } },
        { "proto",     { .description = "Protocol (uci/xboard)",
                        .isRequired = false,
                        .defaultValue = std::nullopt,
                        .type = ValueType::String } },
        { "tc",        { .description = "Time control in format moves/time+inc, or a fixed limit (depth:N, nodes:N, movetime(ms):N, mate:N, 'inf'). Each engine plays under its own tc, so engines may use different kinds", 
                        .isRequired = false, 
                        .defaultValue = std::nullopt, 
                        .type = ValueType::String } },
        { "ponder",    { .description = "Enable pondering, if the engine supports it", 
                        .isRequired = false, 
                        .defaultValue = std::nullopt, 
                        .type = ValueType::Bool } },
        { "gauntlet",  { .description = "Set if engine is part of the gauntlet group.",
                        .isRequired = false,
                        .defaultValue = false,
                        .type = ValueType::Bool } },
        // Reported scores are normally seen from the side to move. Kept defaultless and hidden:
        // it only needs to appear in a file if an engine actually deviates from that.
        { "whitepov",  { .description = "Engine reports scores from white's point of view",
                        .isRequired = false,
                        .defaultValue = std::nullopt,
                        .type = ValueType::Bool,
                        .isHidden = true } },
        { "trace",     { .description = "Sets the engine trace level (none/all/command). Requires that enginelog is enabled to work", 
                        .isRequired = false, 
                        .defaultValue = std::nullopt, 
                        .type = ValueType::String}},
        { "restart",   { 
            .description = "Engine restart mode between the games of a pairing: auto (only if the engine "
                "asks for it via the XBoard feature reuse=0), on (always), or off (never). The end of a "
                "pairing always ends the engines, whatever this is set to",
            .longDescription = restartLongDescription(),
            .isRequired = false, 
            .defaultValue = std::nullopt, 
            .type = ValueType::String }},
        { "option.[name]",  { 
            .description = "UCI engine option", 
            .longDescription = "",
            .isRequired = false, 
            .defaultValue = "", 
            .type = ValueType::String } }
    };
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getLoggingKeys() {
    return {
        { "id",     { 
            .description = "Identifier for the configuration", 
            .isRequired = false, 
            .defaultValue = "default", 
            .type = ValueType::String,
            .isHidden = true }},
        { "engine", { 
            .description = "If true, engine logging is enabled", 
            .isRequired = false, 
            .defaultValue = true, 
            .type = ValueType::Bool }},
        { "path",   { 
            .description = "Path to the logging directory", 
            .isRequired = false,
            .defaultValue = std::string("."), 
            .type = ValueType::PathExists }},
        { "mode",   { 
            .description = "Engine log file strategy: one (single file for all engines), each (separate file per engine)",
            .isRequired = false, 
            .defaultValue = std::string("one"), 
            .type = ValueType::String }},
        { "trace",  { 
            .description = "CLI logging level: none, result, all",
            .isRequired = false, 
            .defaultValue = std::string("result"), 
            .type = ValueType::String }},
        { "mcp",    { 
            .description = "MCP logging level: none, result, all",
            .isRequired = false, 
            .defaultValue = std::string("result"), 
            .type = ValueType::String }},
    };
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getMcpKeys() {
    return {
        { "prefix", {
            .description = "Optional prefix added to MCP tool names (e.g. local_sprt)",
            .longDescription = "Optional MCP tool name prefix used to avoid naming conflicts when multiple MCP servers are active.",
            .isRequired = false,
            .defaultValue = std::string(""),
            .type = ValueType::String } }
    };
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getEachKeys() {
    return {
        { "id",        { .description = "Identifier for the configuration", 
                        .isRequired = false, 
                        .defaultValue = "all", 
                        .type = ValueType::String,
                        .isHidden = true } },
        { "dir",       { .description = "Working directory", 
                        .isRequired = false, 
                        .defaultValue = ".", 
                        .type = ValueType::PathExists } },
        { "proto",     { .description = "Protocol (uci/xboard)", 
                        .isRequired = false, 
                        .defaultValue = "uci", 
                        .type = ValueType::String } },
        { "tc",        { .description = "Time control in format moves/time+inc, or a fixed limit (depth:N, nodes:N, movetime(ms):N, mate:N, 'inf'). Each engine plays under its own tc, so engines may use different kinds", 
                        .isRequired = false, 
                        .defaultValue = "3+0.02", 
                        .type = ValueType::String } },
        { "ponder",    { .description = "Enable pondering, if the engine supports it", 
                        .isRequired = false, 
                        .defaultValue = false, 
                        .type = ValueType::Bool}},
        { "trace",     { .description = "Sets the engine trace level (none/all/command). Requires that enginelog is enabled to work",
                        .isRequired = false, 
                        .defaultValue = "command", 
                        .type = ValueType::String}},
        { "restart",   { .description = "Engine restart mode between the games of a pairing: auto (only "
                            "if the engine asks for it via the XBoard feature reuse=0), on (always), or off "
                            "(never). The end of a pairing always ends the engines, whatever this is set to",
                        .longDescription = restartLongDescription(),
                        .isRequired = false, 
                        .defaultValue = "auto", 
                        .type = ValueType::String }},
        { "option.[name]",  { .description = "UCI engine option", 
                        .isRequired = false, 
                        .defaultValue = "", 
                        .type = ValueType::String } }
    };
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getAnalysisKeys() {
    return {
        { "id",        { .description = "Identifier for the configuration",
                        .isRequired = false,
                        .defaultValue = "analysis",
                        .type = ValueType::String,
                        .isHidden = true } },
        { "pgn",       { .description = "Path and file name of the PGN file holding the games to analyse",
                        .isRequired = true,
                        .defaultValue = "",
                        .type = ValueType::PathExists } },
        { "direction", { .description = "Direction the games are recomputed in (reverse/forward)",
                        .longDescription = "reverse recomputes a game from its last move to its first, which lets the "
                            "engine judge an early move knowing how the game ended. forward recomputes it in the order "
                            "it was played, which is what the engine saw at the time.",
                        .isRequired = false,
                        .defaultValue = "reverse",
                        .type = ValueType::String } },
        { "maxgames",  { .description = "Maximum number of games to analyse (0 = all)",
                        .isRequired = false,
                        .defaultValue = 0,
                        .type = ValueType::UInt } },
        { "book",      { .description = "Whether the opening book is searched as well (analyse/skip)",
                        .longDescription = "skip leaves the book of a game unsearched: the moves before the first one "
                            "the PGN gives an evaluation, the way this tester writes its book moves. They are written "
                            "out as they are, without an evaluation; a move without an evaluation after the first "
                            "evaluated one is searched like every other. A game without any evaluation is left out "
                            "and counted in the report. analyse, the default, searches every move.",
                        .isRequired = false,
                        .defaultValue = "analyse",
                        .type = ValueType::String } }
    };
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getBookEvalKeys() {
    return {
        { "id",            { .description = "Identifier for the configuration",
                            .isRequired = false,
                            .defaultValue = "bookeval",
                            .type = ValueType::String,
                            .isHidden = true } },
        { "book",          { .description = "The 9 bit book whose positions are evaluated",
                            .isRequired = true,
                            .defaultValue = "",
                            .type = ValueType::PathExists } },
        { "out",           { .description = "The evaluated book to write; an existing one is continued",
                            .isRequired = true,
                            .defaultValue = "",
                            .type = ValueType::ValidateOutputPath } },
        { "saveintervalS", { .description = "Interval in seconds to save the evaluated book",
                            .isRequired = false,
                            .defaultValue = 60,
                            .type = ValueType::UInt } },
        { "maxpositions",  { .description = "Positions to search in this run, the rest stays open (0 = all)",
                            .isRequired = false,
                            .defaultValue = 0,
                            .type = ValueType::UInt } },
        { "version",       { .description = "2: every node carries the score of the position after its move, "
                                "from the side that played it; 1: the score of the position it is played from",
                            .isRequired = false,
                            .defaultValue = 2,
                            .type = ValueType::UInt } }
    };
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getEpdKeys() {
    return {
        { "id",        { .description = "Identifier for the configuration", 
                        .isRequired = false, 
                        .defaultValue = "epd", 
                        .type = ValueType::String,
                        .isHidden = true } },
        { "file",      { .description = "Path and file name to the epd file", 
                        .isRequired = true, 
                        .defaultValue = "", 
                        .type = ValueType::PathExists } },
        { "maxtime",   { .description = "Maximum allowed time in seconds per move during EPD analysis.", 
                        .longDescription = "Maximum allowed time in seconds per move during EPD analysis. Ignored when 'depth' or 'nodes' is greater than 0.",
                        .isRequired = false, 
                        .defaultValue = 20, 
                        .type = ValueType::UInt } },
        { "mintime",   { .description = "Minimum required time for an early stop, when a correct move is found", 
                        .longDescription = "Minimum required time for an early stop, when a correct move is found. Ignored when 'depth' or 'nodes' is greater than 0.",
                        .isRequired = false, 
                        .defaultValue = 2, 
                        .type = ValueType::UInt } },
        { "seenplies", { .description = "Amount of plies one of the expected moves must be shown to stop early (0 = off)", 
                        .longDescription = "Amount of plies one of the expected moves must be shown to stop early (0 = off). Ignored when 'depth' or 'nodes' is greater than 0.",
                        .isRequired = false, 
                        .defaultValue = 0, 
                        .type = ValueType::UInt } },
        { "depth",     { .description = "Fixed search depth per position (0 = off, overrides time settings)",
                        .longDescription = "Fixed search depth per position. If this value is greater than 0, EPD runs with a depth-limited search and ignores 'maxtime', 'mintime', and 'seenplies'. Value 0 means not set. Must not be combined with 'nodes' > 0.",
                        .isRequired = false,
                        .defaultValue = 0,
                        .type = ValueType::UInt } },
        { "nodes",     { .description = "Fixed node limit per position (0 = off, overrides time settings)",
                        .longDescription = "Fixed node limit per position. If this value is greater than 0, EPD runs with a node-limited search and ignores 'maxtime', 'mintime', and 'seenplies'. Value 0 means not set. Must not be combined with 'depth' > 0.",
                        .isRequired = false,
                        .defaultValue = 0,
                        .type = ValueType::UInt } },
        { "minsuccess", { .description = "Minimum percentage of best moves that must be found", 
                        .longDescription = "If the success rate is below this threshold, the program will exit with code 13 (MissedTarget).",
                        .isRequired = false, 
                        .defaultValue = 0, 
                        .type = ValueType::UInt} }
    };
}


QaplaHelpers::StableMap<std::string, ParameterDefinition> getSprtKeys() {
    return {
        // Must match SprtTournamentFile::id: that is the id the state file is written and
        // read under, and a section carrying any other id is silently skipped when saving
        // (see SprtTournamentFile::save). The tournament group pairs up the same way, with
        // its default id matching TournamentFile::id.
        { "id",   { .description = "Identifier for the configuration",
                    .isRequired = false,
                    .defaultValue = "sprt-tournament",
                    .type = ValueType::String,
                    .isHidden = true } },
        { "file", { .description = "File to load/save tournament outcome. Its engine sections are "
                    "used only if no engine is configured by command line or settings file",
                    .isRequired = false, 
                    .defaultValue = "", 
                    .type = ValueType::ValidateOutputPath,
                    .exclusive = false } },
        { "saveintervalS", { .description = "Interval in seconds to save tournament state", 
                            .isRequired = false, 
                            .defaultValue = 10, 
                            .type = ValueType::UInt } },
        { "eloH0",  { .description = "H0: If accepted, not stronger by at least eloH0 elo", 
                        .longDescription = "The Elo parameter for the null hypothesis (H0). If the result supports this hypothesis, we conclude that Engine 1's advantage is at most 'eloH0' Elo.",
                        .isRequired = false, 
                        .defaultValue = 0.0, 
                        .type = ValueType::Float } },
        { "eloH1",  { .description = "H1: If accepted, stronger by at least eloH1 elo", 
                        .longDescription = "The Elo parameter for the alternative hypothesis (H1). If the result supports this hypothesis, we conclude that Engine 1's advantage is at least 'eloH1' Elo.",
                        .isRequired = false, 
                        .defaultValue = 5.0, 
                        .type = ValueType::Float } },
        { "alpha", { .description = "Type I error threshold", 
                    .isRequired = false, 
                    .defaultValue = 0.05F, 
                    .type = ValueType::Float } },
        { "beta",  { .description = "Type II error threshold", 
                    .isRequired = false, 
                    .defaultValue = 0.05F, 
                    .type = ValueType::Float } },
        { "maxgames", { .description = "Maximum number of games before forced stop", 
                        .longDescription = "Always set a limit of the maximum amount of games. Low limits are around 10000, a detailed analysis for small elo improvements (e.g. lower:0, uppder:3) would be best with limits around 50000 to 200000 games.",
                        .isRequired = false, 
                        .defaultValue = 10000, 
                        .type = ValueType::UInt } },
        { "model", { .description = "Model used for SPRT calculations normalized, logistic, bayesian", 
                    .isRequired = false, 
                    .defaultValue = "normalized", 
                    .type = ValueType::String } },
        { "pentanomial", { .description = "Use pentanomial model for SPRT calculations", 
                        .isRequired = false, 
                        .defaultValue = true, 
                        .type = ValueType::Bool } },
        { "montecarlo", { .description = "Run Monte Carlo test instead of SPRT", 
                        .isRequired = false, 
                        .defaultValue = false, 
                        .type = ValueType::Bool } }
    };
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getOpeningsKeys() {
    return {
        { "id",    { .description = "Identifier for the configuration", 
                    .isRequired = false, 
                    .defaultValue = "all", 
                    .type = ValueType::String,
                    .isHidden = true } },
        { "file",  { .description = "Path to file with opening positions: pgn, epd, raw or a 9 bit book of "
                    "Qapla, the format found by the content", 
                    .isRequired = true, 
                    .defaultValue = "", 
                    .type = ValueType::PathExists } },
        { "order", { .description = "Order of position selection: random, sequential", 
                    .isRequired = false, 
                    .defaultValue = "sequential", 
                    .type = ValueType::String } },
        { "srand", { .description = "Seed for random opening selection", 
                    .isRequired = false, 
                    .defaultValue = 5489, 
                    .type = ValueType::UInt } },
        { "plies", { .description = "Max number of plies per opening (all = unlimited)", 
                    .isRequired = false, 
                    .defaultValue = "all", 
                    .type = ValueType::String}},
        { "start", { .description = "Index of first opening (1-based)", 
                    .isRequired = false, 
                    .defaultValue = 1, 
                    .type = ValueType::UInt } },
        { "policy", { .description = "Opening switch policy: default, encounter, round", 
                    .isRequired = false, 
                    .defaultValue = "default", 
                    .type = ValueType::String } },
        { "variant", { .description = "Chess variant of the games: standard, chess960", 
                    .longDescription = "chess960 plays every game as Chess960 (Fischer Random): engines get "
                    "UCI_Chess960, castles are sent as the king taking its own rook, the PGN carries "
                    "Variant \"chess960\". A start position whose castling rights name other start squares "
                    "than e/a/h (Shredder-FEN or X-FEN) is played as Chess960 under standard as well.",
                    .isRequired = false, 
                    .defaultValue = "standard", 
                    .type = ValueType::String } }
    };
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getTestKeys() {
    return {
        { "id",         { .description = "Identifier for the configuration", 
                        .isRequired = false, 
                        .defaultValue = "test", 
                        .type = ValueType::String,
                        .isHidden = true } },
        { "underrun",   { .description = "Check for movetime underruns", 
                        .longDescription = "Verifies that the engine does not stop searching too early before the allocated time is used up.",
                        .isRequired = false, 
                        .defaultValue = false, 
                        .type = ValueType::Bool } },
        { "timeusage",  { .description = "Check time usage in test games", 
                        .longDescription = "Measures and validates the engine's time management accuracy during actual games.",
                        .isRequired = false, 
                        .defaultValue = false, 
                        .type = ValueType::Bool } },
        { "numgames",   { .description = "Number of test games to run", 
                        .longDescription = "Specifies the number of games played by the engine against itself to test long-term stability. Values greater than 0 enable the multi-game self-play test (including parallel execution by configured concurrency). A value of 0 skips this test.",
                        .isRequired = false, 
                        .defaultValue = 20, 
                        .type = ValueType::UInt } },
        { "noponder",   { .description = "Skip pondering test", 
                        .longDescription = "Disables tests for the 'ponder' UCI command, which checks if the engine correctly thinks during the opponent's time. (long running, full engine vs. engine game ponder on)",
                        .isRequired = false, 
                        .defaultValue = false, 
                        .type = ValueType::Bool } },
        { "noepd",      { .description = "Skip EPD bestmove test", 
                        .longDescription = "Disables the EPD test, where the engine must find best moves in specific chess positions within a time limit.",
                        .isRequired = false, 
                        .defaultValue = false, 
                        .type = ValueType::Bool } },
        { "nomemory",   { .description = "Skip hash table memory usage test",
                        .longDescription = "Disables the hash table test, which verifies if the engine correctly allocates and frees memory when the 'Hash' option is changed. Off by default: relies on the OS returning freed memory to the process's RSS promptly, which macOS does not do, making the check unreliable there.",
                        .isRequired = false,
                        .defaultValue = true,
                        .type = ValueType::Bool } },
        { "nooption",   { .description = "Skip option crash tests",
                        .longDescription = "Disables the parameter smoke test. WARNING: This test is very long-running and intentionally uses invalid or edge-case values to trigger crashes. Highly recommended to disable for quick checks.",
                        .isRequired = false,
                        .defaultValue = false,
                        .type = ValueType::Bool } },
        { "nooptionspec", { .description = "Skip check of the option declarations against the UCI protocol",
                        .longDescription = "Disables the check of the option lines the engine sends after 'uci' against the UCI protocol: form of the line, fields required and allowed for the type, default within the possible values, spelling, type and default of the options the protocol defines (Hash, Ponder, MultiPV, UCI_...), options declared twice. Takes no time worth mentioning.",
                        .isRequired = false,
                        .defaultValue = false,
                        .type = ValueType::Bool } },
        { "nolowercase", { .description = "Skip lower-case option name test",
                        .longDescription = "Disables the test that checks whether the engine accepts lower-case UCI option names. Off by default: the check compares process RSS before/after, which macOS does not update reliably for this purpose.",
                        .isRequired = false,
                        .defaultValue = true,
                        .type = ValueType::Bool } },
        { "nostop",     { .description = "Skip immediate stop response test", 
                        .longDescription = "Disables testing of the 'stop' command to ensure the engine interrupts its search immediately.",
                        .isRequired = false, 
                        .defaultValue = false, 
                        .type = ValueType::Bool } },
        { "nowait",     { .description = "Skip check that infinite search never returns", 
                        .longDescription = "Disables the infinite mode test, ensuring the engine does not prematurely exit its search when no limits are set.",
                        .isRequired = false, 
                        .defaultValue = false, 
                        .type = ValueType::Bool } },
        { "noanalyze",  { .description = "Skip standard analysis test", 
                        .longDescription = "Disables the standard analysis test, verifying basic move generation and evaluation.",
                        .isRequired = false, 
                        .defaultValue = false, 
                        .type = ValueType::Bool } },
        { "nogolimits", { .description = "Skip test for go limits (depth, nodes, movetime)", 
                        .longDescription = "Disables tests for specific search limits like 'depth', 'nodes', and 'movetime'.",
                        .isRequired = false, 
                        .defaultValue = false, 
                        .type = ValueType::Bool } },
        { "nofens",     { .description = "Skip test for games from FEN", 
                        .longDescription = "Disables testing of move generation from varied FEN positions including En Passant and castling rights.",
                        .isRequired = false, 
                        .defaultValue = false, 
                        .type = ValueType::Bool } },
        { "nocompute",  { .description = "Skip test for single compute game",
                        .longDescription = "Disables the single self-play game test used to verify end-to-end move flow. (long running, full engine vs. engine game)",
                        .isRequired = false,
                        .defaultValue = false,
                        .type = ValueType::Bool } },
        { "nostartstop", { .description = "Skip start/stop runtime verification",
                        .longDescription = "Disables the runtime thresholds of the start/stop test. The test itself still runs and still reports engines that cannot be started or stopped at all, and the measured times are still printed - they are just no longer verified. Useful on slow or loaded machines, or for engines with a long initialization.",
                        .isRequired = false,
                        .defaultValue = false,
                        .type = ValueType::Bool } }
    };
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getPerftKeys() {
    return {
        { "id",       { .description = "Identifier for the configuration",
                        .isRequired = false,
                        .defaultValue = "perft",
                        .type = ValueType::String,
                        .isHidden = true } },
        { "position", { .description = "Position to search from: 'startpos' or a FEN string",
                        .longDescription = "Position to search from. Use 'startpos' for the standard initial position, or any other value is parsed as a FEN string.",
                        .isRequired = false,
                        .defaultValue = "startpos",
                        .type = ValueType::String } },
        { "depth",    { .description = "Search depth in plies",
                        .isRequired = false,
                        .defaultValue = 1,
                        .type = ValueType::UInt } },
        { "divide",   { .description = "Show a per-root-move node count breakdown",
                        .longDescription = "If true, prints the node count for each legal root move separately, in addition to the total. If false, only the total node count is printed.",
                        .isRequired = false,
                        .defaultValue = true,
                        .type = ValueType::Bool } },
        { "showfen",  { .description = "Include the FEN after each root move in the divide output",
                        .longDescription = "If true and 'divide' is enabled, the resulting FEN after each root move is printed alongside its node count.",
                        .isRequired = false,
                        .defaultValue = true,
                        .type = ValueType::Bool } }
    };
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getSystemTestKeys() {
    return {
        { "id",         { .description = "Identifier for the configuration",
                        .isRequired = false,
                        .defaultValue = "systemtest",
                        .type = ValueType::String,
                        .isHidden = true } },
        { "maxcores",   { .description = "Maximum concurrency level to test (0 uses resolved global concurrency)",
                        .longDescription = "Maximum number of parallel games to test. If set to 0, the resolved global concurrency value is used as upper bound.",
                        .isRequired = false,
                        .defaultValue = 0,
                        .type = ValueType::UInt } },
        { "step",       { .description = "Concurrency increase per step",
                        .longDescription = "How many concurrency slots are added after each step interval.",
                        .isRequired = false,
                        .defaultValue = 1,
                        .type = ValueType::UInt } },
        { "steptime",   { .description = "Duration of one step in seconds",
                        .longDescription = "Number of seconds to run one concurrency step before increasing to the next step.",
                        .isRequired = false,
                        .defaultValue = 30,
                        .type = ValueType::UInt } },
        { "test",       { .description = "Enable checking for identical move calculations",
                        .longDescription = "If enabled, checks that in replay mode each computed move matches the expected search depth of the original game.",
                        .isRequired = false,
                        .defaultValue = false,
                        .type = ValueType::Bool } }
    };
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getPgnOutputKeys() {
    return {
        { "id",   { .description = "Identifier for the configuration", 
                    .isRequired = false, 
                    .defaultValue = "all", 
                    .type = ValueType::String,
                    .isHidden = true } },
        { "file", { .description = "Path to the output PGN file", 
                    .isRequired = true, 
                    .defaultValue = "", 
                    .type = ValueType::ValidateOutputPath } },
        { "append", { .description = "Append to existing file instead of overwriting it", 
                    .isRequired = false, 
                    .defaultValue = false, 
                    .type = ValueType::Bool } },
        { "finished", { .description = "Only save finished games", 
                .isRequired = false, 
                .defaultValue = true, 
                .type = ValueType::Bool } },
        { "min", { .description = "Only save minimal tag information in the PGN output", 
                .isRequired = false, 
                .defaultValue = false, 
                .type = ValueType::Bool } },
        { "clock", { .description = "Include clock information in the PGN output", 
                    .isRequired = false, 
                    .defaultValue = true, 
                    .type = ValueType::Bool } },
        { "eval", { .description = "Include evaluation values in the PGN output", 
                    .isRequired = false, 
                    .defaultValue = true, 
                    .type = ValueType::Bool } },
        { "depth", { .description = "Include search depth in the PGN output", 
                    .isRequired = false, 
                    .defaultValue = true, 
                    .type = ValueType::Bool } },
        { "pv", { .description = "Include principal variation in the PGN output", 
                .isRequired = false, 
                .defaultValue = false, 
                .type = ValueType::Bool } },
        { "notation", { .description = "Notation of the moves in the PGN output (san/lan)",
                .longDescription = "san writes the moves in Standard Algebraic Notation (e4, Nf3, exd5, O-O, "
                    "e8=Q), lan in the Long Algebraic Notation engines use (e2e4, g1f3, e4d5, e1g1, e7e8q). "
                    "The principal variation in the comments is written as the engine sent it.",
                .isRequired = false,
                .defaultValue = "san",
                .type = ValueType::String } },
        { "perround", { .description = "Write the games of each round to a file of their own",
                .longDescription = "Every round gets a file of its own, named after 'file' with the round "
                    "number added: file=games.pgn writes games-round-001.pgn, games-round-002.pgn and so on. "
                    "A game is written to its round's file as soon as it is finished, so each file holds "
                    "exactly its round once the round is over. An SPRT plays a single round, and games "
                    "without a round - those of an analysis - go to 'file' itself.",
                .isRequired = false,
                .defaultValue = false,
                .type = ValueType::Bool } }
    };
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getTournamentKeys() {
    return {
        { "id",   { .description = "Identifier for the configuration", 
                    .isRequired = false, 
                    .defaultValue = "tournament", 
                    .type = ValueType::String,
                    .isHidden = true } },
        { "type", { .description = "Tournament type: gauntlet/round-robin", 
                    .isRequired = true, 
                    .defaultValue = "gauntlet", 
                    .type = ValueType::String } },
        { "file", { .description = "Tournament stat file to load and update tournament state. Its "
                    "engine sections are used only if no engine is configured by command line or "
                    "settings file",
                    .isRequired = false, 
                    .defaultValue = "", 
                    .type = ValueType::ValidateOutputPath } },
        { "saveintervalS", { .description = "Interval in seconds to save tournament state", 
                            .isRequired = false, 
                            .defaultValue = 10, 
                            .type = ValueType::UInt } },
        { "append", { .description = "Append to result file instead of overwriting it", 
                    .isRequired = false, 
                    .defaultValue = false, 
                    .type = ValueType::Bool } },
        { "event", { 
                    .description = "Optional event name for PGN or logging", 
                    .isRequired = false, 
                    .defaultValue = "", 
                    .type = ValueType::String } },
        { "games", { 
                    .description = "Number of games per pairing (total games = games * rounds). The engines "
                        "stay alive for all games of a pairing unless restart says otherwise", 
                    .longDescription = "Number of games played in one pairing; the total is games * rounds. "
                        "A pairing keeps its engine processes for all of its games, so this also decides how "
                        "many games an engine plays before it is ended - unless the restart option asks for "
                        "a restart in between.",
                    .isRequired = false, 
                    .defaultValue = 2, 
                    .type = ValueType::UInt } },
        { "rounds", { .description = "Repeat all pairings this many times. Every round builds its own "
                        "pairings, so every round starts fresh engine processes", 
                    .longDescription = "Repeats all pairings this many times. Each round builds pairings of "
                        "its own: when a pairing has played its games, its engines are ended, and the pairing "
                        "of the next round starts new engine processes - even where the two rounds pair the "
                        "very same engines. Splitting a match into rounds is therefore also the way to decide "
                        "how often the engines are started anew.",
                    .isRequired = false, 
                    .defaultValue = 1, 
                    .type = ValueType::UInt } },
        { "repeat", { .description = "Number of consecutive games using same opening (e.g. 2 with swapping colors)", 
                    .isRequired = false, 
                    .defaultValue = 2, 
                    .type = ValueType::UInt } },
        { "noswap", { .description = "Disable automatic color swap after each game", 
                    .isRequired = false, 
                    .defaultValue = false, 
                    .type = ValueType::Bool } },
        { "ratinginterval", { .description = "Interval (in games) for printing rating table", 
                            .isRequired = false, 
                            .defaultValue = 100, 
                            .type = ValueType::UInt } },
        { "averageelo", { .description = "Set average Elo level for scaling rating output", 
                        .isRequired = false, 
                        .defaultValue = 2600, 
                        .type = ValueType::Int } },
        { "outcomeinterval", { .description = "Interval (in games) for printing outcome table", 
                            .isRequired = false, 
                            .defaultValue = 0, 
                            .type = ValueType::UInt } }
    };
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getDrawAdjudicationKeys() {
    return {
        { "id",         { 
            .description = "Identifier for the configuration", 
            .isRequired = false, 
            .defaultValue = "all", 
            .type = ValueType::String,
            .isHidden = true } },
        { "active",   { 
            .description = "Enable draw adjudication", 
            .isRequired = false, 
            .defaultValue = true, 
            .type = ValueType::Bool,
            .isHidden = true } },                    
        { "movenumber", { 
            .description = "Minimum number of full moves before draw adjudication can occur", 
            .longDescription = "The specific move number where draw adjudication becomes active. Before this move number, no draw adjudication will occur.",
            .isRequired = false, 
            .defaultValue = 60, 
            .type = ValueType::UInt } },
        { "movecount",  { 
            .description = "Required number of consecutive moves with evaluation in range", 
            .longDescription = "The number of consecutive moves where the evaluation must remain distinctively within the draw score range to trigger a draw adjudication.",
            .isRequired = false, 
            .defaultValue = 20, 
            .type = ValueType::UInt } },
        { "score",      { 
            .description = "Centipawn score range (+/-) around zero for draw adjudication", 
            .longDescription = "The score threshold in centipawns. If the evaluation of both engines stays within +/- this score for 'movecount' moves, the game is adjudicated as a draw.",
            .isRequired = false, 
            .defaultValue = 20, 
            .type = ValueType::Int } },
        { "test",       { 
            .description = "If true, only reports what would be adjudicated without taking action", 
            .longDescription = "When enabled, it reports potential draw adjudications without terminating the game. Useful for tuning draw settings.",
            .isRequired = false, 
            .defaultValue = false, 
            .type = ValueType::Bool } }
    };
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getResignAdjudicationKeys() {
    return {
        { "id", { 
            .description = "Identifier for the configuration", 
            .isRequired = false, 
            .defaultValue = "all", 
            .type = ValueType::String,
            .isHidden = true } },
        { "active",   { 
            .description = "Enable resignation adjudication", 
            .isRequired = false, 
            .defaultValue = true, 
            .type = ValueType::Bool,
            .isHidden = true } },
        { "movecount", { 
            .description = "Required number of consecutive moves with score below threshold for resignation", 
            .longDescription = "Number of consecutive moves that must maintain a score below the specified threshold to trigger a resignation. A typical value is 5. Setting this to 0 disables resignation adjudication.",   
            .isRequired = true, 
            .defaultValue = 5, 
            .type = ValueType::UInt } },
        { "score",     { 
            .description = "Centipawn score below zero that triggers resignation", 
            .longDescription = "The evaluation threshold in centipawns that triggers a resignation. This value describes the margin by which a side must be falling behind. For example, a value of 500 means the evaluation must be <= -500 cp.",
            .isRequired = false, 
            .defaultValue = 500, 
            .type = ValueType::Int } },
        { "twosided",  { 
            .description = "If true, both sides must meet respective score conditions", 
            .longDescription = "If enabled, both engines must agree on the resignation condition (i.e. one sees itself losing, the other sees itself winning). This reduces false positives but may delay adjudication.",
            .isRequired = false, 
            .defaultValue = false, 
            .type = ValueType::Bool } },
        { "test", { 
            .description = "If true, only reports what would be adjudicated without taking action", 
            .longDescription = "When enabled, the system records statistics on how many games would have been adjudicated, the potential time saved, and any incorrect adjudications, without actually stopping the games. This allows you to test the impact of resignation settings safely.", 
            .isRequired = false, 
            .defaultValue = false, 
            .type = ValueType::Bool } }
    };
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getSpsaKeys() {
    return {
        { "id",            { .description = "Identifier for the configuration", 
                            .isRequired = false, 
                            .defaultValue = "spsa", 
                            .type = ValueType::String,
                            .isHidden = true } },
        { "activepairs",   { .description = "Maximum number of concurrent unfinished tournament pairs", 
                            .isRequired = false, 
                            .defaultValue = 32, 
                            .type = ValueType::UInt } },
        { "learningrate",  { .description = "Global learning rate for parameter updates (r in SPSA algorithm)", 
                            .isRequired = false, 
                            .defaultValue = 0.002F, 
                            .type = ValueType::Float } },
        { "gamesperpair",  { .description = "Number of games per parameter perturbation pair", 
                            .isRequired = false, 
                            .defaultValue = 8, 
                            .type = ValueType::UInt } },
        { "iterations",    { .description = "Maximum number of optimization iterations", 
                            .isRequired = false, 
                            .defaultValue = 20000, 
                            .type = ValueType::UInt } },
        { "outcomeinterval", { .description = "Interval in completed pairs for status and outcome output", 
            .isRequired = false, 
            .defaultValue = 50, 
            .type = ValueType::UInt } },
        { "seed",          { .description = "Random seed for opening selection", 
                            .isRequired = false, 
                            .defaultValue = 0, 
                            .type = ValueType::UInt } }
    };
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getSpsaValueKeys() {
    return {
        { "id",        { .description = "Identifier for the configuration", 
                        .isRequired = false, 
                        .defaultValue = "spsa", 
                        .type = ValueType::String,
                        .isHidden = true } },
        { "name",      { .description = "UCI parameter name to optimize", 
                        .longDescription = "The exact name of the UCI option as reported by the engine (e.g., 'Contempt', 'King Safety').",
                        .isRequired = true, 
                        .defaultValue = "", 
                        .type = ValueType::String } },
        { "default",   { .description = "Starting value for the parameter", 
                        .longDescription = "The initial value from which the optimization starts.",
                        .isRequired = true, 
                        .defaultValue = 0.0F, 
                        .type = ValueType::Float } },
        { "min",       { .description = "Minimum allowed value for the parameter", 
                        .longDescription = "The lower bound for the parameter. The optimizer will not suggest values below this.",
                        .isRequired = true, 
                        .defaultValue = 0.0F, 
                        .type = ValueType::Float } },
        { "max",       { .description = "Maximum allowed value for the parameter", 
                        .longDescription = "The upper bound for the parameter. The optimizer will not suggest values below this.",
                        .isRequired = true, 
                        .defaultValue = 0.0F, 
                        .type = ValueType::Float } },
        { "step",      { .description = "Perturbation step size (c_i in SPSA algorithm)", 
                        .longDescription = "The amount by which the parameter is changed in each direction to estimate the gradient. A rule of thumb is about 5-10% of the expected parameter range.",
                        .isRequired = true, 
                        .defaultValue = 0.0F, 
                        .type = ValueType::Float } }
    };
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getClopKeys() {
    return {
        { "id",               { .description = "Identifier for the configuration",
                                .isRequired = false,
                                .defaultValue = "clop",
                                .type = ValueType::String,
                                .isHidden = true } },
        { "activepairs",      { .description = "Maximum number of concurrent unfinished CLOP sample pairs",
                                .isRequired = false,
                                .defaultValue = 8,
                                .type = ValueType::UInt } },
        { "samples",          { .description = "Maximum number of CLOP samples",
                                .isRequired = false,
                                .defaultValue = 100,
                                .type = ValueType::UInt } },
        { "gamespersample",   { .description = "Number of games per sampled parameter vector",
                                .isRequired = false,
                                .defaultValue = 8,
                                .type = ValueType::UInt } },
        { "warmupsamples",    { .description = "Number of initial random samples before local fitting",
                                .isRequired = false,
                                .defaultValue = 500,
                                .type = ValueType::UInt } },
        { "outcomeinterval",  { .description = "Interval in completed samples for status and outcome output",
                                .isRequired = false,
                                .defaultValue = 10,
                                .type = ValueType::UInt } },
        { "trace",            { .description = "Enable detailed CLOP trace output (diagnostics and signal tables)",
                    .isRequired = false,
                    .defaultValue = false,
                    .type = ValueType::Bool } },
        { "maxweightiterations", { .description = "Maximum iterations for local weight refinement per sample",
                                .isRequired = false,
                                .defaultValue = 25,
                                .type = ValueType::UInt } },
        { "h",                { .description = "Locality factor H for CLOP weighting",
                                .longDescription = "Positive locality factor H in wk(x)=exp((q(x)-mu)/(H*sigma)). Smaller H makes regression more local.",
                                .isRequired = false,
                                .defaultValue = 3.0F,
                                .type = ValueType::Float } },
        { "priorvariance",    { .description = "Gaussian prior variance for logistic regressions",
                                .isRequired = false,
                                .defaultValue = 100.0F,
                                .type = ValueType::Float } },
        { "seed",             { .description = "Random seed for sample generation",
                                .isRequired = false,
                                .defaultValue = 0,
                                .type = ValueType::UInt } }
    };
}

QaplaHelpers::StableMap<std::string, ParameterDefinition> getClopValueKeys() {
    return {
        { "id",        { .description = "Identifier for the configuration",
                        .isRequired = false,
                        .defaultValue = "clop",
                        .type = ValueType::String,
                        .isHidden = true } },
        { "name",      { .description = "UCI parameter name to optimize",
                        .longDescription = "The exact name of the UCI option as reported by the engine.",
                        .isRequired = true,
                        .defaultValue = "",
                        .type = ValueType::String } },
        { "min",       { .description = "Minimum allowed value for the parameter",
                        .isRequired = true,
                        .defaultValue = 0.0F,
                        .type = ValueType::Float } },
        { "max",       { .description = "Maximum allowed value for the parameter",
                        .isRequired = true,
                        .defaultValue = 0.0F,
                        .type = ValueType::Float } }
    };
}

} // namespace QaplaTester::Settings
