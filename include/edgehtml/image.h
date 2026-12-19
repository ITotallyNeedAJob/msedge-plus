// SPDX-License-Identifier: MIT
//
// Portable static image decoding. BMP header handling, GIF LZW and ICO
// frame/alpha handling use selected Windowscodecs.dll branches as evidence.
// PNG, JPEG and WebP use system codecs; PPM/PGM/PBM are portable additions.
// Produces straight-alpha 0xAARRGGBB pixel buffers matching Framebuffer.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace edgehtml {

enum class ImageFormat {
  Unknown,
  Png,
  Jpeg,
  Gif,
  WebP,
  Bmp,
  Ico,
  Ppm,
};

struct DecodedImage {
  int width = 0;
  int height = 0;
  std::vector<std::uint32_t> pixels;  // 0xAARRGGBB (straight alpha)
  ImageFormat format = ImageFormat::Unknown;
  bool has_alpha = false;
  std::string error;

  bool valid() const {
    return width > 0 && height > 0 &&
           pixels.size() ==
               static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
  }
};

const char* image_format_name(ImageFormat fmt);

ImageFormat detect_image_format(const std::uint8_t* data, std::size_t size);
ImageFormat detect_image_format(const std::string& bytes);

DecodedImage decode_image(const std::uint8_t* data, std::size_t size);
DecodedImage decode_image(const std::string& bytes);
DecodedImage decode_image_file(const std::string& path);

}  // namespace edgehtml
