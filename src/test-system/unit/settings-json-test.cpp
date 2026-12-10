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

#include <catch2/catch_test_macros.hpp>

#include "../../cli/settings-json.h"
#include "../../cli/settings-definitions.h"
#include "../../base-elements/app-error.h"
#include "../../tournament/tournament-config.h"

#include <algorithm>
#include <string>

using QaplaTester::AppError;
using QaplaTester::Json::JsonValue;
namespace Settings = QaplaTester::Settings;

namespace {

void registerSettingsOnce() {
    static bool registered = []() {
        Settings::initSettings();
        return true;
    }();
    (void)registered;
}

/**
 * @brief The settings of a tournament, as the remote control of the GUI offers them.
 */
[[nodiscard]] Settings::JsonScope tournamentScope() {
    return Settings::JsonScope{
        .globals = {"concurrency"},
        .groups = {"tournament", "openings", "pgnoutput", "draw", "resign", "each", "engine"},
        .excluded = {"tournament_file", "tournament_append"}};
}

[[nodiscard]] bool isExcluded(const Settings::JsonScope& scope, const std::string& name) {
    return std::ranges::find(scope.excluded, name) != scope.excluded.end();
}

/**
 * @brief Whether a key of a group is offered: neither internal, nor the id, nor freely named.
 */
[[nodiscard]] bool isOfferedKey(const std::string& key, const Settings::ParameterDefinition& definition) {
    return !definition.isInternal && key != "id" && key.find('[') == std::string::npos;
}

/**
 * @brief A value of the given type that differs from most defaults.
 */
[[nodiscard]] JsonValue sampleValue(Settings::ValueType type) {
    switch (type) {
        case Settings::ValueType::Bool: return JsonValue{true};
        case Settings::ValueType::Int:
        case Settings::ValueType::UInt: return JsonValue{3.0};
        case Settings::ValueType::Float: return JsonValue{0.5};
        default: return JsonValue{"sample"};
    }
}

[[nodiscard]] const Settings::GroupDefinition& group(const std::string& name) {
    return Settings::Manager::instance().getGroupDefinitions().at(name);
}

/**
 * @brief Arguments naming every key the scope offers, each with a sample value.
 */
[[nodiscard]] JsonValue allArguments(const Settings::JsonScope& scope) {
    auto arguments = JsonValue::object();
    for (const auto& groupName : scope.groups) {
        const auto& definition = group(groupName);
        auto item = JsonValue::object();
        for (const auto& [key, keyDefinition] : definition.keys) {
            if (!isOfferedKey(key, keyDefinition) || isExcluded(scope, groupName + "_" + key)) {
                continue;
            }
            if (definition.unique) {
                arguments[groupName + "_" + key] = sampleValue(keyDefinition.type);
            } else {
                item[key] = sampleValue(keyDefinition.type);
            }
        }
        if (!definition.unique) {
            arguments[groupName] = JsonValue::array();
            arguments[groupName].push_back(item);
        }
    }
    arguments["concurrency"] = JsonValue{4.0};
    return arguments;
}

} // namespace

TEST_CASE("settings_json_schema_offers_every_key_of_the_scope", "[settings-json]") {
    registerSettingsOnce();
    const auto scope = tournamentScope();
    const auto schema = Settings::createScopeSchema(scope);
    const auto& properties = schema.at("properties");

    CHECK(properties.contains("concurrency"));
    for (const auto& groupName : scope.groups) {
        const auto& definition = group(groupName);
        for (const auto& [key, keyDefinition] : definition.keys) {
            const auto name = groupName + "_" + key;
            if (!isOfferedKey(key, keyDefinition) || isExcluded(scope, name)) {
                continue;
            }
            INFO(name);
            const auto& property = definition.unique
                ? properties.at(name)
                : properties.at(groupName).at("items").at("properties").at(key);
            CHECK(property.at("type").as_string() == Settings::jsonSchemaType(keyDefinition.type));
            CHECK_FALSE(property.at("description").as_string().empty());
        }
    }
    CHECK_FALSE(properties.contains("tournament_file"));
    CHECK_FALSE(properties.contains("tournament_append"));
    // Hidden only keeps a key out of the help text; internal keeps it out of every interface.
    CHECK(properties.contains("draw_active"));
    CHECK(properties.contains("resign_active"));
    const auto& engineKeys = properties.at("engine").at("items").at("properties");
    CHECK(engineKeys.contains("whitepov"));
    CHECK(engineKeys.contains("author"));
    CHECK_FALSE(engineKeys.contains("selected"));
    CHECK_FALSE(engineKeys.contains("originalname"));
    CHECK_FALSE(engineKeys.contains("id"));
    CHECK(schema.at("patternProperties").contains("^each_option_.+$"));
    CHECK(properties.at("engine").at("items").at("patternProperties").contains("^option_.+$"));
    CHECK_FALSE(schema.at("additionalProperties").as_boolean());
}

