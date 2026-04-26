#include "bitmap_font.h"

#include "image_loader.h"

#include <gl/GL.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace aicraft {
namespace {

constexpr unsigned int kGlClampToEdge = 0x812F;

std::string load_character_map(const std::filesystem::path& character_map_path) {
    std::ifstream input(character_map_path, std::ios::binary);
    if (!input) {
        return {};
    }

    std::ostringstream buffer;
    buffer << input.rdbuf();
    std::istringstream lines(buffer.str());
    std::string line;
    std::string characters;
    bool first_line = true;
    while (std::getline(lines, line)) {
        if (first_line) {
            first_line = false;
            if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEFU &&
                static_cast<unsigned char>(line[1]) == 0xBBU &&
                static_cast<unsigned char>(line[2]) == 0xBFU) {
                line.erase(0, 3);
            }
        }
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (!line.empty() && line.front() == '#') {
            continue;
        }
        characters += line;
    }
    return characters;
}

bool pixel_is_drawn(const ImageData& image, int x, int y_from_top) {
    if (x < 0 || y_from_top < 0 || x >= image.width || y_from_top >= image.height) {
        return false;
    }

    // PNG pixels are stored bottom-up for OpenGL upload, but Beta's width scan
    // walks the font atlas using top-left image coordinates.
    const int storage_y = image.height - 1 - y_from_top;
    const std::size_t index =
        (static_cast<std::size_t>(storage_y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)) * 4U;
    const unsigned char blue = image.pixels_rgba[index + 2];
    return blue > 0;
}

void set_gl_color(unsigned int rgba) {
    const float red = static_cast<float>((rgba >> 24) & 255U) / 255.0f;
    const float green = static_cast<float>((rgba >> 16) & 255U) / 255.0f;
    const float blue = static_cast<float>((rgba >> 8) & 255U) / 255.0f;
    const float alpha = static_cast<float>(rgba & 255U) / 255.0f;
    glColor4f(red, green, blue, alpha);
}

unsigned int darken_color(unsigned int rgba) {
    const unsigned int red = ((rgba >> 24) & 255U) / 4U;
    const unsigned int green = ((rgba >> 16) & 255U) / 4U;
    const unsigned int blue = ((rgba >> 8) & 255U) / 4U;
    const unsigned int alpha = rgba & 255U;
    return (red << 24) | (green << 16) | (blue << 8) | alpha;
}

unsigned int color_from_format_code(char code, unsigned int alpha, bool shadow) {
    const std::string codes = "0123456789abcdef";
    const std::size_t found = codes.find(static_cast<char>(std::tolower(static_cast<unsigned char>(code))));
    const int index = found == std::string::npos ? 15 : static_cast<int>(found);

    const int brightness = (index >> 3 & 1) * 85;
    int red = (index >> 2 & 1) * 170 + brightness;
    int green = (index >> 1 & 1) * 170 + brightness;
    int blue = (index & 1) * 170 + brightness;
    if (index == 6) {
        red += 85;
    }
    if (shadow) {
        red /= 4;
        green /= 4;
        blue /= 4;
    }

    return (static_cast<unsigned int>(red) << 24) | (static_cast<unsigned int>(green) << 16) |
           (static_cast<unsigned int>(blue) << 8) | alpha;
}

}  // namespace

BitmapFont::~BitmapFont() {
    unload();
}

bool BitmapFont::load(
    const std::filesystem::path& image_path,
    const std::filesystem::path& character_map_path,
    std::string& error_message) {
    error_message.clear();
    unload();

    ImageData image;
    if (!load_png_rgba(image_path, image, error_message)) {
        return false;
    }

    allowed_characters_ = load_character_map(character_map_path);
    if (allowed_characters_.empty()) {
        error_message = "Failed to load font character map: " + character_map_path.string();
        return false;
    }

    glyph_widths_.fill(8);
    for (int glyph = 0; glyph < 256; ++glyph) {
        const int glyph_x = (glyph % 16) * 8;
        const int glyph_y = (glyph / 16) * 8;
        int last_filled_column = 7;

        for (; last_filled_column >= 0; --last_filled_column) {
            bool column_empty = true;
            for (int row = 0; row < 8 && column_empty; ++row) {
                if (pixel_is_drawn(image, glyph_x + last_filled_column, glyph_y + row)) {
                    column_empty = false;
                }
            }
            if (!column_empty) {
                break;
            }
        }

        if (glyph == 32) {
            last_filled_column = 2;
        }

        glyph_widths_[static_cast<std::size_t>(glyph)] = std::max(last_filled_column + 2, 0);
    }

    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glGenTextures(1, &texture_id_);
    glBindTexture(GL_TEXTURE_2D, texture_id_);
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

    texture_width_ = image.width;
    texture_height_ = image.height;
    return texture_id_ != 0;
}

