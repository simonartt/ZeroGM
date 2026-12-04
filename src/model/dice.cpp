/*
 * SPDX-License-Identifier: MIT
 */

#include "dice.h"
#include "i18n.h"

#include <algorithm>
#include <cctype>
#include <numeric>

namespace model::dice {

// ---------------------------------------------------------------------------
// Conditions and notation

bool Condition::matches(int roll) const {
    switch (compare) {
        case Compare::None:
            return false;
        case Compare::Equal:
            return roll == value;
        case Compare::Greater:
            return roll > value;
        case Compare::GreaterEqual:
            return roll >= value;
        case Compare::Less:
            return roll < value;
        case Compare::LessEqual:
            return roll <= value;
    }
    return false;
}

std::string Condition::to_string() const {
    const auto number = std::to_string(value);
    switch (compare) {
        case Compare::None:
            return "";
        case Compare::Equal:
            return "=" + number;
        case Compare::Greater:
            return ">" + number;
        case Compare::GreaterEqual:
            return ">=" + number;
        case Compare::Less:
            return "<" + number;
        case Compare::LessEqual:
            return "<=" + number;
    }
    return "";
}

std::string DiceGroup::to_string() const {
    std::string text = std::to_string(count) + "d";
    if (fudge) {
        text += "F";
    } else if (percentile) {
        text += "%";
    } else {
        text += std::to_string(sides);
    }
    if (reroll.active()) {
        text += reroll.compare == Compare::Equal ? "r" + std::to_string(reroll.value) : "r" + reroll.to_string();
    }
    if (explode.active()) {
        const bool on_max = explode.compare == Compare::GreaterEqual && explode.value == max_face();
        text += on_max ? "!" : "!" + explode.to_string();
    }
    switch (keep) {
        case KeepRule::All:
            break;
        case KeepRule::KeepHighest:
            text += "kh" + std::to_string(keep_count);
            break;
        case KeepRule::KeepLowest:
            text += "kl" + std::to_string(keep_count);
            break;
        case KeepRule::DropHighest:
            text += "dh" + std::to_string(keep_count);
            break;
        case KeepRule::DropLowest:
            text += "dl" + std::to_string(keep_count);
            break;
    }
    if (success.active()) {
        text += success.to_string();
    }
    return text;
}

int Formula::dice_count() const {
    int total = 0;
    for (const auto& term : terms) {
        if (term.dice) {
            total += term.dice->count;
        }
    }
    return total;
}

std::string Formula::to_string() const {
    std::string text;
    for (std::size_t i = 0; i < terms.size(); ++i) {
        const auto& term = terms[i];
        if (term.sign < 0) {
            text += "-";
        } else if (i > 0) {
            text += "+";
        }
        text += term.dice ? term.dice->to_string() : std::to_string(term.constant);
    }
    return text;
}

// ---------------------------------------------------------------------------
// Parser

namespace {

class Parser {
public:
    explicit Parser(const std::string& text) {
        // Keep a map back to the original positions for error messages.
        for (std::size_t i = 0; i < text.size(); ++i) {
            const auto c = static_cast<unsigned char>(text[i]);
            if (std::isspace(c)) {
                // "2d6 3" must not read as "2d63": keep a space between digits.
                const bool after_digit = !chars_.empty() && std::isdigit(static_cast<unsigned char>(chars_.back()));
                std::size_t next = i;
                while (next < text.size() && std::isspace(static_cast<unsigned char>(text[next]))) {
                    ++next;
                }
                if (after_digit && next < text.size() && std::isdigit(static_cast<unsigned char>(text[next]))) {
                    chars_.push_back(' ');
                    positions_.push_back(i);
                }
                i = next - 1;
                continue;
            }
            chars_.push_back(static_cast<char>(std::tolower(c)));
            positions_.push_back(i);
        }
        end_position_ = text.size();
    }

