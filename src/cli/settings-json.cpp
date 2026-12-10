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

#include "settings-json.h"

#include "../base-elements/app-error.h"
#include "../base-elements/string-helper.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <format>
#include <map>
#include <string_view>
#include <system_error>

namespace QaplaTester::Settings {

namespace {

    constexpr std::string_view NAME_PLACEHOLDER = "[name]";

    /**
     * @brief A key of a group as it was found: the spelling a section holds and its definition.
     */
    struct ResolvedKey {
        std::string key;                    ///< As in a section: "games", "option.Hash".
        const ParameterDefinition* definition = nullptr;
        bool freelyNamed = false;           ///< Defined as "<prefix>.[name]".
        std::string prefix{};               ///< For a freely named key: "option".
        std::string freeName{};             ///< For a freely named key: "Hash".
    };

    [[nodiscard]] bool contains(const std::vector<std::string>& list, const std::string& value) {
        return std::ranges::find(list, value) != list.end();
    }

    /**
     * @brief Finds a key of a group. A freely named key is found by "<prefix>.<Name>" and by
     * "<prefix>_<Name>"; its name keeps its case, everything else is compared in lower case.
     */
    [[nodiscard]] std::optional<ResolvedKey> resolveKey(const GroupDefinition& group,
        const std::string& name) {
        const auto lower = QaplaHelpers::to_lowercase(name);
        if (const auto it = group.keys.find(lower); it != group.keys.end()) {
            if (lower.find('[') != std::string::npos) {
                return std::nullopt;
            }
            return ResolvedKey{.key = lower, .definition = &it->second};
        }
        for (const auto& [key, definition] : group.keys) {
            if (!key.ends_with(NAME_PLACEHOLDER) || key.size() <= NAME_PLACEHOLDER.size() + 1) {
                continue;
            }
            // "option.[name]" -> "option"
            const auto prefix = key.substr(0, key.size() - NAME_PLACEHOLDER.size() - 1);
            for (const char separator : {'.', '_'}) {
                const auto spelled = prefix + separator;
                if (lower.size() > spelled.size() && lower.starts_with(spelled)) {
                    const auto freeName = name.substr(spelled.size());
                    return ResolvedKey{.key = prefix + "." + freeName, .definition = &definition,
                        .freelyNamed = true, .prefix = prefix, .freeName = freeName};
                }
            }
        }
        return std::nullopt;
    }

    /**
     * @brief The name of a key inside an object of a group that occurs several times, or of a
     * group that occurs once once the group name is put in front.
     */
    [[nodiscard]] std::string keyName(const ResolvedKey& resolved) {
        return resolved.freelyNamed ? resolved.prefix + "_" + resolved.freeName : resolved.key;
    }

    /**
     * @brief Whether a key is offered at all: neither internal nor the section's "id". A hidden
     * key is offered: hidden only keeps it out of the help text.
     */
    [[nodiscard]] bool isOffered(const ResolvedKey& resolved) {
        return !resolved.definition->isInternal && resolved.key != "id";
    }

    [[nodiscard]] const GroupDefinition& groupDefinition(const std::string& groupName) {
        const auto& groups = Manager::instance().getGroupDefinitions();
        const auto it = groups.find(QaplaHelpers::to_lowercase(groupName));
        if (it == groups.end()) {
            throw AppError::makeInvalidParameters(
                std::format("Settings group '{}' is not defined.", groupName));
        }
        return it->second;
    }

    [[nodiscard]] std::string descriptionOf(const std::string& description,
        const std::string& longDescription) {
        return longDescription.empty() ? description : longDescription;
    }

    [[nodiscard]] std::string formatDefaultValue(const std::optional<Value>& value) {
        if (!value.has_value()) {
            return "";
        }
        return std::visit([](auto&& arg) -> std::string {
            using T = std::decay_t<decltype(arg)>;
            if constexpr (std::is_same_v<T, std::string>) {
                return arg.empty() ? "" : std::format("(Default: '{}')", arg);
            } else if constexpr (std::is_same_v<T, bool>) {
                return std::format("(Default: {})", arg ? "true" : "false");
            } else {
                return std::format("(Default: {})", arg);
            }
        }, *value);
    }

