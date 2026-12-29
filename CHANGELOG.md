# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added

- **`--test` checks the option declarations against the UCI protocol**: every `option` line is checked for
  its form, its fields, a possible default and, for options such as `Hash` or `Ponder`, the spelling
  and type the protocol defines. Violations return `11`, missed recommendations `12`; `nooptionspec=true` skips it.
- **CLOP shows which parameters matter**: the status table has a column `Relevance`, the probability in
  percent that a parameter has an influence on the results at all, alone or in its interplay with the
  others. Every parameter is judged on its own; the optimization itself is unchanged.
- **Settings as JSON for every interface**: a JSON interface names the setting groups and global
  settings it offers; schema, conversion into sections, check against the definitions and the
  report back all follow from `settings-definitions.cpp`. A key added there appears in every
  interface that offers its group. The MCP server builds its schema with it; the remote control
  of the GUI uses it to set every tournament setting. A key is left out only if its definition
  marks it `isInternal` (the program keeps it for itself: `engine.selected`, `engine.originalName`)
  -- `isHidden` keeps a key out of `--help` alone. So the interfaces now offer `draw_active` and
  `resign_active`, which switch an adjudication off, and an engine's `whitepov` and `author`.
- **Chess960**: `--openings variant=chess960` plays every game as Chess960 (Fischer Random), for
  tournament, SPRT, SPSA and CLOP. Start positions are read with castling rights in Shredder-FEN
  (`HFhf`) or X-FEN (`KQkq`, a file for an inner rook), in any order. UCI engines that offer
  `UCI_Chess960` get it set before the game, an engine without it is reported; castles are sent
  and read as the king taking its own rook, written as `O-O`/`O-O-O` in the PGN, which carries
  `[Variant "chess960"]` and reads that tag back. A start position with castling start squares
  other than e/a/h is played as Chess960 under `variant=standard` too. The board, the move
  generation, check detection, game end and `--perft` handle Chess960 castles: a castle moves
  king and rook as one, also when the king or rook already stands on its target, and a rook that
  shields the king's target makes the castle illegal. WinBoard engines do not play Chess960.
- **EPD position limit** (`EpdManager::initialize(..., maxPositions)`, `EpdManager::wasTruncated()`):
  a caller can read only the first positions of a large EPD file and learn whether the rest was
  left out. Without a limit everything is read, as before.
- **EPD results: only what changed since a caller looked** (`EpdManager::getChangesSince`): a
  caller that keeps a copy of the results, as the GUI does, applies the positions finished since
  instead of copying the whole set on every update - with 600 000 positions a third of a second,
  for every position an engine finishes.
- **`--analysis book=skip` leaves the opening book unsearched**: the moves before the first one
  the PGN gives an evaluation are taken as the book, the way this tester writes its book moves, and
  are not searched - a reverse analysis stops at the first evaluated move. A gap after it is
  searched. The book moves are written out without an evaluation, as they were read; a game without
  any evaluation is left out and counted in the report. `book=analyse`, the default, searches every
  move as before.
  A caller that hands in games it has loaded itself, as the GUI does, skips the book the same way
  with `AnalysisManager::initialize(games, direction, skipBook)`.
- **`--bookeval version=2`, the default: a node carries the position after its move**, the one it
  stands for, as the counts of a book trained with games do: every node and the start position are
  searched, a node carries the score from the side that played its move (`qapla-search-score-v2`),
  the start position's score is the header record 7. `version=1` writes the book as before, the
  score of the position a move is played from. A book evaluated with the same engine and limit, in
  either version, brings its scores into a run: version 2 of a version 1 book only searches its
  leaves.
- **`--bookeval`: every position of a 9 bit book searched once**: the start position and every
  position after a move with moves below it, each with a new game before it, so a score does not
  depend on the order or the number of engines. The scores go into the payload of a new book, as
  the score of the position each move is played from (`qapla-search-score-v1`, signed centipawns,
  mates and "no score" coded beyond 30000). The output book is the state of the run: saved every
  `saveintervalS` and at the end, continued by the next run with the same `out`; `maxpositions`
  stops a run early, a run with positions left open returns `UndefinedResult`.
- **9 bit books of Qapla as openings**: `--openings file=` takes a book of the Qapla engine
  (`src/book9`, file version 9) beside pgn, epd and raw files, for every task that plays from
  openings - tournament, SPRT, SPSA and CLOP. Every line from the start position to a leaf is one
  opening, so order, start, srand, plies and policy work as for a pgn; a move of priority 0 is
  left out with its lines, and a payload of any size is skipped. The format is found by the file,
  under any name. The engine's book code is copied to `src/qapla-engine/book` and `book9`.
