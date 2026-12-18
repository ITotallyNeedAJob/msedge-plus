# Evidence ledger

Target: `MicrosoftEdge.exe` 44.18362.387.0 (PE32+ x64, SHA-256
`3333ef1e496f95e1d158c33ad062598540b72282abef98b494f330cfe0ea082b`), from
`../source-material/Microsoft.MicrosoftEdge_8wekyb3d8bbwe/`.

All pseudocode was produced by IDA/Hex-Rays through the REA MCP server (provider
`ida`, analysis profile digest
`de0c28d0483e1afbcee7100489957f3bbc383dd2db938442c6b8739f26bcb74c`). The exported
pseudocode is preserved under `../source-material/decompiled/`. String literals that the
pseudocode dropped were read directly from the PE image at the addresses referenced
by the disassembly (`objdump -d`), and the parser tables were dumped from
`0x140e3a1d0` / `0x140e6da70`.

Confidence key: **A** = directly reconstructed from decompiled code + resolved
literals/tables; **B** = behaviour recovered, but an external WinRT/OS component is
modelled behind an interface (see notes); **C** = observed but not reconstructed.

## 1. Activation / command-line argument parser

Original source: `d:\os\src\shellcommon\inetcore\spartan\sharedcontrols\activationargsparser.cpp`

| Function | Address | Evidence file | Reconstruction | Confidence |
|---|---|---|---|---|
| `ActivationArgsParser::ParseArguments` | `0x14002d3c0` | `parseargs/functions/0x14002d3c0.c` | `lib/activation_args.cpp:parse_arguments` | A (registry lookup hook: B) |
| `ActivationArgsParser::StartsWithCaseInsensitive` | `0x14000adb0` | `activation/functions/0x14000adb0.c` | `lib/types.cpp:starts_with_case_insensitive` | A |
| `ActivationArgsParser::EqualsCaseInsensitive` | `0x14000ac24` | `activation/functions/0x14000ac24.c` | `lib/types.cpp:equals_case_insensitive` | A |
| `ActivationArgs::GetActivationArguments` | `0x14002d0b4` | `activation_args/functions/0x14002d0b4.c` | `lib/activation_args.cpp:get_activation_arguments` | A/B (HVSI + policy injected) |
| `ActivationArgs::GetCommandLineArguments` | `0x14030df4c` | `activation_args_cli/functions/0x14030df4c.c` | `lib/activation_args.cpp:get_command_line_arguments` | A |
| `ActivationArgs::ValidateInPrivate` | `0x14030dffc` | `activation_args_cli/functions/0x14030dffc.c` | `lib/activation_args.cpp:get_command_line_arguments` | A |
| `HandleUrl` | `0x14030ea00` | `parser_handlers/functions/0x14030ea00.c` | `handle_url` | A |
| `HandlePreLaunch` | `0x14030e9c0` | `parser_handlers/functions/0x14030e9c0.c` | `handle_prelaunch` | A |
| `HandleSavedToSavedPicturesNotification` | `0x14030e9e0` | `parser_handlers/functions/0x14030e9e0.c` | `handle_saved_to_saved_pictures` | A |
| `HandleWebNotification` | `0x14030eb50` | `parser_handlers/functions/0x14030eb50.c` | `handle_web_notification` | A |
| `ParseWebNotificationActivationContext` | `0x14030fbf0` | `parser_handlers/functions/0x14030fbf0.c` | `parse_web_notification_activation_context` | A |
| `HandleWebNotificationsSettings` | `0x14030ec50` | `parser_handlers/functions/0x14030ec50.c` | `handle_web_notifications_settings` | A |
| `HandleDownloadNotification` | `0x14030e6a0` | `parser_handlers_lo/functions/0x14030e6a0.c` | `handle_download_notification` | A |
| `HandleDeleteBrowsingHistory` | `0x14030e680` | `parser_handlers_lo/functions/0x14030e680.c` | `handle_delete_browsing_history` | A |
| `HandleJumpListTopSite` | `0x14030e8a0` | `parser_handlers_lo/functions/0x14030e8a0.c` | `handle_jump_list_top_site` | A |
| `HandleJumpListWindow` | `0x14030e8c0` | `parser_handlers_lo/functions/0x14030e8c0.c` | `handle_jump_list_window` | A |
| `HandleLoadExtension` | `0x14030e8e0` | `parser_handlers_lo/functions/0x14030e8e0.c` | `handle_load_extension` | A |
| `HandleContentTile` | `0x14030e4a0` | `parser_handlers_lo/functions/0x14030e4a0.c` | `handle_content_tile` | A |
| `HandleEdpProxyPort` (`--devtools-server-port`) | `0x14030e6c0` | `parser_handlers_lo/functions/0x14030e6c0.c` | `handle_edp_proxy_port` | A |
| `HandleExternalUserInputId` | `0x14030e760` | `parser_handlers_lo/functions/0x14030e760.c` | `handle_external_user_input_id` | A (source literals resolved from `0x14091e548`, `0x14092056c`, `0x140920558`) |
| `HandleInPrivateArg` | `0x140104a20` | `parser_handlers_misc/functions/0x140104a20.c` | `handle_in_private_arg` | A |
| `HandleApplicationGuardFre` | `0x140104a10` | `parser_handlers_misc/functions/0x140104a10.c` | `handle_application_guard_fre` | A |
| `HandleVsDebug` | `0x140104a30` | `parser_handlers_misc/functions/0x140104a30.c` | `handle_vs_debug` | A |
| handler for `-pinnedSite` | `0x140051390` | REA `procedure_pseudo_code` (`ev_62b7cb33…`) | `handle_pinned_site` | A (3-byte `ret`; no-op) |
| `CreateSingleStringForRemainingArgs` | `0x14030e22c` | `parser_handlers_args/functions/0x14030e22c.c` | `create_single_string_for_remaining_args` | A |
| `ExtractSingleArgument` | `0x14030e354` | `parser_handlers_args/functions/0x14030e354.c` | `extract_single_argument` | A |

