#include "pixelcolor/commands.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <functional>
#include <stdexcept>

#include "pixelcolor/image.hpp"
#include "pixelcolor/text.hpp"

namespace pixelcolor {

using std::invalid_argument;

namespace {

void check_range(long v, long lo, long hi, const std::string& what) {
    if (v < lo || v > hi)
        throw invalid_argument(what + " must be between " + std::to_string(lo) + " and " + std::to_string(hi));
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

int to_int(const std::string& s, const std::string& what) {
    try {
        size_t pos = 0;
        int v = std::stoi(trim(s), &pos);
        if (pos != trim(s).size()) throw invalid_argument("");
        return v;
    } catch (...) {
        throw invalid_argument("Invalid " + what + ": '" + s + "' (expected an integer)");
    }
}

// Days since 1970-01-01 (Howard Hinnant's algorithm)
long days_from_civil(long y, unsigned m, unsigned d) {
    y -= m <= 2;
    const long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = unsigned(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + long(doe) - 719468;
}
// Python's datetime.weekday()+1 : Monday=1 .. Sunday=7
int iso_weekday(long y, unsigned m, unsigned d) {
    long z = days_from_civil(y, m, d);          // 1970-01-01 was a Thursday
    long w = ((z % 7) + 7 + 3) % 7;            // Monday=0
    return int(w) + 1;
}

}  // namespace

bool parse_bool(const std::string& s) {
    std::string v = lower(trim(s));
    return v == "true" || v == "1" || v == "yes" || v == "on";
}

// ------------------------------------------------------------------ simple commands

SendPlan clear() { return single_window_plan("clear", {4, 0, 3, 0x80}); }

SendPlan delete_slot(int n) {
    check_range(n, 0, 255, "Slot index");
    return single_window_plan("delete_slot", {7, 0, 2, 1, 1, 0, uint8_t(n)});
}

SendPlan set_brightness(int level) {
    check_range(level, 0, 100, "Brightness level");
    return single_window_plan("set_brightness", {5, 0, 4, 0x80, uint8_t(level)});
}

SendPlan set_orientation(int o) {
    check_range(o, 0, 3, "Orientation");
    return single_window_plan("set_orientation", {5, 0, 6, 0x80, uint8_t(o)});
}

SendPlan set_power(bool on) { return single_window_plan("set_power", {5, 0, 7, 1, uint8_t(on ? 1 : 0)}); }

SendPlan show_slot(int number) {
    return single_window_plan("show_slot", {7, 0, 8, 0x80, 1, 0, uint8_t(number & 0xFF)});
}

SendPlan set_fun_mode(bool enable) {
    return single_window_plan("set_fun_mode", {5, 0, 4, 1, uint8_t(enable ? 1 : 0)});
}

SendPlan set_pixel(int x, int y, const std::string& color, const DeviceInfo* di) {
    if (di && !(0 <= x && x <= di->width - 1 && 0 <= y && y <= di->height - 1))
        throw invalid_argument("Invalid coordinates range. Range are x[0:" + std::to_string(di->width - 1) +
                               "] y[0:" + std::to_string(di->height - 1) + "]");
    check_range(x, 0, 255, "x");
    check_range(y, 0, 255, "y");
    if (color.size() != 6 || !std::all_of(color.begin(), color.end(), [](unsigned char c) { return std::isxdigit(c); }))
        throw invalid_argument("Color must be a 6-character hexadecimal string.");
    Bytes rgb = from_hex(color);
    // requires_ack = False
    return single_window_plan("set_pixel", {10, 0, 5, 1, 0, rgb[0], rgb[1], rgb[2], uint8_t(x), uint8_t(y)}, false);
}

TimerAction parse_timer_action(const std::string& s) {
    std::string c = lower(trim(s));
    std::replace(c.begin(), c.end(), '-', '_');
    if (c == "stop" || c == "0") return TimerAction::Stop;
    if (c == "start" || c == "1") return TimerAction::Start;
    if (c == "pause" || c == "2") return TimerAction::Pause;
    throw invalid_argument("Invalid timer action: '" + s + "'. Expected stop, start, pause (or 0, 1, 2).");
}

SendPlan set_timer(TimerAction a) { return single_window_plan("set_timer", {5, 0, 9, 0x80, uint8_t(a)}); }

SendPlan set_scores(int p1, int p2) {
    check_range(p1, 0, 99, "score_p1");
    check_range(p2, 0, 99, "score_p2");
    return single_window_plan("set_scores", {8, 0, 0x0A, 0x80, uint8_t(p1), 0, uint8_t(p2), 0});
}

SendPlan set_time(int h, int m, int s) {
    check_range(h, 0, 23, "Hour");
    check_range(m, 0, 59, "Minute");
    check_range(s, 0, 59, "Second");
    return single_window_plan("set_time", {8, 0, 1, 0x80, uint8_t(h), uint8_t(m), uint8_t(s), 0});
}

static std::tm local_now() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return tm;
}

SendPlan set_time_now() {
    std::tm tm = local_now();
    return set_time(tm.tm_hour, tm.tm_min, tm.tm_sec);
}

SendPlan set_clock_mode(int style, const std::string& date, bool show_date, bool format_24) {
    int day, month, year, dow;
    if (date.empty()) {
        std::tm tm = local_now();
        day = tm.tm_mday;
        month = tm.tm_mon + 1;
        year = (tm.tm_year + 1900) % 100;
        dow = iso_weekday(tm.tm_year + 1900, month, day);
    } else {
        // "DD/MM/YYYY" (or YY). NOTE: the Python code rejects 4-digit years because it range-checks the
        // raw year against 0..99; this port accepts both and uses 20YY for two-digit years.
        int parts[3];
        size_t pos = 0;
        for (int i = 0; i < 3; ++i) {
            size_t nx = date.find('/', pos);
            if ((i < 2) == (nx == std::string::npos)) throw invalid_argument("Invalid date format: " + date);
            parts[i] = to_int(date.substr(pos, nx == std::string::npos ? std::string::npos : nx - pos), "date");
            pos = nx + 1;
        }
        day = parts[0];
        month = parts[1];
        int y = parts[2];
        int full = y < 100 ? 2000 + y : y;
        year = full % 100;
        check_range(month, 1, 12, "Month");
        check_range(day, 1, 31, "Day");
        dow = iso_weekday(full, month, day);
    }
    check_range(style, 0, 8, "Clock style");
    check_range(month, 1, 12, "Month");
    check_range(day, 1, 31, "Day");
    return single_window_plan("set_clock_mode",
                              {11, 0, 6, 1, uint8_t(style), uint8_t(format_24), uint8_t(show_date), uint8_t(year),
                               uint8_t(month), uint8_t(day), uint8_t(dow)});
}

SendPlan set_rhythm_mode(int style, const std::vector<int>& levels) {
    if (!(0 <= style && style <= 4))
        throw invalid_argument("rhythm mode style must be between 0 and 4, got " + std::to_string(style));
    if (levels.size() != 11) throw invalid_argument("rhythm mode needs exactly 11 levels");
    Bytes p{16, 0, 1, 2, uint8_t(style)};
    for (size_t i = 0; i < levels.size(); ++i) {
        if (!(0 <= levels[i] && levels[i] <= 15))
            throw invalid_argument("level " + std::to_string(i + 1) + " must be between 0 and 15, got " +
                                   std::to_string(levels[i]));
        p.push_back(uint8_t(levels[i]));
    }
    return single_window_plan("set_rhythm_mode", std::move(p), true);
}

SendPlan set_rhythm_mode_2(int style, int t) {
    if (!(0 <= style && style <= 1))
        throw invalid_argument("rhythm mode style must be between 0 and 1, got " + std::to_string(style));
    if (!(0 <= t && t <= 7)) throw invalid_argument("Level (t) must be between 0 and 7, got " + std::to_string(t));
    return single_window_plan("set_rhythm_mode_2", {6, 0, 0, 2, uint8_t(t), uint8_t(style)});
}

uint8_t parse_schedule_days(const std::string& csv) {
    if (trim(csv).empty()) return 0xFF;
    uint8_t mask = 1;
    size_t pos = 0;
    while (pos <= csv.size()) {
        size_t nx = csv.find(',', pos);
        std::string k = lower(trim(csv.substr(pos, nx == std::string::npos ? std::string::npos : nx - pos)));
        if (k == "mon") mask |= ScheduleDay::Mon;
        else if (k == "tue") mask |= ScheduleDay::Tue;
        else if (k == "wed") mask |= ScheduleDay::Wed;
        else if (k == "thu") mask |= ScheduleDay::Thu;
        else if (k == "fri") mask |= ScheduleDay::Fri;
        else if (k == "sat") mask |= ScheduleDay::Sat;
        else if (k == "sun") mask |= ScheduleDay::Sun;
        else throw invalid_argument("Unknown day: '" + k + "'. Expected: mon,tue,wed,thu,fri,sat,sun");
        if (nx == std::string::npos) break;
        pos = nx + 1;
    }
    return mask;
}

SendPlan set_schedule(int hour, int minute, bool on, uint8_t days, int slot) {
    check_range(hour, 0, 23, "Hour");
    check_range(minute, 0, 59, "Minute");
    check_range(slot, 0, 255, "Slot");
    return single_window_plan("set_schedule",
                              {9, 0, 0x11, 0x80, uint8_t(on ? 1 : 0), uint8_t(slot), days, uint8_t(hour), uint8_t(minute)});
}

// ------------------------------------------------------------------ dispatcher

CommandArgs parse_command_args(const std::vector<std::string>& params) {
    CommandArgs a;
    for (const auto& p : params) {
        size_t eq = p.find('=');
        if (eq != std::string::npos) {
            std::string k = p.substr(0, eq);
            std::replace(k.begin(), k.end(), '-', '_');
            a.keyword[k] = p.substr(eq + 1);
        } else {
            a.positional.push_back(p);
        }
    }
    return a;
}

namespace {

// Resolves an argument by keyword first, otherwise by positional index.
struct Reader {
    const CommandArgs& a;
    std::optional<std::string> get(const char* name, size_t idx) const {
        auto it = a.keyword.find(name);
        if (it != a.keyword.end()) return it->second;
        if (idx < a.positional.size()) return a.positional[idx];
        return std::nullopt;
    }
    std::string str(const char* n, size_t i, const std::string& def) const { return get(n, i).value_or(def); }
    std::string req(const char* n, size_t i, const std::string& cmd) const {
        auto v = get(n, i);
        if (!v) throw invalid_argument(cmd + "() missing required argument: '" + n + "'");
        return *v;
    }
    int num(const char* n, size_t i, int def) const {
        auto v = get(n, i);
        return v ? to_int(*v, n) : def;
    }
    int req_num(const char* n, size_t i, const std::string& cmd) const { return to_int(req(n, i, cmd), n); }
    bool boolean(const char* n, size_t i, bool def) const {
        auto v = get(n, i);
        return v ? parse_bool(*v) : def;
    }
};

using Builder = std::function<SendPlan(const Reader&, const DeviceInfo*)>;

const std::map<std::string, Builder>& registry() {
    static const std::map<std::string, Builder> r = {
        {"clear", [](const Reader&, const DeviceInfo*) { return clear(); }},
        {"set_brightness", [](const Reader& a, const DeviceInfo*) { return set_brightness(a.req_num("level", 0, "set_brightness")); }},
        {"set_clock_mode", [](const Reader& a, const DeviceInfo*) {
             return set_clock_mode(a.num("style", 0, 1), a.str("date", 1, ""), a.boolean("show_date", 2, true),
                                   a.boolean("format_24", 3, true));
         }},
        {"set_rhythm_mode", [](const Reader& a, const DeviceInfo*) {
             std::vector<int> lv;
             for (int i = 1; i <= 11; ++i) lv.push_back(a.num(("l" + std::to_string(i)).c_str(), size_t(i), 0));
             return set_rhythm_mode(a.num("style", 0, 0), lv);
         }},
        {"set_rhythm_mode_2", [](const Reader& a, const DeviceInfo*) { return set_rhythm_mode_2(a.num("style", 0, 0), a.num("t", 1, 0)); }},
        {"set_time", [](const Reader& a, const DeviceInfo*) {
             std::tm tm = local_now();
             return set_time(a.num("hour", 0, tm.tm_hour), a.num("minute", 1, tm.tm_min), a.num("second", 2, tm.tm_sec));
         }},
        {"set_fun_mode", [](const Reader& a, const DeviceInfo*) { return set_fun_mode(a.boolean("enable", 0, false)); }},
        {"set_pixel", [](const Reader& a, const DeviceInfo* di) {
             return set_pixel(a.req_num("x", 0, "set_pixel"), a.req_num("y", 1, "set_pixel"), a.req("color", 2, "set_pixel"), di);
         }},
        {"set_timer", [](const Reader& a, const DeviceInfo*) { return set_timer(parse_timer_action(a.req("action", 0, "set_timer"))); }},
        {"set_scores", [](const Reader& a, const DeviceInfo*) { return set_scores(a.num("score_p1", 0, 0), a.num("score_p2", 1, 0)); }},
        {"delete", [](const Reader& a, const DeviceInfo*) { return delete_slot(a.req_num("n", 0, "delete")); }},
        {"send_text", [](const Reader& a, const DeviceInfo* di) {
             TextOptions o;
             o.rainbow_mode = a.num("rainbow_mode", 1, 0);
             o.animation = parse_animation(a.str("animation", 2, "static"));
             o.save_slot = a.num("save_slot", 3, 0);
             o.speed = a.num("speed", 4, 80);
             o.color = a.str("color", 5, "ffffff");
             if (auto bg = a.get("bg_color", 6)) o.bg_color = *bg;
             o.font = FontConfig::from_string(a.str("font", 7, "UNIFONT"));
             if (auto ch = a.get("char_height", 8)) o.char_height = to_int(*ch, "char_height");
             return send_text(a.req("text", 0, "send_text"), o, di);
         }},
        {"set_orientation", [](const Reader& a, const DeviceInfo*) { return set_orientation(a.num("orientation", 0, 0)); }},
        // NB: Python's signature is (path, resize_method, device_info, save_slot); device_info is injected,
        // so here positional order is path, resize_method, save_slot.
        {"send_image", [](const Reader& a, const DeviceInfo* di) {
             return send_image(a.req("path", 0, "send_image"), parse_resize_method(a.str("resize_method", 1, "crop")), di,
                               a.num("save_slot", 2, 0));
         }},
        {"send_image_hex", [](const Reader& a, const DeviceInfo* di) {
             return send_image_hex(a.req("hex_string", 0, "send_image_hex"), a.req("file_extension", 1, "send_image_hex"),
                                   parse_resize_method(a.str("resize_method", 2, "crop")), di, a.num("save_slot", 3, 0));
         }},
        {"set_power", [](const Reader& a, const DeviceInfo*) { return set_power(a.boolean("on", 0, true)); }},
        {"show_slot", [](const Reader& a, const DeviceInfo*) { return show_slot(a.req_num("number", 0, "show_slot")); }},
        {"set_schedule", [](const Reader& a, const DeviceInfo*) {
             return set_schedule(a.req_num("hour", 0, "set_schedule"), a.req_num("minute", 1, "set_schedule"),
                                 parse_bool(a.req("on", 2, "set_schedule")), parse_schedule_days(a.str("days", 3, "")),
                                 a.num("slot", 4, 0));
         }},
    };
    return r;
}

}  // namespace

std::vector<std::string> command_names() {
    std::vector<std::string> v;
    for (auto& kv : registry()) v.push_back(kv.first);
    return v;
}

SendPlan build_command(const std::string& name, const CommandArgs& args, const DeviceInfo* di) {
    auto it = registry().find(name);
    if (it == registry().end()) throw invalid_argument("Unknown command: " + name);
    return it->second(Reader{args}, di);
}

}  // namespace pixelcolor