- **`--version`**: prints the program name and its version to stdout and exits, without starting
  anything else -- the same line the welcome message and the log header carry.
- **One PGN file per round**: `--pgnoutput perround=true` writes the games of every round to a
  file of their own, `games.pgn` becoming `games-round-001.pgn`, `games-round-002.pgn` and so
  on, instead of one file that grows over the whole tournament.
- **PGN output in LAN**: `--pgnoutput notation=lan` writes the moves as `e2e4` instead of `e4`;
  `san` stays the default.
- **`restart=auto` honours the engine's own wish**: an XBoard engine that reports
  `feature reuse=0` states that it cannot play a second game in the same process. Such an
  engine is now restarted between games, and the engine log names the reason. Until now the
  feature was parsed but never acted upon, so `auto` behaved like `off` for every engine.
  UCI has no equivalent of `reuse`, so UCI engines keep running as before; `on` and `off`
  are unchanged and still override what the engine asks for.

### Changed

- **A book as openings is kept as its tree, not as games**: a run loaded every line of a book as a
  complete game record, a move record of some 300 bytes for every move - a book of 1 M lines took
  5.3 GB and 17 s, one of 10 M lines would have taken some 50 GB. The book is now kept as the two
  bytes and the parent of every node, and a line made a game only when a game starts from it: 48 MB
  and 0.3 s for 1 M lines, 221 MB for 10 M. The games are the same as before, for tournament, SPRT,
  SPSA and CLOP; pgn and epd openings are read as before.
- **Every quit sent to an engine states its reason** in the engine log. Engines are closed at
  the end of a pairing and when a game manager runs out of tasks; both used to appear as a
  bare `quit` with no explanation, while restarts have named their reason since 0.6.0.
- **Engine lifetime is documented where it is decided**: the descriptions of `restart`, and of
  the tournament's `games` and `rounds`, now say that an engine process belongs to one pairing
  and that each round builds pairings of its own — so `rounds` is what determines how often
  engines are started anew, whatever `restart` is set to.

### Fixed

- **Drawn positions are recognised as draws**: Bare kings were not a draw by insufficient material,
  and a threefold repetition was missed when its first occurrence was the position right after the
  last pawn move or capture -- the repetition check looked one ply short. Such games went on, and
  an engine that answers a drawn position with no move (Halogen 11 sends `bestmove a1a1`) lost
  them by an illegal move: 45 of 900 games against Halogen in one tournament, scored as wins
  instead of draws. A bishop each on squares of the same colour was not recognised as a draw
  either: the colour comparison mixed up the precedence of `==` and `!=`.

- **One `ucinewgame` before the first game of a pairing**: the engines got it twice, once when they
  were handed to the game and once when the game started. Engines that clear a large hash on
  `ucinewgame` lost that time once per pairing.
- **Engines no longer outlive a killed tester**: on macOS and Linux SIGTERM, SIGINT and SIGHUP end
  every engine started before the tester ends by the signal, with the same exit code as before; on
  Windows the engines are in a job object that ends them with the tester, also when it is killed.
  An engine searching without a limit (pondering, infinite analysis) does not read its input and
  kept running for hours.
- **No 2 s wait at the end of a game after a bestmove without ponder move**: the engine got no
  `go ponder` and is idle, yet the end of the game sent `stop` and waited for a bestmove until the
  timeout. The `stop` still goes out, without waiting.
- **The startup error says "failed ready ok handshake at startup"**: the ready request ends every
  start, not only one with options.
- **No hang after a tournament when an engine was stopped while starting**: the end of its start
  set the stopped worker running again, so its read loop never ended and the tester waited for it
  forever, one core fully busy. A start no longer overrides a stop, and a read loop also ends once
  the engine's pipe is closed.
- **A failed engine start names the engine and the task**: "Engine  failed UCI handshake" and
  "failed to start for task ," had the name the engine never sent and the task the game manager
  ran before; they now give the configured name and the task of the failed start.
- **The immediate stop test fails on an illegal bestmove**: it only checked that a bestmove came.
- **A castling right without its rook is dropped when a FEN is read**: `KQkq` with the rook on h1
  missing gave a castle that moved a rook that was not there; such a right is now left out, and
  the FEN is written without it. A castling field with a character other than a right, a rook
  file or `-` makes the FEN invalid; it used to end the reading of the FEN there.
- **A book without scores is read without reading past its nodes**: the book evaluation read two
  payload bytes from every node, also from the two-byte nodes of a book without scores. The
  Windows debug runtime stopped the unit tests there.