    ParseResult run() {
        ParseResult result;
        Formula formula;
        if (chars_.empty()) {
            return fail(i18n::tr("Type a formula, e.g. 2d6+3"));
        }
        bool first = true;
        while (pos_ < chars_.size()) {
            Term term;
            if (peek() == '+' || peek() == '-') {
                term.sign = peek() == '-' ? -1 : 1;
                ++pos_;
            } else if (!first) {
                return fail(std::string(i18n::tr("Unexpected '")) + peek() + "'");
            }
            first = false;
            if (!parse_term(term)) {
                return error_;
            }
            formula.terms.push_back(term);
        }
        if (formula.dice_count() > kMaxTotalDice) {
            pos_ = 0;
            return fail(i18n::tr("Too many dice (max ") + std::to_string(kMaxTotalDice) + i18n::tr(")"));
        }
        result.formula = std::move(formula);
        return result;
    }

private:
    char peek(std::size_t ahead = 0) const {
        return pos_ + ahead < chars_.size() ? chars_[pos_ + ahead] : '\0';
    }

    bool is_digit(char c) const { return c >= '0' && c <= '9'; }

    ParseResult fail(const std::string& message) {
        error_.formula.reset();
        error_.error = message;
        error_.position = pos_ < positions_.size() ? positions_[pos_] : end_position_;
        return error_;
    }

    bool fail_bool(const std::string& message) {
        fail(message);
        return false;
    }

    // Reads digits. Returns false (with an error) if there are none or the
    // value is too large.
    bool number(int& out, int limit, const char* what) {
        if (!is_digit(peek())) {
            return fail_bool(std::string(i18n::tr("Expected a number for ")) + what);
        }
        long long value = 0;
        const std::size_t start = pos_;
        while (is_digit(peek())) {
            value = value * 10 + (peek() - '0');
            if (value > limit) {
                pos_ = start;
                return fail_bool(std::string(i18n::tr("Too big: ")) + what + i18n::tr(" max ") + std::to_string(limit));
            }
            ++pos_;
        }
        out = static_cast<int>(value);
        return true;
    }

    // ">=8", ">8", "<=2", "<2", "=1" or a bare number (equal).
    bool condition(Condition& out, const char* what) {
        Compare compare = Compare::Equal;
        if (peek() == '>' && peek(1) == '=') {
            compare = Compare::GreaterEqual;
            pos_ += 2;
        } else if (peek() == '<' && peek(1) == '=') {
            compare = Compare::LessEqual;
            pos_ += 2;
        } else if (peek() == '>') {
            compare = Compare::Greater;
            ++pos_;
        } else if (peek() == '<') {
            compare = Compare::Less;
            ++pos_;
        } else if (peek() == '=') {
            ++pos_;
        }
        int value = 0;
        if (!number(value, kMaxSides, what)) {
            return false;
        }
        out.compare = compare;
        out.value = value;
        return true;
    }

    bool parse_term(Term& term) {
        const std::size_t start = pos_;
        int count = -1;
        if (is_digit(peek())) {
            if (!number(count, kMaxConstant, i18n::tr("the number"))) {
                return false;
            }
        }
        if (peek() != 'd') {
            if (count < 0) {
                if (peek() == '\0') {
                    return fail_bool(i18n::tr("Formula ends too early"));
                }
                return fail_bool(std::string(i18n::tr("Unexpected '")) + peek() + "'");
            }
            term.constant = count;
            return true;
        }
        if (count > kMaxCount) {
            pos_ = start;
            return fail_bool(i18n::tr("Too many dice in one group (max ") + std::to_string(kMaxCount) + i18n::tr(")"));
        }
        if (count == 0) {
            pos_ = start;
            return fail_bool(i18n::tr("Roll at least one die"));
        }
        ++pos_;  // 'd'

        DiceGroup group;
        group.count = count < 0 ? 1 : count;
        if (peek() == '%') {
            group.sides = 100;
            group.percentile = true;
            ++pos_;
        } else if (peek() == 'f') {
            group.sides = 3;
            group.fudge = true;
            ++pos_;
        } else {
            if (!number(group.sides, kMaxSides, i18n::tr("the sides"))) {
                return false;
            }
            if (group.sides < 1) {
                --pos_;
                return fail_bool(i18n::tr("A die needs at least one side"));
            }
        }

        while (true) {
            const char c = peek();
            const std::size_t at = pos_;
            if (c == 'k' || (c == 'd' && (peek(1) == 'h' || peek(1) == 'l'))) {
                if (group.keep != KeepRule::All) {
                    return fail_bool(i18n::tr("Only one keep or drop per group"));
                }
                ++pos_;
                char which = 'h';
                if (peek() == 'h' || peek() == 'l') {
                    which = peek();
                    ++pos_;
                }
                if (c == 'k') {
                    group.keep = which == 'h' ? KeepRule::KeepHighest : KeepRule::KeepLowest;
                } else {
                    group.keep = which == 'h' ? KeepRule::DropHighest : KeepRule::DropLowest;
                }
                if (!number(group.keep_count, kMaxCount, c == 'k' ? i18n::tr("keep") : i18n::tr("drop"))) {
                    return false;
                }
                if (group.keep_count == 0 && c == 'k') {
                    pos_ = at;
                    return fail_bool(i18n::tr("Keep at least one die"));
                }
                group.keep_count = std::min(group.keep_count, group.count);
            } else if (c == '!') {
                if (group.explode.active()) {
                    return fail_bool(i18n::tr("Only one ! per group"));
                }
                ++pos_;
                const char n = peek();
                if (n == '>' || n == '<' || n == '=' || is_digit(n)) {
                    if (!condition(group.explode, i18n::tr("explode"))) {
                        return false;
                    }
                } else {
                    group.explode = {Compare::GreaterEqual, group.max_face()};
                }
                // A condition every face meets would explode forever.
                bool all = true;
                for (int face = group.min_face(); face <= group.max_face(); ++face) {
                    all = all && group.explode.matches(face);
                }
                if (all) {
                    pos_ = at;
                    return fail_bool(i18n::tr("Those dice would explode forever"));
                }
            } else if (c == 'r') {
                if (group.reroll.active()) {
                    return fail_bool(i18n::tr("Only one reroll per group"));
                }
                ++pos_;
                if (peek() == 'o') {
                    ++pos_;  // "ro" is accepted as "reroll once", the only kind
                }
                if (!condition(group.reroll, i18n::tr("reroll"))) {
                    return false;
                }
            } else if (c == '>' || c == '<' || c == '=') {
                if (group.success.active()) {
                    return fail_bool(i18n::tr("Only one target per group"));
                }
                if (!condition(group.success, i18n::tr("the target"))) {
                    return false;
                }
            } else {
                break;
            }
        }
        term.dice = group;
        return true;
    }

