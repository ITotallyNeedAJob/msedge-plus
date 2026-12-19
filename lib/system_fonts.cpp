// SPDX-License-Identifier: MIT
// Portable Fontconfig selection, HarfBuzz word shaping and FreeType rasterization.
#include "edgehtml/font.h"

#include <algorithm>
#include <cmath>

#ifdef EDGEHTML_HAVE_SYSTEM_FONTS
#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb-ft.h>

#include <limits>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#endif

namespace edgehtml {
namespace {
thread_local bool use_system_fonts = true;

float font_pixels(float size) {
  return std::isfinite(size) && size > 0 ? std::min(size, 512.0f) : 0.0f;
}

#ifdef EDGEHTML_HAVE_SYSTEM_FONTS
constexpr FT_Int32 kLoadFlags = FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP;
constexpr float kFixedScale = 1.0f / 64.0f;

struct FontSetDeleter {
  void operator()(FcFontSet* set) const { FcFontSetDestroy(set); }
};
using FontSet = std::unique_ptr<FcFontSet, FontSetDeleter>;

struct Face {
  FT_Face ft;
  hb_font_t* hb;
  FT_F26Dot6 current_size = 0;

  explicit Face(FT_Face handle) : ft(handle), hb(hb_ft_font_create_referenced(handle)) {
    hb_ft_font_set_load_flags(hb, kLoadFlags);
  }
  ~Face() { hb_font_destroy(hb); FT_Done_Face(ft); }

  bool size(FT_F26Dot6 requested) {
    if (requested == current_size) return true;
    if (FT_Set_Char_Size(ft, 0, requested, 72, 72)) return false;
    current_size = requested;
    hb_ft_font_changed(hb);
    return true;
  }

  TextMetrics metrics() const {
    const auto scale = ft->size->metrics.y_scale;
    return {0.0f, std::max(0L, FT_MulFix(ft->ascender, scale)) * kFixedScale,
            std::max(0L, -FT_MulFix(ft->descender, scale)) * kFixedScale};
  }
};

void add_families(FcPattern* pattern, u16string_view list) {
  char16_t quote = 0;
  std::size_t start = 0;
  for (std::size_t i = 0; i <= list.size(); ++i) {
    const bool end = i == list.size();
    const char16_t c = end ? 0 : list[i];
    if (!end && (c == u'\'' || c == u'"')) {
      if (quote == c) quote = 0;
      else if (!quote) quote = c;
    }
    if (!end && (c != u',' || quote)) continue;
    auto name = list.substr(start, i - start);
    start = i + 1;
    constexpr u16string_view whitespace = u" \t\r\n\f";
    const auto first = name.find_first_not_of(whitespace);
    if (first == u16string_view::npos) continue;
    name = name.substr(first, name.find_last_not_of(whitespace) - first + 1);
    if (name.size() >= 2 && (name.front() == u'\'' || name.front() == u'"') &&
        name.back() == name.front()) name = name.substr(1, name.size() - 2);
    if (!name.empty()) {
      const auto utf8 = utf16_to_utf8(name);
      FcPatternAddString(pattern, FC_FAMILY, reinterpret_cast<const FcChar8*>(utf8.c_str()));
    }
  }
  FcPatternAddString(pattern, FC_FAMILY, reinterpret_cast<const FcChar8*>("sans-serif"));
}

struct FontEngine {
  FT_Library library = nullptr;
  std::unordered_map<std::string, FontSet> families;
  std::unordered_map<std::string, std::shared_ptr<Face>> faces;

  FontEngine() {
    if (FT_Init_FreeType(&library)) library = nullptr;
  }
  ~FontEngine() {
    faces.clear();
    if (library) FT_Done_FreeType(library);
  }

