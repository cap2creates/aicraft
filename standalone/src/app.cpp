#include "app.h"

#include "image_loader.h"

#include <gl/GL.h>
#include <gl/GLU.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <iostream>
#include <limits>
#include <numbers>
#include <sstream>
#include <thread>
#include <windowsx.h>

namespace aicraft {
namespace {

using SwapIntervalProc = BOOL(WINAPI*)(int);
using GlGenBuffersProc = void(APIENTRY*)(GLsizei, unsigned int*);
using GlBindBufferProc = void(APIENTRY*)(unsigned int, unsigned int);
using GlBufferDataProc = void(APIENTRY*)(unsigned int, std::ptrdiff_t, const void*, unsigned int);
using GlDeleteBuffersProc = void(APIENTRY*)(GLsizei, const unsigned int*);

constexpr unsigned int kGlClampToEdge = 0x812F;
constexpr unsigned int kGlArrayBuffer = 0x8892;
constexpr unsigned int kGlStaticDraw = 0x88E4;
constexpr int kButtonSingleplayer = 1;
constexpr int kButtonQuit = 2;
constexpr int kButtonPlaySelected = 3;
constexpr int kButtonCreateWorld = 4;
constexpr int kButtonBackToMenu = 5;
constexpr int kButtonDeleteWorld = 6;
constexpr int kButtonMultiplayer = 7;
constexpr int kButtonMods = 8;
constexpr int kButtonOptions = 9;
constexpr int kButtonRenameWorld = 10;
constexpr int kButtonOptionsDone = 11;
constexpr int kButtonOptionMusic = 12;
constexpr int kButtonOptionSound = 13;
constexpr int kButtonOptionInvertMouse = 14;
constexpr int kButtonOptionSensitivity = 15;
constexpr int kButtonOptionDifficulty = 16;
constexpr int kButtonBackToGame = 17;
constexpr int kButtonSaveQuitToTitle = 18;
constexpr int kButtonVideoSettings = 19;
constexpr int kButtonControls = 20;
constexpr int kButtonVideoDone = 21;
constexpr int kButtonOptionGraphics = 22;
constexpr int kButtonOptionRenderDistance = 23;
constexpr int kButtonOptionAmbientOcclusion = 24;
constexpr int kButtonOptionFramerateLimit = 25;
constexpr int kButtonOptionAnaglyph = 26;
constexpr int kButtonOptionViewBobbing = 27;
constexpr int kButtonOptionGuiScale = 28;
constexpr int kButtonOptionAdvancedOpenGL = 29;
constexpr int kButtonOptionFov = 30;
constexpr int kButtonAchievements = 31;
constexpr int kButtonStats = 32;
constexpr int kButtonWorldRowBase = 1000;

struct CameraState {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float target_x = 0.0f;
    float target_y = 0.0f;
    float target_z = 0.0f;
    float forward_x = 0.0f;
    float forward_y = 0.0f;
    float forward_z = -1.0f;
};

struct ScaledResolutionState {
    int scaled_width = 0;
    int scaled_height = 0;
    int scale_factor = 1;
    double scaled_width_double = 0.0;
    double scaled_height_double = 0.0;
};

struct AxisAlignedBox {
    double min_x = 0.0;
    double min_y = 0.0;
    double min_z = 0.0;
    double max_x = 0.0;
    double max_y = 0.0;
    double max_z = 0.0;

    AxisAlignedBox add_coord(double dx, double dy, double dz) const {
        AxisAlignedBox box = *this;
        if (dx < 0.0) {
            box.min_x += dx;
        } else if (dx > 0.0) {
            box.max_x += dx;
        }
        if (dy < 0.0) {
            box.min_y += dy;
        } else if (dy > 0.0) {
            box.max_y += dy;
        }
        if (dz < 0.0) {
            box.min_z += dz;
        } else if (dz > 0.0) {
            box.max_z += dz;
        }
        return box;
    }

    void offset(double dx, double dy, double dz) {
        min_x += dx;
        max_x += dx;
        min_y += dy;
        max_y += dy;
        min_z += dz;
        max_z += dz;
    }

    double calculate_x_offset(const AxisAlignedBox& moving_box, double dx) const {
        if (moving_box.max_y <= min_y || moving_box.min_y >= max_y || moving_box.max_z <= min_z || moving_box.min_z >= max_z) {
            return dx;
        }
        if (dx > 0.0 && moving_box.max_x <= min_x) {
            dx = std::min(dx, min_x - moving_box.max_x);
        } else if (dx < 0.0 && moving_box.min_x >= max_x) {
            dx = std::max(dx, max_x - moving_box.min_x);
        }
        return dx;
    }

    double calculate_y_offset(const AxisAlignedBox& moving_box, double dy) const {
        if (moving_box.max_x <= min_x || moving_box.min_x >= max_x || moving_box.max_z <= min_z || moving_box.min_z >= max_z) {
            return dy;
        }
        if (dy > 0.0 && moving_box.max_y <= min_y) {
            dy = std::min(dy, min_y - moving_box.max_y);
        } else if (dy < 0.0 && moving_box.min_y >= max_y) {
            dy = std::max(dy, max_y - moving_box.min_y);
        }
        return dy;
    }