TEST_CASE("settings_json_every_key_comes_back_as_it_was_given", "[settings-json]") {
    registerSettingsOnce();
    const auto scope = tournamentScope();
    const auto arguments = allArguments(scope);

    const auto data = Settings::jsonToConfigData(scope, arguments.as_object(), "tournament");
    const auto back = Settings::configDataToJson(scope, data, "tournament");

    CHECK(back.stringify() == arguments.stringify());
}

TEST_CASE("settings_json_freely_named_keys_are_engine_options", "[settings-json]") {
    registerSettingsOnce();
    const auto scope = tournamentScope();
    auto arguments = JsonValue::object();
    arguments["each_option_Hash"] = JsonValue{128.0};
    arguments["engine"] = JsonValue::array();
    auto engine = JsonValue::object();
    engine["conf"] = JsonValue{"Qapla"};
    engine["option_Threads"] = JsonValue{2.0};
    engine["option.SyzygyPath"] = JsonValue{"/tb"};
    arguments["engine"].push_back(engine);

    const auto data = Settings::jsonToConfigData(scope, arguments.as_object(), "tournament");

    const auto each = data.getSectionList("each", "tournament");
    REQUIRE(each.has_value());
    REQUIRE(each->size() == 1U);
    CHECK(each->front().getValue("option.Hash") == "128");
    const auto engines = data.getSectionList("engine", "tournament");
    REQUIRE(engines.has_value());
    REQUIRE(engines->size() == 1U);
    CHECK(engines->front().getValue("option.Threads") == "2");
    CHECK(engines->front().getValue("option.SyzygyPath") == "/tb");

    const auto back = Settings::configDataToJson(scope, data, "tournament");
    CHECK(back.at("each_option_Hash").as_string() == "128");
    CHECK(back.at("engine").at(0U).at("option_SyzygyPath").as_string() == "/tb");
}

TEST_CASE("settings_json_refuses_what_the_scope_does_not_offer", "[settings-json]") {
    registerSettingsOnce();
    const auto scope = tournamentScope();
    const auto refused = [&](const std::string& name, const JsonValue& value) {
        auto arguments = JsonValue::object();
        arguments[name] = value;
        CHECK_THROWS_AS(Settings::jsonToConfigData(scope, arguments.as_object(), "tournament"), AppError);
    };

    refused("tournament_gamez", JsonValue{2.0});
    refused("sprt_alpha", JsonValue{0.05});
    refused("tournament_file", JsonValue{"x.qtour"});
    refused("tournament_games", JsonValue{"two"});
    refused("pgnoutput_clock", JsonValue{1.0});
    refused("engine", JsonValue{"Qapla"});

    for (const auto* key : {"speed", "selected", "originalName"}) {
        INFO(key);
        auto engine = JsonValue::object();
        engine[key] = JsonValue{"fast"};
        auto engines = JsonValue::array();
        engines.push_back(engine);
        refused("engine", engines);
    }
}

TEST_CASE("settings_json_parse_checks_against_the_definitions_without_touching_the_program", "[settings-json]") {
    registerSettingsOnce();
    const auto scope = tournamentScope();
    const auto before = Settings::Manager::instance().getGroupInstance("tournament").has_value();

    auto arguments = JsonValue::object();
    arguments["tournament_type"] = JsonValue{"round-robin"};
    arguments["tournament_games"] = JsonValue{7.0};
    auto manager = Settings::parseScope(scope,
        Settings::jsonToConfigData(scope, arguments.as_object(), "tournament"), "tournament");
    CHECK(QaplaTester::TournamentConfigFile::fromManager(manager, "tournament").games == 7U);
    CHECK(Settings::Manager::instance().getGroupInstance("tournament").has_value() == before);

    auto missingBook = JsonValue::object();
    missingBook["tournament_type"] = JsonValue{"round-robin"};
    missingBook["openings_file"] = JsonValue{"this-book-does-not-exist.epd"};
    CHECK_THROWS(Settings::parseScope(scope,
        Settings::jsonToConfigData(scope, missingBook.as_object(), "tournament"), "tournament"));
}
