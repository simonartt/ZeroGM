#include "dice.h"
#include "i18n.h"
#include "dice_book.h"

#include <doctest/doctest.h>

#include <map>
#include <string>

using namespace model::dice;
using services::Random;

namespace {

std::string canonical(const std::string& text) {
    const auto parsed = parse(text);
    REQUIRE_MESSAGE(parsed.ok(), text << ": " << parsed.error);
    return parsed.formula->to_string();
}

RollResult must_roll(const std::string& text, Random& random) {
    std::string error;
    auto result = roll(text, random, &error);
    REQUIRE_MESSAGE(result.has_value(), text << ": " << error);
    return *result;
}

} // namespace

TEST_CASE("parser accepts the documented notation") {
    CHECK(canonical("d20") == "1d20");
    CHECK(canonical("2d6 + 1D4 + 3") == "2d6+1d4+3");
    CHECK(canonical("-1+d6") == "-1+1d6");
    CHECK(canonical("d%") == "1d%");
    CHECK(canonical("4df") == "4dF");
    CHECK(canonical("4d6kh3") == "4d6kh3");
    CHECK(canonical("4d6k3") == "4d6kh3");
    CHECK(canonical("2d20kl1") == "2d20kl1");
    CHECK(canonical("4d6dl1") == "4d6dl1");
    CHECK(canonical("5d6dh2") == "5d6dh2");
    CHECK(canonical("3d6!") == "3d6!");
    CHECK(canonical("d10!>=9") == "1d10!>=9");
    CHECK(canonical("d10!9") == "1d10!=9");
    CHECK(canonical("2d6r1") == "2d6r1");
    CHECK(canonical("2d6ro1") == "2d6r1");
    CHECK(canonical("d20r<3") == "1d20r<3");
    CHECK(canonical("6d10>=8") == "6d10>=8");
    CHECK(canonical("5d6<=2") == "5d6<=2");
    CHECK(canonical("8d6!r1kh5>4") == "8d6r1!kh5>4");
    CHECK(canonical("7") == "7");
}

TEST_CASE("parser rejects bad formulas with a position") {
    struct Bad {
        const char* text;
        std::size_t position;
    };
    for (const auto& bad : {Bad{"", 0}, Bad{"2d", 2}, Bad{"2d6+", 4}, Bad{"2x6", 1}, Bad{"0d6", 0},
                            Bad{"d0", 1}, Bad{"1d6!>=1", 3}, Bad{"d1!", 2}, Bad{"4d6k0", 3},
                            Bad{"2d6 3", 4}, Bad{"101d6", 0}, Bad{"d1001", 1}, Bad{"4d6kh3kl1", 6},
                            Bad{"200d6+200d6", 11}}) {
        const auto parsed = parse(bad.text);
        CHECK_MESSAGE(!parsed.ok(), bad.text);
        CHECK_MESSAGE(!parsed.error.empty(), bad.text);
        CHECK_MESSAGE(parsed.position <= std::string(bad.text).size(), bad.text);
    }
    CHECK(parse("2x6").position == 1);
    CHECK(parse("2d6+").position == 4);
}

TEST_CASE("plain rolls stay in range and add up") {
    Random random(1);
    for (int i = 0; i < 300; ++i) {
        const auto result = must_roll("2d6+1d4+3", random);
        CHECK(result.total >= 6);
        CHECK(result.total <= 19);
        REQUIRE(result.terms.size() == 3);
        int sum = 0;
        for (const auto& term : result.terms) sum += term.value;
        CHECK(sum == result.total);
        CHECK(result.terms[0].dice.size() == 2);
        CHECK(result.terms[2].value == 3);
    }
    const auto minus = must_roll("1d6-10", random);
    CHECK(minus.total < 0);
}

TEST_CASE("same seed gives the same roll") {
    Random a(99);
    Random b(99);
    CHECK(must_roll("8d6!kh5", a).breakdown() == must_roll("8d6!kh5", b).breakdown());
}

TEST_CASE("fudge dice roll -1, 0 or +1") {
    Random random(2);
    std::map<int, int> seen;
    for (int i = 0; i < 200; ++i) {
        const auto result = must_roll("4dF", random);
        CHECK(result.total >= -4);
        CHECK(result.total <= 4);
        for (const auto& die : result.terms[0].dice) seen[die.value]++;
    }
    CHECK(seen.size() == 3);
    CHECK(seen.count(-1) == 1);
    CHECK(seen.count(1) == 1);
}