### Parser tables (dumped from the PE image)

Activation table at `0x140e3a1d0`, 17 entries of `0x70` bytes (inline
`wchar_t name[52]` + handler pointer at `+0x68`):

| # | Name | Handler |
|---|---|---|
| 0 | `-private` | `0x140104a20` (`flags \|= 1`) |
| 1 | `DownloadToastArg` | `0x14030e6a0` (`type = 5`) |
| 2 | `WebsiteNotificationsPermissionManagement` | `0x14030ec50` (`type = 4`) |
| 3 | `-ShowApplicationGuardFRE` | `0x140104a10` (`flags \|= 2`) |
| 4 | `-WebNotification` | `0x14030eb50` |
| 5 | `SavedToSavedPicturesToastArg` | `0x14030e9e0` (`type = 6`) |
| 6 | `-ExternalUserInputId` | `0x14030e760` |
| 7 | `-dbh` | `0x14030e680` (`type = 7`) |
| 8 | `/dbh` | `0x14030e680` (`type = 7`) |
| 9 | `-pinnedSite` | `0x140051390` (no-op) |
| 10 | `-contentTile` | `0x14030e4a0` |
| 11 | `-url` | `0x14030ea00` |
| 12 | `/VSDebugAttach` | `0x140104a30` (`flags \|= 4`) |
| 13 | `-prelaunch` | `0x14030e9c0` (`type = 8`) |
| 14 | `--devtools-server-port` | `0x14030e6c0` |
| 15 | `-jumpList` | `0x14030e8c0` (`type = 9`) |
| 16 | `-topSite` | `0x14030e8a0` (`type = 10`) |

Command-line table at `0x140e6da70`, 4 entries:

| # | Name | Handler |
|---|---|---|
| 0 | `--devtools-server-port` | `0x14030e6c0` |
| 1 | `--url` | `0x14030ea00` |
| 2 | `--private` | `0x140104a20` |
| 3 | `--load-extension` | `0x14030e8e0` |

### Recovered `ActivationParseResults` layout (0x70 bytes)

`+0x20` type (DWORD), `+0x24` flags (DWORD; byte `+0x24` low bits: 1 InPrivate,
2 ApplicationGuardFRE, 4 VSDebug), `+0x28` `NotificationActivationContext*`,
`+0x30` URLs vector, `+0x38` extensions vector, `+0x40` external user input GUID,
`+0x50` external user input source string, `+0x58` notification-statics payload,
`+0x60` devtools server port string, `+0x68` tile pin source string.

`ParserState` layout: `+0x00` mode, `+0x04` external-user-input-id-valid flag,
`+0x08` argv, `+0x10` results, `+0x18` index, `+0x1c` argc.

### Loop semantics (from `0x14002d3c0` disassembly + cold blocks)

* Mode 0 (Activation): consult `WebRuntime.WebNotificationStatics` with the full
  activation string first; on hit set `type = 3` (if still 0), store the looked-up
  object, skip token parsing, still apply the default-URL fallback.
* Tokenise with `CommandLineToArgvW`. Match tokens case-insensitively against the
  mode's table; increment index, call handler.
* Unmatched token, mode 1: if it does not start with `-` (empty token also
  qualifies because the first WCHAR is NUL), call `HandleUrl` (append the single
  token); otherwise skip it.
* Unmatched token, mode 0: if `state+4` is set (`-ExternalUserInputId` succeeded),
  skip it; otherwise join all remaining tokens with single spaces, append as one
  URL and stop.
* If no URL was appended: append `about:demo` when `RetailInfoWrapper::IsDemoModeEnabled()`
  (call `0x14010733c`) is true, else append the empty string.

## 2. Protocol activation parser

| Function | Address | Evidence file | Reconstruction | Confidence |
|---|---|---|---|---|
| `ActivationArgsParser::ParseProtocolArgs` | `0x14000a258` (cold blocks `0x1401dc090..0x1401dc33b`) | `activation/functions/0x14000a258.c` | `lib/protocol_args.cpp:parse_protocol_args` | A |
| `ActivationArgsParser::ParseLaunchFlags` | `0x14000a778` | `activation/functions/0x14000a778.c` | `parse_launch_flags` | A |
| `ActivationArgsParser::IsLibraryRedirectionUrl` | `0x14000ab78` | `activation/functions/0x14000ab78.c` | `is_library_redirection_url` | A |
| `ActivationArgsParser::GetValidNavigationTarget` | `0x14000acd8` | `activation/functions/0x14000acd8.c` | `get_valid_navigation_target` | A |
| `ActivationArgsParser::ParsePartnerCampaignInfoFromUriIfAny` | `0x14030fa80` | `parser_handlers/functions/0x14030fa80.c` | `parse_partner_campaign_info_from_uri_if_any` | A |
| `ActivationArgsParser::ParseBookRelatedProtocolArgs` | `0x14030ec64` | `protocolargs/functions/0x14030ec64.c` | `parse_book_related_protocol_args` | A |
| `ActivationArgsParser::ParseOtherPathProtocolArgs` | `0x14030f5c4` | `protocolargs/functions/0x14030f5c4.c` | `parse_other_path_protocol_args` | A |
| `ProtocolActivationArgs::ProtocolActivationArgs` | `0x14000b43c` | `activation/functions/0x14000b43c.c` | default `ProtocolActivationArgs` | A |
| `IsDeviceFamily` | `0x1408ee6bc` | `urlkiosk/functions/0x1408ee6bc.c` | `lib/policy.cpp:is_device_family` | A |

