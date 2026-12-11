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

#include <initializer_list>
#include <string>

using namespace QaplaTester;

namespace {

    GameState stateFrom(const std::string& fen) {
        GameState state;
        REQUIRE(state.setFen(false, fen));
        return state;
    }

    void play(GameState& state, std::initializer_list<const char*> moves) {
        for (const auto* moveText : moves) {
            const auto move = state.stringToMove(moveText, true);
            REQUIRE_FALSE(move.isEmpty());
            state.doMove(move);
        }
    }

    GameEndCause causeOf(GameState& state) {
        return std::get<0>(state.getGameResult());
    }

}

TEST_CASE("Bare kings are a draw by insufficient material", "[unit][game-state][draw]") {
    SECTION("set up as such") {
        auto state = stateFrom("8/8/4k3/8/8/8/8/4K3 w - - 0 1");
        REQUIRE(causeOf(state) == GameEndCause::DrawByInsufficientMaterial);
    }
    SECTION("reached by capturing the last piece") {
        auto state = stateFrom("8/8/4k3/8/8/8/4r3/4K3 w - - 0 1");
        REQUIRE(causeOf(state) == GameEndCause::Ongoing);
        play(state, { "e1e2" });
        REQUIRE(causeOf(state) == GameEndCause::DrawByInsufficientMaterial);
    }
}

TEST_CASE("One bishop each is a draw only on the same square colour", "[unit][game-state][draw]") {
    SECTION("both bishops on dark squares") {
        auto state = stateFrom("8/8/4k3/2b5/8/8/8/2B1K3 w - - 0 1");
        REQUIRE(causeOf(state) == GameEndCause::DrawByInsufficientMaterial);
    }
    SECTION("both bishops on light squares") {
        auto state = stateFrom("8/8/4k3/3b4/8/8/8/3BK3 w - - 0 1");
        REQUIRE(causeOf(state) == GameEndCause::DrawByInsufficientMaterial);
    }
    SECTION("bishops on opposite colours") {
        auto state = stateFrom("8/8/4k3/2b5/8/8/8/3BK3 w - - 0 1");
        REQUIRE(causeOf(state) == GameEndCause::Ongoing);
    }
}

TEST_CASE("Threefold repetition counts the position right after a pawn move", "[unit][game-state][draw]") {
    auto state = stateFrom("4k1n1/8/8/8/8/8/4P3/4K1N1 w - - 0 1");
    // e2e3 is irreversible: the position after it is the first occurrence
    play(state, { "e2e3" });
    play(state, { "g8f6", "g1f3", "f6g8", "f3g1" });
    REQUIRE(causeOf(state) == GameEndCause::Ongoing);  // second occurrence
    play(state, { "g8f6", "g1f3", "f6g8" });
    REQUIRE(causeOf(state) == GameEndCause::Ongoing);
    play(state, { "f3g1" });
    REQUIRE(causeOf(state) == GameEndCause::DrawByRepetition);  // third occurrence
}

TEST_CASE("Threefold repetition counts the start position of a game", "[unit][game-state][draw]") {
    auto state = stateFrom("4k1n1/8/8/8/8/8/8/4K1N1 w - - 0 1");
    play(state, { "g1f3", "g8f6", "f3g1", "f6g8" });
    REQUIRE(causeOf(state) == GameEndCause::Ongoing);  // second occurrence
    play(state, { "g1f3", "g8f6", "f3g1" });
    REQUIRE(causeOf(state) == GameEndCause::Ongoing);
    play(state, { "f6g8" });
    REQUIRE(causeOf(state) == GameEndCause::DrawByRepetition);  // third occurrence
}
