// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "edgehtml/types.h"

namespace edgehtml {

// ---------------------------------------------------------------------------
// Device family (IsDeviceFamily, 0x1408ee6bc; IEConfiguration_GetDWORD(0x1100003B))
// ---------------------------------------------------------------------------
enum class DeviceFamilyType : std::uint32_t {
  Unknown = 0,
  Desktop = 1,
  Mobile = 2,
  Xbox = 6,  // checked by ParseProtocolArgs (0x14000a258) and BuildActivityReportKeyPath
};

bool is_device_family(DeviceFamilyType family, std::uint32_t current_device_family);

// ---------------------------------------------------------------------------
// Kiosk mode (kioskmodeutil.cpp; GetKioskMode 0x1400104a4,
// InitializeKioskModePolicy 0x1400e28e0, RunningInPrivateKiosk 0x1400dea18,
// RunningKioskAboveLockscreen 0x1408ee0cc)
// ---------------------------------------------------------------------------
enum class KioskMode : std::uint32_t {
  None = 0,
  Kiosk = 1,
  KioskPrivate = 2,
  Configured = 3,
  // The override (KioskMode_RunAsIfKioskModeSet) can hold other values.
};

struct KioskPolicyInputs {
  // Windows.System.UserProfile.AssignedAccessSettings result:
  //   GetForCurrentUser() returns an object (available) and two boolean
  //   properties are read from it (vtable slots +48 and +56 in 0x1400e28e0).
  bool assigned_access_object_available = false;
  bool assigned_access_enabled = false;
  bool assigned_access_kiosk_flag = false;
  // SPGetValue(SPVALUE_GUID_KioskMode_ConfigureKioskMode)
  std::uint32_t configure_kiosk_mode = 0;
  // SPGetValue(SPVALUE_GUID_KioskMode_RunAsIfKioskModeSet): optional override.
  std::optional<std::uint32_t> run_as_if_kiosk_mode_set;
};

class KioskPolicy {
 public:
  explicit KioskPolicy(KioskPolicyInputs inputs);

  // Cached value computed by InitializeKioskModePolicy (dword_140E7A208).
  std::uint32_t initialized_mode() const { return initialized_mode_; }
  // GetKioskMode: override (dword_140E7A20C) when present, else initialized.
  std::uint32_t mode() const { return override_mode_.value_or(initialized_mode_); }
  // RunningKioskAboveLockscreen: (mode - 1) <= 1  (modes 1 and 2).
  bool running_above_lockscreen() const {
    return mode() - 1u <= 1u;
  }
  // RunningInPrivateKiosk: (mode - 1) <= 2  (modes 1, 2 and 3).
  bool running_in_private_kiosk() const { return mode() - 1u <= 2u; }

 private:
  std::uint32_t initialized_mode_ = 0;
  std::optional<std::uint32_t> override_mode_;
};

// ---------------------------------------------------------------------------
// InPrivate (urlutils / spartanutil; 0x1408ee0e4, 0x1408ee28c, 0x1408ee350)
// ---------------------------------------------------------------------------
// BuildActivityReportKeyPath: optional key path for the family-safety policy.
std::optional<u16string> build_activity_report_key_path(u16string_view sid,
                                                        bool xbox_device_family);

// Registry access abstraction for HKLM\...\Parental Controls\users\<sid>\Web.
class RegistryReader {
 public:
  virtual ~RegistryReader() = default;
  // Returns the DWORD value, or nullopt when the key/value cannot be read.
  virtual std::optional<std::uint32_t> read_hklm_dword(
      u16string_view subkey, u16string_view value_name) const = 0;
};

bool family_safety_allows_in_private(u16string_view sid, bool xbox_device_family,
                                     const RegistryReader& registry);

struct InPrivatePolicyInputs {
  bool policy_enabled = false;         // SPIsPolicyEnabledValue(Browser_AllowInPrivate)
  bool policy_allow_in_private = true; // SPGetBOOL(Browser_AllowInPrivate)
  bool family_safety_allows = true;    // FamilySafetyAllowsInPrivate()
  bool running_in_private_kiosk = false;
};

// InPrivateBrowsingAllowed (0x1408ee350) evaluation; caches the first result
// like dword_140E7B300.
class InPrivatePolicy {
 public:
  explicit InPrivatePolicy(InPrivatePolicyInputs inputs);
  bool allowed() const;

 private:
  InPrivatePolicyInputs inputs_;
  mutable std::optional<bool> cached_;
};

// ---------------------------------------------------------------------------
// HVSI (0x1408ee04c, 0x1408ee074)
// ---------------------------------------------------------------------------
bool running_in_hvsi_container(bool process_in_isolated_container,
                               bool run_as_if_in_container_policy);
bool running_on_host_in_hvsi_standalone_mode(
    bool cached_flag, std::optional<bool> standalone_mode_policy);

// ---------------------------------------------------------------------------
// String helpers (spartanutil.cpp; TrimString 0x1408eddac, IsQueryEmpty 0x1408ee3cc)
// ---------------------------------------------------------------------------
// Trims "\t \u00A0\u3000\uFEFF" from both ends. Returns true if modified.
bool trim_string(u16string& text);
bool is_query_empty(u16string_view query);

}  // namespace edgehtml
