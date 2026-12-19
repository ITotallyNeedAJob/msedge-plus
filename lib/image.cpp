// SPDX-License-Identifier: MIT
//
// Portable image decoder reconstructed from Windowscodecs.dll (WIC) semantics
// plus libpng/libjpeg/libwebp backends.
#include "edgehtml/image.h"

#include <algorithm>
#include <csetjmp>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <vector>

#ifdef EDGEHTML_HAVE_LIBPNG
#include <png.h>
#endif

#ifdef EDGEHTML_HAVE_LIBJPEG
#include <jpeglib.h>
#endif

#ifdef EDGEHTML_HAVE_LIBWEBP
#include <webp/decode.h>
#ifdef EDGEHTML_HAVE_LIBWEBPDEMUX
#include <webp/demux.h>
#endif
#endif

namespace edgehtml {
namespace {

constexpr std::size_t kMaxImagePixels = 16u * 1024u * 1024u;

bool check_dimensions(int w, int h, std::string* err) {
  if (w <= 0 || h <= 0) {
    if (err) *err = "invalid image dimensions";
    return false;
  }
  if (static_cast<std::uint64_t>(w) * static_cast<std::uint64_t>(h) >
      kMaxImagePixels) {
    if (err) *err = "image exceeds maximum pixel limit";
    return false;
  }
  return true;
}

inline std::uint32_t pack_argb(std::uint8_t a, std::uint8_t r, std::uint8_t g,
                               std::uint8_t b) {
  return (static_cast<std::uint32_t>(a) << 24) |
         (static_cast<std::uint32_t>(r) << 16) |
         (static_cast<std::uint32_t>(g) << 8) | static_cast<std::uint32_t>(b);
}

inline std::uint16_t read_le16(const std::uint8_t* p) {
  return static_cast<std::uint16_t>(p[0]) |
         (static_cast<std::uint16_t>(p[1]) << 8);
}

inline std::uint32_t read_le32(const std::uint8_t* p) {
  return static_cast<std::uint32_t>(p[0]) |
         (static_cast<std::uint32_t>(p[1]) << 8) |
         (static_cast<std::uint32_t>(p[2]) << 16) |
         (static_cast<std::uint32_t>(p[3]) << 24);
}

inline std::int32_t read_le32s(const std::uint8_t* p) {
  return static_cast<std::int32_t>(read_le32(p));
}

inline void write_le16(std::uint8_t* p, std::uint16_t value) {
  p[0] = static_cast<std::uint8_t>(value & 0xFFu);
  p[1] = static_cast<std::uint8_t>(value >> 8);
}

inline void write_le32(std::uint8_t* p, std::uint32_t value) {
  for (int i = 0; i < 4; ++i)
    p[i] = static_cast<std::uint8_t>((value >> (i * 8)) & 0xFFu);
}

// ---- PNG (libpng) ----------------------------------------------------------

#ifdef EDGEHTML_HAVE_LIBPNG
struct PngMemReader {
  const std::uint8_t* data;
  std::size_t size;
  std::size_t offset;
};

void png_read_cb(png_structp png_ptr, png_bytep out, png_size_t count) {
  auto* reader = static_cast<PngMemReader*>(png_get_io_ptr(png_ptr));
  if (reader == nullptr || reader->offset + count > reader->size) {
    png_error(png_ptr, "unexpected end of PNG data");
    return;
  }
  std::memcpy(out, reader->data + reader->offset, count);
  reader->offset += count;
}

DecodedImage decode_png(const std::uint8_t* data, std::size_t size) {
  DecodedImage out;
  out.format = ImageFormat::Png;
  if (size < 8 || png_sig_cmp(data, 0, 8) != 0) {
    out.error = "not a valid PNG stream";
    return out;
  }
  png_structp png_ptr =
      png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
  if (!png_ptr) {
    out.error = "png_create_read_struct failed";
    return out;
  }
  png_infop info_ptr = png_create_info_struct(png_ptr);
  if (!info_ptr) {
    png_destroy_read_struct(&png_ptr, nullptr, nullptr);
    out.error = "png_create_info_struct failed";
    return out;
  }
  // Keep mutable decoder scratch off the stack across libpng's longjmp.
  auto raw = std::make_unique<std::vector<png_byte>>();
  auto rows = std::make_unique<std::vector<png_bytep>>();
  if (setjmp(png_jmpbuf(png_ptr))) {
    png_destroy_read_struct(&png_ptr, &info_ptr, nullptr);
    out.pixels.clear();
    out.width = 0;
    out.height = 0;
    if (out.error.empty()) out.error = "libpng decode error";
    return out;
  }

  PngMemReader reader{data, size, 0};
  png_set_read_fn(png_ptr, &reader, png_read_cb);
  png_read_info(png_ptr, info_ptr);

  png_uint_32 w = 0, h = 0;
  int bit_depth = 0, color_type = 0, interlace = 0;
  png_get_IHDR(png_ptr, info_ptr, &w, &h, &bit_depth, &color_type, &interlace,
               nullptr, nullptr);
  if (w > static_cast<png_uint_32>(std::numeric_limits<int>::max()) ||
      h > static_cast<png_uint_32>(std::numeric_limits<int>::max()) ||
      !check_dimensions(static_cast<int>(w), static_cast<int>(h), &out.error)) {
    png_destroy_read_struct(&png_ptr, &info_ptr, nullptr);
    return out;
  }

  if (bit_depth == 16) png_set_strip_16(png_ptr);
  if (color_type == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png_ptr);
  if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8)
    png_set_expand_gray_1_2_4_to_8(png_ptr);
  bool has_trns = png_get_valid(png_ptr, info_ptr, PNG_INFO_tRNS) != 0;
  if (has_trns) png_set_tRNS_to_alpha(png_ptr);
  if (color_type == PNG_COLOR_TYPE_RGB || color_type == PNG_COLOR_TYPE_GRAY ||
      color_type == PNG_COLOR_TYPE_PALETTE) {
    png_set_filler(png_ptr, 0xFF, PNG_FILLER_AFTER);
  }
  if (color_type == PNG_COLOR_TYPE_GRAY ||
      color_type == PNG_COLOR_TYPE_GRAY_ALPHA) {
    png_set_gray_to_rgb(png_ptr);
  }
  if (interlace != PNG_INTERLACE_NONE) png_set_interlace_handling(png_ptr);
  png_read_update_info(png_ptr, info_ptr);

  png_size_t rowbytes = png_get_rowbytes(png_ptr, info_ptr);
  if (rowbytes != static_cast<std::size_t>(w) * 4)
    png_error(png_ptr, "unexpected PNG row size");
  raw->resize(static_cast<std::size_t>(h) * rowbytes);
  rows->resize(h);
  for (png_uint_32 y = 0; y < h; ++y) {
    (*rows)[y] = raw->data() + static_cast<std::size_t>(y) * rowbytes;
  }
  png_read_image(png_ptr, rows->data());
  png_read_end(png_ptr, nullptr);
  png_destroy_read_struct(&png_ptr, &info_ptr, nullptr);