    double calculate_z_offset(const AxisAlignedBox& moving_box, double dz) const {
        if (moving_box.max_x <= min_x || moving_box.min_x >= max_x || moving_box.max_y <= min_y || moving_box.min_y >= max_y) {
            return dz;
        }
        if (dz > 0.0 && moving_box.max_z <= min_z) {
            dz = std::min(dz, min_z - moving_box.max_z);
        } else if (dz < 0.0 && moving_box.min_z >= max_z) {
            dz = std::max(dz, max_z - moving_box.min_z);
        }
        return dz;
    }
};

GlGenBuffersProc p_gl_gen_buffers = nullptr;
GlBindBufferProc p_gl_bind_buffer = nullptr;
GlBufferDataProc p_gl_buffer_data = nullptr;
GlDeleteBuffersProc p_gl_delete_buffers = nullptr;

template <typename T>
T load_gl_proc(const char* primary_name, const char* fallback_name = nullptr) {
    auto load_single = [](const char* name) -> T {
        if (name == nullptr) {
            return nullptr;
        }
        PROC proc = wglGetProcAddress(name);
        if (proc == nullptr || proc == reinterpret_cast<PROC>(1) || proc == reinterpret_cast<PROC>(2) ||
            proc == reinterpret_cast<PROC>(3) || proc == reinterpret_cast<PROC>(-1)) {
            return nullptr;
        }
        return reinterpret_cast<T>(proc);
    };

    T proc = load_single(primary_name);
    if (proc != nullptr || fallback_name == nullptr) {
        return proc;
    }
    return load_single(fallback_name);
}

std::filesystem::path executable_directory() {
    wchar_t buffer[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    if (length == 0 || length == MAX_PATH) {
        return std::filesystem::current_path();
    }

    return std::filesystem::path(buffer).parent_path();
}

std::wstring widen(const std::string& text) {
    return std::wstring(text.begin(), text.end());
}

ScaledResolutionState make_scaled_resolution(const RuntimeConfig& config, int width, int height) {
    ScaledResolutionState scaled;
    scaled.scaled_width = std::max(width, 1);
    scaled.scaled_height = std::max(height, 1);
    scaled.scale_factor = 1;

    int gui_scale = config.gui_scale;
    if (gui_scale == 0) {
        gui_scale = 1000;
    }

    while (scaled.scale_factor < gui_scale && scaled.scaled_width / (scaled.scale_factor + 1) >= 320 &&
           scaled.scaled_height / (scaled.scale_factor + 1) >= 240) {
        ++scaled.scale_factor;
    }

    scaled.scaled_width_double = static_cast<double>(scaled.scaled_width) / static_cast<double>(scaled.scale_factor);
    scaled.scaled_height_double = static_cast<double>(scaled.scaled_height) / static_cast<double>(scaled.scale_factor);
    scaled.scaled_width = static_cast<int>(std::ceil(scaled.scaled_width_double));
    scaled.scaled_height = static_cast<int>(std::ceil(scaled.scaled_height_double));
    return scaled;
}

void set_ortho_projection(int width, int height) {
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, static_cast<double>(width), static_cast<double>(height), 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

void set_perspective_projection(int width, int height, double fov_degrees) {
    const double aspect = height > 0 ? static_cast<double>(width) / static_cast<double>(height) : 1.0;
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluPerspective(fov_degrees, aspect, 0.05, 512.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

bool point_in_rect(const RECT& rect, int x, int y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

POINT scaled_mouse_position(
    const RuntimeConfig& config,
    int client_width,
    int client_height,
    int mouse_x,
    int mouse_y) {
    const ScaledResolutionState scaled = make_scaled_resolution(config, client_width, client_height);
    const int safe_width = std::max(client_width, 1);
    const int safe_height = std::max(client_height, 1);

    POINT point{};
    point.x = mouse_x * scaled.scaled_width / safe_width;
    point.y = mouse_y * scaled.scaled_height / safe_height;
    point.x = std::clamp<LONG>(point.x, 0, static_cast<LONG>(std::max(scaled.scaled_width - 1, 0)));
    point.y = std::clamp<LONG>(point.y, 0, static_cast<LONG>(std::max(scaled.scaled_height - 1, 0)));
    return point;
}

std::string percent_or_off_label(const char* label, float value) {
    if (value <= 0.0f) {
        return std::string(label) + ": OFF";
    }
    return std::string(label) + ": " + std::to_string(static_cast<int>(std::round(value * 100.0f))) + "%";
}

std::string music_label(float volume) {
    return percent_or_off_label("Music", volume);
}

std::string sound_label(float volume) {
    return percent_or_off_label("Sound", volume);
}

std::string invert_mouse_label(bool invert_mouse) {
    return std::string("Invert Mouse: ") + (invert_mouse ? "ON" : "OFF");
}

std::string sensitivity_label(float sensitivity) {
    if (sensitivity <= 0.0f) {
        return "Sensitivity: Min";
    }
    if (sensitivity >= 1.0f) {
        return "Sensitivity: Max";
    }

    return "Sensitivity: " + std::to_string(static_cast<int>(std::round(sensitivity * 200.0f))) + "%";
}

std::string difficulty_label(int difficulty) {
    static constexpr const char* kDifficulties[] = {"Peaceful", "Easy", "Normal", "Hard"};
    const int clamped = std::clamp(difficulty, 0, 3);
    return std::string("Difficulty: ") + kDifficulties[clamped];
}

std::string render_distance_label(int render_distance) {
    static constexpr const char* kRenderDistances[] = {"Far", "Normal", "Short", "Tiny"};
    return std::string("Render Distance: ") + kRenderDistances[std::clamp(render_distance, 0, 3)];
}

std::string view_bobbing_label(bool enabled) {
    return std::string("View Bobbing: ") + (enabled ? "ON" : "OFF");
}

std::string anaglyph_label(bool enabled) {
    return std::string("3D Anaglyph: ") + (enabled ? "ON" : "OFF");
}

std::string advanced_opengl_label(bool enabled) {
    return std::string("Advanced OpenGL: ") + (enabled ? "ON" : "OFF");
}

std::string framerate_limit_label(int framerate_limit) {
    static constexpr const char* kFramerateLimits[] = {"Performance: Max FPS", "Performance: Balanced", "Performance: Power saver"};
    return kFramerateLimits[std::clamp(framerate_limit, 0, 2)];
}

std::string graphics_label(bool fancy_graphics) {
    return std::string("Graphics: ") + (fancy_graphics ? "Fancy" : "Fast");
}

std::string ambient_occlusion_label(bool ambient_occlusion) {
    return std::string("Smooth Lighting: ") + (ambient_occlusion ? "ON" : "OFF");
}

std::string gui_scale_label(int gui_scale) {
    static constexpr const char* kGuiScales[] = {"Auto", "Small", "Normal", "Large"};
    return std::string("GUI Scale: ") + kGuiScales[std::clamp(gui_scale, 0, 3)];
}

std::string fov_label(float fov_degrees) {
    return "FOV: " + std::to_string(static_cast<int>(std::round(fov_degrees)));
}

float gui_scale_slider_value(int gui_scale) {
    return static_cast<float>(std::clamp(gui_scale, 0, 3)) / 3.0f;
}

int gui_scale_from_slider(float slider_value) {
    return std::clamp(static_cast<int>(std::round(slider_value * 3.0f)), 0, 3);
}

float fov_slider_value(float fov_degrees) {
    return (std::clamp(fov_degrees, 30.0f, 110.0f) - 30.0f) / 80.0f;
}

int chunk_radius_for_render_distance(int render_distance) {
    static constexpr int kChunkRadii[] = {8, 6, 4, 2};
    return kChunkRadii[std::clamp(render_distance, 0, 3)];
}

int active_fps_cap(const RuntimeConfig& config) {
    if (config.fps_cap > 0) {
        return config.fps_cap;
    }

    switch (config.framerate_limit) {
    case 1:
        return 120;
    case 2:
        return 40;
    default:
        return 0;
    }
}

CameraState make_camera_state(App::ScreenState screen_state, int ticks_ran) {
    CameraState camera;
    const float orbit_angle = static_cast<float>(ticks_ran) * (screen_state == App::ScreenState::WorldView ? 0.0065f : 0.011f);
    const float center_y = screen_state == App::ScreenState::WorldView ? 69.0f : 66.0f;
    const float radius = screen_state == App::ScreenState::WorldView ? 44.0f : 58.0f;
    camera.target_x = 0.0f;
    camera.target_y = center_y;
    camera.target_z = 0.0f;
    camera.x = std::cos(orbit_angle) * radius;
    camera.z = std::sin(orbit_angle) * radius;
    camera.y = (screen_state == App::ScreenState::WorldView ? 82.0f : 80.0f) + std::sin(orbit_angle * 0.33f) * 4.0f;

    const float dir_x = camera.target_x - camera.x;
    const float dir_y = camera.target_y - camera.y;
    const float dir_z = camera.target_z - camera.z;
    const float dir_length = std::sqrt(dir_x * dir_x + dir_y * dir_y + dir_z * dir_z);
    if (dir_length > 0.0001f) {
        camera.forward_x = dir_x / dir_length;
        camera.forward_y = dir_y / dir_length;
        camera.forward_z = dir_z / dir_length;
    }
    return camera;
}

bool chunk_visible(const App::ChunkRenderList& chunk, const CameraState& camera) {
    static_cast<void>(chunk);
    static_cast<void>(camera);
    return true;
}

float distance_to_chunk(const App::ChunkRenderList& chunk, const CameraState& camera) {
    const float dx = chunk.center_x - camera.x;
    const float dy = chunk.center_y - camera.y;
    const float dz = chunk.center_z - camera.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

AxisAlignedBox player_box(const App::PlayerState& player) {
    constexpr double kHalfWidth = 0.3;
    return AxisAlignedBox{
        player.x - kHalfWidth,
        player.y,
        player.z - kHalfWidth,
        player.x + kHalfWidth,
        player.y + 1.8,
        player.z + kHalfWidth};
}

AxisAlignedBox dropped_item_box(const App::DroppedItem& item) {
    constexpr double kHalfWidth = 0.125;
    return AxisAlignedBox{
        item.x - kHalfWidth,
        item.y,
        item.z - kHalfWidth,
        item.x + kHalfWidth,
        item.y + 0.25,
        item.z + kHalfWidth};
}

bool boxes_intersect(const AxisAlignedBox& left, const AxisAlignedBox& right) {
    return left.max_x > right.min_x && left.min_x < right.max_x && left.max_y > right.min_y &&
           left.min_y < right.max_y && left.max_z > right.min_z && left.min_z < right.max_z;
}

std::vector<AxisAlignedBox> collect_collision_boxes(
    const DemoWorld& world,
    const BlockRegistry& block_registry,
    const AxisAlignedBox& search_box);

int first_uncovered_block_y(const DemoWorld& world, int world_x, int world_z) {
    int y = 63;
    while (y + 1 < kChunkHeight && world.get_block_id(world_x, y + 1, world_z) != 0U) {
        ++y;
    }
    return y;
}

bool player_spawn_fits(
    const DemoWorld& world,
    const BlockRegistry& block_registry,
    int world_x,
    int ground_y,
    int world_z) {
    const double spawn_x = static_cast<double>(world_x) + 0.5;
    const double spawn_y = static_cast<double>(ground_y + 1);
    const double spawn_z = static_cast<double>(world_z) + 0.5;

    if (spawn_y < 1.0 || spawn_y + 1.8 >= static_cast<double>(kChunkHeight)) {
        return false;
    }
    if (world.get_block_id(world_x, ground_y + 1, world_z) != 0U || world.get_block_id(world_x, ground_y + 2, world_z) != 0U) {
        return false;
    }

    App::PlayerState candidate;
    candidate.x = spawn_x;
    candidate.y = spawn_y;
    candidate.z = spawn_z;
    const AxisAlignedBox box = player_box(candidate);
    const auto collision_boxes = collect_collision_boxes(world, block_registry, box);
    for (const AxisAlignedBox& collision_box : collision_boxes) {
        if (boxes_intersect(box, collision_box)) {
            return false;
        }
    }
    return true;
}

bool find_spawn_column(
    const DemoWorld& world,
    const BlockRegistry& block_registry,
    std::uint8_t preferred_block_id,
    int& out_x,
    int& out_y,
    int& out_z) {
    if (world.chunks().empty()) {
        return false;
    }

    int min_world_x = std::numeric_limits<int>::max();
    int max_world_x = std::numeric_limits<int>::min();
    int min_world_z = std::numeric_limits<int>::max();
    int max_world_z = std::numeric_limits<int>::min();
    for (const Chunk& chunk : world.chunks()) {
        min_world_x = std::min(min_world_x, chunk.x_position * kChunkWidth);
        max_world_x = std::max(max_world_x, chunk.x_position * kChunkWidth + (kChunkWidth - 1));
        min_world_z = std::min(min_world_z, chunk.z_position * kChunkDepth);
        max_world_z = std::max(max_world_z, chunk.z_position * kChunkDepth + (kChunkDepth - 1));
    }

    const auto try_column = [&](int world_x, int world_z) -> bool {
        if (world_x < min_world_x || world_x > max_world_x || world_z < min_world_z || world_z > max_world_z) {
            return false;
        }

        const int ground_y = first_uncovered_block_y(world, world_x, world_z);
        if (ground_y < 1 || ground_y >= kChunkHeight - 2) {
            return false;
        }

        const std::uint8_t ground_block_id = world.get_block_id(world_x, ground_y, world_z);
        const BlockDefinition& ground_block = block_registry.block_by_id(ground_block_id);
        if (preferred_block_id != 0U) {
            if (ground_block_id != preferred_block_id) {
                return false;
            }
        } else {
            if (!ground_block.collidable || !ground_block.solid || ground_block.material == MaterialKind::Leaves ||
                ground_block.material == MaterialKind::Water) {
                return false;
            }
        }

        if (!player_spawn_fits(world, block_registry, world_x, ground_y, world_z)) {
            return false;
        }

        out_x = world_x;
        out_y = ground_y;
        out_z = world_z;
        return true;
    };

    const int max_radius = std::max(
        std::max(std::abs(min_world_x), std::abs(max_world_x)),
        std::max(std::abs(min_world_z), std::abs(max_world_z)));
    for (int radius = 0; radius <= max_radius; ++radius) {
        for (int offset = -radius; offset <= radius; ++offset) {
            if (try_column(offset, -radius) || try_column(offset, radius) || try_column(-radius, offset) ||
                try_column(radius, offset)) {
                return true;
            }
        }
    }

    return false;
}

void move_dropped_item(
    App::DroppedItem& item,
    const DemoWorld& world,
    const BlockRegistry& block_registry,
    double dx,
    double dy,
    double dz) {
    AxisAlignedBox box = dropped_item_box(item);
    const double original_dy = dy;
    const auto collision_boxes = collect_collision_boxes(world, block_registry, box.add_coord(dx, dy, dz));

    for (const AxisAlignedBox& collision_box : collision_boxes) {
        dy = collision_box.calculate_y_offset(box, dy);
    }
    box.offset(0.0, dy, 0.0);

    for (const AxisAlignedBox& collision_box : collision_boxes) {
        dx = collision_box.calculate_x_offset(box, dx);
    }
    box.offset(dx, 0.0, 0.0);

    for (const AxisAlignedBox& collision_box : collision_boxes) {
        dz = collision_box.calculate_z_offset(box, dz);
    }
    box.offset(0.0, 0.0, dz);

    item.on_ground = original_dy != dy && original_dy < 0.0;
    if (dx != 0.0 || dz != 0.0) {
        item.rotation += static_cast<float>(std::sqrt(dx * dx + dz * dz) * 180.0);
    }

    item.x = (box.min_x + box.max_x) * 0.5;
    item.y = box.min_y;
    item.z = (box.min_z + box.max_z) * 0.5;
}

void offset_from_face(BlockFace face, int& x, int& y, int& z) {
    switch (face) {
    case BlockFace::Down:
        --y;
        break;
    case BlockFace::Up:
        ++y;
        break;
    case BlockFace::North:
        --z;
        break;
    case BlockFace::South:
        ++z;
        break;
    case BlockFace::West:
        --x;
        break;
    case BlockFace::East:
        ++x;
        break;
    }
}

void look_vector(float yaw, float pitch, double& out_x, double& out_y, double& out_z) {
    const float yaw_radians = -yaw * static_cast<float>(std::numbers::pi) / 180.0f - static_cast<float>(std::numbers::pi);
    const float pitch_radians = -pitch * static_cast<float>(std::numbers::pi) / 180.0f;
    const float cos_yaw = std::cos(yaw_radians);
    const float sin_yaw = std::sin(yaw_radians);
    const float cos_pitch = -std::cos(pitch_radians);
    const float sin_pitch = std::sin(pitch_radians);
    out_x = static_cast<double>(sin_yaw * cos_pitch);
    out_y = static_cast<double>(sin_pitch);
    out_z = static_cast<double>(cos_yaw * cos_pitch);
}

void move_flying(App::PlayerState& player, float strafe, float forward, float speed) {
    float magnitude = std::sqrt(strafe * strafe + forward * forward);
    if (magnitude < 0.01f) {
        return;
    }
    if (magnitude < 1.0f) {
        magnitude = 1.0f;
    }

    const float scale = speed / magnitude;
    strafe *= scale;
    forward *= scale;
    const float yaw_radians = player.yaw * static_cast<float>(std::numbers::pi) / 180.0f;
    const float sine = std::sin(yaw_radians);
    const float cosine = std::cos(yaw_radians);
    player.motion_x += static_cast<double>(strafe * cosine - forward * sine);
    player.motion_z += static_cast<double>(forward * cosine + strafe * sine);
}

std::vector<AxisAlignedBox> collect_collision_boxes(
    const DemoWorld& world,
    const BlockRegistry& block_registry,
    const AxisAlignedBox& search_box) {
    std::vector<AxisAlignedBox> boxes;
    const int min_x = static_cast<int>(std::floor(search_box.min_x));
    const int max_x = static_cast<int>(std::floor(search_box.max_x + 1.0));
    const int min_y = static_cast<int>(std::floor(search_box.min_y));
    const int max_y = static_cast<int>(std::floor(search_box.max_y + 1.0));
    const int min_z = static_cast<int>(std::floor(search_box.min_z));
    const int max_z = static_cast<int>(std::floor(search_box.max_z + 1.0));

    for (int world_x = min_x; world_x < max_x; ++world_x) {
        for (int world_y = min_y; world_y < max_y; ++world_y) {
            for (int world_z = min_z; world_z < max_z; ++world_z) {
                const std::uint8_t block_id = world.get_block_id(world_x, world_y, world_z);
                const BlockDefinition& block = block_registry.block_by_id(block_id);
                if (!block.collidable || !block.solid) {
                    continue;
                }

                boxes.push_back(AxisAlignedBox{
                    static_cast<double>(world_x),
                    static_cast<double>(world_y),
                    static_cast<double>(world_z),
                    static_cast<double>(world_x + 1),
                    static_cast<double>(world_y + 1),
                    static_cast<double>(world_z + 1)});
            }
        }
    }

    return boxes;
}

void move_entity(
    App::PlayerState& player,
    const DemoWorld& world,
    const BlockRegistry& block_registry,
    double dx,
    double dy,
    double dz) {
    AxisAlignedBox box = player_box(player);
    const double original_dx = dx;
    const double original_dy = dy;
    const double original_dz = dz;
    const auto collision_boxes = collect_collision_boxes(world, block_registry, box.add_coord(dx, dy, dz));

    for (const AxisAlignedBox& collision_box : collision_boxes) {
        dy = collision_box.calculate_y_offset(box, dy);
    }
    box.offset(0.0, dy, 0.0);

    for (const AxisAlignedBox& collision_box : collision_boxes) {
        dx = collision_box.calculate_x_offset(box, dx);
    }
    box.offset(dx, 0.0, 0.0);

    for (const AxisAlignedBox& collision_box : collision_boxes) {
        dz = collision_box.calculate_z_offset(box, dz);
    }
    box.offset(0.0, 0.0, dz);

    player.collided_horizontally = original_dx != dx || original_dz != dz;
    player.on_ground = original_dy != dy && original_dy < 0.0;
    if (original_dx != dx) {
        player.motion_x = 0.0;
    }
    if (original_dy != dy) {
        player.motion_y = 0.0;
    }
    if (original_dz != dz) {
        player.motion_z = 0.0;
    }

    player.x = (box.min_x + box.max_x) * 0.5;
    player.y = box.min_y;
    player.z = (box.min_z + box.max_z) * 0.5;
}

constexpr double kPlayerEyeHeight = 1.62;
constexpr double kBlockReachDistance = 4.0;

struct RaycastHit {
    bool hit = false;
    int x = 0;
    int y = 0;
    int z = 0;
    BlockFace face = BlockFace::Up;
};

float block_break_strength(const BlockRegistry& block_registry, const App::PlayerState& player, std::uint8_t block_id) {
    const BlockDefinition& block = block_registry.block_by_id(block_id);
    if (block.hardness <= 0.0f) {
        return block.hardness < 0.0f ? 0.0f : 1.0f;
    }

    float strength =
        block.harvestable_by_hand ? (1.0f / (block.hardness * 30.0f)) : (1.0f / (block.hardness * 100.0f));
    if (!player.on_ground) {
        strength /= 5.0f;
    }
    return strength;
}

RaycastHit raycast_block(const DemoWorld& world, const BlockRegistry& block_registry, const App::PlayerState& player, double reach) {
    RaycastHit hit;
    double dir_x = 0.0;
    double dir_y = 0.0;
    double dir_z = 0.0;
    look_vector(player.yaw, player.pitch, dir_x, dir_y, dir_z);

    const double eye_x = player.x;
    const double eye_y = player.y + kPlayerEyeHeight;
    const double eye_z = player.z;
    int previous_block_x = static_cast<int>(std::floor(eye_x));
    int previous_block_y = static_cast<int>(std::floor(eye_y));
    int previous_block_z = static_cast<int>(std::floor(eye_z));

    for (double distance = 0.0; distance <= reach; distance += 0.05) {
        const double sample_x = eye_x + dir_x * distance;
        const double sample_y = eye_y + dir_y * distance;
        const double sample_z = eye_z + dir_z * distance;
        const int block_x = static_cast<int>(std::floor(sample_x));
        const int block_y = static_cast<int>(std::floor(sample_y));
        const int block_z = static_cast<int>(std::floor(sample_z));
        const std::uint8_t block_id = world.get_block_id(block_x, block_y, block_z);
        if (block_registry.has_geometry(block_id) && block_registry.block_by_id(block_id).collidable) {
            hit.hit = true;
            hit.x = block_x;
            hit.y = block_y;
            hit.z = block_z;
            const int delta_x = block_x - previous_block_x;
            const int delta_y = block_y - previous_block_y;
            const int delta_z = block_z - previous_block_z;
            if (delta_x > 0) {
                hit.face = BlockFace::West;
            } else if (delta_x < 0) {
                hit.face = BlockFace::East;
            } else if (delta_y > 0) {
                hit.face = BlockFace::Down;
            } else if (delta_y < 0) {
                hit.face = BlockFace::Up;
            } else if (delta_z > 0) {
                hit.face = BlockFace::North;
            } else if (delta_z < 0) {
                hit.face = BlockFace::South;
            }
            return hit;
        }

        previous_block_x = block_x;
        previous_block_y = block_y;
        previous_block_z = block_z;
    }

    return hit;
}

void draw_chunk_buffer(unsigned int buffer_id, int vertex_count) {
    if (buffer_id == 0 || vertex_count <= 0 || p_gl_bind_buffer == nullptr) {
        return;
    }

    p_gl_bind_buffer(kGlArrayBuffer, buffer_id);
    glVertexPointer(3, GL_FLOAT, sizeof(WorldVertex), reinterpret_cast<const GLvoid*>(offsetof(WorldVertex, x)));
    glTexCoordPointer(2, GL_FLOAT, sizeof(WorldVertex), reinterpret_cast<const GLvoid*>(offsetof(WorldVertex, u)));
    glColorPointer(4, GL_FLOAT, sizeof(WorldVertex), reinterpret_cast<const GLvoid*>(offsetof(WorldVertex, r)));
    glDrawArrays(GL_QUADS, 0, vertex_count);
}

}  // namespace

App::App()
    : project_root_(executable_directory().parent_path()),
      config_path_(project_root_ / "config" / "settings.json"),
      asset_root_(project_root_ / "runtime" / "assets"),
      worlds_root_(project_root_ / "runtime" / "worlds"),
      instance_(GetModuleHandleW(nullptr)) {}

App::~App() {
    shutdown();
}

int App::run(bool headless_test) {
    std::string warning_message;
    if (!load_or_create_config(config_path_, config_, warning_message)) {
        std::cerr << "Failed to load config from " << config_path_.string() << '\n';
        return 1;
    }

    if (!warning_message.empty()) {
        std::cerr << warning_message << '\n';
    }

    client_width_ = config_.window_width;
    client_height_ = config_.window_height;

    if (headless_test) {
        return run_headless_smoke_test();
    }

    return run_windowed();
}

int App::run_headless_smoke_test() {
    BetaTimer smoke_timer(20.0f);
    smoke_timer.update_timer();
    std::this_thread::sleep_for(std::chrono::milliseconds(55));
    smoke_timer.update_timer();

    DemoWorld smoke_world(block_registry_, 1, config_.world_seed);
    smoke_world.rebuild();
    const WorldStats world_stats = smoke_world.stats();
    const auto chunk_meshes = build_chunk_meshes(smoke_world, block_registry_, config_.fancy_graphics);

    int total_opaque_quads = 0;
    int total_translucent_quads = 0;
    for (const ChunkMesh& mesh : chunk_meshes) {
        total_opaque_quads += mesh.opaque_quad_count;
        total_translucent_quads += mesh.translucent_quad_count;
    }

    load_world_library();

    std::cout << "AICraft headless smoke test passed\n";
    std::cout << "config_path=" << config_path_.string() << '\n';
    std::cout << "asset_root=" << asset_root_.string() << '\n';
    std::cout << "worlds_root=" << worlds_root_.string() << '\n';
    std::cout << "vsync=" << (config_.vsync ? "true" : "false") << '\n';
    std::cout << "fps_cap=" << config_.fps_cap << '\n';
    std::cout << "world_seed=" << config_.world_seed << '\n';
    std::cout << "world_chunks=" << world_stats.chunk_count << '\n';
    std::cout << "world_non_air_blocks=" << world_stats.non_air_blocks << '\n';
    std::cout << "world_highest_block_y=" << world_stats.highest_block_y << '\n';
    std::cout << "opaque_quads=" << total_opaque_quads << '\n';
    std::cout << "translucent_quads=" << total_translucent_quads << '\n';
    std::cout << "saved_worlds=" << world_library_.size() << '\n';
    std::cout << "ticks_after_55ms=" << smoke_timer.elapsed_ticks << '\n';
    return 0;
}

int App::run_windowed() {
    if (!initialize_window()) {
        return 1;
    }

    if (!initialize_gl()) {
        return 1;
    }

    if (!load_runtime_assets()) {
        std::cerr << "Runtime asset loading failed.\n";
        return 1;
    }

    load_world_library();
    if (!load_preview_world()) {
        std::cerr << "Preview world initialization failed.\n";
        return 1;
    }

    screen_state_ = ScreenState::MainMenu;
    rebuild_ui();
    fps_update_started_ = std::chrono::steady_clock::now();
    update_window_title();

    while (running_) {
        const auto frame_begin = std::chrono::steady_clock::now();
        pump_messages();
        if (!running_) {
            break;
        }

        timer_.update_timer();
        for (int tick_index = 0; tick_index < timer_.elapsed_ticks; ++tick_index) {
            tick();
        }

        render(timer_.render_partial_ticks);
        SwapBuffers(device_context_);
        update_fps_counter();
        apply_frame_cap(frame_begin);
    }

    return 0;
}

bool App::initialize_window() {
    const wchar_t* class_name = L"AICraftWindowClass";

    WNDCLASSW window_class{};
    window_class.style = CS_OWNDC;
    window_class.lpfnWndProc = StaticWindowProc;
    window_class.hInstance = instance_;
    window_class.lpszClassName = class_name;
    window_class.hCursor = LoadCursor(nullptr, IDC_ARROW);
    window_class.hIcon = LoadIcon(nullptr, IDI_APPLICATION);

    if (RegisterClassW(&window_class) == 0) {
        const DWORD error = GetLastError();
        if (error != ERROR_CLASS_ALREADY_EXISTS) {
            std::cerr << "RegisterClassW failed with error " << error << '\n';
            return false;
        }
    }

    DWORD style = WS_OVERLAPPEDWINDOW;
    DWORD ex_style = 0;
    int window_width = client_width_;
    int window_height = client_height_;
    int position_x = CW_USEDEFAULT;
    int position_y = CW_USEDEFAULT;

    if (config_.fullscreen) {
        style = WS_POPUP;
        window_width = GetSystemMetrics(SM_CXSCREEN);
        window_height = GetSystemMetrics(SM_CYSCREEN);
        client_width_ = window_width;
        client_height_ = window_height;
        position_x = 0;
        position_y = 0;
    } else {
        RECT desired_rect{0, 0, client_width_, client_height_};
        AdjustWindowRect(&desired_rect, style, FALSE);
        window_width = desired_rect.right - desired_rect.left;
        window_height = desired_rect.bottom - desired_rect.top;
    }

    window_handle_ = CreateWindowExW(
        ex_style,
        class_name,
        L"Minecraft Beta 1.7.3 (AICraft)",
        style,
        position_x,
        position_y,
        window_width,
        window_height,
        nullptr,
        nullptr,
        instance_,
        this);

    if (window_handle_ == nullptr) {
        std::cerr << "CreateWindowExW failed.\n";
        return false;
    }

    ShowWindow(window_handle_, SW_SHOW);
    UpdateWindow(window_handle_);
    device_context_ = GetDC(window_handle_);
    return device_context_ != nullptr;
}

bool App::initialize_gl() {
    PIXELFORMATDESCRIPTOR pixel_format{};
    pixel_format.nSize = sizeof(PIXELFORMATDESCRIPTOR);
    pixel_format.nVersion = 1;
    pixel_format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pixel_format.iPixelType = PFD_TYPE_RGBA;
    pixel_format.cColorBits = 32;
    pixel_format.cAlphaBits = 8;
    pixel_format.cDepthBits = 24;
    pixel_format.iLayerType = PFD_MAIN_PLANE;

    const int pixel_format_index = ChoosePixelFormat(device_context_, &pixel_format);
    if (pixel_format_index == 0) {
        std::cerr << "ChoosePixelFormat failed.\n";
        return false;
    }

    if (!SetPixelFormat(device_context_, pixel_format_index, &pixel_format)) {
        std::cerr << "SetPixelFormat failed.\n";
        return false;
    }

    gl_context_ = wglCreateContext(device_context_);
    if (gl_context_ == nullptr) {
        std::cerr << "wglCreateContext failed.\n";
        return false;
    }

    if (!wglMakeCurrent(device_context_, gl_context_)) {
        std::cerr << "wglMakeCurrent failed.\n";
        return false;
    }

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-function-type"
#endif
    auto* swap_interval = reinterpret_cast<SwapIntervalProc>(wglGetProcAddress("wglSwapIntervalEXT"));
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
    p_gl_gen_buffers = load_gl_proc<GlGenBuffersProc>("glGenBuffers", "glGenBuffersARB");
    p_gl_bind_buffer = load_gl_proc<GlBindBufferProc>("glBindBuffer", "glBindBufferARB");
    p_gl_buffer_data = load_gl_proc<GlBufferDataProc>("glBufferData", "glBufferDataARB");
    p_gl_delete_buffers = load_gl_proc<GlDeleteBuffersProc>("glDeleteBuffers", "glDeleteBuffersARB");
    use_vertex_buffers_ =
        p_gl_gen_buffers != nullptr && p_gl_bind_buffer != nullptr && p_gl_buffer_data != nullptr &&
        p_gl_delete_buffers != nullptr;

    if (swap_interval != nullptr) {
        swap_interval(config_.vsync ? 1 : 0);
    }

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.1f);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glFrontFace(GL_CCW);
    return true;
}

bool App::load_runtime_assets() {
    const GdiplusSession gdiplus_session;
    if (!gdiplus_session.valid()) {
        std::cerr << "Failed to initialize GDI+ for PNG loading.\n";
        return false;
    }

    bool loaded_ok = true;
    loaded_ok &= create_texture_from_png(asset_root_ / "title" / "mclogo.png", title_texture_);
    loaded_ok &= create_texture_from_png(asset_root_ / "gui" / "background.png", gui_background_texture_);
    loaded_ok &= create_texture_from_png(asset_root_ / "gui" / "gui.png", gui_texture_);
    loaded_ok &= create_texture_from_png(asset_root_ / "gui" / "icons.png", icons_texture_);
    loaded_ok &= create_texture_from_png(asset_root_ / "terrain.png", terrain_texture_);

    std::string font_error;
    if (!bitmap_font_.load(asset_root_ / "font" / "default.png", asset_root_ / "font.txt", font_error)) {
        std::cerr << font_error << '\n';
        loaded_ok = false;
    }

    loaded_ok &= load_splashes();
    return loaded_ok;
}

bool App::load_splashes() {
    splash_texts_.clear();
    std::ifstream input(asset_root_ / "title" / "splashes.txt", std::ios::binary);
    if (!input) {
        splash_text_ = "missingno";
        return false;
    }

    std::string line;
    while (std::getline(input, line)) {
        line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
        if (!line.empty()) {
            splash_texts_.push_back(line);
        }
    }

    if (!splash_texts_.empty()) {
        const std::size_t splash_index =
            static_cast<std::size_t>(std::llabs(preview_world_seed_)) % splash_texts_.size();
        splash_text_ = splash_texts_[splash_index];
    } else {
        splash_text_ = "missingno";
    }

    return true;
}

bool App::rebuild_world_for_seed(std::int64_t world_seed, int chunk_radius) {
    release_chunk_render_lists();
    world_ = std::make_unique<DemoWorld>(block_registry_, chunk_radius, world_seed);
    world_->rebuild();
    const auto chunk_meshes = build_chunk_meshes(*world_, block_registry_, config_.fancy_graphics);
    return build_chunk_render_lists(chunk_meshes);
}

bool App::load_preview_world() {
    set_mouse_capture(false);
    player_.active = false;
    dropped_items_.clear();
    mining_active_ = false;
    mining_progress_ = 0.0f;
    active_world_name_ = "Preview";
    active_world_seed_ = preview_world_seed_;
    return rebuild_world_for_seed(preview_world_seed_, std::clamp(config_.render_distance_chunks, 2, 3));
}

bool App::load_selected_world() {
    if (selected_world_index_ < 0 || selected_world_index_ >= static_cast<int>(world_library_.size())) {
        return false;
    }

    const WorldManifest manifest = world_library_[static_cast<std::size_t>(selected_world_index_)];
    std::string error_message;
    touch_world_manifest(worlds_root_, manifest, error_message);
    active_world_name_ = manifest.display_name;
    active_world_seed_ = manifest.seed;
    load_world_library();
    for (std::size_t index = 0; index < world_library_.size(); ++index) {
        if (world_library_[index].folder_name == manifest.folder_name) {
            selected_world_index_ = static_cast<int>(index);
            break;
        }
    }
    if (!rebuild_world_for_seed(manifest.seed, std::clamp(config_.render_distance_chunks, 2, 8))) {
        return false;
    }

    player_.hotbar_block_ids.fill(0U);
    player_.hotbar_stack_counts.fill(0);
    dropped_items_.clear();
    initialize_player_spawn();
    return true;
}

bool App::create_new_world() {
    const std::string world_name = "World " + std::to_string(world_library_.size() + 1);
    WorldManifest manifest;
    std::string error_message;
    if (!create_world_manifest(worlds_root_, world_name, generate_default_world_seed(), manifest, error_message)) {
        std::cerr << error_message << '\n';
        return false;
    }

    load_world_library();
    for (std::size_t index = 0; index < world_library_.size(); ++index) {
        if (world_library_[index].folder_name == manifest.folder_name) {
            selected_world_index_ = static_cast<int>(index);
            break;
        }
    }

    if (!load_selected_world()) {
        return false;
    }

    screen_state_ = ScreenState::WorldView;
    rebuild_ui();
    set_mouse_capture(true);
    return true;
}

void App::load_world_library() {
    std::string selected_folder;
    if (selected_world_index_ >= 0 && selected_world_index_ < static_cast<int>(world_library_.size())) {
        selected_folder = world_library_[static_cast<std::size_t>(selected_world_index_)].folder_name;
    }

    world_library_ = load_world_manifests(worlds_root_);
    if (world_library_.empty()) {
        selected_world_index_ = -1;
    } else if (!selected_folder.empty()) {
        selected_world_index_ = 0;
        for (std::size_t index = 0; index < world_library_.size(); ++index) {
            if (world_library_[index].folder_name == selected_folder) {
                selected_world_index_ = static_cast<int>(index);
                break;
            }
        }
    } else {
        selected_world_index_ = 0;
    }
}

void App::shutdown() {
    release_chunk_render_lists();
    bitmap_font_.unload();
    release_texture(title_texture_);
    release_texture(gui_background_texture_);
    release_texture(gui_texture_);
    release_texture(icons_texture_);
    release_texture(terrain_texture_);

    if (gl_context_ != nullptr) {
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(gl_context_);
        gl_context_ = nullptr;
    }

    if (device_context_ != nullptr && window_handle_ != nullptr) {
        ReleaseDC(window_handle_, device_context_);
        device_context_ = nullptr;
    }

    if (window_handle_ != nullptr) {
        DestroyWindow(window_handle_);
        window_handle_ = nullptr;
    }
}

void App::pump_messages() {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0) {
        if (message.message == WM_QUIT) {
            running_ = false;
            return;
        }

        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

void App::tick() {
    ++ticks_ran_;
    handle_pending_input();
    if (screen_state_ == ScreenState::WorldView) {
        tick_world_view();
    }
}

void App::tick_world_view() {
    if (!world_ || !player_.active) {
        return;
    }

    player_.previous_x = player_.x;
    player_.previous_y = player_.y;
    player_.previous_z = player_.z;
    player_.prev_distance_walked_modified = player_.distance_walked_modified;
    player_.prev_camera_yaw = player_.camera_yaw;
    player_.prev_camera_pitch = player_.camera_pitch;

    if (mining_wait_ticks_ > 0) {
        --mining_wait_ticks_;
    }
    if (use_wait_ticks_ > 0) {
        --use_wait_ticks_;
    }

    float move_strafe = 0.0f;
    float move_forward = 0.0f;
    if (key_forward_) {
        move_forward += 1.0f;
    }
    if (key_backward_) {
        move_forward -= 1.0f;
    }
    if (key_left_) {
        move_strafe += 1.0f;
    }
    if (key_right_) {
        move_strafe -= 1.0f;
    }
    if (key_sneak_) {
        move_strafe *= 0.3f;
        move_forward *= 0.3f;
    }

    if (key_jump_ && player_.on_ground) {
        player_.motion_y = 0.42;
    }

    float friction = 0.91f;
    if (player_.on_ground) {
        friction = 0.54600006f;
        const int below_x = static_cast<int>(std::floor(player_.x));
        const int below_y = static_cast<int>(std::floor(player_.y)) - 1;
        const int below_z = static_cast<int>(std::floor(player_.z));
        const std::uint8_t below_block_id = world_->get_block_id(below_x, below_y, below_z);
        if (below_block_id != 0U) {
            friction = block_registry_.slipperiness(below_block_id) * 0.91f;
        }
    }

    const float acceleration = 0.16277136f / (friction * friction * friction);
    move_flying(player_, move_strafe, move_forward, player_.on_ground ? 0.1f * acceleration : 0.02f);
    move_entity(player_, *world_, block_registry_, player_.motion_x, player_.motion_y, player_.motion_z);
    player_.motion_y -= 0.08;
    player_.motion_y *= 0.98;
    player_.motion_x *= friction;
    player_.motion_z *= friction;

    const float horizontal_motion =
        static_cast<float>(std::sqrt(player_.motion_x * player_.motion_x + player_.motion_z * player_.motion_z));
    float bobbing_yaw = std::min(horizontal_motion * 4.0f, 0.1f);
    float bobbing_pitch = static_cast<float>(std::atan(-player_.motion_y * 0.2) * 15.0);
    if (!player_.on_ground || player_.health <= 0) {
        bobbing_yaw = 0.0f;
    }
    if (player_.on_ground || player_.health <= 0) {
        bobbing_pitch = 0.0f;
    }
    player_.camera_yaw += (bobbing_yaw - player_.camera_yaw) * 0.4f;
    player_.camera_pitch += (bobbing_pitch - player_.camera_pitch) * 0.8f;
    player_.distance_walked_modified += horizontal_motion * 0.6f;

    if (player_.y < -64.0) {
        initialize_player_spawn();
        return;
    }

    tick_dropped_items();
    update_world_interactions();
}

void App::tick_dropped_items() {
    if (!world_ || !player_.active) {
        dropped_items_.clear();
        return;
    }

    const AxisAlignedBox player_collision_box = player_box(player_);
    for (DroppedItem& item : dropped_items_) {
        if (item.dead) {
            continue;
        }

        item.previous_x = item.x;
        item.previous_y = item.y;
        item.previous_z = item.z;
        if (item.pickup_delay > 0) {
            --item.pickup_delay;
        }

        item.motion_y -= 0.04;
        move_dropped_item(item, *world_, block_registry_, item.motion_x, item.motion_y, item.motion_z);

        float friction = 0.98f;
        if (item.on_ground) {
            friction = 0.588f;
            const int below_x = static_cast<int>(std::floor(item.x));
            const int below_y = static_cast<int>(std::floor(item.y)) - 1;
            const int below_z = static_cast<int>(std::floor(item.z));
            const std::uint8_t below_block_id = world_->get_block_id(below_x, below_y, below_z);
            if (below_block_id != 0U) {
                friction = block_registry_.slipperiness(below_block_id) * 0.98f;
            }
        }

        item.motion_x *= friction;
        item.motion_y *= 0.98;
        item.motion_z *= friction;
        if (item.on_ground) {
            item.motion_y *= -0.5;
        }

        item.rotation += 2.0f;
        ++item.age;
        if (item.age >= 6000) {
            item.dead = true;
            continue;
        }

        if (item.pickup_delay == 0 && boxes_intersect(player_collision_box, dropped_item_box(item)) &&
            add_block_to_inventory(item.block_id, 1)) {
            item.dead = true;
        }
    }

    dropped_items_.erase(
        std::remove_if(dropped_items_.begin(), dropped_items_.end(), [](const DroppedItem& item) { return item.dead; }),
        dropped_items_.end());
}

void App::update_world_interactions() {
    if (!world_ || !player_.active) {
        return;
    }

    if (mouse_right_down_ && use_wait_ticks_ <= 0) {
        try_place_selected_block();
        use_wait_ticks_ = 5;
    }

    if (!mouse_left_down_) {
        mining_active_ = false;
        mining_progress_ = 0.0f;
        return;
    }

    const RaycastHit hit = raycast_block(*world_, block_registry_, player_, kBlockReachDistance);
    if (!hit.hit || mining_wait_ticks_ > 0) {
        mining_active_ = false;
        mining_progress_ = 0.0f;
        return;
    }

    const std::uint8_t block_id = world_->get_block_id(hit.x, hit.y, hit.z);
    if (!block_registry_.has_geometry(block_id)) {
        mining_active_ = false;
        mining_progress_ = 0.0f;
        return;
    }

    if (!mining_active_ || hit.x != mining_block_x_ || hit.y != mining_block_y_ || hit.z != mining_block_z_) {
        mining_active_ = true;
        mining_block_x_ = hit.x;
        mining_block_y_ = hit.y;
        mining_block_z_ = hit.z;
        mining_progress_ = 0.0f;
    }

    mining_progress_ += block_break_strength(block_registry_, player_, block_id);
    if (mining_progress_ < 1.0f) {
        return;
    }

    const std::uint8_t dropped_block_id = block_registry_.drop_block_id(block_id);
    if (dropped_block_id != 0U) {
        spawn_block_drop(hit.x, hit.y, hit.z, dropped_block_id);
    }
    world_->set_block_id(hit.x, hit.y, hit.z, 0U);
    world_->refresh_height_maps();
    rebuild_world_meshes();
    mining_active_ = false;
    mining_progress_ = 0.0f;
    mining_wait_ticks_ = 5;
}

void App::try_place_selected_block() {
    if (!world_ || !player_.active) {
        return;
    }

    const int selected_slot = std::clamp(player_.selected_hotbar, 0, 8);
    if (player_.hotbar_stack_counts[selected_slot] <= 0) {
        return;
    }

    const std::uint8_t block_id = player_.hotbar_block_ids[selected_slot];
    if (!block_registry_.has_geometry(block_id)) {
        return;
    }

    RaycastHit hit = raycast_block(*world_, block_registry_, player_, kBlockReachDistance);
    if (!hit.hit) {
        return;
    }

    int place_x = hit.x;
    int place_y = hit.y;
    int place_z = hit.z;
    offset_from_face(hit.face, place_x, place_y, place_z);
    if (place_y < 0 || place_y >= kChunkHeight) {
        return;
    }
    if (world_->get_block_id(place_x, place_y, place_z) != 0U) {
        return;
    }

    const AxisAlignedBox placed_block_box{
        static_cast<double>(place_x),
        static_cast<double>(place_y),
        static_cast<double>(place_z),
        static_cast<double>(place_x + 1),
        static_cast<double>(place_y + 1),
        static_cast<double>(place_z + 1)};
    if (boxes_intersect(player_box(player_), placed_block_box)) {
        return;
    }

    world_->set_block_id(place_x, place_y, place_z, block_id);
    world_->refresh_height_maps();
    rebuild_world_meshes();
    --player_.hotbar_stack_counts[selected_slot];
    if (player_.hotbar_stack_counts[selected_slot] <= 0) {
        player_.hotbar_stack_counts[selected_slot] = 0;
        player_.hotbar_block_ids[selected_slot] = 0U;
    }
}

void App::try_drop_selected_block() {
    const int selected_slot = std::clamp(player_.selected_hotbar, 0, 8);
    if (player_.hotbar_stack_counts[selected_slot] <= 0) {
        return;
    }

    const std::uint8_t block_id = player_.hotbar_block_ids[selected_slot];
    spawn_player_drop(block_id);
    --player_.hotbar_stack_counts[selected_slot];
    if (player_.hotbar_stack_counts[selected_slot] <= 0) {
        player_.hotbar_stack_counts[selected_slot] = 0;
        player_.hotbar_block_ids[selected_slot] = 0U;
    }
}

bool App::add_block_to_inventory(std::uint8_t block_id, int count) {
    if (block_id == 0U || count <= 0) {
        return false;
    }

    int remaining = count;
    for (std::size_t slot = 0; slot < player_.hotbar_block_ids.size() && remaining > 0; ++slot) {
        if (player_.hotbar_block_ids[slot] != block_id || player_.hotbar_stack_counts[slot] >= 64) {
            continue;
        }

        const int amount = std::min(remaining, 64 - player_.hotbar_stack_counts[slot]);
        player_.hotbar_stack_counts[slot] += amount;
        remaining -= amount;
    }

    for (std::size_t slot = 0; slot < player_.hotbar_block_ids.size() && remaining > 0; ++slot) {
        if (player_.hotbar_stack_counts[slot] != 0) {
            continue;
        }

        const int amount = std::min(remaining, 64);
        player_.hotbar_block_ids[slot] = block_id;
        player_.hotbar_stack_counts[slot] = amount;
        remaining -= amount;
    }

    return remaining == 0;
}

void App::spawn_block_drop(int block_x, int block_y, int block_z, std::uint8_t block_id) {
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    DroppedItem item;
    item.block_id = block_id;
    item.x = static_cast<double>(block_x) + unit(random_engine_) * 0.7 + 0.15;
    item.y = static_cast<double>(block_y) + unit(random_engine_) * 0.7 + 0.15;
    item.z = static_cast<double>(block_z) + unit(random_engine_) * 0.7 + 0.15;
    item.previous_x = item.x;
    item.previous_y = item.y;
    item.previous_z = item.z;
    item.motion_x = unit(random_engine_) * 0.2 - 0.1;
    item.motion_y = 0.2;
    item.motion_z = unit(random_engine_) * 0.2 - 0.1;
    item.rotation = static_cast<float>(unit(random_engine_) * 360.0);
    item.pickup_delay = 10;
    dropped_items_.push_back(item);
}

void App::spawn_player_drop(std::uint8_t block_id) {
    if (!player_.active || block_id == 0U) {
        return;
    }

    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    DroppedItem item;
    item.block_id = block_id;
    item.x = player_.x;
    item.y = player_.y - 0.3 + kPlayerEyeHeight;
    item.z = player_.z;
    item.previous_x = item.x;
    item.previous_y = item.y;
    item.previous_z = item.z;
    item.rotation = unit(random_engine_) * 360.0f;
    item.pickup_delay = 40;

    float magnitude = 0.3f;
    const float yaw_radians = player_.yaw / 180.0f * static_cast<float>(std::numbers::pi);
    const float pitch_radians = player_.pitch / 180.0f * static_cast<float>(std::numbers::pi);
    item.motion_x = static_cast<double>(-std::sin(yaw_radians) * std::cos(pitch_radians) * magnitude);
    item.motion_z = static_cast<double>(std::cos(yaw_radians) * std::cos(pitch_radians) * magnitude);
    item.motion_y = static_cast<double>(-std::sin(pitch_radians) * magnitude + 0.1f);
    magnitude = 0.02f * unit(random_engine_);
    const float random_angle = unit(random_engine_) * static_cast<float>(std::numbers::pi) * 2.0f;
    item.motion_x += std::cos(random_angle) * magnitude;
    item.motion_y += static_cast<double>((unit(random_engine_) - unit(random_engine_)) * 0.1f);
    item.motion_z += std::sin(random_angle) * magnitude;
    dropped_items_.push_back(item);
}

void App::initialize_player_spawn() {
    if (!world_) {
        player_.active = false;
        return;
    }

    int spawn_x = 0;
    int spawn_ground_y = 0;
    int spawn_z = 0;
    if (!find_spawn_column(*world_, block_registry_, 12U, spawn_x, spawn_ground_y, spawn_z) &&
        !find_spawn_column(*world_, block_registry_, 0U, spawn_x, spawn_ground_y, spawn_z)) {
        spawn_x = 0;
        spawn_z = 0;
        spawn_ground_y = std::max(1, first_uncovered_block_y(*world_, spawn_x, spawn_z));
    }
    const double spawn_y = static_cast<double>(spawn_ground_y + 1);

    player_.x = static_cast<double>(spawn_x) + 0.5;
    player_.y = spawn_y;
    player_.z = static_cast<double>(spawn_z) + 0.5;
    player_.previous_x = player_.x;
    player_.previous_y = player_.y;
    player_.previous_z = player_.z;
    player_.motion_x = 0.0;
    player_.motion_y = 0.0;
    player_.motion_z = 0.0;
    player_.yaw = -180.0f;
    player_.pitch = 0.0f;
    player_.health = 20;
    player_.selected_hotbar = 0;
    player_.distance_walked_modified = 0.0f;
    player_.prev_distance_walked_modified = 0.0f;
    player_.camera_yaw = 0.0f;
    player_.prev_camera_yaw = 0.0f;
    player_.camera_pitch = 0.0f;
    player_.prev_camera_pitch = 0.0f;
    player_.on_ground = true;
    player_.collided_horizontally = false;
    player_.active = true;
    mining_active_ = false;
    mining_progress_ = 0.0f;
    mining_wait_ticks_ = 0;
}

void App::set_mouse_capture(bool enabled) {
    if (window_handle_ == nullptr) {
        return;
    }

    if (mouse_captured_ == enabled && !enabled) {
        return;
    }

    const bool state_changed = mouse_captured_ != enabled;
    mouse_captured_ = enabled;
    ignore_mouse_move_ = enabled;
    if (enabled) {
        RECT client_rect{};
        GetClientRect(window_handle_, &client_rect);
        POINT top_left{client_rect.left, client_rect.top};
        POINT bottom_right{client_rect.right, client_rect.bottom};
        ClientToScreen(window_handle_, &top_left);
        ClientToScreen(window_handle_, &bottom_right);
        RECT clip_rect{top_left.x, top_left.y, bottom_right.x, bottom_right.y};
        ClipCursor(&clip_rect);
        if (state_changed) {
            while (ShowCursor(FALSE) >= 0) {
            }
        }

        POINT center{client_width_ / 2, client_height_ / 2};
        ClientToScreen(window_handle_, &center);
        SetCursorPos(center.x, center.y);
        mouse_x_ = client_width_ / 2;
        mouse_y_ = client_height_ / 2;
        if (state_changed) {
            SetCapture(window_handle_);
        }
        return;
    }

    ClipCursor(nullptr);
    if (state_changed) {
        ReleaseCapture();
        while (ShowCursor(TRUE) < 0) {
        }
    }
}

bool App::rebuild_world_meshes() {
    if (!world_) {
        release_chunk_render_lists();
        return false;
    }

    return build_chunk_render_lists(build_chunk_meshes(*world_, block_registry_, config_.fancy_graphics));
}

void App::render(float partial_ticks) {
    if (screen_state_ == ScreenState::WorldView || is_world_overlay_screen()) {
        render_world(partial_ticks);
    } else {
        glViewport(0, 0, client_width_, client_height_);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }
    render_ui();
}

void App::render_world(float partial_ticks) {
    glViewport(0, 0, client_width_, client_height_);
    set_perspective_projection(
        std::max(client_width_, 1),
        std::max(client_height_, 1),
        static_cast<double>(config_.fov_degrees));
    glClearColor(0.55f, 0.74f, 0.98f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (!world_) {
        return;
    }

    CameraState camera;
    if (player_.active) {
        camera.x = static_cast<float>(player_.previous_x + (player_.x - player_.previous_x) * partial_ticks);
        camera.y = static_cast<float>(player_.previous_y + (player_.y - player_.previous_y) * partial_ticks + kPlayerEyeHeight);
        camera.z = static_cast<float>(player_.previous_z + (player_.z - player_.previous_z) * partial_ticks);
        double forward_x = 0.0;
        double forward_y = 0.0;
        double forward_z = 0.0;
        look_vector(player_.yaw, player_.pitch, forward_x, forward_y, forward_z);
        camera.target_x = camera.x + static_cast<float>(forward_x);
        camera.target_y = camera.y + static_cast<float>(forward_y);
        camera.target_z = camera.z + static_cast<float>(forward_z);
        camera.forward_x = static_cast<float>(forward_x);
        camera.forward_y = static_cast<float>(forward_y);
        camera.forward_z = static_cast<float>(forward_z);
    } else {
        camera = make_camera_state(screen_state_, ticks_ran_);
    }
    glLoadIdentity();
    gluLookAt(
        camera.x,
        camera.y,
        camera.z,
        camera.target_x,
        camera.target_y,
        camera.target_z,
        0.0,
        1.0,
        0.0);
    if (player_.active && config_.view_bobbing) {
        const float walk_delta = player_.distance_walked_modified - player_.prev_distance_walked_modified;
        const float walk = -(player_.distance_walked_modified + walk_delta * partial_ticks);
        const float camera_yaw = player_.prev_camera_yaw + (player_.camera_yaw - player_.prev_camera_yaw) * partial_ticks;
        const float camera_pitch =
            player_.prev_camera_pitch + (player_.camera_pitch - player_.prev_camera_pitch) * partial_ticks;
        glTranslatef(
            std::sin(walk * static_cast<float>(std::numbers::pi)) * camera_yaw * 0.5f,
            -std::abs(std::cos(walk * static_cast<float>(std::numbers::pi)) * camera_yaw),
            0.0f);
        glRotatef(
            std::sin(walk * static_cast<float>(std::numbers::pi)) * camera_yaw * 3.0f,
            0.0f,
            0.0f,
            1.0f);
        glRotatef(
            std::abs(std::cos(walk * static_cast<float>(std::numbers::pi) - 0.2f) * camera_yaw) * 5.0f,
            1.0f,
            0.0f,
            0.0f);
        glRotatef(camera_pitch, 1.0f, 0.0f, 0.0f);
    }

    last_rendered_chunk_count_ = 0;
    last_rendered_opaque_quads_ = 0;
    last_rendered_translucent_quads_ = 0;

    glBindTexture(GL_TEXTURE_2D, terrain_texture_.id);
    glPolygonMode(GL_FRONT_AND_BACK, wireframe_enabled_ ? GL_LINE : GL_FILL);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.1f);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    if (use_vertex_buffers_) {
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glEnableClientState(GL_COLOR_ARRAY);
    }

    std::vector<std::pair<float, std::size_t>> translucent_chunks;
    translucent_chunks.reserve(chunk_render_lists_.size());
    const int render_chunk_radius = chunk_radius_for_render_distance(config_.render_distance);
    const int camera_chunk_x = static_cast<int>(std::floor(camera.x)) >> 4;
    const int camera_chunk_z = static_cast<int>(std::floor(camera.z)) >> 4;

    for (std::size_t index = 0; index < chunk_render_lists_.size(); ++index) {
        const ChunkRenderList& chunk = chunk_render_lists_[index];
        if (!chunk_visible(chunk, camera)) {
            continue;
        }
        if (player_.active &&
            (std::abs(chunk.chunk_x - camera_chunk_x) > render_chunk_radius ||
             std::abs(chunk.chunk_z - camera_chunk_z) > render_chunk_radius)) {
            continue;
        }

        ++last_rendered_chunk_count_;
        if (use_vertex_buffers_) {
            draw_chunk_buffer(chunk.opaque_buffer, chunk.opaque_vertex_count);
        } else if (chunk.opaque_display_list != 0) {
            glCallList(chunk.opaque_display_list);
        }
        if (chunk.opaque_quad_count != 0) {
            last_rendered_opaque_quads_ += chunk.opaque_quad_count;
        }

        if ((use_vertex_buffers_ && chunk.translucent_buffer != 0) ||
            (!use_vertex_buffers_ && chunk.translucent_display_list != 0)) {
            translucent_chunks.emplace_back(distance_to_chunk(chunk, camera), index);
        }
    }

    std::sort(
        translucent_chunks.begin(),
        translucent_chunks.end(),
        [](const auto& left, const auto& right) {
            return left.first > right.first;
        });

    glEnable(GL_BLEND);
    glDepthMask(GL_FALSE);
    for (const auto& entry : translucent_chunks) {
        const ChunkRenderList& chunk = chunk_render_lists_[entry.second];
        if (use_vertex_buffers_) {
            draw_chunk_buffer(chunk.translucent_buffer, chunk.translucent_vertex_count);
        } else {
            glCallList(chunk.translucent_display_list);
        }
        if (chunk.translucent_quad_count != 0) {
            last_rendered_translucent_quads_ += chunk.translucent_quad_count;
        }
    }

    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    render_dropped_items(partial_ticks);

    if (use_vertex_buffers_) {
        p_gl_bind_buffer(kGlArrayBuffer, 0);
        glDisableClientState(GL_COLOR_ARRAY);
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisableClientState(GL_VERTEX_ARRAY);
    }
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glDepthMask(GL_TRUE);
    glDisable(GL_CULL_FACE);
}

void App::render_ui() {
    const ScaledResolutionState scaled = make_scaled_resolution(config_, client_width_, client_height_);
    glViewport(0, 0, client_width_, client_height_);
    set_ortho_projection(scaled.scaled_width, scaled.scaled_height);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glEnable(GL_ALPHA_TEST);

    switch (screen_state_) {
    case ScreenState::MainMenu:
        render_main_menu();
        break;
    case ScreenState::WorldSelect:
        render_world_select();
        break;
    case ScreenState::PauseMenu:
        render_pause_menu();
        break;
    case ScreenState::Options:
        render_options_menu();
        break;
    case ScreenState::VideoOptions:
        render_video_options_menu();
        break;
    case ScreenState::WorldView:
        render_world_view_hud();
        break;
    }

    glDisable(GL_ALPHA_TEST);
    glEnable(GL_DEPTH_TEST);
}

void App::render_main_menu() {
    const ScaledResolutionState scaled = make_scaled_resolution(config_, client_width_, client_height_);
    draw_tiled_background(gui_background_texture_, scaled.scaled_width, scaled.scaled_height, 0);

    if (title_texture_.id != 0) {
        const int logo_anchor_width = 274;
        const float logo_x = static_cast<float>(scaled.scaled_width / 2 - logo_anchor_width / 2);
        const float logo_y = 30.0f;
        draw_textured_subrect(title_texture_, logo_x, logo_y, 155.0f, 44.0f, 0.0f, 0.0f, 155.0f, 44.0f, 1.0f, 1.0f, 1.0f, 1.0f);
        draw_textured_subrect(title_texture_, logo_x + 155.0f, logo_y, 155.0f, 44.0f, 0.0f, 45.0f, 155.0f, 44.0f, 1.0f, 1.0f, 1.0f, 1.0f);
    }

    const double splash_phase = static_cast<double>(GetTickCount64() % 1000ULL) / 1000.0 * std::numbers::pi * 2.0;
    float splash_scale = 1.8f - std::abs(std::sin(static_cast<float>(splash_phase)) * 0.1f);
    splash_scale = splash_scale * 100.0f / static_cast<float>(bitmap_font_.string_width(splash_text_) + 32);
    const float splash_x = static_cast<float>(scaled.scaled_width / 2 + 90);
    const float splash_y = 70.0f;
    glPushMatrix();
    glTranslatef(splash_x, splash_y, 0.0f);
    glRotatef(-20.0f, 0.0f, 0.0f, 1.0f);
    glScalef(splash_scale, splash_scale, 1.0f);
    const float splash_width = static_cast<float>(bitmap_font_.string_width(splash_text_));
    bitmap_font_.draw_text(splash_text_, -splash_width * 0.5f, -8.0f, 0xFFFF00FFU);
    glPopMatrix();

    for (const UiButton& button : ui_buttons_) {
        draw_button(button);
    }

    bitmap_font_.draw_text("Minecraft Beta 1.7.3", 2.0f, 2.0f, 0x505050FFU);
    const std::string footer = "Copyright Mojang AB. Do not distribute.";
    const float footer_x = static_cast<float>(scaled.scaled_width - bitmap_font_.string_width(footer) - 2);
    bitmap_font_.draw_text(footer, footer_x, static_cast<float>(scaled.scaled_height - 10), 0xFFFFFFFFU);
}

void App::render_world_select() {
    const ScaledResolutionState scaled = make_scaled_resolution(config_, client_width_, client_height_);
    draw_tiled_background(gui_background_texture_, scaled.scaled_width, scaled.scaled_height, 0);

    const std::string title = "Select world";
    bitmap_font_.draw_text_with_shadow(
        title,
        static_cast<float>((scaled.scaled_width - bitmap_font_.string_width(title)) / 2),
        20.0f,
        0xFFFFFFFFU);

    if (world_library_.empty()) {
        const std::string empty_text = "No worlds available.";
        bitmap_font_.draw_text_with_shadow(
            empty_text,
            static_cast<float>((scaled.scaled_width - bitmap_font_.string_width(empty_text)) / 2),
            84.0f,
            0xFFC8C8C8U);
    }

    for (const UiButton& button : ui_buttons_) {
        draw_button(button);
        if (button.id >= kButtonWorldRowBase) {
            const int world_index = button.id - kButtonWorldRowBase;
            if (world_index >= 0 && world_index < static_cast<int>(world_library_.size())) {
                const WorldManifest& manifest = world_library_[static_cast<std::size_t>(world_index)];
                bitmap_font_.draw_text_with_shadow(
                    manifest.display_name,
                    static_cast<float>(button.rect.left + 8),
                    static_cast<float>(button.rect.top + 6),
                    0xFFFFFFFFU);
                const std::string detail_line = manifest.folder_name + " (" + manifest.last_played_utc + ")";
                bitmap_font_.draw_text_with_shadow(
                    detail_line,
                    static_cast<float>(button.rect.left + 8),
                    static_cast<float>(button.rect.top + 18),
                    0xFFC8C8C8U);
            }
        }
    }
}

void App::render_pause_menu() {
    const ScaledResolutionState scaled = make_scaled_resolution(config_, client_width_, client_height_);
    draw_solid_quad(
        0.0f,
        0.0f,
        static_cast<float>(scaled.scaled_width),
        static_cast<float>(scaled.scaled_height),
        0.0f,
        0.0f,
        0.0f,
        0.5f);

    const std::string title = "Game menu";
    bitmap_font_.draw_text_with_shadow(
        title,
        static_cast<float>((scaled.scaled_width - bitmap_font_.string_width(title)) / 2),
        40.0f,
        0xFFFFFFFFU);

    for (const UiButton& button : ui_buttons_) {
        draw_button(button);
    }
}

void App::render_options_menu() {
    const ScaledResolutionState scaled = make_scaled_resolution(config_, client_width_, client_height_);
    if (options_return_screen_ == ScreenState::PauseMenu) {
        draw_solid_quad(
            0.0f,
            0.0f,
            static_cast<float>(scaled.scaled_width),
            static_cast<float>(scaled.scaled_height),
            0.0f,
            0.0f,
            0.0f,
            0.5f);
    } else {
        draw_tiled_background(gui_background_texture_, scaled.scaled_width, scaled.scaled_height, 0);
    }

    const std::string title = "Options";
    bitmap_font_.draw_text_with_shadow(
        title,
        static_cast<float>((scaled.scaled_width - bitmap_font_.string_width(title)) / 2),
        20.0f,
        0xFFFFFFFFU);

    for (const UiButton& button : ui_buttons_) {
        draw_button(button);
    }
}

void App::render_video_options_menu() {
    const ScaledResolutionState scaled = make_scaled_resolution(config_, client_width_, client_height_);
    if (options_return_screen_ == ScreenState::PauseMenu) {
        draw_solid_quad(
            0.0f,
            0.0f,
            static_cast<float>(scaled.scaled_width),
            static_cast<float>(scaled.scaled_height),
            0.0f,
            0.0f,
            0.0f,
            0.5f);
    } else {
        draw_tiled_background(gui_background_texture_, scaled.scaled_width, scaled.scaled_height, 0);
    }

    const std::string title = "Video Settings";
    bitmap_font_.draw_text_with_shadow(
        title,
        static_cast<float>((scaled.scaled_width - bitmap_font_.string_width(title)) / 2),
        20.0f,
        0xFFFFFFFFU);

    for (const UiButton& button : ui_buttons_) {
        draw_button(button);
    }
}

void App::render_world_view_hud() {
    const ScaledResolutionState scaled = make_scaled_resolution(config_, client_width_, client_height_);
    const int center_x = scaled.scaled_width / 2;
    const int bottom_y = scaled.scaled_height - 22;
    draw_textured_subrect(
        gui_texture_,
        static_cast<float>(center_x - 91),
        static_cast<float>(bottom_y),
        182.0f,
        22.0f,
        0.0f,
        0.0f,
        182.0f,
        22.0f,
        1.0f,
        1.0f,
        1.0f,
        1.0f);
    draw_textured_subrect(
        gui_texture_,
        static_cast<float>(center_x - 92 + player_.selected_hotbar * 20),
        static_cast<float>(bottom_y - 1),
        24.0f,
        22.0f,
        0.0f,
        22.0f,
        24.0f,
        22.0f,
        1.0f,
        1.0f,
        1.0f,
        1.0f);
    for (int slot_index = 0; slot_index < 9; ++slot_index) {
        const int slot_x = center_x - 90 + slot_index * 20;
        const int slot_y = bottom_y + 3;
        draw_hotbar_item_icon(slot_index, slot_x, slot_y);
        if (player_.hotbar_stack_counts[slot_index] > 1) {
            const std::string count_text = std::to_string(player_.hotbar_stack_counts[slot_index]);
            bitmap_font_.draw_text_with_shadow(
                count_text,
                static_cast<float>(slot_x + 19 - 2 - bitmap_font_.string_width(count_text)),
                static_cast<float>(slot_y + 9),
                0xFFFFFFFFU);
        }
    }
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE_MINUS_DST_COLOR, GL_ONE_MINUS_SRC_COLOR);
    draw_textured_subrect(
        icons_texture_,
        static_cast<float>(center_x - 7),
        static_cast<float>(scaled.scaled_height / 2 - 7),
        16.0f,
        16.0f,
        0.0f,
        0.0f,
        16.0f,
        16.0f,
        1.0f,
        1.0f,
        1.0f,
        1.0f);
    glDisable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    for (int heart_index = 0; heart_index < 10; ++heart_index) {
        const float heart_x = static_cast<float>(center_x - 91 + heart_index * 8);
        const float heart_y = static_cast<float>(scaled.scaled_height - 32);
        draw_textured_subrect(
            icons_texture_,
            heart_x,
            heart_y,
            9.0f,
            9.0f,
            16.0f,
            0.0f,
            9.0f,
            9.0f,
            1.0f,
            1.0f,
            1.0f,
            1.0f);

        if (heart_index * 2 + 1 < player_.health) {
            draw_textured_subrect(
                icons_texture_,
                heart_x,
                heart_y,
                9.0f,
                9.0f,
                52.0f,
                0.0f,
                9.0f,
                9.0f,
                1.0f,
                1.0f,
                1.0f,
                1.0f);
        } else if (heart_index * 2 + 1 == player_.health) {
            draw_textured_subrect(
                icons_texture_,
                heart_x,
                heart_y,
                9.0f,
                9.0f,
                61.0f,
                0.0f,
                9.0f,
                9.0f,
                1.0f,
                1.0f,
                1.0f,
                1.0f);
        }
    }

    const std::string stats_line =
        "FPS " + std::to_string(static_cast<int>(std::round(current_fps_))) + "  XYZ " +
        std::to_string(static_cast<int>(std::floor(player_.x))) + " / " +
        std::to_string(static_cast<int>(std::floor(player_.y))) + " / " +
        std::to_string(static_cast<int>(std::floor(player_.z)));
    bitmap_font_.draw_text_with_shadow(stats_line, 2.0f, 2.0f, 0xFFFFFFFFU);
    bitmap_font_.draw_text_with_shadow(active_world_name_, 2.0f, 12.0f, 0xFFFFFFFFU);
}

void App::draw_hotbar_item_icon(int slot_index, int scaled_x, int scaled_y) const {
    if (slot_index < 0 || slot_index >= static_cast<int>(player_.hotbar_block_ids.size()) || terrain_texture_.id == 0) {
        return;
    }

    if (player_.hotbar_stack_counts[slot_index] <= 0) {
        return;
    }

    const std::uint8_t block_id = player_.hotbar_block_ids[slot_index];
    if (block_id == 0U || !block_registry_.has_geometry(block_id)) {
        return;
    }

    const int texture_index =
        block_registry_.texture_index_for_face(block_id, BlockFace::South, 0U, config_.fancy_graphics, false);
    draw_textured_subrect(
        terrain_texture_,
        static_cast<float>(scaled_x),
        static_cast<float>(scaled_y),
        16.0f,
        16.0f,
        static_cast<float>((texture_index % 16) * 16),
        static_cast<float>((texture_index / 16) * 16),
        16.0f,
        16.0f,
        1.0f,
        1.0f,
        1.0f,
        1.0f);
}

void App::render_dropped_items(float partial_ticks) const {
    if (terrain_texture_.id == 0) {
        return;
    }

    glBindTexture(GL_TEXTURE_2D, terrain_texture_.id);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.1f);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);

    auto emit_face = [&](BlockFace face, int texture_index) {
        constexpr float kTilePixels = 16.0f;
        constexpr float kTileMaxPixel = 15.99f;
        constexpr float kAtlasPixels = 256.0f;
        const float pixel_x = static_cast<float>(texture_index % 16) * kTilePixels;
        const float pixel_y = static_cast<float>(texture_index / 16) * kTilePixels;
        const float u0 = pixel_x / kAtlasPixels;
        const float u1 = (pixel_x + kTileMaxPixel) / kAtlasPixels;
        const float v0 = 1.0f - pixel_y / kAtlasPixels;
        const float v1 = 1.0f - (pixel_y + kTileMaxPixel) / kAtlasPixels;

        switch (face) {
        case BlockFace::Down:
            glTexCoord2f(u0, v0);
            glVertex3f(-0.5f, -0.5f, -0.5f);
            glTexCoord2f(u1, v0);
            glVertex3f(0.5f, -0.5f, -0.5f);
            glTexCoord2f(u1, v1);
            glVertex3f(0.5f, -0.5f, 0.5f);
            glTexCoord2f(u0, v1);
            glVertex3f(-0.5f, -0.5f, 0.5f);
            break;
        case BlockFace::Up:
            glTexCoord2f(u0, v1);
            glVertex3f(-0.5f, 0.5f, 0.5f);
            glTexCoord2f(u1, v1);
            glVertex3f(0.5f, 0.5f, 0.5f);
            glTexCoord2f(u1, v0);
            glVertex3f(0.5f, 0.5f, -0.5f);
            glTexCoord2f(u0, v0);
            glVertex3f(-0.5f, 0.5f, -0.5f);
            break;
        case BlockFace::North:
            glTexCoord2f(u1, v1);
            glVertex3f(0.5f, -0.5f, -0.5f);
            glTexCoord2f(u0, v1);
            glVertex3f(-0.5f, -0.5f, -0.5f);
            glTexCoord2f(u0, v0);
            glVertex3f(-0.5f, 0.5f, -0.5f);
            glTexCoord2f(u1, v0);
            glVertex3f(0.5f, 0.5f, -0.5f);
            break;
        case BlockFace::South:
            glTexCoord2f(u0, v1);
            glVertex3f(-0.5f, -0.5f, 0.5f);
            glTexCoord2f(u1, v1);
            glVertex3f(0.5f, -0.5f, 0.5f);
            glTexCoord2f(u1, v0);
            glVertex3f(0.5f, 0.5f, 0.5f);
            glTexCoord2f(u0, v0);
            glVertex3f(-0.5f, 0.5f, 0.5f);
            break;
        case BlockFace::West:
            glTexCoord2f(u1, v1);
            glVertex3f(-0.5f, -0.5f, -0.5f);
            glTexCoord2f(u0, v1);
            glVertex3f(-0.5f, -0.5f, 0.5f);
            glTexCoord2f(u0, v0);
            glVertex3f(-0.5f, 0.5f, 0.5f);
            glTexCoord2f(u1, v0);
            glVertex3f(-0.5f, 0.5f, -0.5f);
            break;
        case BlockFace::East:
            glTexCoord2f(u1, v1);
            glVertex3f(0.5f, -0.5f, 0.5f);
            glTexCoord2f(u0, v1);
            glVertex3f(0.5f, -0.5f, -0.5f);
            glTexCoord2f(u0, v0);
            glVertex3f(0.5f, 0.5f, -0.5f);
            glTexCoord2f(u1, v0);
            glVertex3f(0.5f, 0.5f, 0.5f);
            break;
        }
    };

    auto draw_shaded_face = [&](BlockFace face, int texture_index, float shade) {
        glColor4f(shade, shade, shade, 1.0f);
        glBegin(GL_QUADS);
        emit_face(face, texture_index);
        glEnd();
    };

    for (const DroppedItem& item : dropped_items_) {
        if (item.dead || item.block_id == 0U || !block_registry_.has_geometry(item.block_id)) {
            continue;
        }

        const float x = static_cast<float>(item.previous_x + (item.x - item.previous_x) * partial_ticks);
        const float y = static_cast<float>(item.previous_y + (item.y - item.previous_y) * partial_ticks);
        const float z = static_cast<float>(item.previous_z + (item.z - item.previous_z) * partial_ticks);
        const float phase = item.rotation / 180.0f * static_cast<float>(std::numbers::pi);
        const float bob = std::sin((static_cast<float>(item.age) + partial_ticks) / 10.0f + phase) * 0.1f + 0.1f;
        const float spin =
            ((static_cast<float>(item.age) + partial_ticks) / 20.0f + phase) * (180.0f / static_cast<float>(std::numbers::pi));

        glPushMatrix();
        glTranslatef(x, y + bob, z);
        glRotatef(spin, 0.0f, 1.0f, 0.0f);
        glScalef(0.25f, 0.25f, 0.25f);

        draw_shaded_face(
            BlockFace::Down,
            block_registry_.texture_index_for_face(item.block_id, BlockFace::Down, 0U, config_.fancy_graphics, false),
            0.5f);
        draw_shaded_face(
            BlockFace::Up,
            block_registry_.texture_index_for_face(item.block_id, BlockFace::Up, 0U, config_.fancy_graphics, false),
            1.0f);
        draw_shaded_face(
            BlockFace::North,
            block_registry_.texture_index_for_face(item.block_id, BlockFace::North, 0U, config_.fancy_graphics, false),
            0.8f);
        draw_shaded_face(
            BlockFace::South,
            block_registry_.texture_index_for_face(item.block_id, BlockFace::South, 0U, config_.fancy_graphics, false),
            0.8f);
        draw_shaded_face(
            BlockFace::West,
            block_registry_.texture_index_for_face(item.block_id, BlockFace::West, 0U, config_.fancy_graphics, false),
            0.6f);
        draw_shaded_face(
            BlockFace::East,
            block_registry_.texture_index_for_face(item.block_id, BlockFace::East, 0U, config_.fancy_graphics, false),
            0.6f);
        glPopMatrix();
    }

    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
}

bool App::is_world_overlay_screen() const {
    return screen_state_ == ScreenState::PauseMenu || screen_state_ == ScreenState::Options ||
           screen_state_ == ScreenState::VideoOptions;
}

void App::rebuild_ui() {
    ui_buttons_.clear();
    const ScaledResolutionState scaled = make_scaled_resolution(config_, client_width_, client_height_);

    if (screen_state_ == ScreenState::MainMenu) {
        const int center_x = scaled.scaled_width / 2;
        const int start_y = scaled.scaled_height / 4 + 48;
        ui_buttons_.push_back(UiButton{
            kButtonSingleplayer,
            RECT{center_x - 100, start_y, center_x + 100, start_y + 20},
            "Singleplayer",
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonMultiplayer,
            RECT{center_x - 100, start_y + 24, center_x + 100, start_y + 44},
            "Multiplayer",
            false,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonMods,
            RECT{center_x - 100, start_y + 48, center_x + 100, start_y + 68},
            "Mods",
            false,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonOptions,
            RECT{center_x - 100, start_y + 84, center_x - 2, start_y + 104},
            "Options...",
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonQuit,
            RECT{center_x + 2, start_y + 84, center_x + 100, start_y + 104},
            "Quit Game",
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        return;
    }

    if (screen_state_ == ScreenState::WorldSelect) {
        const int list_left = scaled.scaled_width / 2 - 110;
        int row_y = 36;
        for (std::size_t index = 0; index < world_library_.size() && index < 5; ++index) {
            ui_buttons_.push_back(UiButton{
                kButtonWorldRowBase + static_cast<int>(index),
                RECT{list_left, row_y, list_left + 220, row_y + 36},
                world_library_[index].display_name,
                true,
                selected_world_index_ == static_cast<int>(index),
                UiButton::Kind::Button,
                0.0f});
            row_y += 36;
        }

        const int bottom_y = scaled.scaled_height - 52;
        const bool has_selection = selected_world_index_ >= 0 && selected_world_index_ < static_cast<int>(world_library_.size());
        ui_buttons_.push_back(UiButton{
            kButtonPlaySelected,
            RECT{scaled.scaled_width / 2 - 154, bottom_y, scaled.scaled_width / 2 - 4, bottom_y + 20},
            "Select World",
            has_selection,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonRenameWorld,
            RECT{scaled.scaled_width / 2 - 154, bottom_y + 24, scaled.scaled_width / 2 - 84, bottom_y + 44},
            "Rename",
            false,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonDeleteWorld,
            RECT{scaled.scaled_width / 2 - 74, bottom_y + 24, scaled.scaled_width / 2 - 4, bottom_y + 44},
            "Delete",
            has_selection,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonCreateWorld,
            RECT{scaled.scaled_width / 2 + 4, bottom_y, scaled.scaled_width / 2 + 154, bottom_y + 20},
            "Create New World",
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonBackToMenu,
            RECT{scaled.scaled_width / 2 + 4, bottom_y + 24, scaled.scaled_width / 2 + 154, bottom_y + 44},
            "Cancel",
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        return;
    }

    if (screen_state_ == ScreenState::PauseMenu) {
        const int center_x = scaled.scaled_width / 2;
        const int top_y = scaled.scaled_height / 4 - 16;
        ui_buttons_.push_back(UiButton{
            kButtonSaveQuitToTitle,
            RECT{center_x - 100, top_y + 120, center_x + 100, top_y + 140},
            "Save and quit to title",
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonBackToGame,
            RECT{center_x - 100, top_y + 24, center_x + 100, top_y + 44},
            "Back to game",
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonOptions,
            RECT{center_x - 100, top_y + 96, center_x + 100, top_y + 116},
            "Options...",
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonAchievements,
            RECT{center_x - 100, top_y + 48, center_x - 2, top_y + 68},
            "Achievements",
            false,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonStats,
            RECT{center_x + 2, top_y + 48, center_x + 100, top_y + 68},
            "Stats",
            false,
            false,
            UiButton::Kind::Button,
            0.0f});
        return;
    }

    if (screen_state_ == ScreenState::Options) {
        const int left_x = scaled.scaled_width / 2 - 155;
        const int right_x = left_x + 160;
        const int top_y = scaled.scaled_height / 6;
        ui_buttons_.push_back(UiButton{
            kButtonOptionMusic,
            RECT{left_x, top_y, left_x + 150, top_y + 20},
            music_label(config_.music_volume),
            true,
            false,
            UiButton::Kind::Slider,
            config_.music_volume});
        ui_buttons_.push_back(UiButton{
            kButtonOptionSound,
            RECT{right_x, top_y, right_x + 150, top_y + 20},
            sound_label(config_.sound_volume),
            true,
            false,
            UiButton::Kind::Slider,
            config_.sound_volume});
        ui_buttons_.push_back(UiButton{
            kButtonOptionInvertMouse,
            RECT{left_x, top_y + 24, left_x + 150, top_y + 44},
            invert_mouse_label(config_.invert_mouse),
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonOptionSensitivity,
            RECT{right_x, top_y + 24, right_x + 150, top_y + 44},
            sensitivity_label(config_.mouse_sensitivity),
            true,
            false,
            UiButton::Kind::Slider,
            config_.mouse_sensitivity});
        ui_buttons_.push_back(UiButton{
            kButtonOptionDifficulty,
            RECT{left_x, top_y + 48, left_x + 150, top_y + 68},
            difficulty_label(config_.difficulty),
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonVideoSettings,
            RECT{scaled.scaled_width / 2 - 100, top_y + 108, scaled.scaled_width / 2 + 100, top_y + 128},
            "Video Settings...",
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonControls,
            RECT{scaled.scaled_width / 2 - 100, top_y + 132, scaled.scaled_width / 2 + 100, top_y + 152},
            "Controls...",
            false,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonOptionsDone,
            RECT{scaled.scaled_width / 2 - 100, top_y + 168, scaled.scaled_width / 2 + 100, top_y + 188},
            "Done",
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        return;
    }

    if (screen_state_ == ScreenState::VideoOptions) {
        const int left_x = scaled.scaled_width / 2 - 155;
        const int right_x = left_x + 160;
        const int top_y = scaled.scaled_height / 6;
        ui_buttons_.push_back(UiButton{
            kButtonOptionGraphics,
            RECT{left_x, top_y, left_x + 150, top_y + 20},
            graphics_label(config_.fancy_graphics),
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonOptionRenderDistance,
            RECT{right_x, top_y, right_x + 150, top_y + 20},
            render_distance_label(config_.render_distance),
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonOptionAmbientOcclusion,
            RECT{left_x, top_y + 24, left_x + 150, top_y + 44},
            ambient_occlusion_label(config_.ambient_occlusion),
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonOptionFramerateLimit,
            RECT{right_x, top_y + 24, right_x + 150, top_y + 44},
            framerate_limit_label(config_.framerate_limit),
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonOptionAnaglyph,
            RECT{left_x, top_y + 48, left_x + 150, top_y + 68},
            anaglyph_label(config_.anaglyph),
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonOptionViewBobbing,
            RECT{right_x, top_y + 48, right_x + 150, top_y + 68},
            view_bobbing_label(config_.view_bobbing),
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonOptionGuiScale,
            RECT{left_x, top_y + 72, left_x + 150, top_y + 92},
            gui_scale_label(config_.gui_scale),
            true,
            false,
            UiButton::Kind::Slider,
            gui_scale_slider_value(config_.gui_scale)});
        ui_buttons_.push_back(UiButton{
            kButtonOptionAdvancedOpenGL,
            RECT{right_x, top_y + 72, right_x + 150, top_y + 92},
            advanced_opengl_label(config_.advanced_opengl),
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
        ui_buttons_.push_back(UiButton{
            kButtonOptionFov,
            RECT{scaled.scaled_width / 2 - 75, top_y + 96, scaled.scaled_width / 2 + 75, top_y + 116},
            fov_label(config_.fov_degrees),
            true,
            false,
            UiButton::Kind::Slider,
            fov_slider_value(config_.fov_degrees)});
        ui_buttons_.push_back(UiButton{
            kButtonVideoDone,
            RECT{scaled.scaled_width / 2 - 100, top_y + 168, scaled.scaled_width / 2 + 100, top_y + 188},
            "Done",
            true,
            false,
            UiButton::Kind::Button,
            0.0f});
    }
}

bool App::handle_slider_press(const POINT& scaled_mouse) {
    for (const UiButton& button : ui_buttons_) {
        if (button.kind == UiButton::Kind::Slider && button.enabled && point_in_rect(button.rect, scaled_mouse.x, scaled_mouse.y)) {
            active_slider_id_ = button.id;
            update_slider_value(button.id, scaled_mouse.x);
            return true;
        }
    }
    return false;
}

void App::update_active_slider(const POINT& scaled_mouse) {
    if (active_slider_id_ != 0) {
        update_slider_value(active_slider_id_, scaled_mouse.x);
    }
}

void App::update_slider_value(int button_id, int mouse_x) {
    const auto found = std::find_if(
        ui_buttons_.begin(),
        ui_buttons_.end(),
        [button_id](const UiButton& button) {
            return button.id == button_id;
        });
    if (found == ui_buttons_.end()) {
        return;
    }

    const int width = found->rect.right - found->rect.left;
    if (width <= 8) {
        return;
    }

    float slider_value = static_cast<float>(mouse_x - (found->rect.left + 4)) / static_cast<float>(width - 8);
    slider_value = std::clamp(slider_value, 0.0f, 1.0f);

    switch (button_id) {
    case kButtonOptionMusic:
        config_.music_volume = slider_value;
        break;
    case kButtonOptionSound:
        config_.sound_volume = slider_value;
        break;
    case kButtonOptionSensitivity:
        config_.mouse_sensitivity = slider_value;
        break;
    case kButtonOptionGuiScale:
        config_.gui_scale = gui_scale_from_slider(slider_value);
        slider_value = gui_scale_slider_value(config_.gui_scale);
        break;
    case kButtonOptionFov:
        config_.fov_degrees = 30.0f + slider_value * 80.0f;
        break;
    default:
        return;
    }

    rebuild_ui();
}

void App::open_options_menu(ScreenState return_screen) {
    active_slider_id_ = 0;
    options_return_screen_ = return_screen;
    set_mouse_capture(false);
    screen_state_ = ScreenState::Options;
    rebuild_ui();
}

void App::close_options_menu() {
    active_slider_id_ = 0;
    save_config(config_path_, config_);
    screen_state_ = options_return_screen_;
    if (screen_state_ == ScreenState::WorldView) {
        set_mouse_capture(true);
    }
    rebuild_ui();
}

void App::close_video_options_menu() {
    active_slider_id_ = 0;
    save_config(config_path_, config_);
    screen_state_ = ScreenState::Options;
    rebuild_ui();
}

void App::handle_pending_input() {
    if (pending_escape_) {
        pending_escape_ = false;
        if (screen_state_ == ScreenState::WorldView) {
            set_mouse_capture(false);
            mouse_left_down_ = false;
            mouse_right_down_ = false;
            active_slider_id_ = 0;
            screen_state_ = ScreenState::PauseMenu;
            rebuild_ui();
        } else if (screen_state_ == ScreenState::PauseMenu) {
            screen_state_ = ScreenState::WorldView;
            rebuild_ui();
            set_mouse_capture(true);
        } else if (screen_state_ == ScreenState::WorldSelect) {
            set_mouse_capture(false);
            screen_state_ = ScreenState::MainMenu;
            load_preview_world();
            rebuild_ui();
        } else if (screen_state_ == ScreenState::Options) {
            close_options_menu();
        } else if (screen_state_ == ScreenState::VideoOptions) {
            close_video_options_menu();
        }
    }

    if (!pending_left_click_) {
        return;
    }

    pending_left_click_ = false;
    const POINT scaled_mouse = scaled_mouse_position(config_, client_width_, client_height_, mouse_x_, mouse_y_);
    for (const UiButton& button : ui_buttons_) {
        if (button.enabled && point_in_rect(button.rect, scaled_mouse.x, scaled_mouse.y)) {
            handle_button(button.id);
            break;
        }
    }
}

void App::handle_button(int button_id) {
    if (button_id >= kButtonWorldRowBase) {
        select_world(button_id - kButtonWorldRowBase);
        return;
    }

    switch (button_id) {
    case kButtonSingleplayer:
        set_mouse_capture(false);
        screen_state_ = ScreenState::WorldSelect;
        rebuild_ui();
        break;
    case kButtonOptions:
        open_options_menu(screen_state_ == ScreenState::PauseMenu ? ScreenState::PauseMenu : ScreenState::MainMenu);
        break;
    case kButtonQuit:
        SendMessageW(window_handle_, WM_CLOSE, 0, 0);
        break;
    case kButtonPlaySelected:
        if (load_selected_world()) {
            screen_state_ = ScreenState::WorldView;
            rebuild_ui();
            set_mouse_capture(true);
        }
        break;
    case kButtonBackToGame:
        screen_state_ = ScreenState::WorldView;
        rebuild_ui();
        set_mouse_capture(true);
        break;
    case kButtonSaveQuitToTitle:
        set_mouse_capture(false);
        mouse_left_down_ = false;
        mouse_right_down_ = false;
        screen_state_ = ScreenState::MainMenu;
        load_preview_world();
        rebuild_ui();
        break;
    case kButtonCreateWorld:
        create_new_world();
        break;
    case kButtonBackToMenu:
        set_mouse_capture(false);
        screen_state_ = ScreenState::MainMenu;
        load_preview_world();
        rebuild_ui();
        break;
    case kButtonDeleteWorld:
        if (selected_world_index_ >= 0 && selected_world_index_ < static_cast<int>(world_library_.size())) {
            std::string error_message;
            delete_world_manifest(
                worlds_root_,
                world_library_[static_cast<std::size_t>(selected_world_index_)],
                error_message);
            load_world_library();
            rebuild_ui();
        }
        break;
    case kButtonOptionInvertMouse:
        config_.invert_mouse = !config_.invert_mouse;
        save_config(config_path_, config_);
        rebuild_ui();
        break;
    case kButtonOptionDifficulty:
        config_.difficulty = (config_.difficulty + 1) & 3;
        save_config(config_path_, config_);
        rebuild_ui();
        break;
    case kButtonVideoSettings:
        save_config(config_path_, config_);
        screen_state_ = ScreenState::VideoOptions;
        rebuild_ui();
        break;
    case kButtonOptionGraphics:
        config_.fancy_graphics = !config_.fancy_graphics;
        rebuild_world_meshes();
        save_config(config_path_, config_);
        rebuild_ui();
        break;
    case kButtonOptionRenderDistance:
        config_.render_distance = (config_.render_distance + 1) & 3;
        config_.render_distance_chunks = chunk_radius_for_render_distance(config_.render_distance);
        save_config(config_path_, config_);
        rebuild_ui();
        break;
    case kButtonOptionAmbientOcclusion:
        config_.ambient_occlusion = !config_.ambient_occlusion;
        save_config(config_path_, config_);
        rebuild_ui();
        break;
    case kButtonOptionFramerateLimit:
        config_.framerate_limit = (config_.framerate_limit + 1) % 3;
        save_config(config_path_, config_);
        rebuild_ui();
        break;
    case kButtonOptionAnaglyph:
        config_.anaglyph = !config_.anaglyph;
        save_config(config_path_, config_);
        rebuild_ui();
        break;
    case kButtonOptionViewBobbing:
        config_.view_bobbing = !config_.view_bobbing;
        save_config(config_path_, config_);
        rebuild_ui();
        break;
    case kButtonOptionAdvancedOpenGL:
        config_.advanced_opengl = !config_.advanced_opengl;
        save_config(config_path_, config_);
        rebuild_ui();
        break;
    case kButtonOptionsDone:
        close_options_menu();
        break;
    case kButtonVideoDone:
        close_video_options_menu();
        break;
    default:
        break;
    }
}

void App::select_world(int index) {
    if (index < 0 || index >= static_cast<int>(world_library_.size())) {
        return;
    }

    selected_world_index_ = index;
    rebuild_ui();
}

void App::update_fps_counter() {
    ++frames_since_fps_update_;
    const auto now = std::chrono::steady_clock::now();
    const auto elapsed = now - fps_update_started_;
    if (elapsed < std::chrono::milliseconds(500)) {
        return;
    }

    const double seconds = std::chrono::duration_cast<std::chrono::duration<double>>(elapsed).count();
    if (seconds > 0.0) {
        current_fps_ = static_cast<float>(frames_since_fps_update_ / seconds);
    }
    frames_since_fps_update_ = 0;
    fps_update_started_ = now;
    update_window_title();
}

void App::update_window_title() {
    if (window_handle_ == nullptr) {
        return;
    }

    std::ostringstream title;
    title << "Minecraft Beta 1.7.3 (AICraft) - " << static_cast<int>(std::round(current_fps_)) << " FPS";
    SetWindowTextW(window_handle_, widen(title.str()).c_str());
}

void App::apply_frame_cap(const std::chrono::steady_clock::time_point& frame_begin) {
    if (config_.vsync) {
        return;
    }

    const int fps_cap = active_fps_cap(config_);
    if (fps_cap <= 0) {
        return;
    }

    const auto frame_budget = std::chrono::microseconds(1000000 / fps_cap);
    const auto frame_time = std::chrono::steady_clock::now() - frame_begin;
    if (frame_time < frame_budget) {
        std::this_thread::sleep_for(frame_budget - frame_time);
    }
}

void App::release_texture(GlTexture& texture) {
    if (texture.id != 0) {
        glDeleteTextures(1, &texture.id);
        texture.id = 0;
    }
    texture.width = 0;
    texture.height = 0;
}

void App::release_chunk_render_lists() {
    for (ChunkRenderList& render_list : chunk_render_lists_) {
        if (render_list.opaque_buffer != 0 && p_gl_delete_buffers != nullptr) {
            p_gl_delete_buffers(1, &render_list.opaque_buffer);
            render_list.opaque_buffer = 0;
        }
        if (render_list.translucent_buffer != 0 && p_gl_delete_buffers != nullptr) {
            p_gl_delete_buffers(1, &render_list.translucent_buffer);
            render_list.translucent_buffer = 0;
        }
        if (render_list.opaque_display_list != 0) {
            glDeleteLists(render_list.opaque_display_list, 1);
            render_list.opaque_display_list = 0;
        }
        if (render_list.translucent_display_list != 0) {
            glDeleteLists(render_list.translucent_display_list, 1);
            render_list.translucent_display_list = 0;
        }
    }
    chunk_render_lists_.clear();
}

bool App::build_chunk_render_lists(const std::vector<ChunkMesh>& chunk_meshes) {
    release_chunk_render_lists();
    chunk_render_lists_.reserve(chunk_meshes.size());

    for (const ChunkMesh& mesh : chunk_meshes) {
        ChunkRenderList render_list;
        render_list.chunk_x = mesh.chunk_x;
        render_list.chunk_z = mesh.chunk_z;
        render_list.center_x = mesh.center_x;
        render_list.center_y = mesh.center_y;
        render_list.center_z = mesh.center_z;
        render_list.radius = mesh.radius;
        render_list.opaque_quad_count = mesh.opaque_quad_count;
        render_list.translucent_quad_count = mesh.translucent_quad_count;
        render_list.opaque_vertex_count = static_cast<int>(mesh.opaque_vertices.size());
        render_list.translucent_vertex_count = static_cast<int>(mesh.translucent_vertices.size());

        if (use_vertex_buffers_) {
            if (!mesh.opaque_vertices.empty()) {
                p_gl_gen_buffers(1, &render_list.opaque_buffer);
                p_gl_bind_buffer(kGlArrayBuffer, render_list.opaque_buffer);
                p_gl_buffer_data(
                    kGlArrayBuffer,
                    static_cast<std::ptrdiff_t>(mesh.opaque_vertices.size() * sizeof(WorldVertex)),
                    mesh.opaque_vertices.data(),
                    kGlStaticDraw);
            }

            if (!mesh.translucent_vertices.empty()) {
                std::vector<WorldVertex> translucent_vertices = mesh.translucent_vertices;
                for (WorldVertex& vertex : translucent_vertices) {
                    vertex.a = 0.85f;
                }
                p_gl_gen_buffers(1, &render_list.translucent_buffer);
                p_gl_bind_buffer(kGlArrayBuffer, render_list.translucent_buffer);
                p_gl_buffer_data(
                    kGlArrayBuffer,
                    static_cast<std::ptrdiff_t>(translucent_vertices.size() * sizeof(WorldVertex)),
                    translucent_vertices.data(),
                    kGlStaticDraw);
            }
            p_gl_bind_buffer(kGlArrayBuffer, 0);
        } else {
            if (!mesh.opaque_vertices.empty()) {
                render_list.opaque_display_list = glGenLists(1);
                glNewList(render_list.opaque_display_list, GL_COMPILE);
                glBindTexture(GL_TEXTURE_2D, terrain_texture_.id);
                glBegin(GL_QUADS);
                for (const WorldVertex& vertex : mesh.opaque_vertices) {
                    glColor4f(vertex.r, vertex.g, vertex.b, vertex.a);
                    glTexCoord2f(vertex.u, vertex.v);
                    glVertex3f(vertex.x, vertex.y, vertex.z);
                }
                glEnd();
                glEndList();
            }

            if (!mesh.translucent_vertices.empty()) {
                render_list.translucent_display_list = glGenLists(1);
                glNewList(render_list.translucent_display_list, GL_COMPILE);
                glBindTexture(GL_TEXTURE_2D, terrain_texture_.id);
                glBegin(GL_QUADS);
                for (const WorldVertex& vertex : mesh.translucent_vertices) {
                    glColor4f(vertex.r, vertex.g, vertex.b, 0.85f);
                    glTexCoord2f(vertex.u, vertex.v);
                    glVertex3f(vertex.x, vertex.y, vertex.z);
                }
                glEnd();
                glEndList();
            }
        }

        chunk_render_lists_.push_back(render_list);
    }

    return !chunk_render_lists_.empty();
}

bool App::create_texture_from_png(const std::filesystem::path& image_path, GlTexture& texture) {
    ImageData image;
    std::string error_message;
    if (!load_png_rgba(image_path, image, error_message)) {
        if (!error_message.empty()) {
            std::cerr << error_message << '\n';
        }
        return false;
    }

    release_texture(texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glGenTextures(1, &texture.id);
    glBindTexture(GL_TEXTURE_2D, texture.id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, static_cast<GLint>(kGlClampToEdge));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, static_cast<GLint>(kGlClampToEdge));
    glTexImage2D(
        GL_TEXTURE_2D,
        0,
        GL_RGBA,
        image.width,
        image.height,
        0,
        GL_RGBA,
        GL_UNSIGNED_BYTE,
        image.pixels_rgba.data());

    texture.width = image.width;
    texture.height = image.height;
    return true;
}

bool App::draw_textured_quad(unsigned int texture_id, float x, float y, float width, float height, float alpha) const {
    if (texture_id == 0) {
        return false;
    }

    glBindTexture(GL_TEXTURE_2D, texture_id);
    glColor4f(1.0f, 1.0f, 1.0f, alpha);
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 1.0f);
    glVertex2f(x, y);
    glTexCoord2f(1.0f, 1.0f);
    glVertex2f(x + width, y);
    glTexCoord2f(1.0f, 0.0f);
    glVertex2f(x + width, y + height);
    glTexCoord2f(0.0f, 0.0f);
    glVertex2f(x, y + height);
    glEnd();
    return true;
}

bool App::draw_textured_subrect(
    const GlTexture& texture,
    float x,
    float y,
    float width,
    float height,
    float texture_x,
    float texture_y,
    float texture_width,
    float texture_height,
    float red,
    float green,
    float blue,
    float alpha) const {
    if (texture.id == 0 || texture.width <= 0 || texture.height <= 0) {
        return false;
    }

    const float u0 = texture_x / static_cast<float>(texture.width);
    const float u1 = (texture_x + texture_width) / static_cast<float>(texture.width);
    const float v0 = 1.0f - texture_y / static_cast<float>(texture.height);
    const float v1 = 1.0f - (texture_y + texture_height) / static_cast<float>(texture.height);

    glBindTexture(GL_TEXTURE_2D, texture.id);
    glColor4f(red, green, blue, alpha);
    glBegin(GL_QUADS);
    glTexCoord2f(u0, v0);
    glVertex2f(x, y);
    glTexCoord2f(u1, v0);
    glVertex2f(x + width, y);
    glTexCoord2f(u1, v1);
    glVertex2f(x + width, y + height);
    glTexCoord2f(u0, v1);
    glVertex2f(x, y + height);
    glEnd();
    return true;
}

void App::draw_tiled_background(const GlTexture& texture, int width, int height, int scroll_offset) const {
    if (texture.id == 0) {
        draw_solid_quad(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.25f, 0.25f, 0.25f, 1.0f);
        return;
    }

    const float u_max = static_cast<float>(width) / 32.0f;
    const float v_base = static_cast<float>(scroll_offset) / 32.0f;
    const float v_max = static_cast<float>(height) / 32.0f + v_base;

    glBindTexture(GL_TEXTURE_2D, texture.id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glColor4f(64.0f / 255.0f, 64.0f / 255.0f, 64.0f / 255.0f, 1.0f);
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, v_max);
    glVertex2f(0.0f, static_cast<float>(height));
    glTexCoord2f(u_max, v_max);
    glVertex2f(static_cast<float>(width), static_cast<float>(height));
    glTexCoord2f(u_max, v_base);
    glVertex2f(static_cast<float>(width), 0.0f);
    glTexCoord2f(0.0f, v_base);
    glVertex2f(0.0f, 0.0f);
    glEnd();
}

void App::draw_solid_quad(float x, float y, float width, float height, float red, float green, float blue, float alpha) const {
    glDisable(GL_TEXTURE_2D);
    glColor4f(red, green, blue, alpha);
    glBegin(GL_QUADS);
    glVertex2f(x, y);
    glVertex2f(x + width, y);
    glVertex2f(x + width, y + height);
    glVertex2f(x, y + height);
    glEnd();
    glEnable(GL_TEXTURE_2D);
}

void App::draw_outline(float x, float y, float width, float height, float red, float green, float blue, float alpha) const {
    glDisable(GL_TEXTURE_2D);
    glColor4f(red, green, blue, alpha);
    glBegin(GL_LINE_LOOP);
    glVertex2f(x, y);
    glVertex2f(x + width, y);
    glVertex2f(x + width, y + height);
    glVertex2f(x, y + height);
    glEnd();
    glEnable(GL_TEXTURE_2D);
}

void App::draw_button(const UiButton& button) const {
    const POINT scaled_mouse = scaled_mouse_position(config_, client_width_, client_height_, mouse_x_, mouse_y_);
    const bool hovered = point_in_rect(button.rect, scaled_mouse.x, scaled_mouse.y);
    if (button.id >= kButtonWorldRowBase) {
        const float red = button.selected ? 0.17f : 0.0f;
        const float green = button.selected ? 0.17f : 0.0f;
        const float blue = button.selected ? 0.17f : 0.0f;
        draw_solid_quad(
            static_cast<float>(button.rect.left),
            static_cast<float>(button.rect.top),
            static_cast<float>(button.rect.right - button.rect.left),
            static_cast<float>(button.rect.bottom - button.rect.top),
            red,
            green,
            blue,
            button.selected ? 0.92f : 0.55f);
        draw_outline(
            static_cast<float>(button.rect.left),
            static_cast<float>(button.rect.top),
            static_cast<float>(button.rect.right - button.rect.left),
            static_cast<float>(button.rect.bottom - button.rect.top),
            button.selected ? 1.0f : 0.5f,
            button.selected ? 1.0f : 0.5f,
            button.selected ? 1.0f : 0.5f,
            button.selected ? 0.85f : 0.35f);
        return;
    }

    const int hover_state = !button.enabled ? 0 : (button.kind == UiButton::Kind::Slider ? 0 : ((hovered || button.selected) ? 2 : 1));
    const int width = button.rect.right - button.rect.left;
    const int height = button.rect.bottom - button.rect.top;
    const int half_width = width / 2;
    draw_textured_subrect(
        gui_texture_,
        static_cast<float>(button.rect.left),
        static_cast<float>(button.rect.top),
        static_cast<float>(half_width),
        static_cast<float>(height),
        0.0f,
        static_cast<float>(46 + hover_state * 20),
        static_cast<float>(half_width),
        static_cast<float>(height),
        1.0f,
        1.0f,
        1.0f,
        1.0f);
    draw_textured_subrect(
        gui_texture_,
        static_cast<float>(button.rect.left + half_width),
        static_cast<float>(button.rect.top),
        static_cast<float>(width - half_width),
        static_cast<float>(height),
        static_cast<float>(200 - (width - half_width)),
        static_cast<float>(46 + hover_state * 20),
        static_cast<float>(width - half_width),
        static_cast<float>(height),
        1.0f,
        1.0f,
        1.0f,
        1.0f);

    if (button.kind == UiButton::Kind::Slider) {
        const int knob_x = button.rect.left + static_cast<int>(button.slider_value * static_cast<float>(width - 8));
        draw_textured_subrect(
            gui_texture_,
            static_cast<float>(knob_x),
            static_cast<float>(button.rect.top),
            4.0f,
            static_cast<float>(height),
            0.0f,
            66.0f,
            4.0f,
            static_cast<float>(height),
            1.0f,
            1.0f,
            1.0f,
            1.0f);
        draw_textured_subrect(
            gui_texture_,
            static_cast<float>(knob_x + 4),
            static_cast<float>(button.rect.top),
            4.0f,
            static_cast<float>(height),
            196.0f,
            66.0f,
            4.0f,
            static_cast<float>(height),
            1.0f,
            1.0f,
            1.0f,
            1.0f);
    }

    const unsigned int color = !button.enabled ? 0xA0A0A0FFU : (hovered ? 0xFFFFA0FFU : 0xE0E0E0FFU);
    const int text_width = bitmap_font_.string_width(button.label);
    const float text_x = static_cast<float>(button.rect.left + (width - text_width) / 2);
    const float text_y = static_cast<float>(button.rect.top + (height - bitmap_font_.line_height()) / 2);
    bitmap_font_.draw_text_with_shadow(button.label, text_x, text_y, color);
}

LRESULT CALLBACK App::StaticWindowProc(HWND hwnd, UINT message, WPARAM w_param, LPARAM l_param) {
    if (message == WM_NCCREATE) {
        const auto* create_struct = reinterpret_cast<const CREATESTRUCTW*>(l_param);
        auto* app = static_cast<App*>(create_struct->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
        return TRUE;
    }

    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (app == nullptr) {
        return DefWindowProcW(hwnd, message, w_param, l_param);
    }

    return app->window_proc(hwnd, message, w_param, l_param);
}

LRESULT App::window_proc(HWND hwnd, UINT message, WPARAM w_param, LPARAM l_param) {
    switch (message) {
    case WM_CLOSE:
        running_ = false;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        running_ = false;
        if (device_context_ != nullptr) {
            ReleaseDC(hwnd, device_context_);
            device_context_ = nullptr;
        }
        window_handle_ = nullptr;
        PostQuitMessage(0);
        return 0;
    case WM_SIZE:
        client_width_ = std::max(1, static_cast<int>(LOWORD(l_param)));
        client_height_ = std::max(1, static_cast<int>(HIWORD(l_param)));
        rebuild_ui();
        if (mouse_captured_) {
            set_mouse_capture(true);
        }
        return 0;
    case WM_MOUSEMOVE:
        mouse_x_ = GET_X_LPARAM(l_param);
        mouse_y_ = GET_Y_LPARAM(l_param);
        if (screen_state_ == ScreenState::WorldView && mouse_captured_ && player_.active) {
            if (ignore_mouse_move_) {
                ignore_mouse_move_ = false;
                return 0;
            }

            const int center_x = client_width_ / 2;
            const int center_y = client_height_ / 2;
            const int delta_x = mouse_x_ - center_x;
            const int delta_y = mouse_y_ - center_y;
            if (delta_x != 0 || delta_y != 0) {
                const float sensitivity_base = config_.mouse_sensitivity * 0.6f + 0.2f;
                const float turn_scale = sensitivity_base * sensitivity_base * sensitivity_base * 8.0f * 0.15f;
                const float pitch_direction = config_.invert_mouse ? 1.0f : -1.0f;
                player_.yaw += static_cast<float>(delta_x) * turn_scale;
                player_.pitch += static_cast<float>(delta_y) * turn_scale * pitch_direction;
                player_.pitch = std::clamp(player_.pitch, -90.0f, 90.0f);

                POINT center{center_x, center_y};
                ClientToScreen(hwnd, &center);
                ignore_mouse_move_ = true;
                SetCursorPos(center.x, center.y);
                mouse_x_ = center_x;
                mouse_y_ = center_y;
            }
        } else if (active_slider_id_ != 0) {
            const POINT scaled_mouse = scaled_mouse_position(config_, client_width_, client_height_, mouse_x_, mouse_y_);
            update_active_slider(scaled_mouse);
        }
        return 0;
    case WM_LBUTTONDOWN:
        if (screen_state_ == ScreenState::WorldView && mouse_captured_) {
            mouse_left_down_ = true;
            return 0;
        }
        mouse_x_ = GET_X_LPARAM(l_param);
        mouse_y_ = GET_Y_LPARAM(l_param);
        mouse_left_down_ = true;
        if (screen_state_ == ScreenState::Options || screen_state_ == ScreenState::VideoOptions) {
            const POINT scaled_mouse = scaled_mouse_position(config_, client_width_, client_height_, mouse_x_, mouse_y_);
            if (handle_slider_press(scaled_mouse)) {
                SetCapture(hwnd);
                return 0;
            }
        }
        SetCapture(hwnd);
        return 0;
    case WM_LBUTTONUP:
        mouse_left_down_ = false;
        if (screen_state_ == ScreenState::WorldView && mouse_captured_) {
            mining_active_ = false;
            mining_progress_ = 0.0f;
            return 0;
        }
        mouse_x_ = GET_X_LPARAM(l_param);
        mouse_y_ = GET_Y_LPARAM(l_param);
        if (active_slider_id_ != 0) {
            const POINT scaled_mouse = scaled_mouse_position(config_, client_width_, client_height_, mouse_x_, mouse_y_);
            update_active_slider(scaled_mouse);
            active_slider_id_ = 0;
            save_config(config_path_, config_);
            ReleaseCapture();
            return 0;
        }
        pending_left_click_ = true;
        ReleaseCapture();
        return 0;
    case WM_RBUTTONDOWN:
        if (screen_state_ == ScreenState::WorldView && mouse_captured_) {
            mouse_right_down_ = true;
            if (use_wait_ticks_ <= 0) {
                try_place_selected_block();
                use_wait_ticks_ = 5;
            }
            return 0;
        }
        mouse_right_down_ = true;
        return 0;
    case WM_RBUTTONUP:
        mouse_right_down_ = false;
        return 0;
    case WM_KEYDOWN:
        if (w_param == VK_ESCAPE) {
            pending_escape_ = true;
            return 0;
        }
        switch (w_param) {
        case 'W':
            key_forward_ = true;
            return 0;
        case 'S':
            key_backward_ = true;
            return 0;
        case 'A':
            key_left_ = true;
            return 0;
        case 'D':
            key_right_ = true;
            return 0;
        case VK_SPACE:
            key_jump_ = true;
            return 0;
        case VK_SHIFT:
            key_sneak_ = true;
            return 0;
        case '1':
        case '2':
        case '3':
        case '4':
        case '5':
        case '6':
        case '7':
        case '8':
        case '9':
            player_.selected_hotbar = static_cast<int>(w_param - '1');
            return 0;
        case 'Q':
            if (screen_state_ == ScreenState::WorldView && mouse_captured_ && (l_param & 0x40000000) == 0) {
                try_drop_selected_block();
            }
            return 0;
        case VK_F4:
            if ((l_param & 0x40000000) == 0) {
                wireframe_enabled_ = !wireframe_enabled_;
            }
            return 0;
        default:
            break;
        }
        break;
    case WM_KEYUP:
        switch (w_param) {
        case 'W':
            key_forward_ = false;
            return 0;
        case 'S':
            key_backward_ = false;
            return 0;
        case 'A':
            key_left_ = false;
            return 0;
        case 'D':
            key_right_ = false;
            return 0;
        case VK_SPACE:
            key_jump_ = false;
            return 0;
        case VK_SHIFT:
            key_sneak_ = false;
            return 0;
        default:
            break;
        }
        break;
    default:
        break;
    }

    return DefWindowProcW(hwnd, message, w_param, l_param);
}

}  // namespace aicraft