Recovered `ProtocolActivationArgs` layout (0x98 bytes): `+0x20` kind (0 none,
1 URL, 2 library, 3 frame recovery), `+0x24` taskbarPin bool, `+0x25`
isMicrosoftEdgeScheme bool, `+0x28` isCallerDifferentFromPackage, `+0x30` caller
PFN, `+0x38` UserId, `+0x40` UserName, `+0x48` UserAuthenticationProvider,
`+0x50` CorrelationVector, `+0x58` URL, `+0x60` launchContext1, `+0x68`
launchContext2, `+0x70` launchContextFlags (1 = launchContext1, 2 = msedge1),
`+0x74` correlationId GUID, `+0x84` frameRecoveryId GUID.

Key literals resolved from the image: `microsoft-edge` (`0x140916b28`), `books`
(`0x140a5f740`/`0x140a7180e`), `ms-xbl-3d8b930f` (`0x140a718b8`), `restricted-`
(`0x140a71768`), `http` (`0x140a71840`), `https` (`0x140a71830`), query names
`taskbarPin`, `url`, `launchContext1`, `launchContext2`, `frameRecoveryId`,
`correlationId`, `msedge1`, `msedge2`, `Microsoft.WindowsStore_8wekyb3d8bbwe`.

Xbox `ms-xbl-3d8b930f` cold block (`0x1401dc090`): requires
`AbsoluteUri.size() > 18` (`cmp $0x12`), strips 18 characters, requires
`sub.size() > 11` (`cmp 0xb`) and `_wcsnicmp(sub, L"restricted-", 11) == 0`,
strips `restricted-`, splits at the first `/`, requires `schemePart` to equal
`http` or `https` (case-insensitive) and non-empty `hostPart`, then builds
`schemePart + "://" + hostPart`.

`ParseLaunchFlags` field order: `taskbarPin` (bool), `url` (validated navigation
target, `kind = 1`, then `Uri(url)` + `IsLibraryRedirectionUrl` -> `kind = 2`),
`launchContext1` (`flags = 1`), `launchContext2`, `frameRecoveryId` (valid
`IIDFromString` -> `kind = 3`).

## 3. URL classification and service-tab endpoints

Original source: `d:\os\src\shellcommon\inetcore\spartan\lib\urlutils\urlutils.cpp`

