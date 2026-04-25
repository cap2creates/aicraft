#pragma once

#define NOMINMAX
#include <windows.h>

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "beta_blocks.h"
#include "beta_timer.h"
#include "beta_world.h"
#include "bitmap_font.h"
#include "config.h"
#include "world_store.h"

namespace aicraft {

class App {
public:
    enum class ScreenState {
        MainMenu,
        WorldSelect,
        Options,
        WorldView
    };

    struct ChunkRenderList {
        int chunk_x = 0;
        int chunk_z = 0;
        float center_x = 0.0f;
        float center_y = 0.0f;
        float center_z = 0.0f;
        float radius = 0.0f;
        int opaque_quad_count = 0;
        int translucent_quad_count = 0;
        int opaque_vertex_count = 0;
        int translucent_vertex_count = 0;
        unsigned int opaque_buffer = 0;
        unsigned int translucent_buffer = 0;
        unsigned int opaque_display_list = 0;
        unsigned int translucent_display_list = 0;
    };

    struct PlayerState {
        double x = 0.0;
        double y = 0.0;
        double z = 0.0;
        double previous_x = 0.0;
        double previous_y = 0.0;
        double previous_z = 0.0;
        double motion_x = 0.0;
        double motion_y = 0.0;
        double motion_z = 0.0;
        float yaw = 0.0f;
        float pitch = 0.0f;
        int health = 20;
        int selected_hotbar = 0;
        bool on_ground = false;
        bool collided_horizontally = false;
        bool active = false;
    };

    App();
    ~App();

    int run(bool headless_test);

private:
    struct GlTexture {
        unsigned int id = 0;
        int width = 0;
        int height = 0;
    };

    struct UiButton {
        enum class Kind {
            Button,
            Slider
        };

        int id = 0;
        RECT rect{};
        std::string label;
        bool enabled = true;
        bool selected = false;
        Kind kind = Kind::Button;
        float slider_value = 0.0f;
    };

    int run_headless_smoke_test();
    int run_windowed();
    bool initialize_window();
    bool initialize_gl();
    bool load_runtime_assets();
    bool load_splashes();
    bool rebuild_world_for_seed(std::int64_t world_seed, int chunk_radius);
    bool load_preview_world();
    bool load_selected_world();
    bool create_new_world();
    void load_world_library();
    void shutdown();
    void pump_messages();
    void tick();
    void tick_world_view();
    void render(float partial_ticks);
    void render_world(float partial_ticks);
    void render_ui();
    void render_main_menu();
    void render_world_select();
    void render_options_menu();
    void render_world_view_hud();
    void rebuild_ui();
    void handle_pending_input();
    void handle_button(int button_id);
    bool handle_slider_press(const POINT& scaled_mouse);
    void update_active_slider(const POINT& scaled_mouse);
    void update_slider_value(int button_id, int mouse_x);
    void close_options_menu();
    void select_world(int index);
    void initialize_player_spawn();
    void set_mouse_capture(bool enabled);
    void update_fps_counter();
    void update_window_title();
    void apply_frame_cap(const std::chrono::steady_clock::time_point& frame_begin);
    void release_texture(GlTexture& texture);
    void release_chunk_render_lists();
    bool build_chunk_render_lists(const std::vector<ChunkMesh>& chunk_meshes);
    bool rebuild_world_meshes();
    bool create_texture_from_png(const std::filesystem::path& image_path, GlTexture& texture);
    bool draw_textured_quad(unsigned int texture_id, float x, float y, float width, float height, float alpha) const;
    bool draw_textured_subrect(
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
        float alpha) const;
    void draw_tiled_background(const GlTexture& texture, int width, int height, int scroll_offset) const;
    void draw_solid_quad(float x, float y, float width, float height, float red, float green, float blue, float alpha) const;
    void draw_outline(float x, float y, float width, float height, float red, float green, float blue, float alpha) const;
    void draw_button(const UiButton& button) const;

    static LRESULT CALLBACK StaticWindowProc(HWND hwnd, UINT message, WPARAM w_param, LPARAM l_param);
    LRESULT window_proc(HWND hwnd, UINT message, WPARAM w_param, LPARAM l_param);

    RuntimeConfig config_;
    BetaTimer timer_{20.0f};
    std::filesystem::path project_root_;
    std::filesystem::path config_path_;
    std::filesystem::path asset_root_;
    std::filesystem::path worlds_root_;

    HINSTANCE instance_ = nullptr;
    HWND window_handle_ = nullptr;
    HDC device_context_ = nullptr;
    HGLRC gl_context_ = nullptr;
    bool running_ = true;
    int client_width_ = 1280;
    int client_height_ = 720;
    int ticks_ran_ = 0;

    int mouse_x_ = 0;
    int mouse_y_ = 0;
    bool mouse_left_down_ = false;
    bool pending_left_click_ = false;
    bool pending_escape_ = false;
    bool mouse_right_down_ = false;
    bool key_forward_ = false;
    bool key_backward_ = false;
    bool key_left_ = false;
    bool key_right_ = false;
    bool key_jump_ = false;
    bool key_sneak_ = false;
    bool mouse_captured_ = false;
    bool ignore_mouse_move_ = false;
    int active_slider_id_ = 0;

    ScreenState screen_state_ = ScreenState::MainMenu;
    std::vector<UiButton> ui_buttons_;
    std::vector<WorldManifest> world_library_;
    int selected_world_index_ = -1;
    std::string active_world_name_ = "Preview";
    std::int64_t active_world_seed_ = 173;
    std::int64_t preview_world_seed_ = 173;

    GlTexture title_texture_;
    GlTexture gui_background_texture_;
    GlTexture gui_texture_;
    GlTexture icons_texture_;
    GlTexture terrain_texture_;
    BitmapFont bitmap_font_;
    BlockRegistry block_registry_;
    std::unique_ptr<DemoWorld> world_;
    std::vector<ChunkRenderList> chunk_render_lists_;
    std::vector<std::string> splash_texts_;
    std::string splash_text_ = "missingno";
    PlayerState player_;
    bool mining_active_ = false;
    int mining_block_x_ = 0;
    int mining_block_y_ = 0;
    int mining_block_z_ = 0;
    float mining_progress_ = 0.0f;
    int mining_wait_ticks_ = 0;

    bool use_vertex_buffers_ = false;
    float current_fps_ = 0.0f;
    int frames_since_fps_update_ = 0;
    std::chrono::steady_clock::time_point fps_update_started_;
    int last_rendered_chunk_count_ = 0;
    int last_rendered_opaque_quads_ = 0;
    int last_rendered_translucent_quads_ = 0;
};

}  // namespace aicraft
