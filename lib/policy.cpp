// SPDX-License-Identifier: MIT
#include "edgehtml/policy.h"

namespace edgehtml {

bool is_device_family(DeviceFamilyType family, std::uint32_t current_device_family) {
  // 0x1408ee6bc: IEConfiguration_GetDWORD(0x1100003B) == family
  return current_device_family == static_cast<std::uint32_t>(family);
}

KioskPolicy::KioskPolicy(KioskPolicyInputs inputs) {
  // 0x1400e28e0 InitializeKioskModePolicy.
  std::uint32_t mode = 0;
  if (inputs.assigned_access_object_available &&
      inputs.assigned_access_enabled) {
    if (inputs.assigned_access_kiosk_flag) {
      mode = (inputs.configure_kiosk_mode == 1 ? 1u : 0u) + 1u;
    } else if (inputs.configure_kiosk_mode == 1) {
      mode = 3;
    }
  }
  initialized_mode_ = mode;
  // The RunAsIfKioskModeSet policy is read by a separate init-once
  // (0x1400deaac); it overrides GetKioskMode when SPGetValue succeeds.
  override_mode_ = inputs.run_as_if_kiosk_mode_set;
}

std::optional<u16string> build_activity_report_key_path(u16string_view sid,
                                                        bool xbox_device_family) {
  // 0x1408ee0e4: "%sSOFTWARE\Microsoft\Windows\CurrentVersion\Parental Controls\users\%s\Web"
  // with "Xbox\" prefix on Xbox (IsDeviceFamily(6)).
  if (sid.empty()) return std::nullopt;
  u16string path;
  if (xbox_device_family) path += u"Xbox\\";
  path += u"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Parental Controls\\users\\";
  path += sid;
  path += u"\\Web";
  return path;
}

bool family_safety_allows_in_private(u16string_view sid, bool xbox_device_family,
                                     const RegistryReader& registry) {
  // 0x1408ee28c FamilySafetyAllowsInPrivate.
  auto key = build_activity_report_key_path(sid, xbox_device_family);
  if (!key) return true;
  auto value = registry.read_hklm_dword(*key, u"Activity Reporting On");
  if (!value) return true;
  return *value == 0;
}

InPrivatePolicy::InPrivatePolicy(InPrivatePolicyInputs inputs)
    : inputs_(inputs) {}

bool InPrivatePolicy::allowed() const {
  // 0x1408ee350 InPrivateBrowsingAllowed.
  if (cached_) return *cached_;
  bool allowed = true;
  if (!inputs_.policy_enabled || inputs_.policy_allow_in_private) {
    allowed = inputs_.family_safety_allows;
  } else {
    allowed = false;
  }
  if (inputs_.running_in_private_kiosk) allowed = true;
  cached_ = allowed;
  return allowed;
}

bool running_in_hvsi_container(bool process_in_isolated_container,
                               bool run_as_if_in_container_policy) {
  // word_140E7A204: low byte = IsProcessInIsolatedContainer (0x14002d0b4),
  // high byte = SPGetValue(ApplicationGuard_RunAsIfInContainer) (0x14002d2e4).
  return process_in_isolated_container || run_as_if_in_container_policy;
}

bool running_on_host_in_hvsi_standalone_mode(
    bool cached_flag, std::optional<bool> standalone_mode_policy) {
  // 0x1408ee074: byte_140E7B1A3 || SPGetBOOL(ApplicationGuard_StandaloneMode)
  return cached_flag || (standalone_mode_policy.has_value() && *standalone_mode_policy);
}

namespace {

bool is_trim_char(char16_t c) {
  return c == u'\t' || c == u' ' || c == 0x00A0 || c == 0x3000 || c == 0xFEFF;
}

}  // namespace

bool trim_string(u16string& text) {
  // 0x1408eddac Spartan::Util::String::TrimString, character set at 0x140a89bc0.
  std::size_t begin = 0;
  while (begin < text.size() && is_trim_char(text[begin])) ++begin;
  std::size_t end = text.size();
  while (end > begin && is_trim_char(text[end - 1])) --end;
  if (begin == 0 && end == text.size()) return false;
  text = text.substr(begin, end - begin);
  return true;
}

bool is_query_empty(u16string_view query) {
  // 0x1408ee3cc IsQueryEmpty.
  u16string copy(query);
  trim_string(copy);
  return copy.empty();
}

}  // namespace edgehtml
