# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Fixed

- **Crash with a single engine on switched sides**: Its data went behind the end of a list. Only
  programs built on the tester, such as the chess GUI, could get there.
- **Crash while engines are replaced**: A search controlled from outside, as on a board of the chess
  GUI, could end the program when its engines were exchanged, restarted or stopped.
- **Small increments survive being written**: A time control such as 3+0.003 was written as
  3.0+0.00, into the PGN file and wherever an engine with a time control of its own is saved.
- **Memory of an engine on macOS**: Reading it started a `ps` each time, which slowed down the
  chess GUI while engines were shown.

## [0.7.0] - 2026-12-30

### Added

- **Game analysis**: New `--analysis` mode recomputes the games of a PGN file and writes them
  with the engine's evaluations, from the last move back to the first or in playing order.
  - `book=skip` leaves the opening book unsearched
  - Works through PGN files of any size
- **Chess960**: `--openings variant=chess960` plays tournaments, SPRT, SPSA and CLOP as Fischer
  Random, with start positions in Shredder-FEN or X-FEN. WinBoard engines do not support it.
- **CLOP shows which parameters matter**: The status table has a column `Relevance`, the
  probability in percent that a parameter influences the results.
- **Option check in `--test`**: The option declarations of a UCI engine are checked against the
  protocol. `nooptionspec=true` skips the check.
- **Qapla books as openings**: `--openings file=` also reads 9 bit books of the Qapla engine.
- **Book evaluation**: New `--bookeval` mode searches every position of a 9 bit Qapla book and
  stores the scores in a new book. An interrupted run can be continued.
- **PGN output**: `notation=lan` writes moves as `e2e4`, `perround=true` writes one file per round.
- **`--version`**: Prints the program name and version and exits.
- **SPSA guide**: [SPSA.md](SPSA.md) explains how to tune engine parameters.

### Changed

- **Linux binary runs without extra packages**: It no longer needs `libc++`, neither to start
  nor to build. Building with g++ works as well.
- **`restart=auto` follows the engine's wish**: An XBoard engine that reports `feature reuse=0`
  is now restarted between games.
- **More complete PGN files**: Unknown tags are kept when games are written again, and the
  principal variation is written in brackets.
- **Every `quit` states its reason** in the engine log.
- **Clearer messages when an engine fails to start**: They name the engine and the task.
- **Stricter immediate stop test**: It no longer depends on timing and also fails on an illegal
  bestmove.

### Fixed

- **Draws were missed**: Bare kings, bishops on squares of the same colour and some threefold
  repetitions were not recognised, so drawn games could end with a loss.
- **Different time controls in one game**: Each engine now plays under its own `tc`. Black used
  White's fixed limit before, and a clock against a fixed limit stopped the tournament.
- **A missing engine scored 50 %**: An engine that cannot be started now loses its games instead
  of drawing them.
- **`--openings plies=N` played one ply too few**, and `plies=0` played the whole opening.
- **Engines kept running after the tester was killed**: They now end with it.
- **Tournament could hang** when an engine was stopped while starting.
- **Two seconds lost at the end of a game** after a bestmove without a ponder move.
- **`ucinewgame` was sent twice** before the first game of a pairing.
- **Engine start was not always confirmed**: `isready` now ends every start, and WinBoard engines
  without `ping` support are no longer taken as not started.
- **Switching between round-robin and gauntlet** dropped the games already played.
- **Switched-off adjudication in files of the GUI** was switched on again when continuing them.
- **Large EPD sets**: Saving and loading results no longer takes endlessly, and positions not yet
  analysed are searched after a restart.
- **PGN reading**: Comments running over several lines broke games off, and some scores were read
  one centipawn too small.
- **FEN with a castling right but no rook** allowed an impossible castle.
- **False "not terminated" report on Windows** for an engine that was already ending.

## [0.6.0] - 2026-08-27

### Added

- **`args` for engines**: now part of the parameter definition, so `--engine args=...`
  is accepted and survives a resume.
- **Perft — move generator node count test**: New `--perft` mode counts all positions
  reachable from a start position to a given depth. Needs no engine, runs across
  `--concurrency` threads. Options: `position`, `depth`, `divide`, `showfen`.
- **Marking engines as selected**: engines file entries can carry a `selected` flag, so
  a graphical front-end can remember which engines were picked.

### Changed

- **Engine sections in tournament/SPRT files no longer merge with a selected engine**:
  selecting an engine on the command line or in a settings file now replaces the file's
  own `[engine]` sections instead of adding to them — engines can be dropped from a
  resumed run, or a file moved to another machine, without every engine being duplicated.
- **Engine sections in state files are shorter**: only what differs from `[each]` is
  recorded, instead of every shared default.
- **Immediate stop test repeats its scenario** ten times instead of once, so a flaky pass
  no longer depends on timing.