    std::vector<char> chars_;
    std::vector<std::size_t> positions_;
    std::size_t end_position_{0};
    std::size_t pos_{0};
    ParseResult error_;
};

int roll_face(const DiceGroup& group, services::Random& random) {
    return group.fudge ? random.range(-1, 1) : random.roll(group.sides);
}

Die make_die(const DiceGroup& group, int value) {
    Die die;
    die.value = value;
    die.sides = group.sides;
    die.fudge = group.fudge;
    return die;
}

} // namespace

ParseResult parse(const std::string& text) {
    return Parser(text).run();
}

// ---------------------------------------------------------------------------
// Rolling

std::string Die::face() const {
    if (fudge) {
        return value > 0 ? "+" : (value < 0 ? "-" : "0");
    }
    return std::to_string(value);
}

RollResult roll(const Formula& formula, services::Random& random) {
    RollResult result;
    result.formula = formula.to_string();

    for (const auto& term : formula.terms) {
        TermResult out;
        out.sign = term.sign;
        if (!term.dice) {
            out.notation = std::to_string(term.constant);
            out.value = term.sign * term.constant;
            result.total += out.value;
            result.terms.push_back(std::move(out));
            continue;
        }

        const DiceGroup& group = *term.dice;
        out.is_dice = true;
        out.notation = group.to_string();
        out.counts_successes = group.success.active();

        int explosions = 0;
        for (int i = 0; i < group.count; ++i) {
            Die die = make_die(group, roll_face(group, random));
            if (group.reroll.matches(die.value)) {
                die.rerolled_from = die.value;
                die.value = roll_face(group, random);
            }
            out.dice.push_back(die);
            // Exploding: keep adding dice while the new one also explodes.
            while (group.explode.matches(out.dice.back().value) && explosions < kMaxExplosions) {
                out.dice.back().exploded = true;
                Die extra = make_die(group, roll_face(group, random));
                extra.bonus = true;
                out.dice.push_back(extra);
                ++explosions;
            }
        }

        // Keep / drop by value. Ties keep the earlier die.
        if (group.keep != KeepRule::All) {
            std::vector<std::size_t> order(out.dice.size());
            std::iota(order.begin(), order.end(), 0);
            const bool highest_first = group.keep == KeepRule::KeepHighest || group.keep == KeepRule::DropHighest;
            std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
                return highest_first ? out.dice[a].value > out.dice[b].value : out.dice[a].value < out.dice[b].value;
            });
            const bool keeping = group.keep == KeepRule::KeepHighest || group.keep == KeepRule::KeepLowest;
            const auto n = static_cast<std::size_t>(group.keep_count);
            for (std::size_t rank = 0; rank < order.size(); ++rank) {
                const bool first_n = rank < n;
                out.dice[order[rank]].kept = keeping ? first_n : !first_n;
            }
        }