  out.width = static_cast<int>(w);
  out.height = static_cast<int>(h);
  out.pixels.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
  bool alpha_seen = false;
  for (png_uint_32 y = 0; y < h; ++y) {
    const std::uint8_t* src = (*rows)[y];
    std::uint32_t* dst = out.pixels.data() + static_cast<std::size_t>(y) * w;
    for (png_uint_32 x = 0; x < w; ++x) {
      std::uint8_t r = src[x * 4 + 0];
      std::uint8_t g = src[x * 4 + 1];
      std::uint8_t b = src[x * 4 + 2];
      std::uint8_t a = src[x * 4 + 3];
      if (a != 0xFF) alpha_seen = true;
      dst[x] = pack_argb(a, r, g, b);
    }
  }
  out.has_alpha = alpha_seen || has_trns ||
                  (color_type & PNG_COLOR_MASK_ALPHA) != 0;
  return out;
}
#endif

// ---- JPEG (libjpeg) --------------------------------------------------------

#ifdef EDGEHTML_HAVE_LIBJPEG
struct JpegErrMgr {
  jpeg_error_mgr pub;
  jmp_buf env;
  char msg[JMSG_LENGTH_MAX];
};

void jpeg_err_exit(j_common_ptr cinfo) {
  auto* err = reinterpret_cast<JpegErrMgr*>(cinfo->err);
  (*cinfo->err->format_message)(cinfo, err->msg);
  longjmp(err->env, 1);
}

DecodedImage decode_jpeg(const std::uint8_t* data, std::size_t size) {
  DecodedImage out;
  out.format = ImageFormat::Jpeg;
  if (size < 3 || data[0] != 0xFF || data[1] != 0xD8) {
    out.error = "not a valid JPEG stream";
    return out;
  }
  // Allocate mutable decoder objects before entering libjpeg's jump scope.
  auto decoder = std::make_unique<jpeg_decompress_struct>();
  auto errors = std::make_unique<JpegErrMgr>();
  auto pixels = std::make_unique<std::vector<std::uint32_t>>();
  auto& cinfo = *decoder;
  auto& jerr = *errors;
  cinfo.err = jpeg_std_error(&jerr.pub);
  jerr.pub.error_exit = jpeg_err_exit;
  if (setjmp(jerr.env)) {
    jpeg_destroy_decompress(&cinfo);
    out.pixels.clear();
    out.width = 0;
    out.height = 0;
    out.error = jerr.msg[0] ? std::string(jerr.msg) : "libjpeg decode error";
    return out;
  }

  jpeg_create_decompress(&cinfo);
  jpeg_mem_src(&cinfo, data, static_cast<unsigned long>(size));
  jpeg_read_header(&cinfo, TRUE);

  bool is_cmyk = (cinfo.jpeg_color_space == JCS_CMYK ||
                  cinfo.jpeg_color_space == JCS_YCCK);
  cinfo.out_color_space = is_cmyk ? JCS_CMYK : JCS_RGB;
  jpeg_calc_output_dimensions(&cinfo);
  if (!check_dimensions(static_cast<int>(cinfo.output_width),
                        static_cast<int>(cinfo.output_height), &out.error)) {
    jpeg_destroy_decompress(&cinfo);
    return out;
  }

  jpeg_start_decompress(&cinfo);
  int w = static_cast<int>(cinfo.output_width);
  int h = static_cast<int>(cinfo.output_height);
  int comps = cinfo.output_components;
  JSAMPARRAY scanline = (*cinfo.mem->alloc_sarray)(
      reinterpret_cast<j_common_ptr>(&cinfo), JPOOL_IMAGE, w * comps, 1);
  pixels->resize(static_cast<std::size_t>(w) * h);

  while (cinfo.output_scanline < cinfo.output_height) {
    int y = static_cast<int>(cinfo.output_scanline);
    jpeg_read_scanlines(&cinfo, scanline, 1);
    const auto* row = scanline[0];
    std::uint32_t* dst = pixels->data() + static_cast<std::size_t>(y) * w;
    if (comps == 4) {
      for (int x = 0; x < w; ++x) {
        std::uint32_t c = row[x * 4 + 0];
        std::uint32_t m = row[x * 4 + 1];
        std::uint32_t yv = row[x * 4 + 2];
        std::uint32_t k = row[x * 4 + 3];
        dst[x] = pack_argb(0xFF, static_cast<std::uint8_t>((c * k) / 255u),
                           static_cast<std::uint8_t>((m * k) / 255u),
                           static_cast<std::uint8_t>((yv * k) / 255u));
      }
    } else if (comps == 3) {
      for (int x = 0; x < w; ++x) {
        dst[x] =
            pack_argb(0xFF, row[x * 3 + 0], row[x * 3 + 1], row[x * 3 + 2]);
      }
    } else if (comps == 1) {
      for (int x = 0; x < w; ++x) {
        std::uint8_t g = row[x];
        dst[x] = pack_argb(0xFF, g, g, g);
      }
    }
  }
  jpeg_finish_decompress(&cinfo);
  jpeg_destroy_decompress(&cinfo);
  out.width = w;
  out.height = h;
  out.pixels = std::move(*pixels);
  return out;
}
#endif

// ---- WebP (libwebp / libwebpdemux) -----------------------------------------

#ifdef EDGEHTML_HAVE_LIBWEBP
DecodedImage decode_webp_rgba_bytes(const std::uint8_t* data, std::size_t size,
                                    bool has_alpha) {
  DecodedImage out;
  out.format = ImageFormat::WebP;
  int w = 0, h = 0;
  std::uint8_t* rgba = WebPDecodeRGBA(data, size, &w, &h);
  if (!rgba) {
    out.error = "WebPDecodeRGBA failed";
    return out;
  }
  if (!check_dimensions(w, h, &out.error)) {
    WebPFree(rgba);
    return out;
  }
  out.width = w;
  out.height = h;
  out.has_alpha = has_alpha;
  out.pixels.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
  for (std::size_t i = 0; i < out.pixels.size(); ++i) {
    std::uint8_t r = rgba[i * 4 + 0];
    std::uint8_t g = rgba[i * 4 + 1];
    std::uint8_t b = rgba[i * 4 + 2];
    std::uint8_t a = rgba[i * 4 + 3];
    if (a != 0xFF) out.has_alpha = true;
    out.pixels[i] = pack_argb(a, r, g, b);
  }
  WebPFree(rgba);
  return out;
}

DecodedImage decode_webp(const std::uint8_t* data, std::size_t size) {
  DecodedImage out;
  out.format = ImageFormat::WebP;
  WebPBitstreamFeatures features;
  if (WebPGetFeatures(data, size, &features) != VP8_STATUS_OK) {
    out.error = "invalid WebP header";
    return out;
  }
  if (!check_dimensions(features.width, features.height, &out.error)) {
    return out;
  }
#ifdef EDGEHTML_HAVE_LIBWEBPDEMUX
  if (features.has_animation) {
    WebPData wp_data{data, size};
    WebPDemuxer* demux = WebPDemux(&wp_data);
    if (demux) {
      WebPIterator iter;
      if (WebPDemuxGetFrame(demux, 1, &iter)) {
        out = decode_webp_rgba_bytes(iter.fragment.bytes, iter.fragment.size,
                                     iter.has_alpha != 0 ||
                                         features.has_alpha != 0);
        WebPDemuxReleaseIterator(&iter);
        WebPDemuxDelete(demux);
        return out;
      }
      WebPDemuxDelete(demux);
    }
  }
#endif
  return decode_webp_rgba_bytes(data, size, features.has_alpha != 0);
}
#endif

// ---- BMP (reconstructed from CGpBmpDecoder in Windowscodecs.dll) -----------

int mask_shift_and_bits(std::uint32_t mask, int* bits_out) {
  if (mask == 0) {
    *bits_out = 0;
    return 0;
  }
  int shift = 0;
  while ((mask & 1u) == 0) {
    mask >>= 1;
    ++shift;
  }
  int bits = 0;
  while ((mask & 1u) != 0) {
    mask >>= 1;
    ++bits;
  }
  *bits_out = bits;
  return shift;
}

std::uint8_t extract_channel(std::uint32_t val, std::uint32_t mask) {
  if (mask == 0) return 0;
  int bits = 0;
  int shift = mask_shift_and_bits(mask, &bits);
  std::uint32_t raw = (val & mask) >> shift;
  if (bits == 8) return static_cast<std::uint8_t>(raw);
  if (bits <= 0) return 0;
  if (bits > 8) return static_cast<std::uint8_t>(raw >> (bits - 8));
  std::uint32_t maxv = (1u << bits) - 1u;
  return static_cast<std::uint8_t>((raw * 255u + maxv / 2u) / maxv);
}

// Reconstructs CGpBmpDecoder::ReadBitmapHeaders (0x1800413b0) +
// CGpBmpDecoder::FixupHeaders (0x180041114) + ConvertRLEto32RGBA / ReadLine.
DecodedImage decode_bmp_internal(const std::uint8_t* data, std::size_t size,
                                 bool require_file_header,
                                 bool double_height_ico) {
  DecodedImage out;
  out.format = ImageFormat::Bmp;
  std::size_t dib_off = 0;
  std::uint32_t pixel_offset = 0;
  if (require_file_header) {
    if (size < 26 || data[0] != 'B' || data[1] != 'M') {
      out.error = "not a valid BMP stream";
      return out;
    }
    pixel_offset = read_le32(data + 10);
    dib_off = 14;
  } else {
    if (size < 12) {
      out.error = "truncated DIB header";
      return out;
    }
  }

  std::uint32_t dib_size = read_le32(data + dib_off);
  // CGpBmpDecoder::ReadBitmapHeaders accepts DIB sizes 12, 40, 56, 108, 124
  // (plus 52-byte BITMAPV2INFOHEADER).
  if (dib_off + dib_size > size ||
      (dib_size != 12 && dib_size != 40 && dib_size != 52 && dib_size != 56 &&
       dib_size != 108 && dib_size != 124)) {
    out.error = "unsupported BMP DIB header size";
    return out;
  }

  int width = 0;
  int height_signed = 0;
  std::uint16_t bpp = 0;
  std::uint32_t compression = 0;
  std::uint32_t colors_used = 0;
  if (dib_size == 12) {
    width = read_le16(data + dib_off + 4);
    height_signed = read_le16(data + dib_off + 6);
    bpp = read_le16(data + dib_off + 10);
  } else {
    width = read_le32s(data + dib_off + 4);
    height_signed = read_le32s(data + dib_off + 8);
    bpp = read_le16(data + dib_off + 14);
    compression = read_le32(data + dib_off + 16);
    if (dib_size >= 36) colors_used = read_le32(data + dib_off + 32);
  }

  if (double_height_ico && height_signed > 0) {
    height_signed /= 2;
  }

  if (height_signed == std::numeric_limits<int>::min()) {
    out.error = "invalid BMP height";
    return out;
  }
  bool top_down = height_signed < 0;
  int height = top_down ? -height_signed : height_signed;
  if (!check_dimensions(width, height, &out.error)) return out;

  // CGpBmpDecoder::FixupHeaders: BI_BITFIELDS (3) only valid for 16 or 32 bpp;
  // otherwise resets compression to BI_RGB (0).
  if (compression == 3 && bpp != 16 && bpp != 32) {
    compression = 0;
  }
  if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 &&
      bpp != 32) {
    out.error = "unsupported BMP bit depth";
    return out;
  }
  if (compression > 3) {
    out.error = "unsupported BMP compression";
    return out;
  }

