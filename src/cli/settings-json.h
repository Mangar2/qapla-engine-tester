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

#include "settings-manager.h"
#include "../base-elements/ini-file.h"
#include "../base-elements/qapla-json.h"

#include <optional>
#include <string>
#include <vector>

/**
 * @file settings-json.h
 * @brief Settings as JSON, derived from the definitions in settings-definitions.cpp.
 *
 * A JSON interface that sets up a run -- the MCP server, the remote control of the GUI -- names
 * the groups and global settings it offers, and everything else follows from the registered
 * definitions: the JSON Schema with types, descriptions and defaults, the conversion of the
 * arguments into the sections the CLI reads, the check of those sections, and the conversion
 * back for a report. A key added to a group in settings-definitions.cpp therefore appears in
 * every interface that offers its group, without a change to the interface.
 *
 * Names on the JSON side:
 * - A global setting keeps its name: "concurrency".
 * - A key of a group that occurs once is "<group>_<key>": "tournament_games". A freely named key,
 *   defined as "<prefix>.[name]", is "<group>_<prefix>_<Name>": "each_option_Hash".
 * - A group that may occur several times is an array of objects named after the group:
 *   "engine": [{"conf": "Stockfish", "tc": "10+0.1", "option_Hash": 128}]. Inside an object a
 *   key keeps its name; a freely named key is "<prefix>_<Name>", "<prefix>.<Name>" is read too.
 */
namespace QaplaTester::Settings {

/**
 * @brief The settings a JSON interface offers.
 */
struct JsonScope {
    std::vector<std::string> globals{};   ///< Global settings, e.g. "concurrency".
    std::vector<std::string> groups{};    ///< Groups, e.g. "tournament", "engine".

    /**
     * @brief Names left out although their group is offered, e.g. "tournament_file".
     *
     * Written as on the JSON side for a group that occurs once. For a group that occurs several
     * times "<group>_<key>" leaves the key out of its objects.
     */
    std::vector<std::string> excluded{};
};

/**
 * @brief The JSON Schema type of a value type: "boolean", "integer", "number" or "string".
 */
[[nodiscard]] std::string jsonSchemaType(ValueType type);

/**
 * @brief Converts a JSON value into a setting value of the given type.
 * @param name The parameter's name, for the error message.
 * @param type The type the definition asks for.
 * @param value The JSON value.
 * @return The typed value.
 * @throws AppError (invalid parameters) if the JSON value does not have that type.
 */
[[nodiscard]] Value jsonToSettingValue(const std::string& name, ValueType type,
    const Json::JsonValue& value);

/**
 * @brief Writes a setting value the way a section holds it. A whole number held as double is
 * written without decimals.
 */
[[nodiscard]] std::string settingValueToString(const Value& value);

/**
 * @brief The schema of one parameter: its type and its description, with the default appended.
 */
[[nodiscard]] Json::JsonValue schemaProperty(const std::string& type, const std::string& description,
    const std::optional<Value>& defaultValue);

/**
 * @brief Adds the schema of a group's keys to a schema's "properties".
 *
 * A group that occurs once adds one property per key, "<group>_<key>". A group that occurs
 * several times adds one array property named after the group. Hidden keys, "id" and freely
 * named keys ("<prefix>.[name]") are left out; see createScopeSchema() for the latter.
 *
 * @param groupName The group.
 * @param properties The "properties" object to add to.
 * @param excluded Names to leave out, see JsonScope::excluded.
 */
void addGroupSchema(const std::string& groupName, Json::JsonValue& properties,
    const std::vector<std::string>& excluded = {});

/**
 * @brief The complete input schema of a scope.
 *
 * Holds every global setting and every group key of the scope. Freely named keys are described
 * by "patternProperties", so that "each_option_Hash" is part of the schema although no option
 * name is known in advance. Nothing else is allowed ("additionalProperties": false).
 */
[[nodiscard]] Json::JsonValue createScopeSchema(const JsonScope& scope);

/**
 * @brief Converts JSON arguments into sections and global parameters.
 *
 * Strict: a name the scope does not offer and a value of the wrong type are refused. Every
 * section gets the given id. The values are checked for their JSON type only; parseScope() checks
 * them against their definitions.
 *
 * @param scope The settings offered.
 * @param arguments The arguments, one per name as described in the file comment.
 * @param id The id of the sections.
 * @return The sections, one per group that occurs once and is named, one per object of a group
 *         that occurs several times, and the global parameters.
 * @throws AppError (invalid parameters) naming the first argument that is refused.
 */
[[nodiscard]] QaplaHelpers::ConfigData jsonToConfigData(const JsonScope& scope,
    const Json::JsonValue::Object& arguments, const std::string& id);

/**
 * @brief Converts sections and global parameters back into JSON, with the names and value types
 * jsonToConfigData() reads.
 *
 * Only what the scope offers is written. Keys without a definition -- what a program keeps in
 * the same sections for itself -- are left out.
 *
 * @param scope The settings offered.
 * @param data The sections and global parameters.
 * @param id The id of the sections to read.
 * @return A JSON object.
 */
[[nodiscard]] Json::JsonValue configDataToJson(const JsonScope& scope,
    const QaplaHelpers::ConfigData& data, const std::string& id);

/**
 * @brief Checks sections against the definitions the way the CLI reads them.
 *
 * Parses the scope's sections and global parameters into a settings manager of their own --
 * the one of the running program is not touched -- and completes them with the defaults.
 * Sections of other groups in the same data are ignored.
 *
 * @param scope The settings offered.
 * @param data The sections and global parameters to check.
 * @param id The id of the sections to check.
 * @return The manager holding them, for the *ConfigFile::fromManager() factories.
 * @throws AppError (invalid parameters) naming what does not fit.
 */
[[nodiscard]] Manager parseScope(const JsonScope& scope, const QaplaHelpers::ConfigData& data,
    const std::string& id);

} // namespace QaplaTester::Settings
