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
#include "uci-option-check.h"

#include "../base-elements/string-helper.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <format>
#include <optional>
#include <set>
#include <sstream>
#include <string_view>

namespace QaplaTester {

namespace {

using Severity = UciOptionFinding::Severity;
using QaplaHelpers::to_lowercase;

/**
 * @brief An option whose meaning, and so its type, is fixed by the protocol.
 */
struct FixedOption {
    std::string_view name;
    std::string_view type;
    std::string_view defaultValue; // empty: the protocol names none
};

constexpr std::array<FixedOption, 16> fixedOptions = { {
    { "Hash", "spin", "" },
    { "NalimovPath", "string", "" },
    { "NalimovCache", "spin", "" },
    { "Ponder", "check", "" },
    { "OwnBook", "check", "" },
    { "MultiPV", "spin", "1" },
    { "UCI_ShowCurrLine", "check", "false" },
    { "UCI_ShowRefutations", "check", "false" },
    { "UCI_LimitStrength", "check", "false" },
    { "UCI_Elo", "spin", "" },
    { "UCI_AnalyseMode", "check", "" },
    { "UCI_Opponent", "string", "" },
    { "UCI_EngineAbout", "string", "" },
    { "UCI_ShredderbasesPath", "string", "" },
    { "UCI_SetPositionValue", "string", "" },
    { "UCI_Chess960", "check", "false" }
} };

/**
 * @brief The fields of one option line as they were sent.
 */
struct DeclaredOption {
    std::string name;
    std::string type;
    std::vector<std::string> defaults;
    std::vector<std::string> mins;
    std::vector<std::string> maxs;
    std::vector<std::string> vars;
    std::string unexpected; // text that belongs to no field
};

void appendToken(std::string& text, const std::string& token) {
    if (!text.empty()) {
        text += ' ';
    }
    text += token;
}

/**
 * @brief Splits "option name <id> type <t> ..." into its fields.
 *
 * The name ends at "type". The default of a string is the rest of the line: it is free text and
 * may contain the words that name the fields.
 */
[[nodiscard]] DeclaredOption splitLine(const std::string& line) {
    DeclaredOption option;
    std::istringstream stream(line);
    std::string token;
    stream >> token; // "option"
    if (!(stream >> token) || token != "name") {
        option.unexpected = token == "option" ? "" : token;
        return option;
    }
    while (stream >> token && token != "type") {
        appendToken(option.name, token);
    }
    stream >> option.type;

    std::string* field = &option.unexpected;
    while (stream >> token) {
        std::vector<std::string>* target = nullptr;
        if (token == "default") { target = &option.defaults; }
        else if (token == "min") { target = &option.mins; }
        else if (token == "max") { target = &option.maxs; }
        else if (token == "var") { target = &option.vars; }

        if (target == nullptr) {
            appendToken(*field, token);
            continue;
        }
        field = &target->emplace_back();
        if (token == "default" && option.type == "string") {
            std::getline(stream >> std::ws, *field);
            break;
        }
    }
    return option;
}

[[nodiscard]] std::optional<int64_t> toInteger(const std::string& text) {
    int64_t value = 0;
    const auto* end = text.data() + text.size();
    const auto [position, error] = std::from_chars(text.data(), end, value);
    if (text.empty() || error != std::errc() || position != end) {
        return std::nullopt;
    }
    return value;
}

/**
 * @brief Checks one option line and collects what it finds.
 */
class LineCheck {
public:
    LineCheck(const std::string& line, std::vector<UciOptionFinding>& findings)
        : line_(line), option_(splitLine(line)), findings_(findings) {}

    /**
     * @brief Runs all checks of the line.
     * @return The option, for the checks across all options.
     */
    const DeclaredOption& run() {
        if (option_.name.empty()) {
            violation("the line does not start with \"option name <id>\"");
            return option_;
        }
        checkName();
        if (option_.type.empty()) {
            violation("the type is missing");
            return option_;
        }
        if (!option_.unexpected.empty()) {
            violation(std::format("unexpected text \"{}\" after the type", option_.unexpected));
        }
        checkRepeated("default", option_.defaults);
        checkRepeated("min", option_.mins);
        checkRepeated("max", option_.maxs);

        if (option_.type == "check") { checkCheck(); }
        else if (option_.type == "spin") { checkSpin(); }
        else if (option_.type == "combo") { checkCombo(); }
        else if (option_.type == "button") { checkButton(); }
        else if (option_.type == "string") { checkString(); }
        else {
            violation(std::format("\"{}\" is not a type of the protocol (check, spin, combo, button, string)",
                option_.type));
        }
        checkFixedOption();
        return option_;
    }

private:
    void add(Severity severity, const std::string& text) {
        const auto subject = option_.name.empty() ? std::string("Option") : "Option \"" + option_.name + "\"";
        findings_.push_back({ .severity = severity, .text = std::format("{}: {} [{}]", subject, text, line_) });
    }
    void violation(const std::string& text) { add(Severity::Violation, text); }
    void note(const std::string& text) { add(Severity::Note, text); }

    void checkName() {
        std::istringstream words(option_.name);
        std::string word;
        while (words >> word) {
            const auto lower = to_lowercase(word);
            if (lower == "name" || lower == "value") {
                note(std::format("the name contains the word \"{}\", which makes \"setoption\" ambiguous", word));
            }
        }
    }