    /**
     * @brief Converts the JSON value of a freely named key. Its definition holds no type of
     * the value -- an engine option may be a number, a switch or a text -- so every scalar is
     * taken and written the way a section holds it.
     */
    [[nodiscard]] std::string freelyNamedValueToString(const std::string& name,
        const Json::JsonValue& value) {
        if (value.is_string()) {
            return value.as_string();
        }
        if (value.is_boolean()) {
            return value.as_boolean() ? "true" : "false";
        }
        if (value.is_number()) {
            return settingValueToString(value.as_number());
        }
        throw AppError::makeInvalidParameters(
            std::format("Parameter '{}' expects a string, number or boolean value.", name));
    }

    [[nodiscard]] std::string valueToString(const std::string& name, const ResolvedKey& resolved,
        const Json::JsonValue& value) {
        if (resolved.freelyNamed) {
            return freelyNamedValueToString(name, value);
        }
        return settingValueToString(jsonToSettingValue(name, resolved.definition->type, value));
    }

    /**
     * @brief Converts a value as a section holds it into the JSON type of its definition. A
     * value that does not read as that type is given as the string it is.
     */
    [[nodiscard]] Json::JsonValue stringToJson(const std::string& text, ValueType type) {
        switch (type) {
            case ValueType::Bool: {
                const auto lower = QaplaHelpers::to_lowercase(text);
                if (lower == "true" || lower == "1" || lower == "on" || lower == "yes") {
                    return true;
                }
                if (lower == "false" || lower == "0" || lower == "off" || lower == "no") {
                    return false;
                }
                return text;
            }
            case ValueType::Int:
            case ValueType::UInt: {
                long long number = 0;
                const auto* end = text.data() + text.size();
                const auto [ptr, ec] = std::from_chars(text.data(), end, number);
                if (ec == std::errc() && ptr == end && !text.empty()) {
                    return static_cast<double>(number);
                }
                return text;
            }
            case ValueType::Float: {
                char* end = nullptr;
                const double number = std::strtod(text.c_str(), &end);
                if (!text.empty() && end == text.c_str() + text.size()) {
                    return number;
                }
                return text;
            }
            default:
                return text;
        }
    }

    /**
     * @brief Reads one section into a JSON object, using the names inside an object of a group
     * that occurs several times. See configDataToJson().
     */
    [[nodiscard]] Json::JsonValue sectionToJson(const std::string& groupName,
        const GroupDefinition& group, const QaplaHelpers::IniFile::Section& section,
        const std::vector<std::string>& excluded) {
        auto object = Json::JsonValue::object();
        for (const auto& [key, value] : section.entries) {
            const auto resolved = resolveKey(group, key);
            if (!resolved || !isOffered(*resolved)) {
                continue;
            }
            const auto name = keyName(*resolved);
            if (contains(excluded, groupName + "_" + name)) {
                continue;
            }
            object[name] = resolved->freelyNamed
                ? Json::JsonValue(value)
                : stringToJson(value, resolved->definition->type);
        }
        return object;
    }

    /**
     * @brief Finds the group that occurs once whose name, followed by '_', starts an argument
     * name. The longest such group name wins.
     */
    [[nodiscard]] std::optional<std::string> uniqueGroupOf(const JsonScope& scope,
        const std::string& lowerName) {
        std::optional<std::string> best;
        for (const auto& groupName : scope.groups) {
            if (!groupDefinition(groupName).unique) {
                continue;
            }
            const auto prefix = QaplaHelpers::to_lowercase(groupName) + "_";
            if (lowerName.size() > prefix.size() && lowerName.starts_with(prefix)
                && (!best || groupName.size() > best->size())) {
                best = groupName;
            }
        }
        return best;
    }

    [[nodiscard]] AppError notOffered(const std::string& name) {
        return AppError::makeInvalidParameters(std::format(
            "Unknown parameter '{}'. The schema lists every parameter that can be set.", name));
    }