void BitmapFont::unload() {
    if (texture_id_ != 0) {
        glDeleteTextures(1, &texture_id_);
        texture_id_ = 0;
    }
    texture_width_ = 0;
    texture_height_ = 0;
    allowed_characters_.clear();
}

bool BitmapFont::valid() const {
    return texture_id_ != 0;
}

int BitmapFont::string_width(std::string_view text) const {
    int width = 0;
    int current_line_width = 0;
    for (std::size_t index = 0; index < text.size(); ++index) {
        const char character = text[index];
        if (character == '\n') {
            width = std::max(width, current_line_width);
            current_line_width = 0;
            continue;
        }
        if (static_cast<unsigned char>(character) == 167U && index + 1 < text.size()) {
            ++index;
            continue;
        }
        const int glyph_index = glyph_index_for_character(character);
        if (glyph_index < 0) {
            continue;
        }
        current_line_width += glyph_widths_[static_cast<std::size_t>(glyph_index)];
    }
    return std::max(width, current_line_width);
}

int BitmapFont::line_height() const {
    return 8;
}

void BitmapFont::draw_text(std::string_view text, float x, float y, unsigned int rgba) const {
    draw_text_internal(text, x, y, rgba, false);
}

void BitmapFont::draw_text_with_shadow(std::string_view text, float x, float y, unsigned int rgba) const {
    draw_text_internal(text, x + 1.0f, y + 1.0f, rgba, true);
    draw_text_internal(text, x, y, rgba, false);
}

int BitmapFont::glyph_index_for_character(char character) const {
    const std::size_t found = allowed_characters_.find(static_cast<char>(static_cast<unsigned char>(character)));
    if (found != std::string::npos) {
        return static_cast<int>(found) + 32;
    }

    return -1;
}

void BitmapFont::draw_text_internal(std::string_view text, float x, float y, unsigned int rgba, bool shadow) const {
    if (!valid() || text.empty()) {
        return;
    }

    glBindTexture(GL_TEXTURE_2D, texture_id_);
    const unsigned int alpha = rgba & 255U;
    unsigned int current_color = shadow ? darken_color(rgba) : rgba;
    set_gl_color(current_color);

    float cursor_x = x;
    float cursor_y = y;
    glBegin(GL_QUADS);
    for (std::size_t index = 0; index < text.size(); ++index) {
        const char character = text[index];
        if (character == '\n') {
            cursor_x = x;
            cursor_y += static_cast<float>(line_height());
            continue;
        }
        if (static_cast<unsigned char>(character) == 167U && index + 1 < text.size()) {
            current_color = color_from_format_code(text[index + 1], alpha, shadow);
            set_gl_color(current_color);
            ++index;
            continue;
        }

        const int glyph_index = glyph_index_for_character(character);
        if (glyph_index < 0) {
            continue;
        }
        const int glyph_column = glyph_index % 16;
        const int glyph_row = glyph_index / 16;
        const float u0 = static_cast<float>(glyph_column * 8) / 128.0f;
        const float u1 = static_cast<float>(glyph_column * 8 + 7.99f) / 128.0f;
        const float v0 = 1.0f - static_cast<float>(glyph_row * 8) / 128.0f;
        const float v1 = 1.0f - static_cast<float>(glyph_row * 8 + 7.99f) / 128.0f;
        const float advance = static_cast<float>(glyph_widths_[static_cast<std::size_t>(glyph_index)]);

        glTexCoord2f(u0, v1);
        glVertex2f(cursor_x, cursor_y + 8.0f);
        glTexCoord2f(u1, v1);
        glVertex2f(cursor_x + 8.0f, cursor_y + 8.0f);
        glTexCoord2f(u1, v0);
        glVertex2f(cursor_x + 8.0f, cursor_y);
        glTexCoord2f(u0, v0);
        glVertex2f(cursor_x, cursor_y);

        cursor_x += advance;
    }
    glEnd();
}

}  // namespace aicraft