    void checkRepeated(std::string_view field, const std::vector<std::string>& values) {
        if (values.size() > 1) {
            violation(std::format("\"{}\" is given {} times", field, values.size()));
        }
    }

    void checkNotAllowed(std::string_view field, const std::vector<std::string>& values) {
        if (!values.empty()) {
            violation(std::format("type {} has no \"{}\"", option_.type, field));
        }
    }

    /**
     * @brief Notes a missing default. All examples of the protocol, which define the allowed
     *        combinations, have one, except for a button.
     * @return True if there is a default to look at.
     */
    bool hasDefault() {
        if (option_.defaults.empty()) {
            note("the default is missing");
            return false;
        }
        return true;
    }

    void checkCheck() {
        checkNotAllowed("min", option_.mins);
        checkNotAllowed("max", option_.maxs);
        checkNotAllowed("var", option_.vars);
        if (hasDefault() && option_.defaults.front() != "true" && option_.defaults.front() != "false") {
            violation(std::format("the default \"{}\" is neither true nor false", option_.defaults.front()));
        }
    }

    [[nodiscard]] std::optional<int64_t> integerOf(std::string_view field, const std::vector<std::string>& values) {
        if (values.empty()) {
            return std::nullopt;
        }
        const auto value = toInteger(values.front());
        if (!value) {
            violation(std::format("{} \"{}\" is not an integer", field, values.front()));
        }
        return value;
    }

    void checkSpin() {
        checkNotAllowed("var", option_.vars);
        if (option_.mins.empty()) { violation("min is missing"); }
        if (option_.maxs.empty()) { violation("max is missing"); }
        const auto min = integerOf("min", option_.mins);
        const auto max = integerOf("max", option_.maxs);
        const auto value = hasDefault() ? integerOf("the default", option_.defaults) : std::nullopt;
        if (min && max && *min > *max) {
            violation(std::format("min {} is greater than max {}", *min, *max));
        } else if (value && ((min && *value < *min) || (max && *value > *max))) {
            violation(std::format("the default {} is outside of min and max", *value));
        }
    }

    void checkCombo() {
        checkNotAllowed("min", option_.mins);
        checkNotAllowed("max", option_.maxs);
        std::set<std::string> values;
        for (const auto& value : option_.vars) {
            if (value.empty()) {
                violation("a \"var\" has no value");
            } else if (!values.insert(to_lowercase(value)).second) {
                note(std::format("the value \"{}\" is given twice", value));
            }
        }
        if (option_.vars.empty()) {
            violation("there is no \"var\", so no value to choose");
        }
        if (hasDefault() && !option_.vars.empty() && !values.contains(to_lowercase(option_.defaults.front()))) {
            violation(std::format("the default \"{}\" is none of the values given by \"var\"", option_.defaults.front()));
        }
    }

    void checkButton() {
        checkNotAllowed("default", option_.defaults);
        checkNotAllowed("min", option_.mins);
        checkNotAllowed("max", option_.maxs);
        checkNotAllowed("var", option_.vars);
    }

    void checkString() {
        checkNotAllowed("min", option_.mins);
        checkNotAllowed("max", option_.maxs);
        checkNotAllowed("var", option_.vars);
        if (hasDefault() && option_.defaults.front().empty()) {
            note("an empty default is written as \"<empty>\"");
        }
    }

    void checkFixedOption() {
        const auto name = to_lowercase(option_.name);
        const auto* const fixed = std::ranges::find_if(fixedOptions,
            [&](const FixedOption& candidate) { return to_lowercase(std::string(candidate.name)) == name; });
        if (fixed == fixedOptions.end()) {
            return;
        }
        if (option_.name != fixed->name) {
            note(std::format("the protocol spells the name \"{}\"", fixed->name));
        }
        if (option_.type != fixed->type) {
            violation(std::format("the protocol defines {} as type {}, not {}", fixed->name, fixed->type, option_.type));
        } else if (!fixed->defaultValue.empty() && !option_.defaults.empty()
            && option_.defaults.front() != fixed->defaultValue) {
            note(std::format("the default of {} should be {}", fixed->name, fixed->defaultValue));
        }
    }

    const std::string& line_;
    DeclaredOption option_;
    std::vector<UciOptionFinding>& findings_;
};

} // anonymous namespace

std::vector<UciOptionFinding> checkUciOptions(const std::vector<std::string>& lines) {
    std::vector<UciOptionFinding> findings;
    std::set<std::string> names;
    for (const auto& line : lines) {
        const auto option = LineCheck(line, findings).run();
        if (!option.name.empty() && !names.insert(to_lowercase(option.name)).second) {
            findings.push_back({ .severity = Severity::Violation,
                .text = std::format("Option \"{}\": declared more than once [{}]", option.name, line) });
        }
    }

    if (!names.contains("hash")) {
        findings.push_back({ .severity = Severity::Note,
            .text = "Option \"Hash\" is missing; the protocol asks every engine to support it" });
    }
    if (names.contains("uci_limitstrength") != names.contains("uci_elo")) {
        findings.push_back({ .severity = Severity::Note,
            .text = "UCI_LimitStrength and UCI_Elo belong together, but only one of them is declared" });
    }
    return findings;
}

} // namespace QaplaTester
