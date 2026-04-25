#include "beta_timer.h"

#include <algorithm>
#include <chrono>

namespace aicraft {
namespace {

long long current_system_millis() {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

long long current_steady_millis() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

}  // namespace

BetaTimer::BetaTimer(float ticks_per_second_in)
    : ticks_per_second(ticks_per_second_in),
      last_sync_sys_clock_(current_system_millis()),
      last_sync_hr_clock_(current_steady_millis()) {}

void BetaTimer::update_timer() {
    const long long system_now = current_system_millis();
    const long long system_delta = system_now - last_sync_sys_clock_;
    const long long steady_now = current_steady_millis();
    const double steady_seconds = static_cast<double>(steady_now) / 1000.0;

    if (system_delta > 1000LL || system_delta < 0LL) {
        last_hr_time_ = steady_seconds;
    } else {
        accumulated_sys_delta_ += system_delta;
        if (accumulated_sys_delta_ > 1000LL) {
            const long long steady_delta = steady_now - last_sync_hr_clock_;
            if (steady_delta > 0LL) {
                const double adjustment =
                    static_cast<double>(accumulated_sys_delta_) / static_cast<double>(steady_delta);
                time_sync_adjustment_ += (adjustment - time_sync_adjustment_) * 0.2;
            }

            last_sync_hr_clock_ = steady_now;
            accumulated_sys_delta_ = 0LL;
        }

        if (accumulated_sys_delta_ < 0LL) {
            last_sync_hr_clock_ = steady_now;
        }
    }

    last_sync_sys_clock_ = system_now;

    double delta_seconds = (steady_seconds - last_hr_time_) * time_sync_adjustment_;
    last_hr_time_ = steady_seconds;
    delta_seconds = std::clamp(delta_seconds, 0.0, 1.0);

    elapsed_partial_ticks += static_cast<float>(
        delta_seconds * static_cast<double>(timer_speed) * static_cast<double>(ticks_per_second));
    elapsed_ticks = static_cast<int>(elapsed_partial_ticks);
    elapsed_partial_ticks -= static_cast<float>(elapsed_ticks);
    elapsed_ticks = std::min(elapsed_ticks, 10);
    render_partial_ticks = elapsed_partial_ticks;
}

}  // namespace aicraft
