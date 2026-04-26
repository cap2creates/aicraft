#include "config.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <optional>
#include <sstream>
#include <string_view>
#include <vector>

namespace aicraft {
namespace {

int chunk_radius_for_render_distance(int render_distance) {
    static constexpr int kChunkRadii[] = {8, 6, 4, 2};
    return kChunkRadii[std::clamp(render_distance, 0, 3)];
}

int render_distance_from_legacy_chunks(int chunk_radius) {
    if (chunk_radius >= 8) {
        return 0;
    }
    if (chunk_radius >= 6) {
        return 1;
    }
    if (chunk_radius >= 4) {
        return 2;
    }
    return 3;
}

std::string serialize_config(const RuntimeConfig& config) {
    std::ostringstream stream;
    const int render_distance = std::clamp(config.render_distance, 0, 3);
    stream << "{\n"
           << "  \"window_width\": " << config.window_width << ",\n"
           << "  \"window_height\": " << config.window_height << ",\n"
           << "  \"fullscreen\": " << (config.fullscreen ? "true" : "false") << ",\n"
           << "  \"vsync\": " << (config.vsync ? "true" : "false") << ",\n"
           << "  \"fps_cap\": " << config.fps_cap << ",\n"
           << "  \"music_volume\": " << config.music_volume << ",\n"
           << "  \"sound_volume\": " << config.sound_volume << ",\n"
           << "  \"gui_scale\": " << config.gui_scale << ",\n"
           << "  \"mouse_sensitivity\": " << config.mouse_sensitivity << ",\n"
           << "  \"invert_mouse\": " << (config.invert_mouse ? "true" : "false") << ",\n"
           << "  \"render_distance\": " << render_distance << ",\n"
           << "  \"view_bobbing\": " << (config.view_bobbing ? "true" : "false") << ",\n"
           << "  \"anaglyph\": " << (config.anaglyph ? "true" : "false") << ",\n"
           << "  \"advanced_opengl\": " << (config.advanced_opengl ? "true" : "false") << ",\n"
           << "  \"framerate_limit\": " << config.framerate_limit << ",\n"
           << "  \"difficulty\": " << config.difficulty << ",\n"
           << "  \"fov_degrees\": " << config.fov_degrees << ",\n"
           << "  \"render_distance_chunks\": " << chunk_radius_for_render_distance(render_distance) << ",\n"
           << "  \"fancy_graphics\": " << (config.fancy_graphics ? "true" : "false") << ",\n"
           << "  \"ambient_occlusion\": " << (config.ambient_occlusion ? "true" : "false") << ",\n"
           << "  \"world_seed\": " << config.world_seed << "\n"
           << "}\n";
    return stream.str();
}

bool write_config(const std::filesystem::path& config_path, const RuntimeConfig& config) {
    std::error_code error_code;
    std::filesystem::create_directories(config_path.parent_path(), error_code);
    std::ofstream output(config_path, std::ios::binary | std::ios::trunc);
    if (!output) {
        return false;
    }

    output << serialize_config(config);
    return output.good();
}

std::optional<std::string> extract_raw_value(std::string_view json, std::string_view key) {
    const std::string marker = "\"" + std::string(key) + "\"";
    std::size_t marker_pos = json.find(marker);
    if (marker_pos == std::string_view::npos) {
        return std::nullopt;
    }

    std::size_t colon_pos = json.find(':', marker_pos + marker.size());
    if (colon_pos == std::string_view::npos) {
        return std::nullopt;
    }

    std::size_t value_pos = colon_pos + 1;
    while (value_pos < json.size() && std::isspace(static_cast<unsigned char>(json[value_pos])) != 0) {
        ++value_pos;
    }
    if (value_pos >= json.size()) {
        return std::nullopt;
    }

    std::size_t end_pos = value_pos;
    const char first = json[value_pos];
    if (first == 't' || first == 'f') {
        while (end_pos < json.size() && std::isalpha(static_cast<unsigned char>(json[end_pos])) != 0) {
            ++end_pos;
        }
    } else if (first == '-' || first == '+' || std::isdigit(static_cast<unsigned char>(first)) != 0) {
        bool seen_decimal = false;
        bool seen_exponent = false;
        ++end_pos;
        while (end_pos < json.size()) {
            const char current = json[end_pos];
            if (std::isdigit(static_cast<unsigned char>(current)) != 0) {
                ++end_pos;
                continue;
            }
            if (current == '.' && !seen_decimal && !seen_exponent) {
                seen_decimal = true;
                ++end_pos;
                continue;
            }
            if ((current == 'e' || current == 'E') && !seen_exponent) {
                seen_exponent = true;
                ++end_pos;
                if (end_pos < json.size() && (json[end_pos] == '+' || json[end_pos] == '-')) {
                    ++end_pos;
                }
                continue;
            }
            break;
        }
    } else {
        return std::nullopt;
    }

    return std::string(json.substr(value_pos, end_pos - value_pos));
}

void append_problem(std::vector<std::string>& problems, const std::string& text) {
    problems.push_back(text);
}

bool parse_bool(std::string_view raw, bool& out_value) {
    if (raw == "true") {
        out_value = true;
        return true;
    }
    if (raw == "false") {
        out_value = false;
        return true;
    }
    return false;
}

bool parse_int(std::string_view raw, int& out_value) {
    try {
        out_value = std::stoi(std::string(raw));
        return true;
    } catch (...) {
        return false;
    }
}

bool parse_float(std::string_view raw, float& out_value) {
    try {
        out_value = std::stof(std::string(raw));
        return true;
    } catch (...) {
        return false;
    }
}

bool parse_long_long(std::string_view raw, std::int64_t& out_value) {
    try {
        out_value = std::stoll(std::string(raw));
        return true;
    } catch (...) {
        return false;
    }
}

void clamp_config(RuntimeConfig& config) {
    if (config.window_width < 320) {
        config.window_width = 320;
    }
    if (config.window_height < 200) {
        config.window_height = 200;
    }
    if (config.fps_cap < 0) {
        config.fps_cap = 0;
    }
    if (config.music_volume < 0.0f) {
        config.music_volume = 0.0f;
    }
    if (config.music_volume > 1.0f) {
        config.music_volume = 1.0f;
    }
    if (config.sound_volume < 0.0f) {
        config.sound_volume = 0.0f;
    }
    if (config.sound_volume > 1.0f) {
        config.sound_volume = 1.0f;
    }
    if (config.gui_scale < 0) {
        config.gui_scale = 0;
    }
    if (config.gui_scale > 3) {
        config.gui_scale = 3;
    }
    if (config.mouse_sensitivity < 0.0f) {
        config.mouse_sensitivity = 0.0f;
    }
    if (config.mouse_sensitivity > 1.0f) {
        config.mouse_sensitivity = 1.0f;
    }
    if (config.render_distance < 0) {
        config.render_distance = 0;
    }
    if (config.render_distance > 3) {
        config.render_distance = 3;
    }
    if (config.framerate_limit < 0) {
        config.framerate_limit = 0;
    }
    if (config.framerate_limit > 2) {
        config.framerate_limit = 2;
    }
    if (config.difficulty < 0) {
        config.difficulty = 0;
    }
    if (config.difficulty > 3) {
        config.difficulty = 3;
    }
    if (config.fov_degrees < 30.0f) {
        config.fov_degrees = 30.0f;
    }
    if (config.fov_degrees > 110.0f) {
        config.fov_degrees = 110.0f;
    }
    if (config.render_distance_chunks < 2) {
        config.render_distance_chunks = 2;
    }
    if (config.render_distance_chunks > 16) {
        config.render_distance_chunks = 16;
    }
    config.render_distance_chunks = chunk_radius_for_render_distance(config.render_distance);
}

}  // namespace

bool save_config(const std::filesystem::path& config_path, const RuntimeConfig& config) {
    return write_config(config_path, config);
}

bool load_or_create_config(
    const std::filesystem::path& config_path,
    RuntimeConfig& config,
    std::string& warning_message) {
    warning_message.clear();

    if (!std::filesystem::exists(config_path)) {
        return write_config(config_path, config);
    }

    std::ifstream input(config_path, std::ios::binary);
    if (!input) {
        warning_message = "Failed to read config file; using defaults in memory.";
        return true;
    }

    std::ostringstream buffer;
    buffer << input.rdbuf();
    const std::string json = buffer.str();
    std::vector<std::string> problems;

    auto load_int = [&](const char* key, int& destination) {
        const auto raw = extract_raw_value(json, key);
        if (!raw.has_value()) {
            append_problem(problems, std::string(key));
            return;
        }

        int parsed = 0;
        if (!parse_int(*raw, parsed)) {
            append_problem(problems, std::string(key));
            return;
        }

        destination = parsed;
    };

    auto load_bool = [&](const char* key, bool& destination) {
        const auto raw = extract_raw_value(json, key);
        if (!raw.has_value()) {
            append_problem(problems, std::string(key));
            return;
        }

        bool parsed = false;
        if (!parse_bool(*raw, parsed)) {
            append_problem(problems, std::string(key));
            return;
        }

        destination = parsed;
    };

    auto load_float = [&](const char* key, float& destination) {
        const auto raw = extract_raw_value(json, key);
        if (!raw.has_value()) {
            append_problem(problems, std::string(key));
            return;
        }

        float parsed = 0.0f;
        if (!parse_float(*raw, parsed)) {
            append_problem(problems, std::string(key));
            return;
        }

        destination = parsed;
    };

    load_int("window_width", config.window_width);
    load_int("window_height", config.window_height);
    load_bool("fullscreen", config.fullscreen);
    load_bool("vsync", config.vsync);
    load_int("fps_cap", config.fps_cap);
    load_float("music_volume", config.music_volume);
    load_float("sound_volume", config.sound_volume);
    load_int("gui_scale", config.gui_scale);
    load_float("mouse_sensitivity", config.mouse_sensitivity);
    load_bool("invert_mouse", config.invert_mouse);
    const auto render_distance_raw = extract_raw_value(json, "render_distance");
    if (render_distance_raw.has_value()) {
        int parsed = 0;
        if (!parse_int(*render_distance_raw, parsed)) {
            append_problem(problems, "render_distance");
        } else {
            config.render_distance = parsed;
        }
    }
    load_bool("view_bobbing", config.view_bobbing);
    load_bool("anaglyph", config.anaglyph);
    load_bool("advanced_opengl", config.advanced_opengl);
    load_int("framerate_limit", config.framerate_limit);
    load_int("difficulty", config.difficulty);
    load_float("fov_degrees", config.fov_degrees);
    load_int("render_distance_chunks", config.render_distance_chunks);
    load_bool("fancy_graphics", config.fancy_graphics);
    load_bool("ambient_occlusion", config.ambient_occlusion);
    {
        const auto raw = extract_raw_value(json, "world_seed");
        if (!raw.has_value()) {
            append_problem(problems, "world_seed");
        } else {
            std::int64_t parsed = 0;
            if (!parse_long_long(*raw, parsed)) {
                append_problem(problems, "world_seed");
            } else {
                config.world_seed = parsed;
            }
        }
    }

    if (!render_distance_raw.has_value()) {
        config.render_distance = render_distance_from_legacy_chunks(config.render_distance_chunks);
    }

    clamp_config(config);

    if (!problems.empty()) {
        std::ostringstream problems_stream;
        problems_stream << "Config keys missing or invalid; defaults were used for: ";
        for (std::size_t index = 0; index < problems.size(); ++index) {
            if (index != 0) {
                problems_stream << ", ";
            }
            problems_stream << problems[index];
        }
        warning_message = problems_stream.str();
        write_config(config_path, config);
    }

    return true;
}

}  // namespace aicraft
