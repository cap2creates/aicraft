#pragma once

#include <array>
#include <filesystem>
#include <string_view>
#include <string>

namespace aicraft {

class BitmapFont {
public:
    BitmapFont() = default;
    ~BitmapFont();

    BitmapFont(const BitmapFont&) = delete;
    BitmapFont& operator=(const BitmapFont&) = delete;

    bool load(
        const std::filesystem::path& image_path,
        const std::filesystem::path& character_map_path,
        std::string& error_message);

    void unload();
    bool valid() const;
    int string_width(std::string_view text) const;
    int line_height() const;
    void draw_text(std::string_view text, float x, float y, unsigned int rgba) const;
    void draw_text_with_shadow(std::string_view text, float x, float y, unsigned int rgba) const;

private:
    int glyph_index_for_character(char character) const;
    void draw_text_internal(std::string_view text, float x, float y, unsigned int rgba, bool shadow) const;

    unsigned int texture_id_ = 0;
    int texture_width_ = 0;
    int texture_height_ = 0;
    std::array<int, 256> glyph_widths_{};
    std::string allowed_characters_;
};

}  // namespace aicraft