  FcFontSet* collection(const FontSpec& font) {
    // Use the same installed outline face at every point size.
    const auto list = font.families.substr(0, 1024);
    auto key = utf16_to_utf8(list) + '\n' + std::to_string(font.weight) + (font.italic ? "i" : "n");
    auto it = families.find(key);
    if (it != families.end()) return it->second.get();
    static const bool configured = FcInit();
    if (!configured) return nullptr;
    auto* pattern = FcPatternCreate();
    if (!pattern) return nullptr;
    add_families(pattern, list);
    FcPatternAddInteger(pattern, FC_WEIGHT, FcWeightFromOpenType(std::clamp(font.weight, 100, 900)));
    FcPatternAddInteger(pattern, FC_SLANT, font.italic ? FC_SLANT_ITALIC : FC_SLANT_ROMAN);
    FcPatternAddBool(pattern, FC_SCALABLE, FcTrue);
    FcConfigSubstitute(nullptr, pattern, FcMatchPattern);
    FcDefaultSubstitute(pattern);
    FcResult result;
    FontSet set(FcFontSort(nullptr, pattern, FcTrue, nullptr, &result));
    FcPatternDestroy(pattern);
    if (families.size() >= 24) families.clear();
    return families.emplace(std::move(key), std::move(set)).first->second.get();
  }

  std::shared_ptr<Face> load(FcPattern* pattern) {
    FcChar8* file = nullptr;
    int index = 0;
    if (FcPatternGetString(pattern, FC_FILE, 0, &file) != FcResultMatch) return {};
    FcPatternGetInteger(pattern, FC_INDEX, 0, &index);
    auto key = std::string(reinterpret_cast<const char*>(file)) + '\n' + std::to_string(index);
    auto it = faces.find(key);
    if (it != faces.end()) return it->second;
    FT_Face ft = nullptr;
    std::shared_ptr<Face> face;
    if (!FT_New_Face(library, reinterpret_cast<const char*>(file), index, &ft)) {
      if (FT_IS_SCALABLE(ft) && !FT_Select_Charmap(ft, FT_ENCODING_UNICODE))
        face = std::make_shared<Face>(ft);
      else
        FT_Done_Face(ft);
    }
    if (faces.size() >= 48) faces.erase(faces.begin());
    faces.emplace(std::move(key), face);
    return face;
  }

