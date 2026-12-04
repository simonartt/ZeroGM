/*
 * SPDX-License-Identifier: MIT
 */

#include "i18n.h"

#include <string_view>
#include <unordered_map>

namespace i18n {
namespace {

struct Entry {
    const char* en;
    const char* zh;
};

#include "i18n_zh.inc"

const std::unordered_map<std::string_view, const char*>& table() {
    static const std::unordered_map<std::string_view, const char*> map = [] {
        std::unordered_map<std::string_view, const char*> built;
        built.reserve(sizeof(kZhText) / sizeof(kZhText[0]));
        for (const auto& entry : kZhText) {
            built.emplace(std::string_view(entry.en), entry.zh);
        }
        return built;
    }();
    return map;
}

Language g_language = Language::Chinese;

} // namespace

Language language() {
    return g_language;
}

void set_language(Language value) {
    g_language = value;
}

const char* language_id(Language value) {
    return value == Language::English ? "en" : "zh";
}

Language language_from_id(const std::string& id) {
    return id == "en" ? Language::English : Language::Chinese;
}

const char* tr(const char* text) {
    if (!text || g_language == Language::English) {
        return text;
    }
    if (text[0] == '\0') {
        return text;
    }
    const auto& map = table();
    const auto it = map.find(std::string_view(text));
    return it == map.end() ? text : it->second;
}

std::string tr(const std::string& text) {
    return text.empty() ? text : std::string(tr(text.c_str()));
}

} // namespace i18n
