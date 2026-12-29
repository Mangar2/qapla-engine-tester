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

#include "../../engine-tester/uci-option-check.h"

#include <string>
#include <vector>

using namespace QaplaTester;

namespace {

const std::string HASH = "option name Hash type spin default 16 min 1 max 1024";

/**
 * @brief Checks one line beside a correct Hash and returns "V:" or "N:" plus text per finding.
 */
std::vector<std::string> check(const std::string& line) {
    std::vector<std::string> texts;
    for (const auto& finding : checkUciOptions({ HASH, line })) {
        texts.push_back((finding.severity == UciOptionFinding::Severity::Violation ? "V:" : "N:") + finding.text);
    }
    return texts;
}

/**
 * @brief True if the line has exactly one finding, of this severity and containing this text.
 */
bool only(const std::string& line, const std::string& severity, const std::string& text) {
    const auto texts = check(line);
    for (const auto& found : texts) {
        UNSCOPED_INFO(found);
    }
    return texts.size() == 1 && texts[0].starts_with(severity) && texts[0].find(text) != std::string::npos;
}

} // namespace

TEST_CASE("UCI options: the examples of the protocol are correct", "[unit][uci-option-check]") {
    const std::vector<std::string> lines = {
        HASH,
        "option name Nullmove type check default true",
        "option name Selectivity type spin default 2 min 0 max 4",
        "option name Style type combo default Normal var Solid var Normal var Risky",
        "option name NalimovPath type string default c:\\",
        "option name Clear Hash type button",
        "option name NalimovCache type spin default 1 min 1 max 32",
        "option name Ponder type check default true",
        "option name MultiPV type spin min 1 max 99 default 1",
        "option name UCI_LimitStrength type check default false",
        "option name UCI_Elo type spin default 1300 min 1100 max 2500",
        "option name UCI_Chess960 type check default false",
        "option name UCI_SetPositionValue type string default <empty>",
        "option name UCI_EngineAbout type string default A name with min 1 max 2 and type var",
        "option name Contempt type spin default -5 min -100 max 100",
        "option name Log Filename type string default <empty>",
    };
    for (const auto& finding : checkUciOptions(lines)) {
        FAIL_CHECK(finding.text);
    }
}

TEST_CASE("UCI options: violations are found", "[unit][uci-option-check]") {
    CHECK(only("option Threads type spin default 1 min 1 max 2", "V:", "does not start with"));
    CHECK(only("option name type check default true", "V:", "does not start with"));
    CHECK(only("option name Foo", "V:", "type is missing"));
    CHECK(only("option name Foo type Check default true", "V:", "not a type of the protocol"));
    CHECK(only("option name Foo type slider default 1 min 0 max 2", "V:", "not a type of the protocol"));
    CHECK(only("option name Foo type check on default true", "V:", "unexpected text \"on\""));
    CHECK(only("option name Foo type check default 1", "V:", "neither true nor false"));
    CHECK(only("option name Foo type check default false min 0", "V:", "has no \"min\""));
    CHECK(only("option name Foo type spin default 1 max 2", "V:", "min is missing"));
    CHECK(only("option name Foo type spin default 1 min 0", "V:", "max is missing"));
    CHECK(only("option name Foo type spin default 1.5 min 0 max 2", "V:", "not an integer"));
    CHECK(only("option name Foo type spin default 9 min 0 max 2", "V:", "outside of min and max"));
    CHECK(only("option name Foo type spin default 1 min 2 max 0", "V:", "greater than max"));
    CHECK(only("option name Foo type spin default 1 default 2 min 0 max 3", "V:", "given 2 times"));
    CHECK(only("option name Foo type combo default a", "V:", "no value to choose"));
    CHECK(only("option name Foo type combo default c var a var b", "V:", "none of the values"));
    CHECK(only("option name Foo type button default x", "V:", "has no \"default\""));
    CHECK(only("option name Foo type string min 1 default x", "V:", "has no \"min\""));
    CHECK(only("option name Hash type spin default 16 min 1 max 1024", "V:", "declared more than once"));
}

TEST_CASE("UCI options: options the protocol defines need its type", "[unit][uci-option-check]") {
    CHECK(only("option name Ponder type spin default 0 min 0 max 1", "V:", "defines Ponder as type check, not spin"));
    CHECK(only("option name MultiPV type string default 1", "V:", "defines MultiPV as type spin"));
    CHECK(only("option name NalimovPath type check default false", "V:", "as type string"));
    CHECK(only("option name MultiPV type spin default 3 min 1 max 9", "N:", "should be 1"));
    CHECK(only("option name UCI_Chess960 type check default true", "N:", "should be false"));
}

TEST_CASE("UCI options: recommendations are notes", "[unit][uci-option-check]") {
    CHECK(only("option name Ponder type check", "N:", "default is missing"));
    CHECK(only("option name ponder type check default false", "N:", "spells the name \"Ponder\""));
    CHECK(only("option name uci_chess960 type check default false", "N:", "spells the name \"UCI_Chess960\""));
    CHECK(check("option name ponder type check").size() == 2); // as reported for Qapla 1.0
    CHECK(only("option name Path type string default ", "N:", "<empty>"));
    CHECK(only("option name draw value type spin default 0 min 0 max 9", "N:", "ambiguous"));
    CHECK(only("option name Foo type combo default a var a var A", "N:", "given twice"));
    CHECK(only("option name UCI_Elo type spin default 1300 min 1100 max 2500", "N:", "belong together"));
    const auto noOptions = checkUciOptions({});
    REQUIRE(noOptions.size() == 1);
    CHECK(noOptions[0].severity == UciOptionFinding::Severity::Note);
}
