/**
 * @license
 * This software is licensed under the GNU LESSER GENERAL PUBLIC LICENSE Version 3. It is furnished
 * "as is", without any support, and with no warranty, express or implied, as to its usefulness for
 * any purpose.
 *
 * @author Volker Böhm
 * @copyright Copyright (c) 2026 Volker Böhm
 */

#include <catch2/catch_test_macros.hpp>

#include "../../game-manager/game-state.h"
#include "../../opening/pgn-io.h"
#include "../../opening/pgn-save.h"

#include <sstream>
#include <string>

using namespace QaplaTester;

namespace {
    // Chess960 start position 0: bishops on a/b, king on f, rooks on e and h
    constexpr const char* START_0 = "bbqnnrkr/pppppppp/8/8/8/8/PPPPPPPP/BBQNNRKR w HFhf - 0 1";

    GameState stateFrom(const std::string& fen, bool chess960 = false) {
        GameState state;
        state.setChess960(chess960);
        REQUIRE(state.setFen(false, fen));
        return state;
    }
}

TEST_CASE("Chess960 positions are read from Shredder-FEN and X-FEN", "[unit][chess960]") {
    SECTION("Shredder-FEN is written back as X-FEN") {
        auto state = stateFrom(START_0);
        REQUIRE(state.isChess960());
        REQUIRE(state.getFen() == "bbqnnrkr/pppppppp/8/8/8/8/PPPPPPPP/BBQNNRKR w KQkq - 0 1");
    }

    SECTION("X-FEN names an inner rook by its file") {
        // Two rooks on the king side of white: h1 is the outermost, g1 has the right
        auto state = stateFrom("4k3/8/8/8/8/8/8/1R2K1RR w G - 0 1");
        REQUIRE(state.isChess960());
        REQUIRE(state.getFen() == "4k3/8/8/8/8/8/8/1R2K1RR w G - 0 1");
    }

    SECTION("A standard position stays standard chess") {
        auto state = stateFrom("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
        REQUIRE_FALSE(state.isChess960());
        REQUIRE(state.getFen() == "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    }

    SECTION("Shredder-FEN of the standard start position is standard chess") {
        auto state = stateFrom("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w HAha - 0 1");
        REQUIRE_FALSE(state.isChess960());
        REQUIRE(state.getFen() == "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    }

    SECTION("A standard position after a Chess960 position castles as standard chess") {
        // The start squares of the first position must not survive into the second
        GameState state;
        REQUIRE(state.setFen(false, START_0));
        REQUIRE(state.setFen(false, "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1"));
        REQUIRE_FALSE(state.isChess960());
        REQUIRE(state.stringToMove("e1c1", true).isCastleMove());
        REQUIRE(state.stringToMove("e1a1", true).isCastleMove());
        REQUIRE(state.stringToMove("e1g1", true).isCastleMove());
    }

    SECTION("A castling right without its rook is dropped") {
        auto state = stateFrom("4k3/8/8/8/8/8/8/4K2R w KQ - 0 1");
        REQUIRE(state.getFen() == "4k3/8/8/8/8/8/8/4K2R w K - 0 1");
    }
}

TEST_CASE("Chess960 castles are read and written as the king taking its own rook", "[unit][chess960]") {
    SECTION("The king takes its rook") {
        // king f1, rook h1: king to g1, rook to f1
        auto state = stateFrom("4k3/8/8/8/8/8/8/5K1R w H - 0 1");
        const auto castle = state.stringToMove("f1h1", true);
        REQUIRE(castle.isCastleMove());
        REQUIRE(state.moveToLan(castle) == "f1h1");
        REQUIRE(state.moveToSan(castle) == "O-O");
        state.doMove(castle);
        REQUIRE(state.getFen() == "4k3/8/8/8/8/8/8/5RK1 b - - 1 1");
    }

    SECTION("The king on its target castles without moving") {
        auto state = stateFrom("4k3/8/8/8/8/8/8/6KR w H - 0 1");
        const auto castle = state.stringToMove("g1h1", true);
        REQUIRE(castle.isCastleMove());
        state.doMove(castle);
        REQUIRE(state.getFen() == "4k3/8/8/8/8/8/8/5RK1 b - - 1 1");
        state.undoMove();
        REQUIRE(state.getFen() == "4k3/8/8/8/8/8/8/6KR w K - 0 1");
    }

    SECTION("O-O and O-O-O find the castle whatever file the king starts on") {
        auto state = stateFrom("1r4kr/8/8/8/8/8/8/1R4KR w HBhb - 0 1");
        REQUIRE(state.stringToMove("O-O", false).isCastleMove());
        const auto queenSide = state.stringToMove("O-O-O", false);
        REQUIRE(queenSide.isCastleMove());
        REQUIRE(state.moveToLan(queenSide) == "g1b1");
    }

    SECTION("In Chess960 a king move to g1 is no castle") {
        // king e1, rook h1 in a Chess960 game: e1g1 is no move, the castle is e1h1
        auto state = stateFrom("4k3/8/8/8/8/8/8/4K2R w K - 0 1", true);
        REQUIRE(state.stringToMove("e1g1", true).isEmpty());
        REQUIRE(state.stringToMove("e1h1", true).isCastleMove());
    }

    SECTION("In standard chess the castle stays e1g1") {
        auto state = stateFrom("4k3/8/8/8/8/8/8/4K2R w K - 0 1");
        const auto castle = state.stringToMove("e1g1", true);
        REQUIRE(castle.isCastleMove());
        REQUIRE(state.moveToLan(castle) == "e1g1");
    }

    SECTION("A rook shielding the king's target forbids the castle") {
        // rook b1 shields c1 from the queen on a1
        auto state = stateFrom("4k3/8/8/8/8/8/8/qRK5 w B - 0 1");
        REQUIRE(state.stringToMove("c1b1", true).isEmpty());
    }

    SECTION("A castle checking through the vacated king square is a check") {
        auto state = stateFrom("8/8/8/8/8/8/8/k1K4R w H - 0 1");
        const auto castle = state.stringToMove("c1h1", true);
        REQUIRE(castle.isCastleMove());
        REQUIRE(state.moveToSan(castle) == "O-O+");
    }
}

TEST_CASE("A Chess960 game carries the Variant tag in its PGN", "[unit][chess960][pgn]") {
    GameRecord opening;
    opening.setStartPosition(false, START_0, true, 0);
    opening.setChess960(true);
    GameState state;
    GameRecord game = state.setFromGameRecordAndCopy(opening);
    REQUIRE(game.isChess960());

    PgnSave writer;
    writer.setOptions({ .file = {}, .onlyFinishedGames = false, .minimalTags = true });
    std::ostringstream out;
    writer.saveGameToStream(out, game);
    INFO("written: " << out.str());
    REQUIRE(out.str().find("[Variant \"chess960\"]") != std::string::npos);
    REQUIRE(out.str().find("[FEN \"bbqnnrkr/pppppppp/8/8/8/8/PPPPPPPP/BBQNNRKR w KQkq - 0 1\"]") != std::string::npos);

    const auto again = PgnIO::parseGame(out.str());
    REQUIRE(again.isChess960());

    SECTION("Other names of the variant are read as Chess960") {
        const auto frc = PgnIO::parseGame("[White \"a\"]\n[Black \"b\"]\n[Variant \"Fischer Random\"]\n\n*\n");
        REQUIRE(frc.isChess960());
        const auto standard = PgnIO::parseGame("[White \"a\"]\n[Black \"b\"]\n[Variant \"Standard\"]\n\n*\n");
        REQUIRE_FALSE(standard.isChess960());
    }
}