  std::shared_ptr<Face> match(FcFontSet* set, char32_t codepoint, FT_F26Dot6 size) {
    for (int i = 0; i < set->nfont; ++i) {
      auto* candidate = set->fonts[i];
      if (codepoint) {
        FcCharSet* charset = nullptr;
        if (FcPatternGetCharSet(candidate, FC_CHARSET, 0, &charset) == FcResultMatch &&
            !FcCharSetHasChar(charset, codepoint)) continue;
      }
      auto face = load(candidate);
      if (face && (!codepoint || FT_Get_Char_Index(face->ft, codepoint)) && face->size(size))
        return face;
    }
    return {};
  }
};

struct Glyph {
  unsigned index;
  float x;
  float y;
};
struct FaceRun {
  std::shared_ptr<Face> face;
  std::vector<Glyph> glyphs;
};

bool format_control(char32_t cp) {
  return cp == 0x200c || cp == 0x200d || (cp >= 0xfe00 && cp <= 0xfe0f) ||
         (cp >= 0xe0100 && cp <= 0xe01ef);
}

// For the existing inline formatter this is ordinarily called with a word or a
// space. Select a fallback face when the primary face lacks a character, then
// shape contiguous same-face spans. This is not paragraph-level bidi layout.
bool shape(u16string_view text, const FontSpec& font, TextMetrics& metrics,
           std::vector<FaceRun>* render) {
  if (!use_system_fonts || text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
    return false;
  const auto px = font_pixels(font.size);
  if (px == 0) return false;
  thread_local FontEngine engine;
  if (!engine.library) return false;
  auto* set = engine.collection(font);
  if (!set) return false;
  const auto size = std::max<FT_F26Dot6>(1, std::lround(px * 64));
  auto primary = engine.match(set, 0, size);
  if (!primary) return false;
  metrics = primary->metrics();
  if (text.empty()) return true;

  const std::vector<std::uint16_t> units(text.begin(), text.end());
  std::unique_ptr<hb_buffer_t, decltype(&hb_buffer_destroy)> buffer(hb_buffer_create(), hb_buffer_destroy);
  if (!hb_buffer_allocation_successful(buffer.get())) return false;
  auto cur = primary;
  std::size_t start = 0;
  auto emit = [&](std::size_t end) {
    if (end == start) return;
    hb_buffer_reset(buffer.get());
    hb_buffer_add_utf16(buffer.get(), units.data(), static_cast<int>(units.size()),
                        static_cast<unsigned>(start), static_cast<int>(end - start));
    hb_buffer_guess_segment_properties(buffer.get());
    hb_shape(cur->hb, buffer.get(), nullptr, 0);
    unsigned count = 0;
    const auto* info = hb_buffer_get_glyph_infos(buffer.get(), &count);
    const auto* pos = hb_buffer_get_glyph_positions(buffer.get(), nullptr);
    if (!info || !pos) return;
    auto fm = cur->metrics();
    metrics.ascent = std::max(metrics.ascent, fm.ascent);
    metrics.descent = std::max(metrics.descent, fm.descent);
    if (render) render->push_back({cur, {}});
    float y = 0;
    for (unsigned i = 0; i < count; ++i) {
      if (render) render->back().glyphs.push_back({info[i].codepoint,
          metrics.advance + pos[i].x_offset * kFixedScale, y - pos[i].y_offset * kFixedScale});
      metrics.advance += pos[i].x_advance * kFixedScale;
      y -= pos[i].y_advance * kFixedScale;
    }
  };

  for (std::size_t i = 0; i < units.size();) {
    const auto at = i;
    char32_t cp = units[i++];
    if (cp >= 0xd800 && cp <= 0xdbff && i < units.size() &&
        units[i] >= 0xdc00 && units[i] <= 0xdfff) {
      cp = 0x10000 + ((cp - 0xd800) << 10) + (units[i++] - 0xdc00);
    }
    std::shared_ptr<Face> face = primary;
    if (format_control(cp)) face = cur;
    else if (!FT_Get_Char_Index(primary->ft, cp)) {
      face = FT_Get_Char_Index(cur->ft, cp) ? cur : engine.match(set, cp, size);
      if (!face) face = primary;
    }
    if (face != cur) {
      emit(at);
      start = at;
      cur = std::move(face);
    }
  }
  emit(text.size());
  return true;
}
#endif
}  // namespace

void set_system_fonts_enabled_for_thread(bool enabled) { use_system_fonts = enabled; }

TextMetrics measure_text(u16string_view text, const FontSpec& font) {
#ifdef EDGEHTML_HAVE_SYSTEM_FONTS
  TextMetrics result;
  if (shape(text, font, result, nullptr)) return result;
#endif
  const float px = font_pixels(font.size);
  return {font_text_width(text, px, font.weight >= 600), font_ascent(px), font_descent(px)};
}

float snap_text_baseline(float baseline) {
  return static_cast<float>(std::floor(static_cast<double>(baseline) + 0.5));
}

bool rasterize_text(u16string_view text, const FontSpec& font, const GlyphMaskSink& sink,
                    float fractional_x) {
#ifdef EDGEHTML_HAVE_SYSTEM_FONTS
  TextMetrics metrics;
  std::vector<FaceRun> runs;
  if (shape(text, font, metrics, &runs)) {
    for (const auto& run : runs) {
      const auto ft = run.face->ft;
      for (const auto& glyph : run.glyphs) {
        const float x = glyph.x + fractional_x;
        if (!(std::abs(x) < 1e8f && std::abs(glyph.y) < 1e8f)) continue;
        const auto left = static_cast<int>(std::floor(x));
        const auto top = static_cast<int>(std::floor(glyph.y));
        FT_Vector shift{std::lround((x - left) * 64), std::lround((top - glyph.y) * 64)};
        FT_Set_Transform(ft, nullptr, &shift);
        const auto loaded = FT_Load_Glyph(ft, glyph.index, kLoadFlags);
        FT_Set_Transform(ft, nullptr, nullptr);
        if (loaded || FT_Render_Glyph(ft->glyph, FT_RENDER_MODE_NORMAL)) continue;
        const auto& bitmap = ft->glyph->bitmap;
        if (!bitmap.buffer || !bitmap.width || !bitmap.rows || bitmap.pixel_mode != FT_PIXEL_MODE_GRAY)
          continue;
        sink({left + ft->glyph->bitmap_left, top - ft->glyph->bitmap_top,
              static_cast<int>(bitmap.width), static_cast<int>(bitmap.rows), bitmap.pitch, bitmap.buffer});
      }
    }
    return true;
  }
#else
  (void)text;
  (void)font;
  (void)sink;
  (void)fractional_x;
#endif
  return false;
}
}  // namespace edgehtml