  std::uint32_t r_mask = 0x00FF0000u, g_mask = 0x0000FF00u,
                b_mask = 0x000000FFu, a_mask = 0u;
  if (bpp == 16) {
    r_mask = 0x7C00u;
    g_mask = 0x03E0u;
    b_mask = 0x001Fu;
  }
  std::size_t extra_masks_bytes = 0;
  if (compression == 3) {
    if (dib_size >= 52) {
      r_mask = read_le32(data + dib_off + 40);
      g_mask = read_le32(data + dib_off + 44);
      b_mask = read_le32(data + dib_off + 48);
      if (dib_size >= 56) a_mask = read_le32(data + dib_off + 52);
    } else if (dib_off + dib_size + 12 <= size) {
      r_mask = read_le32(data + dib_off + dib_size);
      g_mask = read_le32(data + dib_off + dib_size + 4);
      b_mask = read_le32(data + dib_off + dib_size + 8);
      extra_masks_bytes = 12;
    }
  } else if (double_height_ico && bpp == 32) {
    a_mask = 0xFF000000u;
  } else if (dib_size >= 56) {
    std::uint32_t am = read_le32(data + dib_off + 52);
    if (am != 0) a_mask = am;
  }

  // Palette handling per CGpBmpDecoder::ReadBitmapHeaders / FixupHeaders.
  std::vector<std::uint32_t> palette;
  std::size_t pal_bytes = 0;
  if (bpp <= 8) {
    std::size_t entry_size = (dib_size == 12) ? 3 : 4;
    std::uint32_t max_entries = 1u << bpp;
    std::uint32_t ncolors =
        (colors_used != 0 && colors_used <= max_entries) ? colors_used
                                                         : max_entries;
    std::size_t pal_off = dib_off + dib_size + extra_masks_bytes;
    pal_bytes = static_cast<std::size_t>(ncolors) * entry_size;
    if (pal_off + pal_bytes > size) {
      out.error = "truncated BMP color palette";
      return out;
    }
    palette.resize(256, pack_argb(0xFF, 0, 0, 0));
    for (std::uint32_t i = 0; i < ncolors; ++i) {
      const std::uint8_t* e = data + pal_off + i * entry_size;
      palette[i] = pack_argb(0xFF, e[2], e[1], e[0]);
    }
  } else if (!double_height_ico && colors_used > 0 && compression != 3) {
    std::size_t entry_size = (dib_size == 12) ? 3 : 4;
    std::uint32_t ncolors = std::min<std::uint32_t>(colors_used, 256u);
    pal_bytes = static_cast<std::size_t>(ncolors) * entry_size;
  }

  if (!require_file_header || pixel_offset == 0) {
    pixel_offset =
        static_cast<std::uint32_t>(dib_off + dib_size + extra_masks_bytes +
                                   pal_bytes);
  } else {
    // FixupHeaders checks bfOffBits against computed header+palette end.
    std::size_t min_off =
        dib_off + dib_size + extra_masks_bytes + pal_bytes;
    if (pixel_offset < min_off && min_off < size) {
      pixel_offset = static_cast<std::uint32_t>(min_off);
    }
  }

  if (pixel_offset >= size) {
    out.error = "BMP pixel offset out of range";
    return out;
  }

  out.width = width;
  out.height = height;
  out.pixels.assign(static_cast<std::size_t>(width) *
                        static_cast<std::size_t>(height),
                    0u);

  const std::uint8_t* pix = data + pixel_offset;
  std::size_t pix_size = size - pixel_offset;