    /**
     * @brief Converts one object of a group that occurs several times into a section.
     */
    [[nodiscard]] QaplaHelpers::IniFile::Section objectToSection(const JsonScope& scope,
        const std::string& groupName, const Json::JsonValue& item, const std::string& id) {
        if (!item.is_object()) {
            throw AppError::makeInvalidParameters(
                std::format("Parameter '{}' expects an array of objects.", groupName));
        }
        const auto& group = groupDefinition(groupName);
        QaplaHelpers::IniFile::Section section;
        section.name = groupName;
        section.addEntry("id", id);
        for (const auto& [name, value] : item.as_object()) {
            const auto qualifiedName = groupName + "." + name;
            const auto resolved = resolveKey(group, name);
            if (!resolved || !isOffered(*resolved)
                || contains(scope.excluded, groupName + "_" + keyName(*resolved))) {
                throw notOffered(qualifiedName);
            }
            section.addEntry(resolved->key, valueToString(qualifiedName, *resolved, value));
        }
        return section;
    }

} // namespace

std::string jsonSchemaType(ValueType type) {
    switch (type) {
        case ValueType::Bool: return "boolean";
        case ValueType::Int:
        case ValueType::UInt: return "integer";
        case ValueType::Float: return "number";
        default: return "string";
    }
}

Value jsonToSettingValue(const std::string& name, ValueType type, const Json::JsonValue& value) {
    switch (type) {
        case ValueType::String:
        case ValueType::PathExists:
        case ValueType::ValidateOutputPath:
            if (!value.is_string()) {
                throw AppError::makeInvalidParameters(std::format("Parameter '{}' expects a string value.", name));
            }
            return value.as_string();

        case ValueType::Int:
            if (!value.is_number()) {
                throw AppError::makeInvalidParameters(std::format("Parameter '{}' expects an integer value.", name));
            }
            return static_cast<int>(value.as_number());

        case ValueType::UInt:
            if (!value.is_number()) {
                throw AppError::makeInvalidParameters(std::format("Parameter '{}' expects an unsigned integer value.", name));
            }
            return static_cast<unsigned int>(value.as_number());

        case ValueType::Float:
            if (!value.is_number()) {
                throw AppError::makeInvalidParameters(std::format("Parameter '{}' expects a number value.", name));
            }
            return value.as_number();

        case ValueType::Bool:
            if (!value.is_boolean()) {
                throw AppError::makeInvalidParameters(std::format("Parameter '{}' expects a boolean value.", name));
            }
            return value.as_boolean();

        default:
            throw AppError::makeInvalidParameters(std::format("Unsupported type for parameter '{}'.", name));
    }
}

std::string settingValueToString(const Value& value) {
    if (std::holds_alternative<std::string>(value)) {
        return std::get<std::string>(value);
    }
    if (std::holds_alternative<int>(value)) {
        return std::to_string(std::get<int>(value));
    }
    if (std::holds_alternative<unsigned int>(value)) {
        return std::to_string(std::get<unsigned int>(value));
    }
    if (std::holds_alternative<bool>(value)) {
        return std::get<bool>(value) ? "true" : "false";
    }
    if (std::holds_alternative<double>(value)) {
        const double number = std::get<double>(value);
        if (std::floor(number) == number) {
            return std::to_string(static_cast<long long>(number));
        }
        return std::to_string(number);
    }
    return "";
}

Json::JsonValue schemaProperty(const std::string& type, const std::string& description,
    const std::optional<Value>& defaultValue) {
    auto property = Json::JsonValue::object();
    property["type"] = type;

    std::string fullDescription = description;
    const auto defaultText = formatDefaultValue(defaultValue);
    if (!defaultText.empty()) {
        if (!fullDescription.empty() && fullDescription.back() != ' ') {
            fullDescription += " ";
        }
        fullDescription += defaultText;
    }
    property["description"] = fullDescription;
    return property;
}

void addGroupSchema(const std::string& groupName, Json::JsonValue& properties,
    const std::vector<std::string>& excluded) {
    const auto& groups = Manager::instance().getGroupDefinitions();
    const auto it = groups.find(groupName);
    if (it == groups.end()) {
        return;
    }
    const auto& group = it->second;

    const auto isLeftOut = [&](const std::string& key, const ParameterDefinition& definition) {
        return definition.isInternal || key == "id" || key.find('[') != std::string::npos
            || key.find(']') != std::string::npos || contains(excluded, groupName + "_" + key);
    };

    if (!group.unique) {
        auto arrayProperty = Json::JsonValue::object();
        arrayProperty["type"] = "array";
        auto items = Json::JsonValue::object();
        items["type"] = "object";
        auto& itemProperties = items["properties"] = Json::JsonValue::object();
        for (const auto& [key, definition] : group.keys) {
            if (isLeftOut(key, definition)) {
                continue;
            }
            itemProperties[key] = schemaProperty(jsonSchemaType(definition.type),
                descriptionOf(definition.description, definition.longDescription),
                definition.defaultValue);
        }
        arrayProperty["items"] = std::move(items);
        arrayProperty["description"] = descriptionOf(group.description, group.longDescription);
        properties[groupName] = std::move(arrayProperty);
        return;
    }

    for (const auto& [key, definition] : group.keys) {
        if (isLeftOut(key, definition)) {
            continue;
        }
        properties[std::format("{}_{}", groupName, key)] = schemaProperty(
            jsonSchemaType(definition.type),
            descriptionOf(definition.description, definition.longDescription),
            definition.defaultValue);
    }
}

Json::JsonValue createScopeSchema(const JsonScope& scope) {
    auto schema = Json::JsonValue::object();
    schema["type"] = "object";
    auto& properties = schema["properties"] = Json::JsonValue::object();
    auto patternProperties = Json::JsonValue::object();

    const auto& globals = Manager::instance().getDefinitions();
    for (const auto& name : scope.globals) {
        const auto it = globals.find(QaplaHelpers::to_lowercase(name));
        if (it == globals.end() || contains(scope.excluded, name)) {
            continue;
        }
        const auto& definition = it->second;
        properties[name] = schemaProperty(jsonSchemaType(definition.type),
            descriptionOf(definition.description, definition.longDescription),
            definition.defaultValue);
    }

    for (const auto& groupName : scope.groups) {
        addGroupSchema(groupName, properties, scope.excluded);
        const auto& group = groupDefinition(groupName);
        if (!group.unique) {
            properties[groupName]["items"]["additionalProperties"] = false;
        }

        // Freely named keys: one pattern per "<prefix>.[name]" definition.
        for (const auto& [key, definition] : group.keys) {
            if (!key.ends_with(NAME_PLACEHOLDER) || definition.isInternal) {
                continue;
            }
            const auto prefix = key.substr(0, key.size() - NAME_PLACEHOLDER.size() - 1);
            auto property = Json::JsonValue::object();
            property["type"] = Json::JsonValue::array();
            for (const char* type : {"string", "number", "boolean"}) {
                property["type"].push_back(type);
            }
            property["description"] = std::format("{} Written {}_<Name>, e.g. {}_Hash.",
                descriptionOf(definition.description, definition.longDescription), prefix, prefix);
            if (group.unique) {
                patternProperties[std::format("^{}_{}_.+$", groupName, prefix)] = std::move(property);
            } else {
                auto& items = properties[groupName]["items"];
                if (!items.contains("patternProperties")) {
                    items["patternProperties"] = Json::JsonValue::object();
                }
                items["patternProperties"][std::format("^{}_.+$", prefix)] = std::move(property);
            }
        }
    }

    if (patternProperties.size() > 0) {
        schema["patternProperties"] = std::move(patternProperties);
    }
    schema["additionalProperties"] = false;
    return schema;
}

QaplaHelpers::ConfigData jsonToConfigData(const JsonScope& scope,
    const Json::JsonValue::Object& arguments, const std::string& id) {
    QaplaHelpers::ConfigData data;
    // Ordered by group, so the sections come out in the same order every time.
    std::map<std::string, QaplaHelpers::IniFile::Section> uniqueSections;
    const auto& globals = Manager::instance().getDefinitions();

    for (const auto& [name, value] : arguments) {
        const auto lowerName = QaplaHelpers::to_lowercase(name);

        if (contains(scope.globals, name) && !contains(scope.excluded, name)) {
            const auto it = globals.find(lowerName);
            if (it == globals.end()) {
                throw notOffered(name);
            }
            data.addGlobalParameter(name,
                settingValueToString(jsonToSettingValue(name, it->second.type, value)));
            continue;
        }

        if (contains(scope.groups, name) && !groupDefinition(name).unique) {
            if (!value.is_array()) {
                throw AppError::makeInvalidParameters(
                    std::format("Parameter '{}' expects an array of objects.", name));
            }
            for (const auto& item : value.as_array()) {
                data.addSection(objectToSection(scope, name, item, id));
            }
            continue;
        }

        const auto groupName = uniqueGroupOf(scope, lowerName);
        if (!groupName) {
            throw notOffered(name);
        }
        const auto& group = groupDefinition(*groupName);
        const auto resolved = resolveKey(group, name.substr(groupName->size() + 1));
        if (!resolved || !isOffered(*resolved)
            || contains(scope.excluded, *groupName + "_" + keyName(*resolved))) {
            throw notOffered(name);
        }
        auto& section = uniqueSections[*groupName];
        if (section.name.empty()) {
            section.name = *groupName;
            section.addEntry("id", id);
        }
        section.addEntry(resolved->key, valueToString(name, *resolved, value));
    }

    for (const auto& [groupName, section] : uniqueSections) {
        data.addSection(section);
    }
    return data;
}

Json::JsonValue configDataToJson(const JsonScope& scope, const QaplaHelpers::ConfigData& data,
    const std::string& id) {
    auto result = Json::JsonValue::object();

    const auto& globals = Manager::instance().getDefinitions();
    for (const auto& [name, value] : data.getGlobalParameters()) {
        if (!contains(scope.globals, name) || contains(scope.excluded, name)) {
            continue;
        }
        if (const auto it = globals.find(QaplaHelpers::to_lowercase(name)); it != globals.end()) {
            result[name] = stringToJson(value, it->second.type);
        }
    }

    for (const auto& groupName : scope.groups) {
        const auto& group = groupDefinition(groupName);
        const auto sections = data.getSectionList(groupName, id)
            .value_or(QaplaHelpers::IniFile::SectionList{});
        if (!group.unique) {
            auto array = Json::JsonValue::array();
            for (const auto& section : sections) {
                array.push_back(sectionToJson(groupName, group, section, scope.excluded));
            }
            result[groupName] = std::move(array);
            continue;
        }
        if (sections.empty()) {
            continue;
        }
        const auto object = sectionToJson(groupName, group, sections.front(), scope.excluded);
        for (const auto& [name, value] : object.as_object()) {
            result[groupName + "_" + name] = value;
        }
    }
    return result;
}

Manager parseScope(const JsonScope& scope, const QaplaHelpers::ConfigData& data,
    const std::string& id) {
    QaplaHelpers::ConfigData scoped;
    for (const auto& [name, value] : data.getGlobalParameters()) {
        if (contains(scope.globals, name)) {
            scoped.addGlobalParameter(name, value);
        }
    }
    for (const auto& groupName : scope.groups) {
        for (const auto& section : data.getSectionList(groupName, id)
                .value_or(QaplaHelpers::IniFile::SectionList{})) {
            scoped.addSection(section);
        }
    }

    // A copy: the definitions are needed, the values of the running program must stay as they are.
    Manager manager = Manager::instance();
    manager.clearValues();
    manager.parseInput(scoped, /*overwrite=*/true, /*strict=*/true);
    manager.validateGroupCompleteness();
    return manager;
}

} // namespace QaplaTester::Settings