TEST_CASE("percentile rolls 1 to 100") {
    Random random(3);
    for (int i = 0; i < 300; ++i) {
        const auto total = must_roll("d%", random).total;
        CHECK(total >= 1);
        CHECK(total <= 100);
    }
}

TEST_CASE("keep highest keeps the right dice") {
    Random random(4);
    for (int i = 0; i < 200; ++i) {
        const auto result = must_roll("4d6kh3", random);
        const auto& dice = result.terms[0].dice;
        REQUIRE(dice.size() == 4);
        int kept = 0;
        int lowest_kept = 7;
        int dropped_value = 0;
        int sum = 0;
        for (const auto& die : dice) {
            if (die.kept) {
                ++kept;
                lowest_kept = std::min(lowest_kept, die.value);
                sum += die.value;
            } else {
                dropped_value = die.value;
            }
        }
        CHECK(kept == 3);
        CHECK(dropped_value <= lowest_kept);
        CHECK(result.total == sum);
    }
}

TEST_CASE("drop lowest equals keep highest") {
    Random a(5);
    Random b(5);
    for (int i = 0; i < 50; ++i) {
        CHECK(must_roll("4d6dl1", a).total == must_roll("4d6kh3", b).total);
    }
}

TEST_CASE("advantage and disadvantage pick the right die") {
    Random random(6);
    for (int i = 0; i < 200; ++i) {
        const auto adv = must_roll("2d20kh1", random);
        const auto& d = adv.terms[0].dice;
        CHECK(adv.total == std::max(d[0].value, d[1].value));
        const auto dis = must_roll("2d20kl1", random);
        const auto& e = dis.terms[0].dice;
        CHECK(dis.total == std::min(e[0].value, e[1].value));
    }
}

TEST_CASE("exploding dice add a die on max") {
    Random random(7);
    bool saw_explosion = false;
    for (int i = 0; i < 500; ++i) {
        const auto result = must_roll("3d6!", random);
        const auto& dice = result.terms[0].dice;
        int originals = 0;
        for (std::size_t d = 0; d < dice.size(); ++d) {
            if (!dice[d].bonus) ++originals;
            CHECK(dice[d].exploded == (dice[d].value == 6));
            if (dice[d].exploded) {
                saw_explosion = true;
                REQUIRE(d + 1 < dice.size());
                CHECK(dice[d + 1].bonus);
            }
        }
        CHECK(originals == 3);
    }
    CHECK(saw_explosion);
}

TEST_CASE("explosions are capped") {
    Random random(8);
    const auto result = must_roll("d2!>=2", random);
    CHECK(result.terms[0].dice.size() <= static_cast<std::size_t>(kMaxExplosions) + 1);
}

TEST_CASE("reroll replaces matching dice once") {
    Random random(9);
    bool saw_reroll = false;
    for (int i = 0; i < 300; ++i) {
        const auto result = must_roll("2d6r1", random);
        for (const auto& die : result.terms[0].dice) {
            if (die.rerolled_from) {
                saw_reroll = true;
                CHECK(*die.rerolled_from == 1);
            }
        }
    }
    CHECK(saw_reroll);
}

TEST_CASE("success counting counts hits") {
    Random random(10);
    for (int i = 0; i < 200; ++i) {
        const auto result = must_roll("6d10>=8", random);
        int hits = 0;
        for (const auto& die : result.terms[0].dice) {
            CHECK(die.success == (die.value >= 8));
            hits += die.success ? 1 : 0;
        }
        CHECK(result.total == hits);
        CHECK(result.terms[0].counts_successes);
    }
}

TEST_CASE("breakdown marks dropped, exploded and successes") {
    Random random(11);
    bool dropped = false;
    for (int i = 0; i < 50 && !dropped; ++i) {
        const auto text = must_roll("4d6kh3+2", random).breakdown();
        CHECK(text.rfind("4d6kh3 [", 0) == 0);
        CHECK(text.find("] + 2") != std::string::npos);
        dropped = text.find('~') != std::string::npos;
    }
    CHECK(dropped);
    CHECK(must_roll("3d10>=1", random).breakdown().find(std::string("3") + i18n::tr(" hits")) != std::string::npos);
}