  if (compression == 1 && bpp == 8) {
    int x = 0, y = 0;
    std::size_t p = 0;
    while (p + 1 < pix_size && y < height) {
      std::uint8_t count = pix[p++];
      std::uint8_t val = pix[p++];
      if (count > 0) {
        std::uint32_t col = palette[val];
        int dy = top_down ? y : (height - 1 - y);
        for (int k = 0; k < count && x < width; ++k, ++x) {
          out.pixels[static_cast<std::size_t>(dy) * width + x] = col;
        }
      } else if (val == 0) {
        x = 0;
        ++y;
      } else if (val == 1) {
        break;
      } else if (val == 2) {
        if (p + 1 >= pix_size) break;
        x = std::min(width, x + pix[p++]);
        y += pix[p++];
      } else {
        int dy = top_down ? y : (height - 1 - y);
        for (int k = 0; k < val && p < pix_size; ++k) {
          std::uint8_t idx = pix[p++];
          if (x < width)
            out.pixels[static_cast<std::size_t>(dy) * width + x] = palette[idx];
          if (x < width) ++x;
        }
        if ((val & 1u) != 0 && p < pix_size) ++p;
      }
    }
    return out;
  }

  if (compression == 2 && bpp == 4) {
    int x = 0, y = 0;
    std::size_t p = 0;
    while (p + 1 < pix_size && y < height) {
      std::uint8_t count = pix[p++];
      std::uint8_t val = pix[p++];
      if (count > 0) {
        std::uint32_t c0 = palette[(val >> 4) & 0x0F];
        std::uint32_t c1 = palette[val & 0x0F];
        int dy = top_down ? y : (height - 1 - y);
        for (int k = 0; k < count && x < width; ++k, ++x) {
          out.pixels[static_cast<std::size_t>(dy) * width + x] =
              (k & 1) ? c1 : c0;
        }
      } else if (val == 0) {
        x = 0;
        ++y;
      } else if (val == 1) {
        break;
      } else if (val == 2) {
        if (p + 1 >= pix_size) break;
        x = std::min(width, x + pix[p++]);
        y += pix[p++];
      } else {
        int dy = top_down ? y : (height - 1 - y);
        int bytes = (val + 1) / 2;
        if (static_cast<std::size_t>(bytes) > pix_size - p)
          return DecodedImage{0, 0, {}, ImageFormat::Bmp, false, "truncated RLE4 run"};
        for (int k = 0; k < val; ++k) {
          std::uint8_t byte = pix[p + k / 2];
          std::uint8_t idx = (k & 1) ? (byte & 0x0F) : ((byte >> 4) & 0x0F);
          if (x < width)
            out.pixels[static_cast<std::size_t>(dy) * width + x] = palette[idx];
          if (x < width) ++x;
        }
        p += static_cast<std::size_t>(bytes);
        if ((bytes & 1) != 0 && p < pix_size) ++p;
      }
    }
    return out;
  }

  std::size_t row_stride =
      ((static_cast<std::size_t>(width) * bpp + 31u) / 32u) * 4u;
  if (row_stride * static_cast<std::size_t>(height) > pix_size) {
    out.error = "truncated BMP pixel data";
    out.pixels.clear();
    out.width = 0;
    out.height = 0;
    return out;
  }

  bool alpha_seen = false;
  for (int row = 0; row < height; ++row) {
    const std::uint8_t* src = pix + static_cast<std::size_t>(row) * row_stride;
    int dy = top_down ? row : (height - 1 - row);
    std::uint32_t* dst = out.pixels.data() + static_cast<std::size_t>(dy) * width;
    if (bpp == 32) {
      for (int x = 0; x < width; ++x) {
        std::uint32_t v = read_le32(src + x * 4);
        std::uint8_t r = extract_channel(v, r_mask);
        std::uint8_t g = extract_channel(v, g_mask);
        std::uint8_t b = extract_channel(v, b_mask);
        std::uint8_t a = a_mask != 0 ? extract_channel(v, a_mask) : 0xFF;
        if (a != 0xFF) alpha_seen = true;
        dst[x] = pack_argb(a, r, g, b);
      }
    } else if (bpp == 24) {
      for (int x = 0; x < width; ++x) {
        dst[x] = pack_argb(0xFF, src[x * 3 + 2], src[x * 3 + 1], src[x * 3]);
      }
    } else if (bpp == 16) {
      for (int x = 0; x < width; ++x) {
        std::uint16_t v = read_le16(src + x * 2);
        std::uint8_t r = extract_channel(v, r_mask);
        std::uint8_t g = extract_channel(v, g_mask);
        std::uint8_t b = extract_channel(v, b_mask);
        std::uint8_t a = a_mask != 0 ? extract_channel(v, a_mask) : 0xFF;
        if (a != 0xFF) alpha_seen = true;
        dst[x] = pack_argb(a, r, g, b);
      }
    } else if (bpp == 8) {
      for (int x = 0; x < width; ++x) dst[x] = palette[src[x]];
    } else if (bpp == 4) {
      for (int x = 0; x < width; ++x) {
        std::uint8_t byte = src[x / 2];
        std::uint8_t idx = (x & 1) ? (byte & 0x0F) : ((byte >> 4) & 0x0F);
        dst[x] = palette[idx];
      }
    } else if (bpp == 1) {
      for (int x = 0; x < width; ++x) {
        std::uint8_t byte = src[x / 8];
        std::uint8_t idx = (byte >> (7 - (x & 7))) & 1u;
        dst[x] = palette[idx];
      }
    }
  }
  out.has_alpha = alpha_seen;
  return out;
}

DecodedImage decode_bmp(const std::uint8_t* data, std::size_t size) {
  return decode_bmp_internal(data, size, /*require_file_header=*/true,
                             /*double_height_ico=*/false);
}

// ---- ICO / CUR (reconstructed from CGpIcoDecoder in Windowscodecs.dll) -----

// CalculateTotalIconDataSize (0x18005cf30): aligned XOR rows plus palette.
// The AND mask is handled separately by HrPrepareIcon.
bool calculate_icon_data_size(std::int32_t width, std::int32_t height,
                              std::uint16_t bit_count, std::uint16_t planes,
                              std::uint32_t colors_used,
                              std::uint32_t compression,
                              std::uint32_t* out) {
  if (width <= 0 || height <= 0 || compression == 3 || bit_count == 0 ||
      planes == 0)
    return false;
  const std::uint64_t bpp =
      static_cast<std::uint64_t>(bit_count) * planes;
  if (bpp == 0 || bpp > 0xFFFFFFFFu ||
      static_cast<std::uint64_t>(width) > 0x7FFFFFF8ULL / bpp)
    return false;
  const std::uint64_t stride =
      ((static_cast<std::uint64_t>(width) * bpp + 7) / 8 + 3) & ~3ULL;
  const std::uint64_t xor_bytes =
      stride * static_cast<std::uint64_t>(height);
  if (xor_bytes == 0 || xor_bytes > 0xFFFFFFFFu) return false;
  std::uint32_t palette = 0;
  if (bit_count == 1 || bit_count == 4 || bit_count == 8) {
    const std::uint32_t maximum = 1u << bit_count;
    palette = colors_used == 0 ? maximum : std::min(colors_used, maximum);
  }
  const std::uint64_t total = xor_bytes + static_cast<std::uint64_t>(palette) * 4;
  if (total > 0xFFFFFFFFu) return false;
  *out = static_cast<std::uint32_t>(total);
  return true;
}