| Function | Address | Evidence file | Reconstruction | Confidence |
|---|---|---|---|---|
| `UrlUtils::GetUrlKind` | `0x1408eea64` | `urlkiosk/functions/0x1408eea64.c` | `lib/url_utils.cpp:get_url_kind` | A |
| `IsAboutApplicationGuard` | `0x1408ef0a0` | `urlutils/functions/0x1408ef0a0.c` | `urlutils::is_about_application_guard` | A |
| `IsAboutCompass` | `0x1408ef0fc` | `urlutils/functions/0x1408ef0fc.c` | `urlutils::is_about_compass` | A |
| `IsAboutCompat` | `0x1408ef180` | `urlutils/functions/0x1408ef180.c` | `urlutils::is_about_compat` | A |
| `IsAboutConfig` | `0x1408ef1c4` | `urlutils/functions/0x1408ef1c4.c` | `urlutils::is_about_config` | A |
| `IsAboutFlags` | `0x1408ef208` | `urlutils/functions/0x1408ef208.c` | `urlutils::is_about_flags` | A |
| `IsAboutMMX` | `0x1408ef24c` | `urlutils/functions/0x1408ef24c.c` | `urlutils::is_about_mmx` | A |
| `IsAboutOfflineTabs` | `0x1408ef2d0` | `urlutils/functions/0x1408ef2d0.c` | `urlutils::is_about_offline_tabs` | A |
| `IsAboutStart` | `0x1408ef32c` | `urlutils/functions/0x1408ef32c.c` | `urlutils::is_about_start` | A |
| `IsAboutTabs` | `0x1408ef3b0` | `urlutils/functions/0x1408ef3b0.c` | `urlutils::is_about_tabs` | A |
| `IsStartFresh` | `0x1408ef434` | `urlutils/functions/0x1408ef434.c` | `urlutils::is_start_fresh` | A |
| `StringEndsWith` | `0x1408ef4f0` | `urlutils/functions/0x1408ef4f0.c` | `urlutils::string_ends_with` | A |
| `ValidateUrlAsServiceTabEndpoint` | `0x1408ef554` | `urlutils/functions/0x1408ef554.c` | `validate_url_as_service_tab_endpoint` | A/B (`IUri` modelled) |
| `GetIsInAllowedDomainList` | `0x1408ee8bc` | `urlkiosk/functions/0x1408ee8bc.c` | `is_in_allowed_domain_list` | A/B (`IUri::GetDomain` modelled) |
| `InitializeNewTabPageServiceTabSettings` | `0x1408eec84` | `urlutils/functions/0x1408eec84.c` | `initialize_service_tab_settings` | A/B (SPGet* injected) |
| `InitializeNewTabPageServiceTabSettingsHelper` | `0x1408eecc4` | `urlutils/functions/0x1408eecc4.c` | `default_service_tab_settings` + `initialize_service_tab_settings` | A |
| `GetAndValidateServiceTabEndpoint` | `0x1408ee76c` | `urlutils/functions/0x1408ee76c.c` | `initialize_service_tab_settings` | A |
| `GetAndValidateFallbackHiveEndpoint` | `0x1408ee6dc` | `urlutils/functions/0x1408ee6dc.c` | `initialize_service_tab_settings` | A |

Resolved `IsAbout*` literals (VA -> UTF-16 string):

* `0x140a610f0` `about:applicationguard`, `0x140a60c80` `/assets/ApplicationGuard/LearnMore.html`
* `0x140a61060` `about:compass`
* `0x140a610d0` `about:compat`, `0x140a60900` `res://edgehtml.dll/compat.htm`
* `0x140a610b0` `about:config`, `0x140a60940` `res://edgehtml.dll/flags.htm`
* `0x140a60548` `about:flags`, `0x140a60940` `res://edgehtml.dll/flags.htm`
* `0x140a60560` `about:mmx`
* `0x140a605d8` `about:offlinetabs`, `0x140a608b0` `/assets/OfflineTabs/OfflineTabs.html`
* `0x140a60600` `about:start`
* `0x140a605c0` `about:tabs`
* `0x140a60c30` `/assets/errorpages/startfresh.html`
* `0x140a60cd0` `ms-appx-web://microsoft.microsoftedge` (37 chars)

`GetUrlKind` mapping (exact order): `about:blank` 1, tabs 2, offline tabs
`0x10000`, start 4, mmx `0x80000`, compass `0x20000`, `about:inprivate` 8,
`about:demo` 16, `about:home` 32, flags 64, config 128, startfresh 512, compat
256, applicationguard 2048, prefix `ms-appx-web://microsoft.microsoftedge/assets/errorpages/`
4096, prefix `ms-browser-extension://` `0x2000`, prefix `read:` `0x4000`, prefix
`file://` `0x8000`, prefix `about:newsfeed` `0x40000`, otherwise 0. `about:tabs`/
`start`/`mmx`/`compass` also match when the URL starts with the corresponding
configured service-tab endpoint (case-insensitive, length = endpoint length).

Allowed domain list (`off_140A60DE0`, 11 entries): `bing.com`, `msn.cn`,
`msn.com`, `appstestwebsite.azurewebsites.net`, `bing-exp.com`,
`working-bing-int.com`, `staging-bing-int.com`, `bing-int.com`, `msn-int.com`,
`microsoft.com`, `passcraperhost.corp.microsoft.com`. `GetIsInAllowedDomainList`
compares `IUri::GetDomain` (vtable slot 10, offset `+0x50` = 80), then compares
against `AllowedTestDomain` when non-empty.

