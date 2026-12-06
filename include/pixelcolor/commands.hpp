// Command builders (commands/*.py). Each returns a SendPlan; nothing here touches BLE.
// Validation failures throw std::invalid_argument (Python: ValueError).
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "pixelcolor/device_info.hpp"
#include "pixelcolor/types.hpp"

namespace pixelcolor {

enum class TimerAction : uint8_t { Stop = 0, Start = 1, Pause = 2 };
TimerAction parse_timer_action(const std::string& s);  // "start"/"pause"/"stop"/"0"/"1"/"2"

// Schedule day bitmask (set_schedule.py). Bit 0 is always set on the wire.
namespace ScheduleDay {
inline constexpr uint8_t Mon = 0x02, Tue = 0x04, Wed = 0x08, Thu = 0x10,
                         Fri = 0x20, Sun = 0x40, Sat = 0x80;
}
// "mon,sat" -> mask; empty -> 0xFF (all days)
uint8_t parse_schedule_days(const std::string& csv);

SendPlan clear();
SendPlan delete_slot(int n);                  // 0..255
SendPlan set_brightness(int level);           // 0..100
SendPlan set_orientation(int orientation);    // 0..3
SendPlan set_power(bool on);
SendPlan show_slot(int number);
SendPlan set_fun_mode(bool enable);
SendPlan set_pixel(int x, int y, const std::string& rrggbb, const DeviceInfo* di = nullptr);
SendPlan set_timer(TimerAction a);
SendPlan set_scores(int p1, int p2);          // 0..99 each
SendPlan set_time(int hour, int minute, int second);
SendPlan set_time_now();
SendPlan set_clock_mode(int style, const std::string& date_ddmmyyyy, bool show_date, bool format_24);
SendPlan set_rhythm_mode(int style, const std::vector<int>& levels);  // 11 levels 0..15
SendPlan set_rhythm_mode_2(int style, int t);
SendPlan set_schedule(int hour, int minute, bool on, uint8_t days_mask = 0xFF, int slot = 0);

// ---- string-driven dispatcher (the equivalent of commands.COMMANDS + cli.py) ----
struct CommandArgs {
    std::vector<std::string> positional;
    std::map<std::string, std::string> keyword;  // keys normalised: '-' -> '_'
};
// Splits "key=value" params the way lib/args.py does.
CommandArgs parse_command_args(const std::vector<std::string>& params);

// Names of all registered commands (same set as Python's COMMANDS).
std::vector<std::string> command_names();

// Builds the plan for a named command. `di` is injected for commands that use it
// (send_text, send_image, set_pixel). Throws std::invalid_argument on bad input / unknown command.
SendPlan build_command(const std::string& name, const CommandArgs& args, const DeviceInfo* di);

bool parse_bool(const std::string& s);

}  // namespace pixelcolor
