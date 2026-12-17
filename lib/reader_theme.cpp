// SPDX-License-Identifier: MIT
#include "edgehtml/reader_theme.h"

#include <stdexcept>
#include <vector>

namespace edgehtml {
namespace reader_theme {
namespace {

struct ThemeEntry {
  int value;
  const char16_t* panel;
};

// Base resource names recovered from 0x1402bfa54. Each theme maps to:
//   "<panel>/[using:Windows.UI.Xaml.Controls]ToolTipService/ToolTip"
//   "<panel>/[using:Windows.UI.Xaml.Automation]AutomationProperties/Name"
constexpr ThemeEntry kThemes[] = {
    {1, u"LayoutCustomizationPanel_LightTheme"},
    {2, u"LayoutCustomizationPanel_SepiaTheme"},
    {3, u"LayoutCustomizationPanel_GrayTheme"},
    {4, u"LayoutCustomizationPanel_DarkTheme"},
    {5, u"LearningToolsPanel_GreenTheme"},
    {6, u"LearningToolsPanel_BlueTheme"},
    {7, u"LearningToolsPanel_YellowTheme"},
    {8, u"LearningToolsPanel_RoseTheme"},
    {9, u"LearningToolsPanel_ApricotTheme"},
    {10, u"LearningToolsPanel_LightorangeTheme"},
    {11, u"LearningToolsPanel_LightyellowTheme"},
    {12, u"LearningToolsPanel_LimeTheme"},
    {13, u"LearningToolsPanel_LightgreenTheme"},
    {14, u"LearningToolsPanel_LighttealTheme"},
    {15, u"LearningToolsPanel_TurquoiseTheme"},
    {16, u"LearningToolsPanel_TealTheme"},
    {17, u"LearningToolsPanel_SkyblueTheme"},
    {18, u"LearningToolsPanel_LightblueTheme"},
    {19, u"LearningToolsPanel_LavenderTheme"},
    {20, u"LearningToolsPanel_OrchidTheme"},
    {21, u"LearningToolsPanel_PinkTheme"},
    {22, u"LearningToolsPanel_CarnationTheme"},
};

constexpr char16_t kToolTipSuffix[] =
    u"/[using:Windows.UI.Xaml.Controls]ToolTipService/ToolTip";
constexpr char16_t kNameSuffix[] =
    u"/[using:Windows.UI.Xaml.Automation]AutomationProperties/Name";

}  // namespace

ThemeResourceKeys theme_to_resource_keys(int theme) {
  for (const auto& entry : kThemes) {
    if (entry.value == theme) {
      ThemeResourceKeys keys;
      keys.name_key = u16string(entry.panel) + kNameSuffix;
      keys.tooltip_key = u16string(entry.panel) + kToolTipSuffix;
      return keys;
    }
  }
  // wil::details::in1diag3::_FailFast_Unexpected at readerthemeutils.cpp:108.
  throw std::logic_error("ReaderThemeUtils::ThemeToResourceString: unexpected theme");
}

std::pair<u16string, u16string> theme_to_resource_string(
    int theme, const ResourceLoader& loader) {
  ThemeResourceKeys keys = theme_to_resource_keys(theme);
  // The original fetches the ToolTip resource first and the Name resource
  // second, then returns pair{Name, ToolTip}.
  u16string tooltip = loader.get_string(keys.tooltip_key);
  u16string name = loader.get_string(keys.name_key);
  return {std::move(name), std::move(tooltip)};
}

}  // namespace reader_theme
}  // namespace edgehtml