struct IconDirEntry {
  int width = 0;
  int height = 0;
  int color_count = 0;
  int planes = 0;
  int bit_count = 0;
  std::uint32_t bytes_in_res = 0;
  std::uint32_t image_offset = 0;
  bool is_png = false;
  std::int64_t score = 0;
  std::uint16_t directory_bit_count = 0;
  std::uint16_t directory_planes = 0;
  bool repair_dib_from_directory = false;
};

// Reconstructs CGpIcoDecoder::HrReadHeader (0x18005c790),
// CheckAndFixIconDesc (0x18005ccec), CheckPngIcon (0x18005bb00), and
// HrPrepareIcon (0x18005bd5c).
DecodedImage decode_ico(const std::uint8_t* data, std::size_t size) {
  DecodedImage out;
  out.format = ImageFormat::Ico;
  if (size < 6) {
    out.error = "truncated ICO header";
    return out;
  }
  std::uint16_t reserved = read_le16(data + 0);
  std::uint16_t type = read_le16(data + 2);
  std::uint16_t count = read_le16(data + 4);
  if (reserved != 0 || (type != 1 && type != 2) || count == 0) {
    out.error = "not a valid ICO/CUR stream";
    return out;
  }
  if (6u + static_cast<std::size_t>(count) * 16u > size) {
    out.error = "truncated ICO directory";
    return out;
  }

  std::vector<IconDirEntry> entries;
  entries.reserve(count);
  for (std::uint16_t i = 0; i < count; ++i) {
    const std::uint8_t* e = data + 6 + static_cast<std::size_t>(i) * 16u;
    IconDirEntry item;
    item.width = e[0] == 0 ? 256 : e[0];
    item.height = e[1] == 0 ? 256 : e[1];
    item.color_count = e[2];
    item.planes = read_le16(e + 4);
    item.bit_count = read_le16(e + 6);
    item.directory_planes = item.planes;
    item.directory_bit_count = item.bit_count;
    item.bytes_in_res = read_le32(e + 8);
    item.image_offset = read_le32(e + 12);
    if (item.image_offset >= size ||
        item.bytes_in_res > size - item.image_offset ||
        item.bytes_in_res < 8) {
      continue;
    }
    const std::uint8_t* res = data + item.image_offset;
    if (item.bytes_in_res >= 8 && res[0] == 0x89 && res[1] == 'P' &&
        res[2] == 'N' && res[3] == 'G' && res[4] == 0x0D &&
        res[5] == 0x0A && res[6] == 0x1A && res[7] == 0x0A) {
      item.is_png = true;
      if (item.bit_count == 0) item.bit_count = 32;
      item.score = item.width * item.height * 32 + item.bit_count;
      entries.push_back(item);
      continue;
    }
    if (item.bytes_in_res < 40) continue;
    std::uint32_t bi_size = read_le32(res);
    if (bi_size != 40) continue;
    std::int32_t bi_w = read_le32s(res + 4);
    std::int32_t bi_h = read_le32s(res + 8);
    std::uint16_t bi_planes = read_le16(res + 12);
    std::uint16_t bi_bpp = read_le16(res + 14);
    const std::uint32_t bi_compression = read_le32(res + 16);
    const std::uint32_t bi_clr_used = read_le32(res + 32);
    std::uint32_t directory_size = 0;
    std::uint32_t header_size = 0;
    const bool directory_valid = calculate_icon_data_size(
        item.width, item.height, item.directory_bit_count, item.directory_planes,
        item.color_count, bi_compression, &directory_size);
    const bool header_valid = calculate_icon_data_size(
        bi_w, bi_h / 2, bi_bpp, bi_planes, bi_clr_used, bi_compression,
        &header_size);
    const std::uint32_t available = item.bytes_in_res - 40;
    if (directory_valid && directory_size <= available) {
      item.repair_dib_from_directory =
          !header_valid || header_size > available || directory_size > header_size;
    }
    if (directory_valid && header_valid && directory_size > available &&
        header_size > available)
      continue;
    if (!item.repair_dib_from_directory && bi_w > 0 && bi_h > 0) {
      item.width = bi_w;
      item.height = bi_h / 2;
      item.bit_count = bi_bpp;
      item.planes = bi_planes;
      item.color_count = static_cast<std::uint8_t>(bi_clr_used);
    }
    if (item.color_count == 16) item.bit_count = 4;
    if (item.planes > 4) continue;
    if (item.planes != 0) item.bit_count *= item.planes;
    if (item.bit_count != 1 && item.bit_count != 4 && item.bit_count != 8 &&
        item.bit_count != 16 && item.bit_count != 24 && item.bit_count != 32) {
      continue;
    }
    if (!check_dimensions(item.width, item.height, nullptr)) continue;
    item.score = static_cast<std::int64_t>(item.width) * item.height * 32 + item.bit_count;
    entries.push_back(item);
  }

  if (entries.empty()) {
    out.error = "ICO contains no valid icon entries";
    return out;
  }

  // Pick the highest resolution / deepest color entry (WIC MatchImage order).
  std::sort(entries.begin(), entries.end(),
            [](const IconDirEntry& a, const IconDirEntry& b) {
              return a.score > b.score;
            });

  for (const IconDirEntry& best : entries) {
    const std::uint8_t* res = data + best.image_offset;
    if (best.is_png) {
#ifdef EDGEHTML_HAVE_LIBPNG
      DecodedImage png = decode_png(res, best.bytes_in_res);
      if (png.valid()) {
        png.format = ImageFormat::Ico;
        return png;
      }
#endif
      continue;
    }

    // Build a synthetic BMP-without-file-header DIB decode and apply 1bpp AND mask.
    std::vector<std::uint8_t> dib(res, res + best.bytes_in_res);
    if (best.repair_dib_from_directory) {
      write_le32(dib.data() + 4, static_cast<std::uint32_t>(best.width));
      write_le32(dib.data() + 8, static_cast<std::uint32_t>(best.height * 2));
      write_le16(dib.data() + 12, best.directory_planes);
      write_le16(dib.data() + 14, best.directory_bit_count);
      write_le32(dib.data() + 32, static_cast<std::uint32_t>(best.color_count));
    }
    DecodedImage dib_img = decode_bmp_internal(
        dib.data(), dib.size(), /*require_file_header=*/false,
        /*double_height_ico=*/true);
    if (!dib_img.valid()) continue;

    // CGpIcoDecoder::HrPrepareIcon checks whether a 32bpp icon actually uses
    // non-zero alpha (HrCheckAlphaIcon). If not, apply the 1bpp AND mask.
    bool has_nonzero_alpha = false;
    if (read_le16(dib.data() + 14) == 32) {
      for (std::uint32_t px : dib_img.pixels) {
        if (((px >> 24) & 0xFFu) != 0) {
          has_nonzero_alpha = true;
          break;
        }
      }
      if (!has_nonzero_alpha) {
        for (std::uint32_t& px : dib_img.pixels) px |= 0xFF000000u;
        dib_img.has_alpha = false;
      }
    }

    if (!has_nonzero_alpha) {
      std::uint16_t bpp = read_le16(dib.data() + 14);
      std::uint32_t clr_used = read_le32(dib.data() + 32);
      std::uint32_t pal_entries = 0;
      if (bpp <= 8) {
        pal_entries = clr_used != 0 ? std::min(clr_used, 256u) : (1u << bpp);
      }
      std::size_t xor_stride =
          ((static_cast<std::size_t>(dib_img.width) * bpp + 31u) / 32u) * 4u;
      std::size_t and_stride =
          ((static_cast<std::size_t>(dib_img.width) + 31u) / 32u) * 4u;
      std::size_t and_offset =
          40u + static_cast<std::size_t>(pal_entries) * 4u +
          xor_stride * static_cast<std::size_t>(dib_img.height);
      if (and_offset + and_stride * static_cast<std::size_t>(dib_img.height) <=
          dib.size()) {
        const std::uint8_t* and_mask = dib.data() + and_offset;
        for (int row = 0; row < dib_img.height; ++row) {
          int dy = dib_img.height - 1 - row;
          const std::uint8_t* mrow =
              and_mask + static_cast<std::size_t>(row) * and_stride;
          std::uint32_t* dst = dib_img.pixels.data() +
                               static_cast<std::size_t>(dy) * dib_img.width;
          for (int x = 0; x < dib_img.width; ++x) {
            bool transparent =
                ((mrow[x / 8] >> (7 - (x & 7))) & 1u) != 0;
            if (transparent) {
              dst[x] &= 0x00FFFFFFu;
              dib_img.has_alpha = true;
            }
          }
        }
      }
    } else {
      dib_img.has_alpha = true;
    }

    dib_img.format = ImageFormat::Ico;
    return dib_img;
  }

  out.error = "failed to decode ICO frames";
  return out;
}

