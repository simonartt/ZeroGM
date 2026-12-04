/*
 * SPDX-License-Identifier: MIT
 */

#include "table_tools.h"

#include "dice.h"
#include "i18n.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <climits>
#include <cstdio>

namespace model::table {
namespace {

std::string trim(const std::string& text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) {
        ++begin;
    }
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return text.substr(begin, end - begin);
}

std::string lower(std::string text) {
    for (auto& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

// Whole non-negative number made only of digits, capped to avoid overflow.
std::optional<long long> digits(const std::string& text) {
    if (text.empty() || text.size() > 9) {
        return std::nullopt;
    }
    long long value = 0;
    for (char c : text) {
        if (!std::isdigit(static_cast<unsigned char>(c))) {
            return std::nullopt;
        }
        value = value * 10 + (c - '0');
    }
    return value;
}

std::optional<int> plain_int(const std::string& text) {
    std::string body = text;
    bool negative = false;
    if (!body.empty() && (body[0] == '-' || body[0] == '+')) {
        negative = body[0] == '-';
        body = body.substr(1);
    }
    const auto value = digits(body);
    if (!value || *value > 1000000) {
        return std::nullopt;
    }
    return static_cast<int>(negative ? -*value : *value);
}

std::string string_field(const services::Json& obj, const char* key) {
    const auto it = obj.find(key);
    return it != obj.end() && it->is_string() ? it->get<std::string>() : std::string();
}

template <typename T>
T number_field(const services::Json& obj, const char* key, T fallback) {
    const auto it = obj.find(key);
    return it != obj.end() && it->is_number_integer() ? it->get<T>() : fallback;
}

std::optional<int> optional_int(const services::Json& obj, const char* key) {
    const auto it = obj.find(key);
    if (it != obj.end() && it->is_number_integer()) {
        return it->get<int>();
    }
    return std::nullopt;
}

bool bool_field(const services::Json& obj, const char* key, bool fallback) {
    const auto it = obj.find(key);
    return it != obj.end() && it->is_boolean() ? it->get<bool>() : fallback;
}

services::Json optional_json(const std::optional<int>& value) {
    return value ? services::Json(*value) : services::Json(nullptr);
}

std::size_t clamp_index(std::size_t index, std::size_t size) {
    return size == 0 ? 0 : std::min(index, size - 1);
}

} // namespace

Millis wall_clock_now() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

// ---------------------------------------------------------------------------
// Durations

std::optional<Millis> parse_duration(const std::string& raw) {
    const std::string text = lower(trim(raw));
    if (text.empty()) {
        return std::nullopt;
    }
    Millis total = 0;

    if (text.find(':') != std::string::npos) {
        // m:ss or h:mm:ss
        std::vector<std::string> parts;
        std::size_t start = 0;
        while (true) {
            const auto colon = text.find(':', start);
            parts.push_back(trim(text.substr(start, colon == std::string::npos ? std::string::npos : colon - start)));
            if (colon == std::string::npos) {
                break;
            }
            start = colon + 1;
        }
        if (parts.size() < 2 || parts.size() > 3) {
            return std::nullopt;
        }
        std::vector<long long> values;
        for (std::size_t i = 0; i < parts.size(); ++i) {
            const auto value = digits(parts[i]);
            if (!value) {
                return std::nullopt;
            }
            // Every part after the first is 0..59.
            if (i > 0 && (*value > 59 || parts[i].size() != 2)) {
                return std::nullopt;
            }
            values.push_back(*value);
        }
        if (values.size() == 2) {
            total = values[0] * kMinute + values[1] * kSecond;
        } else {
            total = values[0] * kHour + values[1] * kMinute + values[2] * kSecond;
        }
    } else if (const auto minutes = digits(text)) {
        total = *minutes * kMinute;
    } else {
        // Number + unit groups: 1h30m, 1h 30m 15s, 90s, 2 min
        std::size_t i = 0;
        bool any = false;
        int last_rank = 4;  // h=3, m=2, s=1; must go down
        while (i < text.size()) {
            while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) {
                ++i;
            }
            if (i >= text.size()) {
                break;
            }
            std::size_t j = i;
            while (j < text.size() && std::isdigit(static_cast<unsigned char>(text[j]))) {
                ++j;
            }
            const auto number = digits(text.substr(i, j - i));
            if (!number) {
                return std::nullopt;
            }
            while (j < text.size() && std::isspace(static_cast<unsigned char>(text[j]))) {
                ++j;
            }
            std::size_t k = j;
            while (k < text.size() && std::isalpha(static_cast<unsigned char>(text[k]))) {
                ++k;
            }
            const std::string unit = text.substr(j, k - j);
            Millis scale = 0;
            int rank = 0;
            if (unit == "h" || unit == "hr" || unit == "hrs" || unit == "hour" || unit == "hours") {
                scale = kHour;
                rank = 3;
            } else if (unit == "m" || unit == "min" || unit == "mins" || unit == "minute" || unit == "minutes") {
                scale = kMinute;
                rank = 2;
            } else if (unit == "s" || unit == "sec" || unit == "secs" || unit == "second" || unit == "seconds") {
                scale = kSecond;
                rank = 1;
            } else {
                return std::nullopt;
            }
            if (rank >= last_rank) {
                return std::nullopt;
            }
            last_rank = rank;
            total += *number * scale;
            if (total > kMaxDuration) {
                return std::nullopt;
            }
            any = true;
            i = k;
        }
        if (!any) {
            return std::nullopt;
        }
    }
    if (total <= 0 || total > kMaxDuration) {
        return std::nullopt;
    }
    return total;
}

std::string format_duration(Millis ms) {
    if (ms < 0) {
        ms = 0;
    }
    const Millis seconds = (ms + kSecond - 1) / kSecond;
    const long long h = seconds / 3600;
    const long long m = (seconds / 60) % 60;
    const long long s = seconds % 60;
    char text[32];
    if (h > 0) {
        std::snprintf(text, sizeof(text), "%lld:%02lld:%02lld", h, m, s);
    } else {
        std::snprintf(text, sizeof(text), "%lld:%02lld", m, s);
    }
    return text;
}

std::string describe_duration(Millis ms) {
    const Millis seconds = std::max<Millis>(0, (ms + kSecond - 1) / kSecond);
    const long long h = seconds / 3600;
    const long long m = (seconds / 60) % 60;
    const long long s = seconds % 60;
    std::string out;
    auto add = [&out](long long value, const char* unit) {
        if (!out.empty()) {
            out += ' ';
        }
        out += std::to_string(value) + unit;
    };
    if (h > 0) add(h, "h");
    if (m > 0) add(m, "m");
    if (s > 0 || out.empty()) add(s, "s");
    return out;
}

// ---------------------------------------------------------------------------
// Timers

Millis Timer::elapsed(Millis now) const {
    Millis total = banked;
    if (running()) {
        total += std::max<Millis>(0, now - started_at);  // clock set back: no negative time
    }
    return total;
}

Millis Timer::shown(Millis now) const {
    const Millis e = elapsed(now);
    return is_countdown() ? std::max<Millis>(0, duration - e) : e;
}

bool Timer::finished(Millis now) const {
    return is_countdown() && duration > 0 && elapsed(now) >= duration;
}

double Timer::progress(Millis now) const {
    if (!is_countdown() || duration <= 0) {
        return 0.0;
    }
    return std::clamp(static_cast<double>(elapsed(now)) / static_cast<double>(duration), 0.0, 1.0);
}

void Timer::start(Millis now) {
    if (running() || finished(now)) {
        return;
    }
    started_at = now > 0 ? now : 1;
}

void Timer::pause(Millis now) {
    if (!running()) {
        return;
    }
    banked = elapsed(now);
    if (is_countdown()) {
        banked = std::min(banked, duration);
    }
    started_at = 0;
}

void Timer::toggle(Millis now) {
    if (finished(now)) {
        reset();
    } else if (running()) {
        pause(now);
    } else {
        start(now);
    }
}

void Timer::reset() {
    banked = 0;
    started_at = 0;
    alerted = false;
}

void Timer::adjust(Millis delta, Millis now) {
    if (is_countdown()) {
        // Change the time left: move the length, but keep at least one second
        // left so "-1 min" on a nearly done timer does not fire it.
        const Millis e = std::min(elapsed(now), duration);
        Millis left = std::max<Millis>(0, duration - e) + delta;
        left = std::clamp<Millis>(left, kSecond, kMaxDuration);
        duration = std::min(kMaxDuration, e + left);
        if (!finished(now)) {
            alerted = false;
        }
        if (running() && elapsed(now) > duration) {
            pause(now);
        }
    } else {
        const bool was_running = running();
        pause(now);
        banked = std::clamp<Millis>(banked + delta, 0, kMaxDuration);
        if (was_running) {
            start(now);
        }
    }
}

void Timer::set_duration(Millis length) {
    duration = std::clamp<Millis>(length, kSecond, kMaxDuration);
    banked = std::min(banked, duration);
    alerted = false;
}

const std::vector<TimerTemplate>& timer_templates() {
    static const std::vector<TimerTemplate> templates = {
        {i18n::tr("Countdown..."), i18n::tr("Timer"), TimerKind::Countdown, 0},
        {i18n::tr("Stopwatch"), i18n::tr("Stopwatch"), TimerKind::Stopwatch, 0},
        {i18n::tr("Torch (1 hour)"), i18n::tr("Torch"), TimerKind::Countdown, kHour},
        {i18n::tr("Lantern (4 hours)"), i18n::tr("Lantern"), TimerKind::Countdown, 4 * kHour},
        {i18n::tr("Short rest (10 min)"), i18n::tr("Short rest"), TimerKind::Countdown, 10 * kMinute},
        {i18n::tr("Effect (1 min)"), i18n::tr("Effect"), TimerKind::Countdown, kMinute},
        {i18n::tr("Turn limit (30 s)"), i18n::tr("Turn"), TimerKind::Countdown, 30 * kSecond},
        {i18n::tr("Break (15 min)"), i18n::tr("Break"), TimerKind::Countdown, 15 * kMinute},
    };
    return templates;
}

// ---------------------------------------------------------------------------
// Alarm sounds

const std::vector<AlarmSound>& alarm_sounds() {
    static const std::vector<AlarmSound> sounds = {
        {"beeps", i18n::tr("Beeps")},
        {"chime", i18n::tr("Chime")},
        {"bell", i18n::tr("Bell")},
        {"gong", i18n::tr("Gong")},
        {"horn", i18n::tr("Horn")},
        {"drums", i18n::tr("War drums")},
        {"none", i18n::tr("Silent")},
    };
    return sounds;
}

const AlarmSound* find_alarm_sound(const std::string& id) {
    for (const auto& sound : alarm_sounds()) {
        if (id == sound.id) {
            return &sound;
        }
    }
    return nullptr;
}

std::string alarm_sound_file(const std::string& id) {
    if (id == "none" || !find_alarm_sound(id)) {
        return {};
    }
    return "audio/alarm-" + id + ".wav";
}

// ---------------------------------------------------------------------------
// Counters

int Counter::clamp(int v) const {
    if (min && v < *min) v = *min;
    if (max && v > *max) v = *max;
    return v;
}

std::optional<double> Counter::fraction() const {
    if (!min || !max || *max <= *min) {
        return std::nullopt;
    }
    return std::clamp(static_cast<double>(value - *min) / static_cast<double>(*max - *min), 0.0, 1.0);
}

const std::vector<CounterTemplate>& counter_templates() {
    static const std::vector<CounterTemplate> templates = {
        {i18n::tr("Hit points"), {i18n::tr("HP"), 10, 10, 1, 0, 10}},
        {i18n::tr("Torches"), {i18n::tr("Torches"), 6, 6, 1, 0, std::nullopt}},
        {i18n::tr("Ammo"), {i18n::tr("Ammo"), 20, 20, 1, 0, std::nullopt}},
        {i18n::tr("Rations"), {i18n::tr("Rations"), 7, 7, 1, 0, std::nullopt}},
        {i18n::tr("Gold"), {i18n::tr("Gold"), 0, 0, 10, 0, std::nullopt}},
        {i18n::tr("Uses per day"), {i18n::tr("Uses"), 3, 3, 1, 0, 3}},
        {i18n::tr("Custom"), {i18n::tr("Counter"), 0, 0, 1, std::nullopt, std::nullopt}},
    };
    return templates;
}

std::optional<int> roll_number(const std::string& raw, services::Random& random, std::string* error) {
    const std::string text = trim(raw);
    if (const auto value = plain_int(text)) {
        return value;
    }
    std::string message;
    const auto result = model::dice::roll(text, random, &message);
    if (!result) {
        if (error) {
            *error = message.empty() ? i18n::tr("Type a number or dice, e.g. d20+2") : message;
        }
        return std::nullopt;
    }
    return result->total;
}

CounterEntry parse_counter_entry(const std::string& raw, services::Random& random) {
    CounterEntry entry;
    std::string text = trim(raw);
    if (text.empty()) {
        entry.error = i18n::tr("Type a number, +3, -5 or -2d6");
        return entry;
    }
    int sign = 1;
    if (text[0] == '+' || text[0] == '-') {
        entry.relative = true;
        sign = text[0] == '-' ? -1 : 1;
        text = trim(text.substr(1));
    }
    if (text.empty() || text[0] == '+' || text[0] == '-') {
        entry.error = i18n::tr("Type a number, +3, -5 or -2d6");
        return entry;
    }
    if (const auto value = plain_int(text)) {
        entry.amount = sign * *value;
        entry.ok = true;
        return entry;
    }
    std::string message;
    const auto result = model::dice::roll(text, random, &message);
    if (!result) {
        entry.error = message.empty() ? i18n::tr("Type a number, +3, -5 or -2d6") : message;
        return entry;
    }
    entry.amount = sign * result->total;
    entry.detail = result->breakdown();
    entry.ok = true;
    return entry;
}

int apply_counter_entry(Counter& counter, const CounterEntry& entry) {
    if (!entry.ok) {
        return 0;
    }
    const int before = counter.value;
    if (entry.relative) {
        counter.adjust(entry.amount);
    } else {
        counter.set(entry.amount);
    }
    return counter.value - before;
}

// ---------------------------------------------------------------------------
// Tracker

const Combatant* Tracker::current() const {
    return turn_ < order_.size() ? &order_[turn_] : nullptr;
}

const Combatant* Tracker::next_up() const {
    if (order_.size() < 2) {
        return nullptr;
    }
    return &order_[(turn_ + 1) % order_.size()];
}

std::size_t Tracker::insert_sorted(Combatant combatant) {
    auto it = std::find_if(order_.begin(), order_.end(),
                           [&](const Combatant& other) { return other.initiative < combatant.initiative; });
    const auto index = static_cast<std::size_t>(it - order_.begin());
    order_.insert(it, std::move(combatant));
    return index;
}

std::optional<std::size_t> Tracker::add(Combatant combatant) {
    if (order_.size() >= kMaxCombatants) {
        return std::nullopt;
    }
    const bool keep_turn = !order_.empty() && started();
    const auto index = insert_sorted(std::move(combatant));
    if (keep_turn && index <= turn_) {
        ++turn_;  // keep the turn with the same combatant
    }
    return index;
}

void Tracker::remove(std::size_t index) {
    if (index >= order_.size()) {
        return;
    }
    order_.erase(order_.begin() + static_cast<std::ptrdiff_t>(index));
    if (index < turn_) {
        --turn_;
    } else if (turn_ >= order_.size()) {
        // The last one acted and was removed: the next turn starts a round.
        turn_ = 0;
        if (index == order_.size() && !order_.empty() && index > 0) {
            ++round_;
        }
    }
    if (order_.empty()) {
        turn_ = 0;
    }
}

std::size_t Tracker::set_initiative(std::size_t index, int initiative) {
    if (index >= order_.size()) {
        return index;
    }
    if (!started()) {
        // Before the first turn ends the top of the order goes first.
        Combatant moved = order_[index];
        moved.initiative = initiative;
        order_.erase(order_.begin() + static_cast<std::ptrdiff_t>(index));
        return insert_sorted(std::move(moved));
    }
    const bool was_current = index == turn_;
    Combatant moved = order_[index];
    moved.initiative = initiative;
    order_.erase(order_.begin() + static_cast<std::ptrdiff_t>(index));
    // Keep track of who has the turn by position.
    std::size_t turn = turn_;
    if (!was_current && index < turn) {
        --turn;
    }
    const auto new_index = insert_sorted(std::move(moved));
    if (was_current) {
        turn_ = new_index;
    } else {
        turn_ = turn + (new_index <= turn ? 1 : 0);
    }
    return new_index;
}

void Tracker::rename(std::size_t index, std::string name) {
    if (index < order_.size() && !name.empty()) {
        order_[index].name = std::move(name);
    }
}

void Tracker::clear() {
    order_.clear();
    turn_ = 0;
    round_ = 1;
    started_ = false;
}

bool Tracker::next() {
    started_ = true;
    if (order_.empty()) {
        ++round_;
        return true;
    }
    ++turn_;
    if (turn_ >= order_.size()) {
        turn_ = 0;
        ++round_;
        return true;
    }
    return false;
}

void Tracker::previous() {
    if (turn_ > 0) {
        --turn_;
        return;
    }
    if (round_ > 1) {
        --round_;
        turn_ = order_.empty() ? 0 : order_.size() - 1;
    }
}

void Tracker::restart() {
    round_ = 1;
    turn_ = 0;
    started_ = false;
}

services::Json Tracker::to_json() const {
    services::Json list = services::Json::array();
    for (const auto& c : order_) {
        list.push_back({{"name", c.name}, {"initiative", c.initiative}});
    }
    return {{"round", round_}, {"turn", turn_}, {"started", started_}, {"order", list}};
}

Tracker Tracker::from_json(const services::Json& json) {
    Tracker tracker;
    if (!json.is_object()) {
        return tracker;
    }
    if (const auto it = json.find("order"); it != json.end() && it->is_array()) {
        for (const auto& item : *it) {
            if (!item.is_object() || tracker.order_.size() >= kMaxCombatants) {
                continue;
            }
            Combatant c{string_field(item, "name"), number_field<int>(item, "initiative", 0)};
            if (!c.name.empty()) {
                tracker.order_.push_back(std::move(c));  // saved order is kept as is
            }
        }
    }
    tracker.round_ = std::max(1, number_field<int>(json, "round", 1));
    tracker.turn_ = clamp_index(number_field<std::size_t>(json, "turn", 0), tracker.order_.size());
    tracker.started_ = bool_field(json, "started", tracker.round_ > 1 || tracker.turn_ > 0);
    return tracker;
}

// ---------------------------------------------------------------------------
// TableTools

bool TableTools::add_timer(Timer timer) {
    if (timers_.size() >= kMaxTimers) {
        return false;
    }
    timers_.push_back(std::move(timer));
    return true;
}

bool TableTools::add_counter(Counter counter) {
    if (counters_.size() >= kMaxCounters) {
        return false;
    }
    counter.value = counter.clamp(counter.value);
    counters_.push_back(std::move(counter));
    return true;
}

void TableTools::remove_timer(std::size_t index) {
    if (index < timers_.size()) {
        timers_.erase(timers_.begin() + static_cast<std::ptrdiff_t>(index));
    }
    timer_selected = clamp_index(timer_selected, timers_.size());
}

void TableTools::remove_counter(std::size_t index) {
    if (index < counters_.size()) {
        counters_.erase(counters_.begin() + static_cast<std::ptrdiff_t>(index));
    }
    counter_selected = clamp_index(counter_selected, counters_.size());
}

std::vector<DueAlarm> TableTools::collect_finished(Millis now) {
    std::vector<DueAlarm> done;
    for (auto& timer : timers_) {
        if (timer.finished(now) && !timer.alerted) {
            DueAlarm alarm;
            alarm.name = timer.name;
            alarm.sound = sound_for(timer);
            timer.pause(now);  // stop at 0:00
            timer.alerted = true;
            done.push_back(std::move(alarm));
        }
    }
    return done;
}

std::size_t TableTools::running_count() const {
    return static_cast<std::size_t>(
        std::count_if(timers_.begin(), timers_.end(), [](const Timer& t) { return t.running(); }));
}

std::string TableTools::sound_for(const Timer& timer) const {
    if (!timer.sound.empty() && find_alarm_sound(timer.sound)) {
        return timer.sound;
    }
    return find_alarm_sound(default_sound) ? default_sound : std::string(kDefaultAlarmSound);
}

std::vector<DueAlarm> TableTools::due_alarms(Millis now) const {
    std::vector<DueAlarm> due;
    for (const auto& timer : timers_) {
        if (timer.running() && timer.finished(now) && !timer.alerted) {
            DueAlarm alarm;
            alarm.key = timer.name + "|" + std::to_string(timer.started_at) + "|" + std::to_string(timer.banked) +
                        "|" + std::to_string(timer.duration);
            alarm.name = timer.name;
            alarm.sound = sound_for(timer);
            due.push_back(std::move(alarm));
        }
    }
    return due;
}

std::optional<Millis> TableTools::next_alarm_at() const {
    std::optional<Millis> next;
    for (const auto& timer : timers_) {
        if (timer.running() && timer.is_countdown() && !timer.alerted) {
            const Millis at = timer.started_at + (timer.duration - timer.banked);
            if (!next || at < *next) {
                next = at;
            }
        }
    }
    return next;
}

services::Json TableTools::to_json() const {
    services::Json timers = services::Json::array();
    for (const auto& t : timers_) {
        timers.push_back({
            {"name", t.name},
            {"kind", t.is_countdown() ? "countdown" : "stopwatch"},
            {"duration", t.duration},
            {"banked", t.banked},
            {"started_at", t.started_at},
            {"alerted", t.alerted},
            {"sound", t.sound},
        });
    }
    services::Json counters = services::Json::array();
    for (const auto& c : counters_) {
        counters.push_back({
            {"name", c.name},
            {"value", c.value},
            {"start", c.start},
            {"step", c.step},
            {"min", optional_json(c.min)},
            {"max", optional_json(c.max)},
        });
    }
    return {
        {"version", 1},
        {"tab", tab},
        {"timer_selected", timer_selected},
        {"counter_selected", counter_selected},
        {"combatant_selected", combatant_selected},
        {"muted", muted},
        {"default_sound", default_sound},
        {"timers", timers},
        {"counters", counters},
        {"tracker", tracker_.to_json()},
    };
}

TableTools TableTools::with_defaults() {
    TableTools tools;
    Timer torch;
    torch.name = i18n::tr("Torch");
    torch.duration = kHour;
    tools.timers_.push_back(torch);
    tools.counters_.push_back(counter_templates()[0].counter);
    tools.counters_.push_back(counter_templates()[1].counter);
    return tools;
}

TableTools TableTools::from_json(const services::Json& json) {
    if (!json.is_object()) {
        return with_defaults();
    }
    TableTools tools;
    tools.tab = std::clamp(number_field<int>(json, "tab", 0), 0, 2);
    tools.muted = bool_field(json, "muted", false);
    if (const auto sound = string_field(json, "default_sound"); find_alarm_sound(sound)) {
        tools.default_sound = sound;
    }

    if (const auto it = json.find("timers"); it != json.end() && it->is_array()) {
        for (const auto& item : *it) {
            if (!item.is_object() || tools.timers_.size() >= kMaxTimers) {
                continue;
            }
            Timer t;
            t.name = string_field(item, "name");
            t.kind = string_field(item, "kind") == "stopwatch" ? TimerKind::Stopwatch : TimerKind::Countdown;
            t.duration = std::clamp<Millis>(number_field<Millis>(item, "duration", 0), 0, kMaxDuration);
            t.banked = std::clamp<Millis>(number_field<Millis>(item, "banked", 0), 0, kMaxDuration);
            t.started_at = std::max<Millis>(0, number_field<Millis>(item, "started_at", 0));
            t.alerted = bool_field(item, "alerted", false);
            if (const auto sound = string_field(item, "sound"); find_alarm_sound(sound)) {
                t.sound = sound;
            }
            if (t.name.empty() || (t.is_countdown() && t.duration <= 0)) {
                continue;
            }
            tools.timers_.push_back(std::move(t));
        }
    }
    if (const auto it = json.find("counters"); it != json.end() && it->is_array()) {
        for (const auto& item : *it) {
            if (!item.is_object() || tools.counters_.size() >= kMaxCounters) {
                continue;
            }
            Counter c;
            c.name = string_field(item, "name");
            c.min = optional_int(item, "min");
            c.max = optional_int(item, "max");
            if (c.min && c.max && *c.min > *c.max) {
                c.max.reset();
            }
            c.step = std::max(1, number_field<int>(item, "step", 1));
            c.start = number_field<int>(item, "start", 0);
            c.value = c.clamp(number_field<int>(item, "value", c.start));
            if (!c.name.empty()) {
                tools.counters_.push_back(std::move(c));
            }
        }
    }
    if (const auto it = json.find("tracker"); it != json.end()) {
        tools.tracker_ = Tracker::from_json(*it);
    }
    tools.timer_selected = clamp_index(number_field<std::size_t>(json, "timer_selected", 0), tools.timers_.size());
    tools.counter_selected =
        clamp_index(number_field<std::size_t>(json, "counter_selected", 0), tools.counters_.size());
    tools.combatant_selected =
        clamp_index(number_field<std::size_t>(json, "combatant_selected", 0), tools.tracker_.order().size());
    return tools;
}

std::string next_copy_name(const std::string& name, const std::vector<std::string>& taken) {
    // Split a trailing " N".
    std::string base = name;
    int number = 1;
    if (const auto space = name.rfind(' '); space != std::string::npos && space + 1 < name.size()) {
        if (const auto value = digits(name.substr(space + 1)); value && *value < 100000) {
            base = name.substr(0, space);
            number = static_cast<int>(*value);
        }
    }
    for (int n = number + 1; n < number + 1000; ++n) {
        std::string candidate = base + " " + std::to_string(n);
        if (std::find(taken.begin(), taken.end(), candidate) == taken.end()) {
            return candidate;
        }
    }
    return base + " +";
}

} // namespace model::table
