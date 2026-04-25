#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace aicraft {

struct ImageData {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> pixels_rgba;
};

class GdiplusSession {
public:
    GdiplusSession();
    ~GdiplusSession();

    GdiplusSession(const GdiplusSession&) = delete;
    GdiplusSession& operator=(const GdiplusSession&) = delete;

    bool valid() const;

private:
    unsigned long long token_ = 0;
    bool valid_ = false;
};

bool load_png_rgba(const std::filesystem::path& image_path, ImageData& image, std::string& error_message);

}  // namespace aicraft
