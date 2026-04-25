#include "image_loader.h"

#include <windows.h>
#include <gdiplus.h>

namespace aicraft {

GdiplusSession::GdiplusSession() {
    Gdiplus::GdiplusStartupInput startup_input;
    ULONG_PTR gdiplus_token = 0;
    if (Gdiplus::GdiplusStartup(&gdiplus_token, &startup_input, nullptr) == Gdiplus::Ok) {
        token_ = static_cast<unsigned long long>(gdiplus_token);
        valid_ = true;
    }
}

GdiplusSession::~GdiplusSession() {
    if (valid_) {
        Gdiplus::GdiplusShutdown(static_cast<ULONG_PTR>(token_));
    }
}

bool GdiplusSession::valid() const {
    return valid_;
}

bool load_png_rgba(const std::filesystem::path& image_path, ImageData& image, std::string& error_message) {
    error_message.clear();

    Gdiplus::Bitmap bitmap(image_path.c_str());
    if (bitmap.GetLastStatus() != Gdiplus::Ok) {
        error_message = "Failed to open PNG: " + image_path.string();
        return false;
    }

    const int width = static_cast<int>(bitmap.GetWidth());
    const int height = static_cast<int>(bitmap.GetHeight());
    if (width <= 0 || height <= 0) {
        error_message = "PNG has invalid dimensions: " + image_path.string();
        return false;
    }

    Gdiplus::Rect rect(0, 0, width, height);
    Gdiplus::BitmapData bitmap_data;
    if (bitmap.LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bitmap_data) !=
        Gdiplus::Ok) {
        error_message = "Failed to lock PNG pixels: " + image_path.string();
        return false;
    }

    image.width = width;
    image.height = height;
    image.pixels_rgba.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U);

    for (int y = 0; y < height; ++y) {
        const auto* source_row =
            static_cast<const unsigned char*>(bitmap_data.Scan0) + static_cast<std::size_t>(y) * bitmap_data.Stride;
        auto* dest_row =
            image.pixels_rgba.data() +
            static_cast<std::size_t>(height - 1 - y) * static_cast<std::size_t>(width) * 4U;

        for (int x = 0; x < width; ++x) {
            const unsigned char blue = source_row[x * 4 + 0];
            const unsigned char green = source_row[x * 4 + 1];
            const unsigned char red = source_row[x * 4 + 2];
            const unsigned char alpha = source_row[x * 4 + 3];

            dest_row[x * 4 + 0] = red;
            dest_row[x * 4 + 1] = green;
            dest_row[x * 4 + 2] = blue;
            dest_row[x * 4 + 3] = alpha;
        }
    }

    bitmap.UnlockBits(&bitmap_data);
    return true;
}

}  // namespace aicraft
