#pragma once

namespace aicraft {

class BetaTimer {
public:
    explicit BetaTimer(float ticks_per_second);

    void update_timer();

    float ticks_per_second;
    int elapsed_ticks = 0;
    float render_partial_ticks = 0.0f;
    float timer_speed = 1.0f;
    float elapsed_partial_ticks = 0.0f;

private:
    double last_hr_time_ = 0.0;
    long long last_sync_sys_clock_ = 0;
    long long last_sync_hr_clock_ = 0;
    long long accumulated_sys_delta_ = 0;
    double time_sync_adjustment_ = 1.0;
};

}  // namespace aicraft