// ---- GIF (reconstructed from CGpGifDecoder + CLZWExpandGif) ----------------

DecodedImage decode_gif(const std::uint8_t* data, std::size_t size) {
  DecodedImage out;
  out.format = ImageFormat::Gif;
  if (size < 13 || (std::memcmp(data, "GIF87a", 6) != 0 &&
                    std::memcmp(data, "GIF89a", 6) != 0)) {
    out.error = "not a valid GIF stream";
    return out;
  }
  int canvas_w = read_le16(data + 6);
  int canvas_h = read_le16(data + 8);
  if (!check_dimensions(canvas_w, canvas_h, &out.error)) return out;
  std::uint8_t packed = data[10];
  bool has_gct = (packed & 0x80u) != 0;
  int gct_size = has_gct ? (1 << ((packed & 0x07u) + 1)) : 0;
  std::uint8_t bg_index = data[11];

  std::size_t pos = 13;
  std::vector<std::uint32_t> gct(256, 0xFF000000u);
  if (has_gct) {
    if (pos + static_cast<std::size_t>(gct_size) * 3 > size) {
      out.error = "truncated GIF global color table";
      return out;
    }
    for (int i = 0; i < gct_size; ++i) {
      gct[i] = pack_argb(0xFF, data[pos], data[pos + 1], data[pos + 2]);
      pos += 3;
    }
  }

  std::uint32_t bg_color =
      (has_gct && bg_index < gct_size) ? gct[bg_index] : 0u;
  out.width = canvas_w;
  out.height = canvas_h;
  out.pixels.assign(static_cast<std::size_t>(canvas_w) *
                        static_cast<std::size_t>(canvas_h),
                    bg_color);

  int transparent_index = -1;
  bool decoded_frame = false;

  while (pos < size) {
    std::uint8_t intro = data[pos++];
    if (intro == 0x3Bu) break;
    if (intro == 0x21u) {
      if (pos >= size) break;
      std::uint8_t label = data[pos++];
      if (label == 0xF9u && pos < size && data[pos] >= 4) {
        std::uint8_t blk_size = data[pos];
        if (pos + 1 + blk_size <= size) {
          std::uint8_t gce_packed = data[pos + 1];
          if ((gce_packed & 0x01u) != 0) {
            transparent_index = data[pos + 4];
            out.has_alpha = true;
            if (transparent_index == static_cast<int>(bg_index)) {
              std::fill(out.pixels.begin(), out.pixels.end(), 0u);
            }
          }
        }
      }
      while (pos < size) {
        std::uint8_t sz = data[pos++];
        if (sz == 0) break;
        if (pos + sz > size) {
          pos = size;
          break;
        }
        pos += sz;
      }
      continue;
    }
    if (intro != 0x2Cu) break;
    if (pos + 9 > size) {
      out.error = "truncated GIF image descriptor";
      break;
    }
    int img_x = read_le16(data + pos);
    int img_y = read_le16(data + pos + 2);
    int img_w = read_le16(data + pos + 4);
    int img_h = read_le16(data + pos + 6);
    std::uint8_t img_packed = data[pos + 8];
    pos += 9;

    bool has_lct = (img_packed & 0x80u) != 0;
    bool interlaced = (img_packed & 0x40u) != 0;
    int lct_size = has_lct ? (1 << ((img_packed & 0x07u) + 1)) : 0;
    std::vector<std::uint32_t> palette = gct;
    if (has_lct) {
      if (pos + static_cast<std::size_t>(lct_size) * 3 > size) {
        out.error = "truncated GIF local color table";
        break;
      }
      for (int i = 0; i < lct_size; ++i) {
        palette[i] = pack_argb(0xFF, data[pos], data[pos + 1], data[pos + 2]);
        pos += 3;
      }
    }

    if (pos >= size) {
      out.error = "truncated GIF LZW minimum code size";
      break;
    }
    int min_code_size = data[pos++];
    if (min_code_size < 2 || min_code_size > 8) {
      out.error = "invalid GIF LZW code size";
      break;
    }

    std::vector<std::uint8_t> compressed;
    while (pos < size) {
      std::uint8_t sz = data[pos++];
      if (sz == 0) break;
      if (pos + sz > size) {
        compressed.insert(compressed.end(), data + pos, data + size);
        pos = size;
        break;
      }
      compressed.insert(compressed.end(), data + pos, data + pos + sz);
      pos += sz;
    }

    // Reconstructs CLZWExpand<CLZWExpandGif>::Expand (0x18003daf0):
    // 4096-entry dictionary, clear/EOI handling, and out-of-range code clamp.
    int clear_code = 1 << min_code_size;
    int eoi_code = clear_code + 1;
    int code_size = min_code_size + 1;
    int next_code = eoi_code + 1;
    int max_code_for_width = 1 << code_size;

    std::uint16_t prefix[4096];
    std::uint8_t suffix[4096];
    std::uint8_t first_chars[4096];
    std::uint8_t stack[4096];
    auto reset_dict = [&]() {
      for (int i = 0; i < clear_code; ++i) {
        prefix[i] = 0xFFFFu;
        suffix[i] = static_cast<std::uint8_t>(i);
        first_chars[i] = static_cast<std::uint8_t>(i);
      }
      code_size = min_code_size + 1;
      next_code = eoi_code + 1;
      max_code_for_width = 1 << code_size;
    };
    reset_dict();

    if (!check_dimensions(img_w, img_h, &out.error)) break;
    std::size_t expected_pixels = static_cast<std::size_t>(img_w) * img_h;
    std::vector<std::uint8_t> indices;
    indices.reserve(expected_pixels);

    std::size_t byte_pos = 0;
    std::uint32_t bit_buf = 0;
    int bit_count = 0;
    int prev_code = -1;
    std::uint8_t first_char = 0;

    auto read_code = [&]() -> int {
      while (bit_count < code_size) {
        if (byte_pos >= compressed.size()) return -1;
        bit_buf |= static_cast<std::uint32_t>(compressed[byte_pos++])
                   << bit_count;
        bit_count += 8;
      }
      int c = static_cast<int>(bit_buf & ((1u << code_size) - 1u));
      bit_buf >>= code_size;
      bit_count -= code_size;
      return c;
    };

    while (indices.size() < expected_pixels) {
      int code = read_code();
      if (code < 0 || code == eoi_code) break;
      if (code == clear_code) {
        reset_dict();
        prev_code = -1;
        continue;
      }
      if (code > next_code) {
        // CLZWExpandGif::Expand recovery for corrupt codes.
        if (next_code == eoi_code + 1)
          code &= (clear_code - 1);
        else
          code = next_code;
      }
      int cur = code;
      int sp = 0;
      if (cur == next_code && prev_code >= 0) {
        stack[sp++] = first_char;
        cur = prev_code;
      } else if (cur >= next_code) {
        break;
      }
      while (cur >= clear_code && sp < 4096) {
        stack[sp++] = suffix[cur];
        cur = prefix[cur];
        if (cur == 0xFFFF) break;
      }
      if (cur < 0 || cur >= 4096 || sp >= 4096) break;
      first_char = suffix[cur];
      stack[sp++] = first_char;
      for (int i = sp - 1; i >= 0 && indices.size() < expected_pixels; --i) {
        indices.push_back(stack[i]);
      }
      if (prev_code >= 0 && next_code < 4096) {
        prefix[next_code] = static_cast<std::uint16_t>(prev_code);
        suffix[next_code] = first_char;
        first_chars[next_code] = first_chars[prev_code];
        ++next_code;
        if (next_code == max_code_for_width && code_size < 12) {
          max_code_for_width += (1 << code_size);
          ++code_size;
        }
      }
      prev_code = code;
    }

    if (indices.size() != expected_pixels) {
      out.error = "incomplete GIF frame";
      break;
    }
    if (transparent_index >= 0) std::fill(out.pixels.begin(), out.pixels.end(), 0u);
    static const int kPassStart[4] = {0, 4, 2, 1};
    static const int kPassStep[4] = {8, 8, 4, 2};
    std::size_t idx_pos = 0;
    if (!interlaced) {
      for (int ry = 0; ry < img_h; ++ry) {
        int cy = img_y + ry;
        for (int rx = 0; rx < img_w; ++rx) {
          if (idx_pos >= indices.size()) break;
          std::uint8_t ci = indices[idx_pos++];
          int cx = img_x + rx;
          if (cx >= 0 && cy >= 0 && cx < canvas_w && cy < canvas_h &&
              static_cast<int>(ci) != transparent_index) {
            out.pixels[static_cast<std::size_t>(cy) * canvas_w + cx] =
                palette[ci];
          }
        }
      }
    } else {
      for (int pass = 0; pass < 4; ++pass) {
        for (int ry = kPassStart[pass]; ry < img_h; ry += kPassStep[pass]) {
          int cy = img_y + ry;
          for (int rx = 0; rx < img_w; ++rx) {
            if (idx_pos >= indices.size()) break;
            std::uint8_t ci = indices[idx_pos++];
            int cx = img_x + rx;
            if (cx >= 0 && cy >= 0 && cx < canvas_w && cy < canvas_h &&
                static_cast<int>(ci) != transparent_index) {
              out.pixels[static_cast<std::size_t>(cy) * canvas_w + cx] =
                  palette[ci];
            }
          }
        }
      }
    }
    decoded_frame = true;
    break;
  }

  if (!decoded_frame && out.error.empty()) {
    out.error = "GIF contains no image frames";
  }
  if (!out.error.empty() && !decoded_frame) {
    out.pixels.clear();
    out.width = 0;
    out.height = 0;
  }
  return out;
}