TEST_CASE("natural max and min ignore d2 and dropped dice") {
    Random random(12);
    bool max_seen = false;
    bool min_seen = false;
    for (int i = 0; i < 200; ++i) {
        const auto r = must_roll("d20", random);
        CHECK(r.any_natural_max() == (r.total == 20));
        CHECK(r.any_natural_min() == (r.total == 1));
        max_seen = max_seen || r.any_natural_max();
        min_seen = min_seen || r.any_natural_min();
        CHECK_FALSE(must_roll("d2", random).any_natural_max());
    }
    CHECK(max_seen);
    CHECK(min_seen);
}

TEST_CASE("quick formulas and advantage helpers") {
    CHECK(quick_formula(1, 20) == "1d20");
    CHECK(quick_formula(3, 6) == "3d6");
    CHECK(quick_formula(1, 100) == "d%");
    CHECK(quick_formula(0, 8) == "1d8");
    CHECK(with_advantage("d20+5", true) == "2d20kh1+5");
    CHECK(with_advantage("1d20-1", false) == "2d20kl1-1");
    CHECK(with_advantage("2d6+3", true) == "2d20kh1+3");
    CHECK(with_advantage("", true) == "2d20kh1");
    CHECK(with_advantage("nonsense", false) == "2d20kl1");
    CHECK(with_advantage("2d20kl1+2", true) == "2d20kh1+2");
}

TEST_CASE("dice book keeps history newest first and capped") {
    DiceBook book = DiceBook::with_defaults();
    Random random(13);
    for (std::size_t i = 0; i < DiceBook::kMaxHistory + 5; ++i) {
        book.add(HistoryEntry::from_roll(must_roll("d20", random), "", static_cast<std::int64_t>(i)));
    }
    CHECK(book.history().size() == DiceBook::kMaxHistory);
    CHECK(book.history().front().time == static_cast<std::int64_t>(DiceBook::kMaxHistory + 4));
}

TEST_CASE("dice book presets validate and reorder") {
    DiceBook book;
    CHECK(book.add_preset({"Fireball", "8d6"}));
    CHECK(book.add_preset({"Sword", "1d8+3"}));
    CHECK_FALSE(book.add_preset({"Broken", "8x6"}));
    CHECK(book.presets().size() == 2);
    CHECK(book.move_preset(1, -1) == 0);
    CHECK(book.presets()[0].name == "Sword");
    CHECK(book.move_preset(0, -1) == 0);
    CHECK_FALSE(book.update_preset(0, {"Sword", "nope"}));
    CHECK(book.update_preset(0, {"Greatsword", "2d6+3"}));
    book.remove_preset(0);
    CHECK(book.presets().size() == 1);
    CHECK(book.presets()[0].name == "Fireball");
}

TEST_CASE("dice book round trips through JSON") {
    DiceBook book = DiceBook::with_defaults();
    Random random(14);
    book.add(HistoryEntry::from_roll(must_roll("4d6kh3", random), "Stats", 1234));
    book.add_preset({"Sneak attack", "3d6"});
    book.set_last_formula("2d8+4");
    book.set_quick_count(4);
    book.set_muted(true);

    const auto loaded = DiceBook::from_json(book.to_json());
    CHECK(loaded.last_formula() == "2d8+4");
    CHECK(loaded.quick_count() == 4);
    CHECK(loaded.muted());
    CHECK(loaded.presets().size() == book.presets().size());
    CHECK(loaded.presets().back().name == "Sneak attack");
    REQUIRE(loaded.history().size() == 1);
    CHECK(loaded.history()[0].label == "Stats");
    CHECK(loaded.history()[0].breakdown == book.history()[0].breakdown);
    CHECK(loaded.history()[0].time == 1234);
}

TEST_CASE("dice book survives bad JSON") {
    const auto empty = DiceBook::from_json(services::Json::parse("[1,2]"));
    CHECK_FALSE(empty.presets().empty());
    const auto odd = DiceBook::from_json(services::Json::parse(
        R"({"quick_count": 9999, "presets": [5, {"formula": "2d6"}, {"name": "x", "formula": "bad"}],
            "history": [{"total": 3}, "x"]})"));
    CHECK(odd.quick_count() == kMaxCount);
    REQUIRE(odd.presets().size() == 1);
    CHECK(odd.presets()[0].name == "2d6");
    CHECK(odd.history().empty());
}
