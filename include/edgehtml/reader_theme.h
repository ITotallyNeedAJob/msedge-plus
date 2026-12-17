// SPDX-License-Identifier: MIT
#pragma once

#include <utility>

#include "edgehtml/types.h"

namespace edgehtml {
namespace reader_theme {

// SpModel::ViewModel::Theme values handled by
// SpartanXAML::ReaderThemeUtils::ThemeToResourceString (0x1402bfa54).
enum class Theme : int {
  Light = 1,
  Sepia = 2,
  Gray = 3,
  Dark = 4,
  Green = 5,
  Blue = 6,
  Yellow = 7,
  Rose = 8,
  Apricot = 9,
  LightOrange = 10,
  LightYellow = 11,
  Lime = 12,
  LightGreen = 13,
  LightTeal = 14,
  Turquoise = 15,
  Teal = 16,
  SkyBlue = 17,
  LightBlue = 18,
  Lavender = 19,
  Orchid = 20,
  Pink = 21,
  Carnation = 22,
};

struct ThemeResourceKeys {
  // pair.first  -> "[using:Windows.UI.Xaml.Automation]AutomationProperties/Name"
  // pair.second -> "[using:Windows.UI.Xaml.Controls]ToolTipService/ToolTip"
  u16string name_key;
  u16string tooltip_key;
};

// Throws std::logic_error for any value outside 1..22, matching the
// wil::details::in1diag3::_FailFast_Unexpected call at 0x1402bfa54.
ThemeResourceKeys theme_to_resource_keys(int theme);

// Resource loader abstraction for SharedUtilities::IResourceLoaderInternal.
class ResourceLoader {
 public:
  virtual ~ResourceLoader() = default;
  virtual u16string get_string(u16string_view resource_key) const = 0;
};

// Returns { name_resource, tooltip_resource } as the original function does.
std::pair<u16string, u16string> theme_to_resource_string(int theme,
                                                         const ResourceLoader& loader);

}  // namespace reader_theme
}  // namespace edgehtml
