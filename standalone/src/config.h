#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace aicraft {

struct RuntimeConfig {
    int window_width = 1280;
    int window_height = 720;
    bool fullscreen = false;
    bool vsync = false;
    int fps_cap = 0;
    float music_volume = 1.0f;
    float sound_volume = 1.0f;
    int gui_scale = 0;
    float mouse_sensitivity = 0.5f;
    bool invert_mouse = false;
    int render_distance = 0;
    bool view_bobbing = true;
    bool anaglyph = false;
    bool advanced_opengl = false;
    int framerate_limit = 1;
    int difficulty = 2;
    float fov_degrees = 70.0f;
    int render_distance_chunks = 8;
    bool fancy_graphics = true;
    bool ambient_occlusion = true;
    std::int64_t world_seed = 173LL;
};

bool load_or_create_config(
    const std::filesystem::path& config_path,
    RuntimeConfig& config,
    std::string& warning_message);

bool save_config(const std::filesystem::path& config_path, const RuntimeConfig& config);

}  // namespace aicraft