Defaults (`0x1408eecc4`), locale `LocaleNameToLCID(L"!x-sys-default-locale") == 2052`:

| Setting | zh-CN (2052) | other |
|---|---|---|
| NewTabPageUrl | `https://www.msn.cn/spartan/ntp` | `https://www.msn.com/spartan/ntp` |
| StartPageUrl | `https://www.msn.cn/spartan/dhp` | `https://www.msn.com/spartan/dhp` |
| MMXPageUrl | `https://www.msn.com/spartan/mmx` | same |
| CompassPageUrl | `https://www.msn.cn/compass/ntp` | `https://www.msn.com/spartan/ntp` |
| AllowedTestDomain | `""` | `""` |

`ValidateUrlAsServiceTabEndpoint`: `CreateUri(url, 0x100)`, scheme enum `== 2 ||
== 11` (http/https as reported by `IUri::GetScheme`), `IUri::GetHostType != 0`,
domain in allowed list.

## 4. Kiosk / InPrivate / HVSI / string helpers

| Function | Address | Evidence file | Reconstruction | Confidence |
|---|---|---|---|---|
| `Kiosk::GetKioskMode` | `0x1400104a4` | `kiosk/functions/0x1400104a4.c` | `KioskPolicy::mode` | A/B (AssignedAccessSettings modelled) |
| `Kiosk::InitializeKioskModePolicy` | `0x1400e28e0` | `kiosk_impl/functions/0x1400e28e0.c` | `KioskPolicy` constructor | A/B |
| `wil::init_once_nothrow<lambda_e403…>` (RunAsIfKioskModeSet) | `0x1400deaac` | `kiosk_impl/functions/0x1400deaac.c` | `KioskPolicyInputs::run_as_if_kiosk_mode_set` | A |
| `Kiosk::RunningInPrivateKiosk` | `0x1400dea18` | `kiosk_impl/functions/0x1400dea18.c` | `KioskPolicy::running_in_private_kiosk` | A |
| `Kiosk::RunningKioskAboveLockscreen` | `0x1408ee0cc` | `urlkiosk/functions/0x1408ee0cc.c` | `KioskPolicy::running_above_lockscreen` | A |
| `InPrivate::InPrivateBrowsingAllowed` | `0x1408ee350` | `urlkiosk/functions/0x1408ee350.c` | `InPrivatePolicy::allowed` | A/B (policy inputs injected) |
| `InPrivate::FamilySafetyAllowsInPrivate` | `0x1408ee28c` | `urlkiosk/functions/0x1408ee28c.c` | `family_safety_allows_in_private` | A/B (registry injected) |
| `InPrivate::BuildActivityReportKeyPath` | `0x1408ee0e4` | `urlkiosk/functions/0x1408ee0e4.c` | `build_activity_report_key_path` | A |
| `HVSI::RunningInHvsiContainer` | `0x1408ee04c` | `urlkiosk/functions/0x1408ee04c.c` | `running_in_hvsi_container` | A |
| `HVSI::RunningOnHostInHvsiStandaloneMode` | `0x1408ee074` | `urlkiosk/functions/0x1408ee074.c` | `running_on_host_in_hvsi_standalone_mode` | A |
| `Spartan::Util::String::TrimString` | `0x1408eddac` | `urlutils/functions/0x1408eddac.c` | `trim_string` | A (trim set at `0x140a89bc0`: `\t \u00A0\u3000\uFEFF`) |
| `IsQueryEmpty` | `0x1408ee3cc` | `urlkiosk/functions/0x1408ee3cc.c` | `is_query_empty` | A |
| `GetCachedVariantState<Feature_Prelaunch>` | `0x14002e314` | `parseargs/functions/0x14002e314.c` | not reconstructed (Wil feature staging glue) | C |