- **Unified report log headers** across SPRT, Tournament, EPD, CLOP, SPSA and Engine-Test.
- **More accurate Elo ratings**: fitted to each engine's actual score instead of averaged
  per duel, so ratings no longer depend on match order or occasionally invert against a
  clearly weaker opponent.
- **Gauntlet tournaments without an explicit `gauntlet=true`** now use the first engine
  listed instead of rejecting the run.
- **Engine restarts state their reason** in the engine log.
- **Reliable handling of special characters** (quotes, backslashes, tabs) in engine names
  when writing result/report files.
- **Clearer MCP errors on malformed input**, reported instead of ignored.
- **`--test` hash-table memory and lower-case-option checks are off by default**
  (`nomemory`, new `nolowercase`): both compare process memory before/after a `Hash`
  change, which macOS does not reliably reflect, so they failed regardless of the engine
  tested.
- **Tournament standings render identically during and after the run**, and in `info`;
  error column now labelled `+/-`, Elo shown to one decimal.
- **Documentation — return codes**: clarified that an engine failing during SPRT/tournament
  returns the run's normal outcome, not `10`; codes `10`–`12` are `--test`-only.

### Fixed

- **Tournament/SPRT files with UCI options could not be resumed, or lost `[each]`'s shared
  options on save**: engine sections wrote UCI options without the `option.` prefix the
  file format requires; reading and writing are now consistent.
- **Wrong clock times for openings with Black to move**: time, increment and moves-to-go
  were assigned to the wrong side.
- **SPRT result files were not saved**, due to a mismatched internal name.
- **Engine capability cache could become unreadable** for options with a choice list; old
  caches still read correctly.
- **Duplicate identifier lines in configuration files** are now replaced instead of piling
  up.
- **Empty optional file paths were rejected** as a parameter error.
- **Normal engine shutdown was logged as a disconnect error.**
- **A stopped run could hang for ever**: a stop was treated as carried out while it was
  still queued, so whoever waited for it was never released.
- **Crash on exit while engines were still running**: the logging singletons were destroyed
  under the threads still writing to them.
- **Sending `quit` to an engine that had already gone could kill the process** through
  SIGPIPE instead of reporting a broken pipe.

## [0.5.0] - 2026-04-03

### Added

- **MCP server**: Qapla Engine Tester can run as a Model Context Protocol server,
  making its test and tournament features usable from AI assistants
  - SPRT, SPSA, CLOP, EPD, tournament and engine test available as callable tools
  - Jobs can be queued and run in the background
  - Prepared settings files can be used
  - Results are reported back and log files can be retrieved

- **Per-engine logging**: New `[logging]` configuration group
  - `logging.path`: directory for log files
  - `logging.mode=one|each`: all engines in one log file (`one`, default), or a
    separate log file per engine instance (`each`)
  - `logging.engine`: switch engine logging on or off

- **Automated integration tests**: A test suite that runs Qapla Engine Tester end
  to end and checks exit codes, generated files and their content

- **SPRT decision modes**: Five ways of computing the SPRT decision
  - Per-game statistics: normalized, logistic and bayesian model
  - Per-game-pair statistics: normalized and logistic model
  - Selectable via `--sprt model` and `--sprt pentanomial`

- **Resumable SPRT runs**: SPRT result files are now shared between the
  graphical interface and the command line
  - Written and read by both applications
  - Saved periodically during the run (`--sprt saveinterval`)
  - Interrupted SPRT runs can be continued

- **SPSA parameter optimization**: Automatic tuning of engine parameters
  - New `--spsa` and `--spsa value` parameter groups
  - Parameters are improved step by step over many self-play games

- **CLOP parameter optimization**: A second tuning method, designed for noisy
  results
  - New `--clop` and `--clop value` parameter groups
  - Concentrates games on the most promising parameter values
  - Also available from the command line and via the MCP server, with queued and
    background execution

- **System test**: New `--systemtest` mode measuring speed stability
  - Shows how evenly a computer distributes computing power to engines when
    several games run in parallel
  - Replays identical games at increasing numbers of parallel games
  - Reports speed fluctuation per step, so you can pick the highest number of
    parallel games that still yields trustworthy results

- **EPD enhancements**: EPD tests can now run with a fixed `depth` or node count
  (`nodes`) instead of a time limit

- **WinBoard/XBoard engine support**: Engines using the WinBoard (XBoard)
  protocol are fully supported alongside UCI engines

- **Engine command-line arguments**: Engines can be started with additional
  command-line arguments

- **SPRT final result in the log**: The log file now contains the final SPRT
  decision including its statistics

### Changed

- **Reworked configuration handling**: All settings are managed uniformly, which
  makes settings files, command line and MCP behave consistently
- **Adjudication is now also active in rapid mode**
