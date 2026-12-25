#include "util/image.hpp"

#include <algorithm>
#include <vector>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_WINDOWS_UTF8  // paths are UTF-8 (only affects Windows)
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_GIF
#include "stb_image.h"

namespace mosaic {

// Takes over what stb read (null if it couldn't).
static bool takeRgba(unsigned char* rgba, std::vector<uint8_t>& out, int width, int height, std::string& error) {
    if (!rgba) {
        error = stbi_failure_reason() ? stbi_failure_reason() : "cannot read image";
        return false;
    }
    out.resize(static_cast<size_t>(width) * height * 4);
    for (size_t i = 0; i < out.size(); i += 4) {
        out[i] = rgba[i + 2];
        out[i + 1] = rgba[i + 1];
        out[i + 2] = rgba[i];
        out[i + 3] = rgba[i + 3];
    }
    stbi_image_free(rgba);
    return true;
}

bool loadImageBGRA(const std::string& path, std::vector<uint8_t>& out, int& width, int& height, std::string& error) {
    int channels = 0;
    unsigned char* rgba = stbi_load(path.c_str(), &width, &height, &channels, 4);
    return takeRgba(rgba, out, width, height, error);
}

bool decodeImageBGRA(const uint8_t* data, size_t size, int maxSide, std::vector<uint8_t>& out, int& width, int& height, std::string& error) {
    int channels = 0;
    if (!stbi_info_from_memory(data, static_cast<int>(size), &width, &height, &channels)) {
        error = "not a PNG or JPEG picture";
        return false;
    }
    if (width > maxSide || height > maxSide) {
        error = "the picture is larger than " + std::to_string(maxSide) + " pixels";
        return false;
    }
    unsigned char* rgba = stbi_load_from_memory(data, static_cast<int>(size), &width, &height, &channels, 4);
    return takeRgba(rgba, out, width, height, error);
}

static uint8_t clamp8(double v) { return static_cast<uint8_t>(v < 0 ? 0 : v > 255 ? 255 : v + 0.5); }

void decodeUyvyToBgra(const uint8_t* src, int width, int height, int stride, std::vector<uint8_t>& out) {
    out.resize(static_cast<size_t>(width) * height * 4);
    for (int y = 0; y < height; ++y) {
        const uint8_t* s = src + static_cast<size_t>(y) * stride;
        uint8_t* d = out.data() + static_cast<size_t>(y) * width * 4;
        for (int x = 0; x + 1 < width; x += 2, s += 4) {
            double cb = (s[0] - 128.0) / 224.0, cr = (s[2] - 128.0) / 224.0;
            for (int k = 0; k < 2; ++k, d += 4) {
                double yy = (s[1 + 2 * k] - 16.0) / 219.0;
                d[2] = clamp8(255.0 * (yy + 1.5748 * cr));
                d[1] = clamp8(255.0 * (yy - 0.1873 * cb - 0.4681 * cr));
                d[0] = clamp8(255.0 * (yy + 1.8556 * cb));
                d[3] = 255;
            }
        }
    }
}

void shrinkToBgra(const uint8_t* src, int width, int height, int stride, bool uyvy, int maxWidth, std::vector<uint8_t>& out, int& outW,
                  int& outH) {
    outW = std::max(1, std::min(width, maxWidth));
    outH = std::max(1, static_cast<int>(static_cast<long long>(height) * outW / std::max(1, width)));
    out.resize(static_cast<size_t>(outW) * outH * 4);
    for (int y = 0; y < outH; ++y) {
        const uint8_t* row = src + static_cast<size_t>(static_cast<long long>(y) * height / outH) * stride;
        uint8_t* d = out.data() + static_cast<size_t>(y) * outW * 4;
        for (int x = 0; x < outW; ++x, d += 4) {
            int sx = static_cast<int>(static_cast<long long>(x) * width / outW);
            if (uyvy) {
                const uint8_t* s = row + static_cast<size_t>(sx / 2) * 4;  // U Y0 V Y1
                double cb = (s[0] - 128.0) / 224.0, cr = (s[2] - 128.0) / 224.0;
                double yy = (s[1 + 2 * (sx & 1)] - 16.0) / 219.0;
                d[2] = clamp8(255.0 * (yy + 1.5748 * cr));
                d[1] = clamp8(255.0 * (yy - 0.1873 * cb - 0.4681 * cr));
                d[0] = clamp8(255.0 * (yy + 1.8556 * cb));
            } else {
                const uint8_t* s = row + static_cast<size_t>(sx) * 4;
                d[0] = s[0];
                d[1] = s[1];
                d[2] = s[2];
            }
            d[3] = 255;
        }
    }
}

std::string encodeJpegBGRA(const uint8_t* bgra, int width, int height, int stride, int quality) {
    if (!bgra || width <= 0 || height <= 0) return {};
    std::vector<uint8_t> rgb(static_cast<size_t>(width) * height * 3);
    for (int y = 0; y < height; ++y) {
        const uint8_t* s = bgra + static_cast<size_t>(y) * stride;
        uint8_t* d = rgb.data() + static_cast<size_t>(y) * width * 3;
        for (int x = 0; x < width; ++x, s += 4, d += 3) {
            d[0] = s[2];
            d[1] = s[1];
            d[2] = s[0];
        }
    }
    std::string out;
    stbi_write_jpg_to_func(
        [](void* ctx, void* data, int size) { static_cast<std::string*>(ctx)->append(static_cast<char*>(data), size); },
        &out, width, height, 3, rgb.data(), quality);
    return out;
}

}  // namespace mosaic
