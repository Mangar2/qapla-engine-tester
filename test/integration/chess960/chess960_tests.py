#!/usr/bin/env python3
"""Chess960 Tests - Validates Chess960 (Fischer Random) support.

test/opening/chess960.epd holds the 960 start positions in Shredder-FEN, in the order of their
numbers (0 = bbqnnrkr). Spike 1.4 offers UCI_Chess960 and plays the games; the Qapla test engines
do not offer it. The perft counts are python-chess 2.0.0 with chess960=True; the first position
is the first of the published Chess960 perft positions.
"""

from typing import Any, Dict, List

_LOG = "test/integration/log/chess960"
_ENGINES = "--enginesfile=test/integration/engines/engines.ini"
_OPENINGS = "--openings file=test/opening/chess960.epd order=sequential"

# No game of the run ended by an illegal move or a loss on time
_NO_ILLEGAL_MOVE = r"(?s)\A(?!.*(illegal move|loss timeout|disconnected)).*Tournament outcome"


def get_tests() -> List[Dict[str, Any]]:
    """Return list of Chess960 tests."""
    return [
        {
            "name": "chess960-perft-published",
            "description": "Perft of a published Chess960 position given in Shredder-FEN",
            "args": "--concurrency=4 --perft "
                    "position=\"bqnb1rkr/pp3ppp/3ppn2/2p5/5P2/P2P4/NPP1P1PP/BQ1BNRKR w HFhf - 2 9\" "
                    f"depth=4 divide=false --logging path={_LOG}",
            "log_path": _LOG,
            "validators": [
                {"type": "exitCode", "expected": 0},
                {"type": "stdout", "content": "perft finished: depth=4 nodes=326672"},
            ],
            "cleanup": _LOG,
        },
        {
            "name": "chess960-perft-castles",
            "description": "Perft with castles of both sides where the rooks stand next to the king's targets",
            "args": "--concurrency=4 --perft position=\"1r2k1r1/8/8/8/8/8/8/1R2K1R1 b GBgb - 0 1\" "
                    f"depth=4 divide=false --logging path={_LOG}",
            "log_path": _LOG,
            "validators": [
                {"type": "exitCode", "expected": 0},
                {"type": "stdout", "content": "perft finished: depth=4 nodes=272627"},
            ],
            "cleanup": _LOG,
        },
        {
            "name": "chess960-games",
            "description": "Chess960 games: UCI_Chess960 set, no illegal move, PGN with Variant and FEN",
            "args": f"--concurrency=2 {_ENGINES} --tournament type=round-robin games=4 "
                    f"{_OPENINGS} variant=chess960 --each tc=0.5+0.01 "
                    "--engine conf='Spike 1.4' --engine conf='Spike 1.4' "
                    f"--pgnoutput file={_LOG}/games.pgn --logging path={_LOG}",
            "log_path": _LOG,
            "validators": [
                {"type": "exitCode", "expected": 0},
                {"type": "stdout", "content": _NO_ILLEGAL_MOVE, "isRegex": True},
                {
                    "type": "fileContent",
                    "path": f"{_LOG}/games.pgn",
                    "content": r"\[FEN \"bbqnnrkr/pppppppp/8/8/8/8/PPPPPPPP/BBQNNRKR w KQkq - 0 1\"\]"
                               r"\s*\[SetUp \"1\"\]\s*\[Variant \"chess960\"\]",
                    "isRegex": True,
                    "message": "The first game does not carry the start position as X-FEN and the Variant tag",
                },
                {
                    "type": "logFiles",
                    "path": "",
                    "pattern": "engine-*.log",
                    "count": 1,
                    "content": "setoption name UCI_Chess960 value true",
                },
            ],
            "cleanup": _LOG,
        },
        {
            "name": "chess960-engine-without-option",
            "description": "An engine without UCI_Chess960 in a Chess960 run is reported",
            "args": f"--concurrency=2 {_ENGINES} --tournament type=round-robin games=2 "
                    f"{_OPENINGS} variant=chess960 --each tc=depth:2 "
                    "--engine conf='Spike 1.4' --engine conf='Qapla 0.4.0' "
                    f"--logging engine=false path={_LOG}",
            "log_path": _LOG,
            "validators": [
                {"type": "stdout", "content": "does not offer UCI_Chess960 but plays a Chess960 game"},
            ],
            "cleanup": _LOG,
        },
        {
            "name": "chess960-invalid-variant",
            "description": "An unknown variant is refused",
            "args": f"{_ENGINES} --tournament type=round-robin games=2 "
                    f"{_OPENINGS} variant=crazyhouse --each tc=depth:2 "
                    "--engine conf='Spike 1.4' --engine conf='Qapla 0.4.0' "
                    f"--logging engine=false path={_LOG}",
            "log_path": _LOG,
            "validators": [
                {"type": "exitCode", "expected": 2},
                {"type": "stdout", "content": "Unsupported openings variant: crazyhouse"},
            ],
            "cleanup": _LOG,
        },
    ]