        int value = 0;
        for (auto& die : out.dice) {
            if (!die.kept) {
                continue;
            }
            if (out.counts_successes) {
                die.success = group.success.matches(die.value);
                value += die.success ? 1 : 0;
            } else {
                value += die.value;
            }
        }
        out.value = term.sign * value;
        result.total += out.value;
        result.terms.push_back(std::move(out));
    }
    return result;
}

std::optional<RollResult> roll(const std::string& text, services::Random& random, std::string* error) {
    const auto parsed = parse(text);
    if (!parsed.ok()) {
        if (error) {
            *error = parsed.error;
        }
        return std::nullopt;
    }
    return roll(*parsed.formula, random);
}

bool RollResult::has_dice() const {
    return std::any_of(terms.begin(), terms.end(), [](const TermResult& t) { return t.is_dice; });
}

bool RollResult::any_natural_max() const {
    for (const auto& term : terms) {
        for (const auto& die : term.dice) {
            if (die.notable() && die.is_max()) {
                return true;
            }
        }
    }
    return false;
}

bool RollResult::any_natural_min() const {
    for (const auto& term : terms) {
        for (const auto& die : term.dice) {
            if (die.notable() && die.is_min()) {
                return true;
            }
        }
    }
    return false;
}

std::string RollResult::breakdown() const {
    std::string text;
    for (std::size_t i = 0; i < terms.size(); ++i) {
        const auto& term = terms[i];
        if (i > 0 || term.sign < 0) {
            text += term.sign < 0 ? (i > 0 ? " - " : "-") : " + ";
        }
        if (!term.is_dice) {
            text += term.notation;
            continue;
        }
        text += term.notation + " [";
        for (std::size_t d = 0; d < term.dice.size(); ++d) {
            const auto& die = term.dice[d];
            if (d > 0) {
                text += i18n::tr(", ");
            }
            if (!die.kept) {
                text += "~";
            }
            if (die.rerolled_from) {
                text += "^";
            }
            text += die.face();
            if (die.exploded) {
                text += "!";
            }
            if (die.success) {
                text += "*";
            }
        }
        text += "]";
        if (term.counts_successes) {
            const int hits = term.sign * term.value;
            text += " " + std::to_string(hits) + (hits == 1 ? i18n::tr(" hit") : i18n::tr(" hits"));
        }
    }
    return text;
}

std::string quick_formula(int count, int sides) {
    count = std::max(1, count);
    if (sides == 100 && count == 1) {
        return "d%";
    }
    return std::to_string(count) + "d" + std::to_string(sides);
}

std::string with_advantage(const std::string& formula, bool advantage) {
    const auto parsed = parse(formula);
    Formula out;
    bool replaced = false;
    if (parsed.ok()) {
        out = *parsed.formula;
        for (auto& term : out.terms) {
            if (term.dice && !term.dice->fudge && term.dice->sides == 20 && !term.dice->percentile) {
                term.dice->count = 2;
                term.dice->keep = advantage ? KeepRule::KeepHighest : KeepRule::KeepLowest;
                term.dice->keep_count = 1;
                term.dice->explode = {};
                term.dice->success = {};
                replaced = true;
                break;
            }
        }
        if (!replaced) {
            // No d20: keep the flat modifiers only, e.g. "2d6+3" -> "2d20kh1+3".
            std::vector<Term> constants;
            for (const auto& term : out.terms) {
                if (!term.dice) {
                    constants.push_back(term);
                }
            }
            out.terms = std::move(constants);
        }
    }
    if (!replaced) {
        Term d20;
        DiceGroup group;
        group.count = 2;
        group.sides = 20;
        group.keep = advantage ? KeepRule::KeepHighest : KeepRule::KeepLowest;
        group.keep_count = 1;
        d20.dice = group;
        out.terms.insert(out.terms.begin(), d20);
        out.terms.front().sign = 1;
    }
    return out.to_string();
}

} // namespace model::dice
