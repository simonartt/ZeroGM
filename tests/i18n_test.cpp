/*
 * SPDX-License-Identifier: MIT
 */

#include "i18n.h"
#include "settings.h"
#include "temp_dir.h"

#include <doctest/doctest.h>

#include <string>

TEST_CASE("known strings are translated, unknown ones pass through") {
    i18n::set_language(i18n::Language::Chinese);

    CHECK(std::string(i18n::tr("Settings")) != "Settings");
    CHECK(std::string(i18n::tr("Settings")).empty() == false);

    // Nothing is lost when a literal has no entry yet: it shows in English.
    const char* unknown = "a string that is not in the table";
    CHECK(std::string(i18n::tr(unknown)) == unknown);
    CHECK(std::string(i18n::tr(std::string(unknown))) == unknown);
}

TEST_CASE("english mode returns the literal itself") {
    const char* text = "Roll tables";
    i18n::set_language(i18n::Language::English);
    CHECK(i18n::tr(text) == text);
    i18n::set_language(i18n::Language::Chinese);
}

TEST_CASE("language ids round-trip") {
    CHECK(std::string(i18n::language_id(i18n::Language::Chinese)) == "zh");
    CHECK(std::string(i18n::language_id(i18n::Language::English)) == "en");
    CHECK(i18n::language_from_id("en") == i18n::Language::English);
    CHECK(i18n::language_from_id("zh") == i18n::Language::Chinese);
    // Unknown ids fall back to the localised default.
    CHECK(i18n::language_from_id("") == i18n::Language::Chinese);
    CHECK(i18n::language_from_id("kl") == i18n::Language::Chinese);
}

TEST_CASE("the language is saved with the other settings") {
    TempDir dir;
    services::DataStore store(dir.path());

    model::settings::Settings settings;
    settings.language = "en";
    model::settings::save(store, settings);

    const auto loaded = model::settings::load(store);
    CHECK(loaded.language == "en");

    // A settings.json from an older build has no language yet.
    store.remove(model::settings::kStore);
    CHECK(model::settings::load(store).language == "zh");
}