Kiosk mode computation (`0x1400e28e0`): query
`Windows.System.UserProfile.AssignedAccessSettings` via
`RoGetActivationFactory`; if the per-user object exists and its first boolean
(vtable `+0x30`) is true, read a second boolean (vtable `+0x38`) and
`SPGetValue(ConfigureKioskMode)`; result is `1 + (configure == 1)` when the second
boolean is true, `3` when it is false and `configure == 1`, else `0`. A separate
init-once reads `KioskMode_RunAsIfKioskModeSet` into `dword_140E7A20C` with
`byte_140E7B054` as the "override present" flag. `GetKioskMode` returns the
override when present, else `dword_140E7A208`. `RunningInPrivateKiosk` is
`(mode - 1) <= 2`; `RunningKioskAboveLockscreen` is `(mode - 1) <= 1`.

InPrivate logic (`0x1408ee350`): if the policy is not enabled, or the policy
value is true, `allowed = FamilySafetyAllowsInPrivate()`; if the policy is enabled
and false, `allowed = false`; `RunningInPrivateKiosk()` forces `allowed = true`.
Result cached as `2 - allowed` (`1` = allowed).

## 5. Reader themes

| Function | Address | Evidence file | Reconstruction | Confidence |
|---|---|---|---|---|
| `ReaderThemeUtils::ThemeToResourceString` | `0x1402bfa54` | `theme/functions/0x1402bfa54.c` | `lib/reader_theme.cpp:theme_to_resource_keys` / `theme_to_resource_string` | A |
| `ThemeDataTemplateSelector::SelectTemplateCore` dtors | `0x1402bf907..` | `theme/functions/0x1402bf907.c` … | not reconstructed (XAML template selection glue) | C |

Theme values 1..4 use `LayoutCustomizationPanel_*Theme` (Light, Sepia, Gray,
Dark); values 5..22 use `LearningToolsPanel_*Theme`: Green, Blue, Yellow, Rose,
Apricot, Lightorange, Lightyellow, Lime, Lightgreen, Lightteal, Turquoise, Teal,
Skyblue, Lightblue, Lavender, Orchid, Pink, Carnation. Each theme maps to the
resource keys `<panel>/[using:Windows.UI.Xaml.Controls]ToolTipService/ToolTip`
and `<panel>/[using:Windows.UI.Xaml.Automation]AutomationProperties/Name`. The
original fetches ToolTip first and Name second and returns `{Name, ToolTip}`.
Values outside 1..22 hit `wil::details::in1diag3::_FailFast_Unexpected`
(`readerthemeutils.cpp:108`); the reconstruction throws `std::logic_error`.

## 6. Observed but not reconstructed (C)

* `SpartanXAML::ActivationHelper::HandleOnProtocolActivatedInternal`
  (`0x14000afdc`, `activation/functions/0x14000afdc.c`): telemetry calls
  (`EdgeActivatedWithCustomProtocol`, `OnProtocolActivated`,
  `OnAboutCompassProtocolActivated` when `GetUrlKind(url) == 0x20000`), view
  selection via `ActivationViewSwitcherWrapper`/`GetBestEffortViewIdForActivation`,
  `PendingProtocolActivation` tracking, `SetProtocolLibraryActivationArgsHandler`,
  fallback to `about:home` when `results+0x28 != 0` else `about:blank`, and
  `OpenNewWindowHandler` / `SecondaryLaunchWithNoUrl` dispatch. Depends on the
  XAML view manager and is left as documented behaviour.
* `ActivationManager::SetAppPreviousExecutionState` (`0x14002e61c`),
  `ActivationManager::SetupFrameThread` (`0x14002e744`),
  `MainPage::PostLaunchInit` (`0x140010594`), `FrameTelemetry::WindowOpened`
  (`0x140010284`) — WinRT/XAML runtime orchestration.
