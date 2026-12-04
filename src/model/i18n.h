/*
 * SPDX-License-Identifier: MIT
 *
 * UI translations.
 *
 * User-visible literals are wrapped in i18n::tr("..."). The Chinese table is
 * compiled in (i18n_zh.inc, generated from i18n/zh.json by
 * i18n/tools/build_table.py). A string without an entry is shown unchanged, so
 * screens can be translated one at a time and a new string never breaks the
 * build or shows an empty label.
 */

#pragma once

#include <string>

namespace i18n {

enum class Language {
    Chinese,
    English,
};

Language language();
void set_language(Language language);

// "zh" / "en", as saved in settings.json.
const char* language_id(Language language);
Language language_from_id(const std::string& id);

// Translated text for a UI string; returns `text` itself when there is no
// entry, so unknown strings pass through unchanged.
const char* tr(const char* text);
std::string tr(const std::string& text);

} // namespace i18n