// ---- PPM / PGM / PBM (built-in P1-P6) --------------------------------------

bool is_pnm_ws(std::uint8_t c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool read_pnm_token(const std::uint8_t* data, std::size_t size,
                    std::size_t* pos, std::string* tok) {
  tok->clear();
  while (*pos < size) {
    if (is_pnm_ws(data[*pos])) {
      ++(*pos);
    } else if (data[*pos] == '#') {
      while (*pos < size && data[*pos] != '\n') ++(*pos);
    } else {
      break;
    }
  }
  while (*pos < size && !is_pnm_ws(data[*pos]) && data[*pos] != '#') {
    tok->push_back(static_cast<char>(data[*pos]));
    ++(*pos);
  }
  return !tok->empty();
}

bool parse_int_strict(const std::string& s, int* out) {
  if (s.empty()) return false;
  long long v = 0;
  for (char c : s) {
    if (c < '0' || c > '9') return false;
    v = v * 10 + (c - '0');
    if (v > 100000000LL) return false;
  }
  *out = static_cast<int>(v);
  return true;
}

DecodedImage decode_pnm(const std::uint8_t* data, std::size_t size) {
  DecodedImage out;
  out.format = ImageFormat::Ppm;
  if (size < 3 || data[0] != 'P' || data[1] < '1' || data[1] > '6') {
    out.error = "not a valid PNM stream";
    return out;
  }
  int kind = data[1] - '0';
  std::size_t pos = 2;
  std::string tok;
  int w = 0, h = 0, maxval = 1;
  if (!read_pnm_token(data, size, &pos, &tok) || !parse_int_strict(tok, &w) ||
      !read_pnm_token(data, size, &pos, &tok) || !parse_int_strict(tok, &h)) {
    out.error = "invalid PNM dimensions";
    return out;
  }
  if (!check_dimensions(w, h, &out.error)) return out;
  if (kind != 1 && kind != 4) {
    if (!read_pnm_token(data, size, &pos, &tok) ||
        !parse_int_strict(tok, &maxval) || maxval <= 0 || maxval > 65535) {
      out.error = "invalid PNM maxval";
      return out;
    }
  }
  if (kind >= 4) {
    if (pos >= size || !is_pnm_ws(data[pos])) {
      out.error = "truncated binary PNM header";
      return out;
    }
    ++pos;
  }

  out.width = w;
  out.height = h;
  out.has_alpha = false;
  out.pixels.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));

  auto scale = [&](int v) -> std::uint8_t {
    return static_cast<std::uint8_t>(
        (std::min(v, maxval) * 255 + maxval / 2) / maxval);
  };

  if (kind == 6) {
    std::size_t bytes_per_sample = maxval > 255 ? 2 : 1;
    std::size_t need = out.pixels.size() * 3u * bytes_per_sample;
    if (pos + need > size) {
      out.error = "truncated P6 data";
      out.pixels.clear();
      out.width = out.height = 0;
      return out;
    }
    for (std::size_t i = 0; i < out.pixels.size(); ++i) {
      std::size_t p = pos + i * 3u * bytes_per_sample;
      if (bytes_per_sample == 1) {
        out.pixels[i] = pack_argb(0xFF, scale(data[p]), scale(data[p + 1]),
                                  scale(data[p + 2]));
      } else {
        int r = (data[p] << 8) | data[p + 1];
        int g = (data[p + 2] << 8) | data[p + 3];
        int b = (data[p + 4] << 8) | data[p + 5];
        out.pixels[i] = pack_argb(0xFF, scale(r), scale(g), scale(b));
      }
    }
  } else if (kind == 5) {
    std::size_t bytes_per_sample = maxval > 255 ? 2 : 1;
    if (pos + out.pixels.size() * bytes_per_sample > size) {
      out.error = "truncated P5 data";
      out.pixels.clear();
      out.width = out.height = 0;
      return out;
    }
    for (std::size_t i = 0; i < out.pixels.size(); ++i) {
      std::size_t p = pos + i * bytes_per_sample;
      std::uint8_t g = bytes_per_sample == 1
                           ? scale(data[p])
                           : scale((data[p] << 8) | data[p + 1]);
      out.pixels[i] = pack_argb(0xFF, g, g, g);
    }
  } else if (kind == 4) {
    std::size_t row_bytes = (static_cast<std::size_t>(w) + 7u) / 8u;
    if (pos + row_bytes * static_cast<std::size_t>(h) > size) {
      out.error = "truncated P4 data";
      out.pixels.clear();
      out.width = out.height = 0;
      return out;
    }
    for (int y = 0; y < h; ++y) {
      const std::uint8_t* row =
          data + pos + static_cast<std::size_t>(y) * row_bytes;
      for (int x = 0; x < w; ++x) {
        bool black = ((row[x / 8] >> (7 - (x & 7))) & 1u) != 0;
        std::uint8_t v = black ? 0 : 255;
        out.pixels[static_cast<std::size_t>(y) * w + x] =
            pack_argb(0xFF, v, v, v);
      }
    }
  } else if (kind == 3) {
    for (std::size_t i = 0; i < out.pixels.size(); ++i) {
      int r = 0, g = 0, b = 0;
      if (!read_pnm_token(data, size, &pos, &tok) ||
          !parse_int_strict(tok, &r) ||
          !read_pnm_token(data, size, &pos, &tok) ||
          !parse_int_strict(tok, &g) ||
          !read_pnm_token(data, size, &pos, &tok) ||
          !parse_int_strict(tok, &b)) {
        out.error = "truncated P3 data";
        out.pixels.clear();
        out.width = out.height = 0;
        return out;
      }
      out.pixels[i] = pack_argb(0xFF, scale(r), scale(g), scale(b));
    }
  } else if (kind == 2) {
    for (std::size_t i = 0; i < out.pixels.size(); ++i) {
      int g = 0;
      if (!read_pnm_token(data, size, &pos, &tok) ||
          !parse_int_strict(tok, &g)) {
        out.error = "truncated P2 data";
        out.pixels.clear();
        out.width = out.height = 0;
        return out;
      }
      std::uint8_t v = scale(g);
      out.pixels[i] = pack_argb(0xFF, v, v, v);
    }
  } else if (kind == 1) {
    for (std::size_t i = 0; i < out.pixels.size(); ++i) {
      while (pos < size && (is_pnm_ws(data[pos]) || data[pos] == '#')) {
        if (data[pos] == '#') {
          while (pos < size && data[pos] != '\n') ++pos;
        } else {
          ++pos;
        }
      }
      if (pos >= size || (data[pos] != '0' && data[pos] != '1')) {
        out.error = "truncated P1 data";
        out.pixels.clear();
        out.width = out.height = 0;
        return out;
      }
      std::uint8_t v = (data[pos++] == '1') ? 0 : 255;
      out.pixels[i] = pack_argb(0xFF, v, v, v);
    }
  }
  return out;
}

}  // namespace

