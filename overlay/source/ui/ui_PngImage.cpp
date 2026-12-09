#include <ui/ui_PngImage.hpp>
#include <tr/tr_Translation.hpp>
#include <ui/ui_TeslaExtras.hpp>
#include <ui/upng.h>
#include <cstdio>
#include <cstring>

namespace ui {

    // The icon is drawn at ~214x90; anything above this is pure waste. More
    // importantly, upng decodes the whole PNG before we downscale it, so a
    // 4000x4000 image would allocate ~64 MB and stall/freeze the overlay.
    static constexpr u64 MaxDecodedPixels = 512ull * 512ull;

    static bool ReadPngDimensions(const char *path, u32 &width, u32 &height) {
        FILE *file = fopen(path, "rb");
        if(file == nullptr) {
            return false;
        }

        u8 header[24] = {};
        const auto read = fread(header, 1, sizeof(header), file);
        fclose(file);
        if(read != sizeof(header)) {
            return false;
        }
        if(header[0] != 0x89 || header[1] != 'P' || header[2] != 'N' || header[3] != 'G') {
            return false;
        }
        if(memcmp(header + 12, "IHDR", 4) != 0) {
            return false;
        }

        width = (static_cast<u32>(header[16]) << 24) |
                (static_cast<u32>(header[17]) << 16) |
                (static_cast<u32>(header[18]) << 8) |
                static_cast<u32>(header[19]);
        height = (static_cast<u32>(header[20]) << 24) |
                 (static_cast<u32>(header[21]) << 16) |
                 (static_cast<u32>(header[22]) << 8) |
                 static_cast<u32>(header[23]);
        return (width != 0) && (height != 0);
    }

    bool PngImage::Load(const std::string &png_path, const u32 max_width, const u32 max_height) {
        this->Reset();

        tsl::hlp::doWithSDCardHandle([&]() {
            auto upng = upng_new_from_file(png_path.c_str());
            if(upng == nullptr) {
                this->SetError("UpngInvalidFile"_tr);
                return;
            }

            // Reject oversized images before upng allocates the full RGBA
            // buffer. This is the same error the UI already shows for
            // UPNG_ENOMEM, so users get a clear "image too large" message
            // instead of a multi-second stall or a freeze.
            u32 png_width = 0;
            u32 png_height = 0;
            if(ReadPngDimensions(png_path.c_str(), png_width, png_height) &&
               (static_cast<u64>(png_width) * static_cast<u64>(png_height) > MaxDecodedPixels)) {
                this->SetError("UpngImageTooLarge"_tr);
                upng_free(upng);
                return;
            }

            upng_decode(upng);
            switch(upng_get_error(upng)) {
                case UPNG_EOK: {
                    const auto png_fmt = upng_get_format(upng);
                    const auto is_rgb = (png_fmt == UPNG_RGB8) || (png_fmt == UPNG_RGB16);
                    /*
                    *  DELETE ONCE RGB DOWNSCALE WORKS PROPERLY
                    */
                    if(is_rgb) {
                        this->SetError("UpngUnsupportedRgbPng"_tr);
                        break;
                    }
                    /* DELETE END */

                    const auto upng_width = upng_get_width(upng);
                    const auto upng_height = upng_get_height(upng);
                    const auto bpp = upng_get_bpp(upng);
                    const auto bit_depth = upng_get_bitdepth(upng);
                    const auto img_depth = bpp / bit_depth;
                    const auto scale1 = (double)max_height / (double)upng_height;
                    const auto scale2 = (double)max_width / (double)upng_width;
                    const auto scale = std::min(scale1, scale2);
                    if(scale > 1.0) {
                        this->SetError("UpngUpscaleUnsupported"_tr);
                        break;
                    }

                    this->path = png_path;
                    this->img_buffer_width = (int)((double)upng_width * scale);
                    this->img_buffer_height = (int)((double)upng_height * scale);
                    this->img_buffer.resize(img_buffer_width * img_buffer_height * img_depth);
                    std::fill(img_buffer.begin(), img_buffer.end(), 0);

                    const auto img_buf = upng_get_buffer(upng);
                    for(auto h = 0; h < this->img_buffer_height; h++) {
                        for(auto w = 0; w < this->img_buffer_width; w++) {
                            const auto pixel = h * img_buffer_width * img_depth + w * img_depth;
                            const auto nearest_match = ((int)(h / scale) * (upng_width * img_depth)) + ((int)(w / scale) * img_depth);
                            for(u32 d = 0; d < img_depth; d++) {
                                this->img_buffer[pixel + d] = img_buf[nearest_match + d];
                            }
                        }
                    }
                    break;
                }
                case UPNG_ENOMEM: {
                    this->SetError("UpngImageTooLarge"_tr);
                    break;
                }
                case UPNG_ENOTFOUND: {
                    this->SetError("UpngImageNotFound"_tr);
                    break;
                }
                case UPNG_ENOTPNG: {
                    this->SetError("UpngNotPngImage"_tr);
                    break;
                }
                case UPNG_EMALFORMED: {
                    this->SetError("UpngMalformedPng"_tr);
                    break;
                }
                case UPNG_EUNSUPPORTED: {
                    this->SetError("UpngUnsupportedPng"_tr);
                    break;
                }
                case UPNG_EUNINTERLACED: {
                    this->SetError("UpngUnsupportedInterlacing"_tr);
                    break;
                }
                case UPNG_EUNFORMAT: {
                    this->SetError("UpngUnsupportedColorFormat"_tr);
                    break;
                }
                case UPNG_EPARAM: {
                    this->SetError("UpngInvalidParameter"_tr);
                    break;
                }
            }
            upng_free(upng);
        });

        return this->is_error;
    }

}