- **The immediate stop of the engine test no longer depends on timing**: `go infinite` and `stop`
  go to a UCI engine in a single write, so the stop is pending before the search starts. As a
  command of its own the stop lost the race on a fast machine, and an engine that mishandles an
  early stop (Qapla 0.3.0) passed the test. A WinBoard engine gets the stop right behind the
  commands that start the search.
- **Every engine start ends with a ready request**: `isready` was sent only when options were
  set, and `setoption name Ponder` came after it, so `readyok` never confirmed the whole start.
  Now the options and the ponder setting go first and `isready` always follows. A WinBoard engine
  gets `ping` only if it reported `feature ping=1`; one without it never answers and was taken as
  not started whenever options were set.
- **An engine that is ending by itself is no longer reported as not terminated on Windows**:
  `TerminateProcess` refuses such a process with error 5; qet threw there and left the process
  and pipe handles open. It now waits for the process to end and closes the handles in every case.
- **The ponder SPRT test runs five games at a time instead of ten**: ten games with a pondering
  engine need about fourteen cores; on a ten-core Mac the pondering engine got only 1.25 times the
  CPU time of its opponent instead of about 1.9 times, the ponder advantage vanished and the test
  could end in H0.
- **EPD results of a large position set are written and read in linear time**: every line of the
  result table searched the whole set for its position by id, so writing and reading it was
  quadratic - 600 000 positions never finished saving, and the GUI that autosaves them froze. A
  position's result is now taken by its index; loading finds the positions through a map from id
  to index, a repeated id matched line by line in file order. Reporting a finished position no
  longer copies every engine's whole set, and initializing again replaces the positions instead of
  adding to them.
- **An EPD position not analysed yet stays to be analysed after saving and loading**: it was
  written like an analysed one without a move and read back as analysed, so a run continued after
  a restart never searched it. It is written as `?`, having no result.
- **An engine that cannot be started loses its games**: if the first engine of a pairing could not
  be started - its executable deleted after it was configured, say - the second was not started
  either, both counted as failed, and every game was scored a draw: a tournament against a missing
  engine ended at 50%. Each engine is now started on its own, and the one that is there wins every
  game by forfeit. `EngineWorkerFactory::findUnstartableEngine()` tells before a run which engine
  cannot be started and why, in the words the start itself would use.
- **`--openings plies=N` plays N plies of the opening**: it played one less - `plies=8` left the
  engines the eighth ply - and `plies=0` played the whole opening instead of none. The count was
  turned into the index of the last ply on reading, while it is used as a count. Tournament files
  saved by the GUI wrote one ply more to make up for it; such a file now plays one ply more than
  was set in the GUI, until it is saved again with a GUI that has the fix.
- **The score of a PGN comment is rounded to centipawns**: it was cut off, and since a value
  such as 0.29 is 0.28999... as a double, `+0.29` was read as 28 -- about one score in fifteen
  came out a centipawn too small in its amount.
- **Switching a tournament between round-robin and gauntlet keeps its games**: the two types
  build the same encounter the other way round, and the stored results did not match the
  turned pairing -- they were dropped silently on continue and on loading a file. The pairing
  now keeps the orientation its results were stored in.
- **`--analysis` works through PGN files of any size**: the games are read one at a time while
  the run goes on, and only the games being analysed are held in memory. Until now the whole
  file was loaded first, at roughly a hundred times its size - a 1 GB file was killed by the
  system before the first game was written. The written games are unchanged. Before the run
  the file is read once to count its games, which takes a few minutes for a file of a
  million games.
- **Adjudication switched off in the GUI stays off**: the GUI keeps the `[draw]` and `[resign]`
  blocks in its tournament and SPRT files and marks a switched-off one with `active=false`. qet
  ignored that flag, so continuing such a file switched the adjudication on. It is honoured
  now, and a switched-off block no longer asks for its other settings - `[resign]` without
  `movecount` was refused. `active` exists for compatibility with the GUI only and is not
  meant to be set by hand; to run without adjudication, leave the block out.
- **Engines with different kinds of time control play each other**: each engine now searches and
  ponders under its own `tc` (clock, `movetime(ms):N`, `depth:N`, `nodes:N`). Until now black
  used white's fixed limit, and a clock against a fixed limit stopped the tournament.
- **Linux binary starts without an LLVM runtime installed**: The Linux build now uses
  `libstdc++`, the runtime every distribution ships, and links it into the binary. It
  no longer needs `libc++` -- neither to start, where the released binary asked for a
  `libc++.so.1` that was not there, nor to build, where it had to be installed first.
- **Builds with g++ as well**: A `constexpr` member without an initialiser and four
  lambdas in a header without `inline` were accepted by clang but rejected by GCC, the
  compiler a Linux machine already has.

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