const char* image_format_name(ImageFormat fmt) {
  switch (fmt) {
    case ImageFormat::Png: return "png";
    case ImageFormat::Jpeg: return "jpeg";
    case ImageFormat::Gif: return "gif";
    case ImageFormat::WebP: return "webp";
    case ImageFormat::Bmp: return "bmp";
    case ImageFormat::Ico: return "ico";
    case ImageFormat::Ppm: return "ppm";
    case ImageFormat::Unknown:
    default: return "unknown";
  }
}

ImageFormat detect_image_format(const std::uint8_t* data, std::size_t size) {
  if (data == nullptr || size < 2) return ImageFormat::Unknown;
  // Signatures cross-checked with urlmon!CContentAnalyzer::CheckBinaryImageHeaders
  // (0x180018fc8) and Windowscodecs.dll stream patterns.
  if (size >= 8 && data[0] == 0x89 && data[1] == 'P' && data[2] == 'N' &&
      data[3] == 'G' && data[4] == 0x0D && data[5] == 0x0A &&
      data[6] == 0x1A && data[7] == 0x0A) {
    return ImageFormat::Png;
  }
  if (size >= 3 && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF) {
    return ImageFormat::Jpeg;
  }
  if (size >= 5 && (std::memcmp(data, "GIF87", 5) == 0 ||
                    std::memcmp(data, "GIF89", 5) == 0)) {
    return ImageFormat::Gif;
  }
  if (size >= 12 && std::memcmp(data, "RIFF", 4) == 0 &&
      std::memcmp(data + 8, "WEBP", 4) == 0) {
    return ImageFormat::WebP;
  }
  if (size >= 14 && data[0] == 'B' && data[1] == 'M' &&
      read_le16(data + 6) == 0 && read_le16(data + 8) == 0) {
    return ImageFormat::Bmp;
  }
  if (size >= 6 && data[0] == 0 && data[1] == 0 &&
      (data[2] == 1 || data[2] == 2) && data[3] == 0) {
    return ImageFormat::Ico;
  }
  if (size >= 3 && data[0] == 'P' && data[1] >= '1' && data[1] <= '6' &&
      (data[2] == ' ' || data[2] == '\t' || data[2] == '\r' ||
       data[2] == '\n' || data[2] == '#')) {
    return ImageFormat::Ppm;
  }
  return ImageFormat::Unknown;
}

ImageFormat detect_image_format(const std::string& bytes) {
  return detect_image_format(
      reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size());
}

DecodedImage decode_image(const std::uint8_t* data, std::size_t size) {
  ImageFormat fmt = detect_image_format(data, size);
  switch (fmt) {
    case ImageFormat::Png:
#ifdef EDGEHTML_HAVE_LIBPNG
      return decode_png(data, size);
#else
      return DecodedImage{0, 0, {}, ImageFormat::Png, false,
                          "PNG support not enabled in this build"};
#endif
    case ImageFormat::Jpeg:
#ifdef EDGEHTML_HAVE_LIBJPEG
      return decode_jpeg(data, size);
#else
      return DecodedImage{0, 0, {}, ImageFormat::Jpeg, false,
                          "JPEG support not enabled in this build"};
#endif
    case ImageFormat::WebP:
#ifdef EDGEHTML_HAVE_LIBWEBP
      return decode_webp(data, size);
#else
      return DecodedImage{0, 0, {}, ImageFormat::WebP, false,
                          "WebP support not enabled in this build"};
#endif
    case ImageFormat::Gif:
      return decode_gif(data, size);
    case ImageFormat::Bmp:
      return decode_bmp(data, size);
    case ImageFormat::Ico:
      return decode_ico(data, size);
    case ImageFormat::Ppm:
      return decode_pnm(data, size);
    case ImageFormat::Unknown:
    default:
      return DecodedImage{0, 0, {}, ImageFormat::Unknown, false,
                          "unrecognized image format"};
  }
}

DecodedImage decode_image(const std::string& bytes) {
  return decode_image(reinterpret_cast<const std::uint8_t*>(bytes.data()),
                      bytes.size());
}

DecodedImage decode_image_file(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    DecodedImage err;
    err.error = "cannot open file: " + path;
    return err;
  }
  std::string bytes((std::istreambuf_iterator<char>(in)),
                    std::istreambuf_iterator<char>());
  return decode_image(bytes);
}

}  // namespace edgehtml