* Wil feature staging helpers (`GetCachedFeatureEnabledState` `0x1408ee7a0`,
  `GetCurrentFeatureEnabledState` `0x1408ee85c`) — Windows Velocity glue.

## 7. Unknowns / limitations

* `WebRuntime.WebNotificationStatics` instance method names were not recovered
  from `eModel.dll`; the reconstruction models the two observed calls (a boolean
  membership check on the activation string followed by a lookup) as
  `NotificationActivationRegistry::try_lookup`. The key is the full activation
  string (`a1`).
* `IUri::GetDomain` is approximated with a public-suffix heuristic (common
  two-label ccTLD suffixes); Windows urlmon uses its own suffix table.
* `Windows.Foundation.Uri` canonicalisation is approximated; the properties used
  by the recovered functions are implemented and tested.
* Registry/policy reads (`SPGetValue`, `SPGetStringAlloc`, `SPGetInHiveValue`,
  `SPIsPolicyEnabledValue`, `SPGetBOOL`, `RegOpenKeyExW`/`RegQueryValueExW`) are
  injected through interfaces rather than calling Windows APIs.
* The target binaries cannot be executed on this Linux host; all behaviour is
  derived from static analysis (IDA/Hex-Rays) and disassembly.

## 8. REA evidence IDs (this session)

| Operation | Evidence ID |
|---|---|
| `open_binary` MicrosoftEdge.exe (ida) | — (session target) |
| `search_procedures` `ActivationArgsParser` | `ev_29e67e245e276d81f102a31b997007faae760d5cccf69e44fc67d113842b94d6` |
| `search_procedures` handler/helper regex | `ev_4f5fe7e60be016ed25bf3a79ec0212c32135eb6fb94a8cc610a96c73260a236e` |
| `xrefs` `0x14002d3c0` (ParseArguments callers) | `ev_4e9ea461b45334b2b4bd329f36c0febd0e7b387a32ee5ea3ab2861a275f4129f` |
| `decompile_all` `urlutils` | `ev_97ef4741b0b9f636e1890ef4e5437f5f3d98b79e98ed8550cdd1cfe2d4adf896` |
| `decompile_all` `parser_handlers` (+resume) | `ev_6838824961d6a8f230c0b205d8e936068d4b8f13f7d4f7a9e2905f8666026f19`, `ev_0d059732dd457a0dd5234b7c43d0b369d55b00dfd77604bba0c0ae2f5dbec690` |
| `decompile_all` `parser_handlers_lo` | `ev_d2650b060ca12ddb113f7fe67e7ef271925d98e4c5408613e2d8e9d69dbb24d1` |
| `decompile_all` `parser_handlers_misc` | `ev_3b81109e45be22b730dab57e23a70ed5c8076b7e10c04695194d0c659d3d0eb9` |
| `decompile_all` `kiosk_impl` (+resume) | `ev_38428bd65193f8a1656008e6e2ada5645574654f74abcd74d08d9de36be32a23`, `ev_76123a9966bee28a570ff8b9e03dec8514bc007de168ffa90cc82aae46810d18` |
| `decompile_all` `parser_handlers_args` | `ev_c4e95f4b345314672129260486583c4692b08757516c51b0805b791dd4243979` |
| `decompile_all` `activation_args` | `ev_6aac884053bd785dc59847d7d73c1fc03cb545f2259fd32d6bba4e401f766240` |
| `decompile_all` `activation_args_cli` | `ev_2e6bbe3336727e3c794e6b9663175be53af80d67c5957778bb617b7de966f334` |
| `procedure_pseudo_code` `0x140051390` (`-pinnedSite`) | `ev_62b7cb338cf8cba003ff002d0031fa0cce72f17cdf80dc9fecc86371fe8c3750` |
| `xrefs` `0x140a73168` (`restricted-`) | `ev_8cbbbec57e2f91fe626d29a15e45af8a49a3695e529c9214b2950e73726b7869` |
