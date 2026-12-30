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

## Subsystem ledger (module status)

Strict labels for every module in `MSEdge+/`. Headers carry the status of the
implementation they declare.

* **RE-VERIFIED** - reconstructed from IDA dumps; every listed routine is cited by
  VA (plus offsets/cold blocks/tables where relevant) in the numbered sections.
* **PARTIAL** - hybrid. The DLL-derived functions are listed explicitly; everything
  else is portable C++17.
* **SPEC-ONLY** - our own implementation with zero EdgeHTML DLL evidence. It may
  follow the HTML/CSS/URL specifications or use Linux backends, but it is not
  claimed to match EdgeHTML internals.

| Module | Status | Basis |
|---|---|---|
| `lib/activation_args.cpp` | RE-VERIFIED | §1: activation-argument parser, CLI parser and all `Handle*` handlers, each with a VA. |
| `lib/protocol_args.cpp` | RE-VERIFIED | §2: `ParseProtocolArgs` (`0x14000a258` + cold blocks), `ParseLaunchFlags`, book/path protocol arguments. |
| `lib/url_utils.cpp` | RE-VERIFIED | §3: `UrlUtils` classification and service-tab endpoints with VAs. |
| `lib/reader_theme.cpp` | RE-VERIFIED | §5: `ReaderThemeUtils::ThemeToResourceString` (`0x1402bfa54`) and theme keys. |
| `lib/color_value.cpp`, `lib/color_tables.cpp` | RE-VERIFIED | §9.1: 19 `CColorValue` routines with VAs; CSS and system colour tables extracted verbatim. |
| `lib/html_tokenizer.cpp` | RE-VERIFIED | §9.2: every tokenizer state handler with a VA. |
| `lib/markup_version.cpp` | RE-VERIFIED | §33: `CMarkupVersion` standards/almost-standards predicates (`0x1804D7E20`, `0x1804D7D98`), quirky PUBLIC-ID equality list and 54-entry prefix table from `off_1812B43E8` (`0x18041C460`), IBM system ID. |
| `lib/css_tokenizer.cpp` | RE-VERIFIED | §9.3: CSS tokenizer and token type mapping with VAs. |
| `lib/types.cpp` | PARTIAL | DLL: `StartsWithCaseInsensitive` (`0x14000adb0`), `EqualsCaseInsensitive` (`0x14000ac24`), §1. Rest: portable string helpers. |
| `lib/policy.cpp` | PARTIAL | DLL: `Kiosk::GetKioskMode` (`0x1400104a4`), `InitializeKioskModePolicy` (`0x1400e28e0`) and the §4 helpers; EdgeIso attribute IDs/widths/flag mapping (§12). Modelled: assigned-access settings and policy inputs. |
| `include/edgehtml/edgeiso_policy.h` | PARTIAL | §12: process-attribute IDs, widths and flag-to-payload mapping taken from `edgeIso.dll`; attribute meanings and Linux application are not reproduced. |
| `lib/uri.cpp` | PARTIAL | DLL: `CoInternetCombineIUriNoCache` (`0x18000c2e0`), `PrivateCoInternetCombineIUri` (`0x180010330`) and scheme records, §10. Rest: portable URL parsing (not the full COM `IUri` contract). |
| `lib/net.cpp` | PARTIAL | DLL: urlmon `CheckBinaryImageHeaders` (`0x180018fc8`), `CheckBinaryHeaders` (`0x1800191b0`), `SampleData` (`0x1800189c0`), `FindMimeFromData` (`0x180017920`) and iertutil scheme/FastMime tables, §10. Rest: libcurl HTTP(S)/TLS/redirects. |
| `lib/image.cpp` | PARTIAL | DLL: WIC BMP `ReadBitmapHeaders`/`FixupHeaders`/`ConvertRLEto32RGBA`, GIF `Expand`, ICO `HrReadHeader`/`CheckAndFixIconDesc`/`CheckPngIcon`/`DecodeDib`/`HrPrepareIcon`, §10. Rest: libpng/libjpeg/libwebp pixel decoding and portable budgets. |
| `lib/font.cpp` | PARTIAL | DLL: `CDXRenderTarget::SnapGlyphRunBaseline` (`0x1800626a0`) identity-transform case, §13. Rest: portable 5x7 bitmap font and metrics. |
| `lib/system_fonts.cpp` | SPEC-ONLY | Linux Fontconfig/HarfBuzz/FreeType backends; §13 states no DirectWrite or Uniscribe internals were reconstructed. |
| `lib/command_line.cpp` | SPEC-ONLY | CLI glue; no EdgeHTML function is mapped to it in this ledger. |
| `lib/css_parser.cpp` | PARTIAL | DLL: attribute-selector value grammar and absence of Selectors 4 case flags from `HandleAttributeSelector` (`0x180437890`, §34); `:nth-*()` grammar from `CNthSelectorPart::LoadParam` (`0x1804695C0`, §35); property-name and `!important` rules from `ParseOneDeclaration`/`ParseOneValueCore` (`0x18036D7A0`/`0x18036E0F0`, §36); `:lang()` duplicate/list rules from `HandleLangPseudoSelector` (`0x1804F39E8`, §41); single-simple-selector `:not()` grammar from `HandlePseudoSelector` (`0x18034E2F0`, §65); `:hover`/`:active`/`:checked`-only rule after pseudo-elements from `HandleSimpleSelectorSequenceAfterPseudoElement` (`0x1804E05B0`, §42); `@keyframes` selector lists from `ParseKeyframeSelector` (`0x18041BDD0`, §43); pseudo-name set from `AddPseudoFromPartMap` (`0x18034E950`, §44); `:read-write`/`:read-only` matching from `CWritableSelectorPart` (`0x18084E30C`, §46) with the eligibility mask from `IsReadOnlyEligible`/`IsTextAndNotHiddenInternal`/`IsDateTimeControl` (`0x180087554`/`0x1800897D0`/`0x180089410`, §78); `:required`/`:optional` matching from `CSite::MatchRequiredOrOptionalSelector` (`0x1808C6030`, §48); `:valid`/`:invalid` candidate and value-missing rules from `CSite::DoValidation` (`0x180086D18`, §49; custom validity §96) and the `pattern` constraint (§72) including its multiple-value split from `ValidatePatternConstraint` (`0x180085E40`, §73) and URL type mismatch from `ValidateTypeConstraint` (`0x1802E08A0`, §75); value extraction and minlength from `GetValueForValidation`/`GetMinLength` (`0x180085F00`/`0x180BC1D80`, §50) and named-radio group checking via `TraverseGroup` (`0x180BC6830`, §79); numeric min/max/step constraints from `ValidateNumericConstraints` (`0x1800D2900`, §51); email type mismatch from `ValidateEmail` (`0x1802E099C`, §52); `contenteditable` inheritance from `ContentEditabilityFromAttribute` (`0x180476AD4`, §53); type-selector namespace resolution from `HandleNamespaceAndElementName`/`LookupNamespaceAtomAndURI` (`0x1803700D0`/`0x180843E80`, §69); namespace-context lookup from `FindNamespaceFromPrefix` (`0x18084FD1C`, §70). Rest: portable selector/declaration/stylesheet parser layered on the RE-VERIFIED tokenizer (§9.4). |
| `lib/dom.cpp` | PARTIAL | DLL: namespace-aware attribute name matching from `GetAttributeNode`/`GetAttributeNodeNSLegacy` (`0x1800D9554`/`0x1800D95E0`, §45); comment-skipping `textContent` from `GetTextContent` (`0x180140800`, §57) and the non-empty-only setter from `SetTextContent` (`0x180115CB0`, §58); mutation-record queueing from `CDOMNode::IsObservingMutations`/`QueueMutationRecord` called by `ie9_removeAttributeNSInternal` (`0x180047268`, §95). Rest: portable DOM per the HTML specification (§9.5). |
| `lib/html_parser.cpp` | PARTIAL | DLL: DOCTYPE classification from §33 (`CMarkupVersion` predicates at `0x1804D7E20`/`0x1804D7D98`, quirky IDs from `0x18041C460`); `<a>`/`<form>` start-tag rules from `StartAnchor`/`HandleStartForm` (`0x18018E610`/`0x18018AE60`, §37); adoption-agency inner-loop cap and foster decision from `AdoptionAgencyAlgorithm` (`0x18018E770`, §38); end-tag paths for `</br>`/`</body>`/`</html>` (`0x18031EF60`/`0x1804C66A0`/`0x18031CA90`, §39); form end-tag pop rule from `EndFormToken` (`0x18018EF50`, §60) and its template-branch parse error (§71); character-token NUL error from `HandleCharacterToken` (`0x1804FB550`, §77); duplicate `html`/`body` merge errors and the nested `button` error from `MergeAttrsForHtml`/`MergeAttrsForBody`/`StartButton` (`0x180C45650`/`0x180C45590`/`0x180246EE0`, §76); out-of-scope error from `CloseUpToTargetWithScope` (`0x1804C13D0`, §62). Rest: portable HTML5 tree constructor (§9.5). |
| `lib/style.cpp` | PARTIAL | DLL: `var()` deferred-validation rule and custom-property registration from `ParseOneValueCore`/`ParseOneDeclaration` (`0x18036E0F0`/`0x18036D7A0`, §40); CSS-wide keyword recognition from `ParseValueFromCharactersNative` (`0x18036BBA0`, §59); legacy comma-only color function grammar from `TryConsumeColorFunction` (`0x18036A3F0`, §66). Rest: portable cascade (§9.6); consumes `CColorValue`, which is RE-VERIFIED. |
| `lib/layout.cpp` | PARTIAL | DLL: quirks-mode body min-height from `ApplyQuirksBodyMinHeightSizing` (`0x1802E76D8`, §54). Rest: portable block/inline/table/flex/positioning layout (§9.7). |
| `lib/render.cpp` | SPEC-ONLY | Portable software rasterizer, PNG/PPM writers (§9.8). |
| `lib/page.cpp` | SPEC-ONLY | Portable document pipeline (parse -> style -> layout -> paint). |
| `lib/form.cpp` | SPEC-ONLY | Portable form submission and encodings (§20, §28). |
| `lib/csp.cpp` | PARTIAL | DLL: host-source accept/reject rules and the port wildcard from `TryAsHostSource` (`0x180058080`, §55, §56). Rest: portable CSP parser/enforcer (§30, §32). |
| `lib/content_process.cpp`, `lib/sandbox_wire.cpp` | SPEC-ONLY | Linux sandbox broker and wire protocol (§12, §15); Bubblewrap/seccomp design choices, not AppContainer emulation. |
| `lib/browser_tab.cpp`, `lib/browser_worker.cpp` | SPEC-ONLY | Portable tab/worker host (§11, §15). |
| `lib/page_script.cpp`, `lib/local_page_script.cpp`, `lib/js_runtime.cpp` | SPEC-ONLY | ChakraCore JsRT bindings and MSEdge+ script policy (§11); no EdgeHTML script-engine internals reconstructed. |
| `tools/browser_window.cpp` | SPEC-ONLY | GTK 3/Cairo presentation layer (§11); no XAML/WinRT hosting reproduced. |
| `tools/edgehtml_recon.cpp` | SPEC-ONLY | CLI diagnostics for the portable engine. |
| `tools/sandbox_content.cpp`, `tools/sandbox_script_runtime.cpp` | SPEC-ONLY | Linux content helpers and seccomp policy (§12). |

### Saved analysis databases

Built once with headless IDA Pro 9.5 (`idat -A`) at low priority and kept outside
the application tree in `../source-material/ida/work/`:

| Database | Size | Companion text indexes |
|---|---|---|
| `edgeiso.i64` | 12.6 MB | `.functions.txt`, `.strings.txt`, `.exports.txt` |
| `urlmon.i64` | 33.2 MB | `.functions.txt`, `.strings.txt`, `.exports.txt` |
| `iertutil.i64` | 34.4 MB | `.functions.txt`, `.strings.txt`, `.exports.txt` |
| `edgehtml.i64` | 563.5 MB | `.functions.txt`, `.strings.txt`, `.exports.txt`, `.names.txt`, `.enums.txt` (rebuilt 2026-12-20 twice; the second rebuild after a truncated repack left the file unopenable, verified with 9 segments / 100502 functions) |

Future RE opens these databases instead of re-analyzing a DLL. The export script is
`../source-material/ida/export_database.py`; the build driver is
`../source-material/ida/build_databases.sh`.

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

## 9. EdgeHTML engine (`edgehtml.dll` 11.00.17763.9623)

Target: `../source-material/edgehtml/edgehtml.dll`, PE32+ x86-64, image base
`0x180000000`, 26,809,856 bytes, SHA-256
`47ffe4f7c275012fac148b1d83ba41c0a6a9861a54cc0631df0ac71fe5617a98`, file version
`11.00.17763.9623` (Windows 10 1809). Source module names recovered from the PDB
stream include `colorval.obj`, `html5tokenizer.obj`, `html5parser.obj`,
`html5treeconstructor.obj`, `cssparser.obj` and `css3calc.obj`. Addresses below are
virtual addresses in `edgehtml.dll`.

### 9.1 Colour value subsystem (`CColorValue`)

| Function | Address | Reconstruction |
|---|---|---|
| `CColorValue::FromHtmlString` | `0x18043d9a0` | `CColorValue::from_html_string` |
| `CColorValue::HexColor` | `0x18043dae0` | `CColorValue::hex_color` |
| `CColorValue::NameColor` | `0x180440548` | `CColorValue::name_color` |
| `CompareColorValuePairsByName` | `0x180515e40` | `compare_color_name` (binary search) |
| `CColorValue::FindByIndex` | `0x1801cc244` | `css_color_entry_by_index` / `system_color_entry_by_index` |
| `CColorValue::IsValid` | `0x1802e57b8` | `CColorValue::is_valid` |
| `CColorValue::IsDefined` | `0x18035db50` | `CColorValue::is_defined` |
| `CColorValue::IsUnsetColor` | `0x1807a8588` | `CColorValue::is_unset_color` |
| `CColorValue::HasDirectColorRef` | `0x180429b88` | `CColorValue::has_direct_color_ref` |
| `CColorValue::GetPureColorRef` | `0x180428f20` | `CColorValue::get_pure_color_ref` |
| `CColorValue::GetColorRef` | `0x1804289a4` | `CColorValue::get_color_ref` |
| `CColorValue::GetAlpha` | `0x18042a4a0` | `CColorValue::get_alpha` |
| `CColorValue::GetColorChannels` | `0x180428e30` | `CColorValue::get_color_channels` |
| `CColorValue::GetHexColorLength` | `0x1801caee4` | `CColorValue::get_hex_color_length` |
| `CColorValue::GetStringFormat` | `0x1801cae60` | `CColorValue::get_string_format` |
| `CColorValue::FormatBuffer` | `0x1801cac00` | `CColorValue::format_buffer` / `format` |
| `CColorValue::GetHSLFromRGB` | `0x1801cc260` | `CColorValue::get_hsl_from_rgb` |
| `CColorValue::CompositeSourceOver` | `0x1802f7aa4` | `CColorValue::composite_source_over` |
| `GetColorValueFromString` | `0x1807f51a0` | `get_color_value_from_string` |

Tables extracted verbatim from the image:

* `g_CssColorTable`: 148 entries (name, length, `0x00BBGGRR` colour, table index),
  including `rebeccapurple` (index 119, `0x993366`) and `-ms-hotlight`
  (index 0, `0x00001A`).
* `g_SystemColorTable`: 29 entries (name, length, `GetSysColor` index, table index).

Value layout (`8` bytes): DWORD BGR colour at `+0`, type byte at `+3`, float alpha
at `+4`. Types 0..20 and 255 match the original enum (`Direct`, `Rgba`, `Hex1..6`,
`Transparent`, `Invert`, `CurrentColor`, `CssNamed`, `SystemNamed`, `SystemIndex`,
`Unset`, `Reserved15`, `Rgb`, `RgbaExplicit`, `Hsl`, `Hsla`,
`TransparentExplicit`, `Invalid`). `ParsingFlags` bits: `AllowInvert=1`,
`Lenient=2`, `HexFallback=4`, `NoTrim=8`. `GetSysColor` is injected through
`set_system_color_provider`; the default palette approximates Windows 10 1809.
`FormatBuffer` capacity handling mirrors `StringCchCopyNW`/`StringCchPrintfW`
(`STRSAFE_E_INSUFFICIENT_BUFFER` and the `hex_length + 2` capacity cap); unsupported
types hit `Abandonment::Fail` (`std::logic_error` in the reconstruction).

### 9.2 HTML5 tokenizer (`CHtml5Tokenizer`)

| Function | Address | Reconstruction |
|---|---|---|
| `CHtml5Tokenizer::CHtml5Tokenizer` | `0x1804c3368` | `CHtml5Tokenizer::CHtml5Tokenizer` |
| `CHtml5Tokenizer::~CHtml5Tokenizer` | `0x1804bc54c` | implicit |
| `ParseBuffer` | `0x1804f9fb0` | `run_parse_loop` |
| `Data_StateHandler` (also RCDATA) | `0x1804f98d0` | `data_state` |
| `RAWTEXT_StateHandler` (RAWTEXT/ScriptData/PLAINTEXT) | `0x1804fa3b0` | `rawtext_state` |
| `TagOpen_StateHandler` | `0x1804303a0` | `tag_open_state` |
| `TagName_StateHandler` | `0x18034aa80` | `tag_name_state` |
| `EndTagOpen_StateHandler` | `0x180430100` | `end_tag_open_state` |
| `RCDATALessThanSign_StateHandler` (RCDATA/RAWTEXT/Script `<`) | `0x180511d60` | `less_than_sign_state` |
| `RCDATAEndTagOpen_StateHandler` | `0x180430bb0` | `end_tag_open_state` |
| `RCDATAEndTagName_StateHandler` | `0x180430e10` | `end_tag_name_state` |
| `ScriptDataEscapeStart_StateHandler` | `0x180511c90` | `script_escape_start_state` |
| `ScriptDataEscaped_StateHandler` | `0x1802c6cc0` | `script_escaped_state` |
| `ScriptDataEscapedDashDash_StateHandler` | `0x1802e7d50` | `script_escaped_dash_dash_state` |
| `ScriptDataEscapedLessThanSign_StateHandler` | `0x180c406c0` | `script_escaped_less_than_sign_state` |
| `ScriptDataDoubleEscapeStart_StateHandler` | `0x180c404c0` | `script_double_escape_state` |
| `ScriptDataDoubleEscapedLessThanSign_StateHandler` | `0x180c40630` | `script_double_escaped_less_than_sign_state` |
| `BeforeAttributeName_StateHandler` | `0x18038b990` | `before_attribute_name_state` |
| `AttributeName_StateHandler` | `0x180503640` | `attribute_name_state` |
| `AfterAttributeName_StateHandler` | `0x1802f4c10` | `after_attribute_name_state` |
| `BeforeAttributeValue_StateHandler` | `0x180430cb0` | `before_attribute_value_state` |
| `AttributeValue_StateHandler` | `0x18038bb80` | `attribute_value_quoted_state` |
| `AttributeValueUnquoted_StateHandler` | `0x1801de300` | `attribute_value_unquoted_state` |
| `AfterAttributeValueQuoted_StateHandler` | `0x18034a880` | `after_attribute_value_quoted_state` |
| `SelfClosingStartTag_StateHandler` | `0x18054a400` | `self_closing_start_tag_state` |
| `BogusComment_StateHandler` | `0x180c3fbc0` | `bogus_comment_state` |
| `MarkupDeclarationOpen_StateHandler` | `0x180430720` | `markup_declaration_open_state` |
| `CommentStart_StateHandler` | `0x18055c1f0` | `comment_start_state` |
| `CommentStartDash_StateHandler` | `0x18031eae0` | `comment_start_dash_state` |
| `Comment_StateHandler` | `0x18050b390` | `comment_state` |
| `CommentEndDash_StateHandler` | `0x180430b30` | `comment_end_dash_state` |
| `CommentEnd_StateHandler` | `0x1804f7d00` | `comment_end_state` |
| `CommentEndBang_StateHandler` | `0x180c3fe20` | `comment_end_bang_state` |
| `DOCTYPE_StateHandler` | `0x18056a490` | `doctype_state` |
| `BeforeDOCTYPEName_StateHandler` | `0x180559430` | `before_doctype_name_state` |
| `DOCTYPEName_StateHandler` | `0x18054f060` | `doctype_name_state` |
| `AfterDOCTYPEName_StateHandler` | `0x18030cfa0` | `after_doctype_name_state` |
| `DOCTYPEBetweenKeywordAndIdentifier_StateHandler` | `0x1802d11a0` | `doctype_keyword_or_identifier_state` |
| `DOCTYPEQuotedIdentifier_StateHandler` | `0x180289080` | `doctype_quoted_identifier_state` |
| `AfterDOCTYPESystemIdentifier_StateHandler` | `0x180309a20` | `after_doctype_system_identifier_state` |
| `BogusDOCTYPE_StateHandler` | `0x180c3fc10` | `bogus_doctype_state` |
| `CDataSection_StateHandler` | `0x180c3fc70` | `cdata_section_state` |
| `MSDetectPublicOrSystemKeyword_StateHandler` | `0x1802b6f90` | `ms_detect_public_or_system_keyword_state` |
| `CharacterReferenceInData_StateHandler` | `0x180431040` | `character_reference_state` |
| `ConsumeACharacterReference` | `0x180431080` | `consume_character_reference` |
| `ValidateNumericCharacterReference` | `0x180252360` | `validate_numeric_character_reference` |
| `AccumulateChar` | `0x1804308a8` | `accumulate_char` |
| `HandleWhitespace` | `0x180c4010c` | `handle_whitespace` |
| `PushRawTextAsToken` | `0x18043185c` | `push_raw_text` |
| `EmitCharacterToken` | `0x1804fa610` | `emit_character_token` |
| `EmitElementToken` | `0x18034cd70` | `emit_element_token` |
| `CreateElementToken` | `0x1804318e4` | `start_element_token` |
| `SetTagName` | `0x18034b0b0` | `set_tag_name` |
| `FlushAttrName()` | `0x1802e463c` | `flush_attribute_name` |
| `FlushAttrName(str,len)` | `0x1805594e4` | `set_attribute_name_literal` |
| `StartAttribute` | `0x180559528` | `create_attribute` |
| `StartAttrValue` | `0x1802515f8` | `start_attribute_value` |
| `FlushAttrValue` | `0x180432cd0` | `flush_attribute_value` |
| `EmitCommentToken` | `0x1804f7dc8` | `emit_comment_token` |
| `EmitDOCTYPEToken` | `0x18054f0f8` | `emit_doctype_token` |
| `EmitEmptyDOCTYPEToken` | `0x180c3ff1c` | `emit_empty_doctype_token` |
| `CleanupCurrentHtmTag` | `0x18054f14c` | `cleanup_current_tag` |
| `ReplayToken` | `0x180c40418` | pause/replay state |
| `EmitEOF` | `0x1804fa7ac` | `push_eof_token` |
| `Data_EOFHandler` | `0x1804f9850` | `data_eof_handler` |
| `CharacterReferenceInData_EOFHandler` | `0x1802a6a10` | `character_reference_eof_handler` |
| `BogusCommentEOFHandler` | `0x180c3fb70` | `bogus_comment_eof_handler` |
| `CDataSectionEOFHandler` | `0x180c3fc40` | `cdata_section_eof_handler` |
| `EmitTokenDOCTYPEEOFHandler` | `0x180c3ff60` | `emit_token_doctype_eof_handler` |
| `EmptyDOCTYPEEOFHandler` | `0x180c3ffd0` | `empty_doctype_eof_handler` |
| `EndTagOpen_EOFHandler` | `0x180c40030` | `end_tag_open_eof_handler` |
| `FlushAttrValueDOCTYPEEOFHandler` | `0x180c400b0` | `flush_attr_value_doctype_eof_handler` |
| `ParseErrorEmitReconsumeEOFHandler` | `0x180c401a0` | `parse_error_emit_reconsume_eof_handler` |
| `ParseErrorReconsumeEOFHandler` | `0x180c401e0` | `parse_error_reconsume_eof_handler` |
| `RCDATAEndTagName_EOFHandler` | `0x180c40230` | `end_tag_name_eof_handler` |
| `RCDATAEndTagOpen_EOFHandler` | `0x180c40300` | `end_tag_open_eof_handler` |
| `RCDATALessThanSign_EOFHandler` | `0x180c40390` | `less_than_sign_eof_handler` |
| `TagOpen_EOFHandler` | `0x180c40800` | `tag_open_eof_handler` |
| `ReconsumeInScriptDataEOFHandler` | `0x18057cf30` | `reconsume_in_script_data_eof_handler` |

Extracted tables:

* `s_aryTokenizerStates` at `0x1816eaf70` (69 entries, stride 32 bytes: state name
  pointer, state handler, EOF handler, flags bit 0 = emit pending character token
  at end of `ParseBuffer`). Names, handler addresses, EOF addresses and flags are
  embedded verbatim in `lib/html_tokenizer_tables.inc` and exposed via
  `state_table_size`, `state_name`, `state_flags`, `state_handler_address`,
  `state_eof_handler_address`.
* `s_aryNamedReferences` at `0x18131cc70` (2,125 entries, stride 24: name, flag
  `requires_semicolon`, codepoint1, codepoint2) embedded in
  `lib/html_tokenizer_tables.inc`.
* `s_aryNumericReferenceReplacements` at `0x18154c5b0` (32 entries, Windows-1252
  C1 replacements `0x80..0x9F`, e.g. `0x80 -> U+20AC`, `0x9F -> U+0178`).

`ParseBuffer` behaviour: tracks pending CR so CRLF normalizes to one LF; maps
`U+FDEF` to `U+FFFD`; clears the reconsume flag before dispatch; calls the state
handler through the table; increments the input index unless the handler requested
reconsume; at exit emits the pending character token when the state's flag bit 0 is
set, then runs the EOF handler chain. `Data_StateHandler` coalesces ASCII runs and
handles whitespace, `&` (state 1/3), `<` (state 7/10) and NUL (parse error 1405).
`ParseErrorReconsumeEOFHandler` clears the 1,024-character buffer before switching to
Data and reconsuming, so an unfinished start tag at EOF emits only the EOF token
(plus parse error 1411).

Limitations: the tokenizer is standalone; the tree constructor is responsible for
switching to RCDATA/RAWTEXT/ScriptData and for providing the "appropriate end tag"
name (available through the `last_start_tag_name` overload). The full HTML5 parser,
tree constructor, DOM and CSS layout are not yet reconstructed.

### 9.3 CSS tokenizer (`CssTokenizer` / `CssToken`)

| Function | Address | Reconstruction |
|---|---|---|
| `CssTokenizer::CssTokenizer` | `0x180553004` | `CssTokenizer::CssTokenizer` |
| `CssTokenizer::Init(span)` | `0x18033a4e0` | `CssTokenizer::init` |
| `CssTokenizer::Init(ptr,len)` | `0x1804300cc` | `CssTokenizer::init` wrapper |
| `CssTokenizer::NextToken` | `0x18036f550` | `CssTokenizer::next_token` |
| `CssTokenizer::NextNonSpaceToken` | `0x180832a30` | `CssTokenizer::next_non_space_token` |
| `CssTokenizer::CurrentToken` | `0x180575fc0` | `CssTokenizer::current_token` |
| `CssTokenizer::IsAtEndOfTokenStream` | `0x180832a20` | `CssTokenizer::is_at_end_of_token_stream` |
| `CssTokenizer::IsKeyword` | `0x18042f49c` | `CssTokenizer::is_keyword` |
| `CssTokenizer::IsEndMediaQueryToken` | `0x18042ed44` | `CssTokenizer::is_end_media_query_token` |
| `CssTokenizer::IsEndMediaListToken` | `0x18042ed6c` | `CssTokenizer::is_end_media_list_token` |
| `CssTokenizer::IsEndOfDeclarationToken` | `0x18041bc68` | `CssTokenizer::is_end_of_declaration_token` |
| `CssTokenizer::NextChar` | `0x180367ca0` | `CssTokenizer::next_char` |
| `CssTokenizer::NextCharLineCount` | `0x18050dc50` | `CssTokenizer::next_char_line_count` |
| `CssTokenizer::PeekNextChar` | `0x18052d0d0` | `CssTokenizer::peek_next_char` |
| `CssTokenizer::PeekNextCurrentChar` | `0x180832a54` | `CssTokenizer::peek_next_current_char` |
| `CssTokenizer::EatWhiteSpace` | `0x18055cda8` | `CssTokenizer::eat_whitespace` |
| `CssTokenizer::HandleIdent` | `0x18036f490` | `CssTokenizer::handle_ident` |
| `CssTokenizer::HandleDigit` | `0x18036f200` | `CssTokenizer::handle_digit` |
| `CssTokenizer::HandleHyphen` | `0x18052d070` | `CssTokenizer::handle_hyphen` |
| `CssTokenizer::HandleString` | `0x18050db60` | `CssTokenizer::handle_string` |
| `CssTokenizer::HandleURI` | `0x18036ff10` | `CssTokenizer::handle_uri` |
| `CssTokenizer::HandleForwardSlash` | `0x180251640` | `CssTokenizer::handle_forward_slash` |
| `CssTokenizer::HandleLeftBracket` | `0x1808329bc` | `CssTokenizer::handle_left_bracket` |
| `CssTokenizer::HandleAt` | `0x18043ffa0` | `CssTokenizer::handle_at` |
| `CssTokenizer::HandleEscape` | `0x180275a08` | `CssTokenizer::handle_escape` |
| `CssTokenizer::IsUnicode` | `0x180275b64` | `CssTokenizer::is_unicode` |
| `CssTokenizer::FallBackFromURIToFunction` | `0x180832984` | `CssTokenizer::fall_back_from_uri_to_function` |
| `CssTokenizer::PushTokenStack` | `0x1805405f0` | `CssTokenizer::push_token_stack` |
| `CssTokenizer::VerifyPopTokenStack` | `0x180543498` | `CssTokenizer::verify_pop_token_stack` |
| `CssTokenizer::IsSpace` | `0x180370050` | `CssTokenizer::is_space` |
| `CssTokenizer::IsIdentifierChar` | `0x18036fe80` | `CssTokenizer::is_identifier_char` |
| `CssTokenizer::IsIdentFirstChar` | `0x18036fed0` | `CssTokenizer::is_ident_first_char` |
| `CssToken::Init` | `0x180369c20` | `CssToken` default state |
| `CssToken::IsStringEqualTo` | `0x18043cae0` | `CssToken::is_string_equal_to` |
| `CssToken::IsKeyword` | `0x18043974c` | `CssToken::is_keyword` |
| `CssToken::IsFunction` | `0x1801f9908` | `CssToken::is_function` |
| `CssToken::EnsureStringBuffered` | `0x1802c4914` | decoded string accumulation |
| `CssToken::StringSpan` | `0x180438060` | `CssToken::string` |
| `CssToken::GetNumericDouble` | `0x180431c48` | `CssToken::get_numeric_double` (`wcstod` equivalent) |
| `CssToken::GetNumericInteger` | `0x1804aba8c` | `CssToken::get_numeric_integer` (`wcstoul` equivalent) |
| `CssToken::NestingDepthChange` | `0x180832910` | `CssToken::nesting_depth_change` |
| `CssToken::CopyFrom` | `0x180370500` | value semantics |

`CssToken` layout in the binary (embedded at `CssTokenizer+48`): `+0` token type
(`TOKEN_TYPE`), `+8/+16` raw source span, `+24/+32` numeric text span, `+40/+48`
string content span, `+56` `CBuffer*`, `+64` flags (`0x1` escapes/string buffer,
`0x2` number saw `.`, `0x4` number saw exponent, `0x8` string already buffered).
Observed token type values: `Ident=1`, `Number=2`, `Minus=4`, `Plus=5`, `Slash=6`,
`Comma=7`, `Semicolon=8`, `Dot=9`, `Colon=10`, `Equals=11`, `Star=12`,
`Comment=14`, `LParen=17`, `RParen=18`, `LBrace=19`, `RBrace=20`, `EOF=22`,
`String=23`, `Hash=24` (identifier chars after `#`), `Bang=25`, `CDO=26`, `CDC=27`,
`Greater=28`, `Tilde=29`, `LBracket=30`, `RBracket=31`, `Includes=32` (`~=`),
`DashMatch=33` (`|=`), `PrefixMatch=34` (`^=`), `SuffixMatch=35` (`$=`),
`SubstringMatch=36` (`*=`), `Percentage=37`, `Dimension=38`, `Uri=39`,
`BadStringOrUri=40`, `Whitespace=41`, `Function=42`, `Delim=43`, at-keywords
`45..55` (`import`, `page`, `media`, `font-face`, `charset`, `namespace`,
`keyframes`, `-ms-viewport`, `list`, unknown, `supports`), `HashId=57`
(would-start-identifier after `#`), `Pipe=58`.

Behaviour notes recovered from the handlers:

* `NextToken` resets the token and `token_start_ = read_index_ - 1`, dispatches on
  `cur_`, and skips `Comment` tokens (`14`) by looping. At EOF it pops pending
  closing tokens from the token stack (`)`/`]`/`}` pushed by `(`, `[`, `{` and
  functions) before returning `EndOfFile`.
* `HandleHyphen`: `-->` yields `CDC`; otherwise a would-start-identifier `-`
  scans an identifier, and lone `-` yields `Minus` (4). `-` followed by `(`
  yields `Function`.
* `HandleDigit`: scans digits, `%`, `.`, exponent (`e`/`E` with optional sign and
  digit), and an identifier unit (yielding `Dimension`); `.` without a following
  digit yields `Dot` (9). Numeric text excludes `%` and unit.
* `HandleString`: decodes escapes, treats backslash-newline as line continuation
  (invalid escape path), returns `BadStringOrUri` on an unescaped newline.
* `HandleURI`: parses quoted or unquoted URLs; on failure falls back to a
  `Function` token (rewinding `read_index_`/line bookkeeping). In the quoted
  fallback path the function token's string content has already been replaced
  by `HandleString`, matching the original binary.
* `HandleEscape`/`IsUnicode`: up to 6 hex digits, optional single whitespace
  terminator (CRLF handled as a unit), UTF-16 surrogate encoding for codepoints
  above `U+FFFF`; a backslash followed by LF/FF/CR is rejected.
* Token stack pop at EOF sets `raw_length = 0`; unmatched `)`/`}`/`]` yield
  `Delim` when the stack top mismatches, or the closing token type when the
  stack is empty.

### 9.4 CSS selector / declaration / stylesheet parser (`css_parser.h`, `css_parser.cpp`)

Portable reconstruction layered directly on the extracted `CssTokenizer` token
stream (it consumes `CssToken` type values, string/number fields and the token
stack's closing delimiters):

* **Selectors** — selector lists, complex selectors and all four combinators
  (descendant, `>`, `+`, `~`), type/universal selectors with namespace prefixes
  (`ns|E`, `*|E`, `|E`), `#id`, `.class`, attribute selectors
  (`[a]`, `=`, `~=`, `|=`, `^=`, `$=`, `*=`, case flags `i`/`s`), pseudo-classes
  (`:root`, `:first-child`, `:last-child`, `:only-child`, `:empty`, `:nth-child`,
  `:nth-last-child`, `:nth-of-type`, `:nth-last-of-type`, `:first-of-type`,
  `:last-of-type`, `:only-of-type`, `:not`, `:is`/`:matches`/`-webkit-any`,
  `:where`, `:has`, `:link`/`:any-link`, `:visited`, dynamic pseudo-classes,
  `:checked`, `:disabled`, `:enabled`, `:lang`), pseudo-elements (`::before`,
  `::after`, `::first-line`, `::first-letter`, legacy single-colon forms, other
  `::name`), `an+b` / `odd` / `even` parsing, specificity computation.
* **Matching** — right-to-left complex-selector matching against `dom.h` nodes
  (`matches_selector`, `matches_selector_list`, `matches_compound`,
  `matches_pseudo_element`), including `:nth-*` sibling/type indexing and
  `:has()` descendant search.
* **Declarations** — property/value split, lowercased property names, custom
  properties (`--*`) preserved, trailing `!important` detection, balanced
  nesting tracking, recovery from malformed declarations.
* **Stylesheets** — qualified rules, at-rules (`@media`, `@supports`, `@import`,
  `@font-face`, `@page`, `@viewport`, `@keyframes`, unknown at-rules), nested
  rule parsing for conditional groups, declaration parsing for `@font-face` /
  `@page`, media-query evaluation (all/screen/print, `not`/`only`, `and`,
  min/max width/height, orientation, comma lists) and `@supports` property
  checks.

### 9.5 HTML5 tree constructor + DOM (`dom.h`, `dom.cpp`, `html_parser.h`, `html_parser.cpp`)

`CHtml5Tokenizer` was extended with an incremental interface
(`begin`/`next_token`/`set_state`/`set_last_start_tag_name`, with `process_char`
factored out of `run_parse_loop`) so the tree constructor can switch tokenizer
states between tokens, matching the original parser-driven state machine.

`HtmlParser` reconstructs the HTML5 tree construction algorithm:

* **DOM** — `Node` kinds Document / DocumentType / Element / Text / Comment,
  HTML/SVG/MathML namespaces, attribute helpers, tree mutation, element
  sibling/index helpers, `text_content`, HTML serialization with entity
  escaping and rawtext handling, `get_element_by_id`,
  `get_elements_by_tag_name`, `query_selector`/`query_selector_all` using the
  reconstructed selector matcher.
* **Insertion modes** — Initial, BeforeHtml, BeforeHead, InHead,
  InHeadNoscript, AfterHead, InBody, Text, InTable, InTableText, InCaption,
  InColumnGroup, InTableBody, InRow, InCell, InSelect, InSelectInTable,
  InTemplate, AfterBody, InFrameset, AfterFrameset, AfterAfterBody,
  AfterAfterFrameset.
* **Algorithms** — stack of open elements, scope checks (default, list item,
  button, table, select), active formatting elements with markers, formatting
  element reconstruction, adoption agency algorithm (outer/inner loops, furthest
  block, bookmark handling), foster parenting for table content, implied
  html/head/body/head-body creation, duplicate `html`/`body` attribute merging,
  optional end tag generation (`p`, `li`, `dd`/`dt`, headings, `option`,
  `optgroup`, `rb`/`rt`/`rp`/`rtc`), DOCTYPE quirks detection, scripting flag
  affecting `<noscript>`, template insertion-mode stack, SVG/MathML namespace
  inheritance, leading-LF skipping for `<pre>`/`<listing>`/`<textarea>`.
* **Tokenizer state switching** — `title`/`textarea` -> RCDATA; `style`,
  `xmp`, `iframe`, `noembed`, `noframes`, scripting `noscript` -> RAWTEXT;
  `script` -> ScriptData; `plaintext` -> PLAINTEXT.

### 9.6 Style cascade (`style.h`, `style.cpp`)

`StyleEngine` computes `ComputedStyle` for every DOM element:

* UA stylesheet (block/inline/table/list defaults, body margin, heading sizes,
  margins, lists, links, bold/italic/underline, form controls, `[hidden]`).
* Cascade origins: UA (0) -> author (1) -> inline style attribute (2), sorted by
  `!important`, origin, selector specificity and source order.
* Inheritance for color/font/text properties/white-space/visibility/list-style,
  initial values for non-inherited properties, `inherit` keyword handling.
* Shorthand expansion: `margin`, `padding`, `border`, `border-{top,right,bottom,
  left}`, `border-width/style/color`, `border-radius`, `background`,
  `font` (style/variant/weight/size/line-height/family), `flex` (none/auto/
  grow/shrink/basis), `flex-direction/wrap/grow/shrink/basis`, `gap`,
  `justify-content`, `align-items`, `list-style`, `text-decoration`.
* Value resolution: px/em/rem/%/pt/pc/in/cm/mm/q/ex/ch/vw/vh/vmin/vmax,
  font-size keywords and relative sizes, line-height normal/number/length,
  colors through the reconstructed `CColorValue` (named/hex) plus CSS
  `rgb()`/`rgba()`/`hsl()`/`hsla()` parsing, `currentColor`/`transparent`.
* `@media` and `@supports` filtering via `StyleEngine::flatten_rules`.

### 9.7 Layout engine (`layout.h`, `layout.cpp`)

`LayoutEngine` builds a box tree from the DOM + computed styles and lays it out
in absolute page coordinates:

* Box types: Block, Inline, InlineBlock, Text, Table, TableRowGroup, TableRow,
  TableCell, Flex, ListItem, Replaced. Anonymous block boxes wrap mixed
  block/inline children; flex containers group inline runs into anonymous flex
  items.
* Block formatting: margin resolution and sibling margin collapsing
  (`max(prev_bottom, next_top)`), border/padding edges, content-box/border-box
  sizing, min/max width/height, auto horizontal margin centering, relative
  offsets, floats (left/right placement and flow clearance).
* Inline formatting: whitespace collapsing per `white-space` mode
  (normal/nowrap/pre/pre-wrap/pre-line), word wrapping with greedy line
  breaking, line box ascent/descent/baseline calculation, inline text fragments
  with per-run styles (bold/italic/color/underline/line-through), inline-block
  and replaced boxes placed on the baseline, text-align left/center/right,
  text-indent, `<br>` handling and blank lines.
* Replaced elements: `img` (width/height attributes, alt label, placeholder
  icon), `input` (text/checkbox/radio/submit/reset/button/hidden, value/size),
  `button`, `select` (option width), `textarea` (cols/rows).
* Tables: row group/row/cell collection, implicit row/column handling,
  intrinsic column widths, proportional shrinking to fit and expansion for
  fixed-width tables, row height equalization and cell stretching, caption
  layout.
* Flex: row direction with gap, flex-basis/intrinsic base sizes, grow/shrink
  distribution, justify-content (start/center/end/space-between/space-around),
  align-items (stretch/start/center/end); column direction stacking with gap
  and grow distribution.
* Positioning: absolute/fixed boxes deferred until after normal flow, containing
  block resolution (nearest positioned ancestor or viewport), left/right and
  top/bottom constraint solving, shrink-to-fit when width is auto, static
  position fallback.
* `dump_layout` renders the box tree for CLI diagnostics.

### 9.8 Software rasterizer and static page pipeline (`font.h`, `render.h`,
`render.cpp`, `page.h`, `page.cpp`)

* Built-in 5x7 ASCII bitmap font (`lib/font5x7.inc`, generated by
  `tools/gen_font.py` design; 10 units per em, 6-unit advance, baseline at 8
  units) with metrics shared by layout and rendering.
* `Framebuffer`: ARGB pixels, nested clip rectangles, alpha-blended pixel/rect
  fills, bitmap text with scaling/bold/italic shear, circles and lines.
* `Renderer`: canvas background propagation (html -> body -> white), box
  backgrounds, solid/dashed/dotted/double borders, inline text runs with
  underline/line-through, list markers (bullet/square/decimal), replaced
  element placeholders (image icon, checkbox/radio/buttons/inputs), inline-block
  fragment painting, absolute descendants inside inline content, overflow
  clipping, opacity scaling, debug box outlines.
* `write_png` emits PNG RGB8 with zlib stored deflate blocks, CRC32 and Adler32
  (no external dependencies); `write_ppm` emits binary PPM.
* `render_html_to_page`: parse HTML -> collect `<style>` text and local
  `<link rel=stylesheet href>` files in document order -> cascade -> layout ->
  rasterize, with `full_page` height expansion.

### 9.9 Verification

`tests/test_main.cpp` covers the new layers: CSS selector/declaration/stylesheet
parsing, specificity, selector matching on DOM nodes, HTML tree construction
(implied tags, adoption agency, foster parenting, rawtext/rcdata/script,
templates, SVG namespaces, incremental tokenizer state switching), cascade and
shorthand/color/unit resolution, layout geometry (block boxes, wrapping,
tables, flex, absolute/relative, floats) and framebuffer/PNG/PPM output. The
suite reports **1066/1066 checks passed** at that milestone.

## 10. Static image and resource loading

The supplied DLLs and pseudocode exports are reference inputs only, under
`../source-material/Dll-dependencies/` and `../source-material/decompiled/`.
No Windows DLL is linked or executed. Addresses below are image VAs in those
particular samples; the observations are static, not runtime equivalence tests.

| DLL (SHA-256) | Observed routine or table | Portable use |
| --- | --- | --- |
| `Windowscodecs.dll` (`5cb1a3901138fc3f4b8a14ef5607b30640ece27b10472500e6406f9b9df175c6`) | `CGpBmpDecoder::ReadBitmapHeaders` `0x1800413b0`, `FixupHeaders` `0x180041114`, `ConvertRLEto32RGBA` `0x1800f9df0` | BMP header normalization, palette/offset handling, and selected compressed runs. Portable bounds checks are deliberate differences. |
| same | `CLZWExpandGif::Expand` `0x18003daf0` | GIF dictionary reset, code-width growth, and selected out-of-range recovery; the renderer uses one frame only. |
| same | `CGpIcoDecoder::HrReadHeader` `0x18005c790`, `CheckAndFixIconDesc` `0x18005ccec`, `CheckPngIcon` `0x18005bb00`, `DecodeDib` `0x18005c314`, `HrPrepareIcon` `0x18005bd5c` | Directory and DIB/PNG frame handling, bidirectional directory/DIB reconciliation using the recovered XOR-row/palette size calculation, 32-bit alpha detection and AND-mask fallback. Entry-to-header repair covers inconsistent headers, truecolor ICO palette offsets and native color-count truncation. Malformed size-calculation branches and raw 256px directory-byte semantics remain portable differences; frame selection is an approximation, not WIC's complete `MatchImage` policy. |
| `urlmon.dll` (`74aa853dc722c818472d1d21217b81348560982c0b574613d1ceeb3e14ba9871`) | `CContentAnalyzer::CheckBinaryImageHeaders` `0x180018fc8`, `CheckBinaryHeaders` `0x1800191b0`, `SampleData` `0x1800189c0`, `FindMimeFromData` `0x180017920` | Selected signatures and byte-sampling heuristics, including WAV/AU, AIFF, AVI, MPEG, Java, ZIP, compress/gzip, MIDI and PDF signatures. Constants and branch order were checked against the DLL disassembly. The portable function uses modern `image/jpeg`/`image/png` names and does not emulate all caller flags, legacy aliases or MIME precedence. Sniffing is diagnostic, not a browser security policy. |
| `iertutil.dll` (`de92b6a0da048b429c8820dbfb5e24dbfce7eda011b686488a15976aff53d9a2`) | `CoInternetCombineIUriNoCache` `0x18000c2e0`, `PrivateCoInternetCombineIUri` `0x180010330`; scheme records `0x180082630` (24 × 88 bytes), FastMime records `0x180134fe0` (15 × 40 bytes) | Scheme/default port and MIME/extension lookup from table data. URL combination ports common URL components, not the full COM `IUri` contract or Windows path rules. |

HTTP(S), redirects, TLS and content uncompression are **libcurl**, not
reconstructed WinINet. PNG/JPEG/WebP pixels use **libpng/libjpeg/libwebp**;
PNM support, `data:` decoding, resource budgets, local-file restrictions and
nearest-neighbor compositing are portable implementation choices. No equivalence
is claimed for EdgeHTML's download state machine, Windows zones, browser cookie
policy, origin policy, Windows cache policy, or the complete WIC codec set. (The
bounded session jar in §21 and resource cache in §22 are portable additions, not
DLL-derived behavior.)

Tests exercise table lookups, GIF/BMP/ICO pixels, PNG alpha, truncated-input
handling, directory-to-DIB repair for an inconsistent ICO header, truecolor
ICO `biClrUsed` offset handling, mocked HTTP with redirected relative assets,
and rendering to the framebuffer. A loopback HTTP run also exercised the libcurl path and verified
that redirects to `file:` are rejected. These tests run MSEdge+, not the DLLs.

## 11. Native window and trusted local page script host

`tools/browser_window.cpp` is a GTK 3/Cairo presentation layer for MSEdge+'s
existing software framebuffer. `BrowserTab` adds navigation, history, frame
hit testing, and event dispatch. Line fragments now retain their source DOM
node for hit testing, and `paint_document` reruns style/layout/paint on an
existing tree instead of reparsing it. These are portable integration choices;
no XAML/WinRT hosting, EdgeHTML browser process, or binary ABI is reproduced.

`PageScript` uses the open-source ChakraCore JsRT context and binds a subset of
standard DOM, event and timer APIs to MSEdge+'s nodes through a native callback.
Remote pages are script-free. The trusted-file opt-in, post-parse script timing,
250 ms watchdog and memory limit are MSEdge+ policies, not observations about
the Windows executable. Tests cover redirected links, fragment navigation,
back/forward, blocked remote-to-file links, click bubbling and cancellation,
DOM mutation/reflow, timer cancellation, permission changes on navigation,
and runtime recovery after a script timeout.

The installable desktop app layers multiple independent `BrowserWorker` tabs
on this portable host. A worker owns its DOM, resource fetcher, and ChakraCore
context; GTK consumes immutable framebuffer snapshots. Navigation and reload run
outside the UI thread, and Stop uses libcurl's transfer callback. The launcher,
file chooser, address normalization, keyboard shortcuts, and window preferences
are application features, not behaviors attributed to a Windows binary.

## 12. Restricted content-process launch (Edge 1903)

This pass pairs x64 `eModel.dll` **11.0.18362.418** (SHA-256
`4a8db31791617013d809873c7b672bdf701ccba7089f4aa1f2c9068f2c0821f5`) with
`edgeIso.dll` **11.0.18362.329** (SHA-256
`e7ee26aa695362a4fde7a66e6ac90a01db25fd7951b614179d92f3444fccacca`). Winbindex
identifies both hashes in 1903 KB4517389. Do not mix these ordinal mappings
with the 1809 `edgehtml.dll` sample or with differently named attachments.

| Static evidence | Observation |
| --- | --- |
| `eModel.dll` import record `ev_58c6db912131429b85389e2804f7b9f3ba6bf1f6805b8c5aa31ea23e4a231bcb`; `edgeIso.dll` export record `ev_c439187aa7a5df84acf9d7e9a8abaaa4ce5cb4ecb5ab9212d0b320a79673d6d3` | `eModel` delay-imports `edgeIso` ordinal 82 at `0x1809570b8`. The matched export is `IsoCreateProcess` at `0x1800275b0`. Ordinals 175 and 176 map to `IsoGetAppContainer` and `IsoCreateAppContainer`, respectively. |
| `eModel` cross-reference `ev_387e43cef1fdfb21ff07bda37a9f518c07540987e1f360bb6d29bdabaecf5852`; pseudocode `ev_74da058922e8faccf36184450387443e14a973078c804b02527b8c3d5aa89699` | `_LCIECreateProcessManagerAtILHelper` calls ordinal 82 at `0x1800fe8c1`. This establishes one manager-side call, not every renderer launch path. |
| `edgeIso` `IsoCreateProcess` `ev_9973007bfc7dd4644ed75c109414269590547744c0df09d2d3ee604cbb6f2f13`; `CreateRACProcessWithCommandLine` (`0x18000bf74`) `ev_7e4eb0d354f7a5689777c90c3cfe2ed04e4dccc2d8b37aaa5dda72fe6c3de4f8` | `IsoCreateProcess` dispatches through an isolation scope. The examined Restricted AppContainer (RAC) command-line path obtains flags from `s_GetRACLaunchFlags` and passes them to a Windows activation-interface call. |
| `edgeIso` `BuildProcessSecurityAttributeBlob` (`0x18000b19c`) `ev_86d6fc924d85fc61b137b8905cdc557a475e728ffb1f3e214cacede5206b1a8b`; imports `ev_2875bfcc1b7d598c7677ecd1ac275b6562013ad5e2e4d5dc0e98a75d8c72dcdc` | The DLL constructs a list of process attributes and delegates serialization to the restricted-AppContainer API set. `edgeiso_policy.h` ports the observed attribute IDs, widths and flag-to-payload mapping, taking the two Win32k fields as inputs. It does not assign meanings to every bit or apply these attributes on Linux. |

The Linux `sandbox-render` prototype preserves the separation between the host
that supplies input and the restricted content process that interprets it. On
Linux x86-64, Bubblewrap establishes namespaces and read-only mounts; the
`msedge-content` helper installs a syscall allowlist before parsing, denies
writable path opens, sockets, spawning and new executable mappings, and receives
only bounded input/output descriptors. Read-only opens are allowed inside the
restricted mount namespace for system font and Fontconfig access (home
directories are not mounted; §13). Time, memory and output sizes are bounded.
These controls are **Linux design choices**, not an AppContainer emulation.
The initial prototype handled a single static document via the CLI (§15 adds
remote desktop tabs). Remote JavaScript remains disabled, and Windows kernel enforcement and runtime
policy defaults were not observed. The retained REA checkpoint is
`/tmp/opencode/msedge-edgeiso-evidence.json` (static evidence only).

## 13. Fonts: EdgeHTML glyph-run boundary and Linux backends

The inspected target is `edgehtml.dll` 11.0.17763.9623 (SHA-256
`47ffe4f7c275012fac148b1d83ba41c0a6a9861a54cc0631df0ac71fe5617a98`).

| Static evidence | Boundary or behavior |
| --- | --- |
| PE imports `ev_ddcf0dc8578fcf3f04db47566ede305a8a44597ab3aac75931ebbb9d54abd47d` | Imports `DWriteCreateFactory` from `DWrite.dll` and `ScriptItemize` / `ScriptBreak` from the Uniscribe API set. This shows dependencies, not a runtime call trace. |
| `CDXFont::ChooseBestMatchingFont` (`0x1804199a0`, `ev_5d0a580cddfc559fad6a9c0adb4297e62574fe525f2d843164c4f826ad41e7ee`) | Queries a DirectWrite font set and examines variation ranges and style simulations. This scoring and simulation routine is **not** ported by Fontconfig matching. |
| `Layout::STextBoxFragment::GetGlyphRunMeasurer` (`0x180144ffc`, `ev_ff389667714f1c2afe6fe45a522e8ba282f9075269b6683d426cc09853a7f787`) | Dispatches based on compact vs. full text-fragment representation. The portable formatter instead measures the same shaped advances it paints. |
| `CDXRenderTarget::DrawGlyphRun` and `DrawGlyphRunCommon` (`0x1800621d0`, `0x180062300`, `ev_f38b19ed1936ff739224e4e33eacade2167a9007efd71c858003c3697f17dfb0`, `ev_68aa3dd05790bf90a6f30692d7054313ece091470a00bf11532a01633c411cce`) | Takes a pre-shaped `DWRITE_GLYPH_RUN`, snaps its baseline, and submits to the render target; color glyph handling is a separate path. |
| `CDXRenderTarget::SnapGlyphRunBaseline` (`0x1800626a0`, `ev_13addaa854105cca85b58b9e64047cdcd69002c71979b3dd8f7b60dd5bba2df3`) | **Ported for the identity-transform case:** preserve X, snap Y with `floor(y + 0.5)` within framebuffer coordinates. Transformed and integer-saturation branches are outside this portable renderer. |

`system_fonts.cpp` uses Fontconfig, HarfBuzz and FreeType as Linux backends.
No DirectWrite or Uniscribe internals were reconstructed. Glyph shaping runs
within the existing inline formatter, which does not implement a full bidi
paragraph pass; color glyphs and downloaded font faces are not wired up.
The restricted helper uses these Linux backends too. Bubblewrap mounts `/usr`,
`/etc/fonts` and the system font cache read-only, and the seccomp filter permits
only read-only `openat` calls inside that namespace; per-user font directories
are not mounted. This keeps the bitmap fallback when no usable face exists while
allowing installed system outlines in isolated tabs. Retained static REA
evidence: `/tmp/opencode/msedge-font-evidence.json`.

## 14. Brokered static remote documents

Static analysis of the same x64 `edgehtml.dll` (11.0.17763.9623) establishes
where EdgeHTML delegated downloading, not that its policy was same-origin-only:

| Routine | Observed behavior |
| --- | --- |
| `CDwnBindData::CommonBindSetup` at `0x1803d1e64`, `ev_68ac367d6f7ad74c324f5eb6e6c00774d283b5ee126a29c9d6ec9eb8a67e0cb6` | Calls `AllowResource` during bind setup. |
| `CDwnBindData::AllowResource` at `0x1803d2010`, `ev_eb68e9518ef24e258ea723be04101581abcf7f30494b0ecb5d7d665131ee210b` | The recovered routine checks a scheme-specific Windows floppy/file case and returns an HRESULT. It is not a generic origin policy. |
| `CDwnBindData::CompleteMonikerBind` at `0x180c22f1c`, `ev_3d248ac1467d3be9562f3e3506604c52789672d46b3133e6a8b7e656f18d5cfd` | Creates a URL moniker (`CreateURLMonikerEx2`) and a bind context, then delegates through `CTridentFilterHost::BindToMoniker`. |

The new Linux broker follows the separation between content and downloading,
not the Windows implementation or its origin rules. The privileged command
fetches the user-selected document with libcurl; the static worker runs the
HTML/CSS and image pipeline behind the existing Bubblewrap and seccomp boundary.
The worker requests URLs over a bounded inherited socket, never by opening a
network socket itself. The parent uses libcurl's URL parser for same-origin
comparison against the final document URL, rejects credentials and redirects
for subresources, accepts only CSS/image media types, and applies request,
byte, and wall-clock limits. This comparison is a scheme/host/port test, not
DNS rebinding protection or a complete web security policy. At this milestone
only the CLI used the broker; §15 extends it to remote desktop tabs. The opt-in loopback integration
test verifies allowed CSS/image pixels and denied network requests independently
of Windows. Retained static evidence: `/tmp/opencode/msedge-download-binding-evidence.json`.

## 15. Desktop tab process boundary

The desktop shell now uses the §12 restricted process and §14 resource broker
for every remote document. This is Linux integration built on that earlier
binary evidence, not an assertion about the Windows IPC format or hit-testing
implementation. Local pages keep their existing renderer and trusted-script
opt-in. Remote JavaScript is disabled by default; §16 describes the later
opt-in persistent interpreter.

The content helper returns capped, length-prefixed metadata and raw x86-64
ARGB pixels (no parent-side PNG or HTML decoding for tab frames). The parent
validates viewport and content dimensions, exact pixel length, UTF-8 string
fields, clipped link rectangles and anchor offsets before publishing the
result, and only after a successful worker exit. Worker links are accepted
for navigation only on a matching-frame user click and after HTTP(S) URL
validation. History and scroll offsets remain parent state: the helper supplies
anchor positions, not navigation commands or permissions. The browser remembers
scroll per history entry and reuses its validated frame for fragment jumps.
A failed launch or malformed frame leaves the previous page and history intact;
there is no in-process HTTP document fallback in desktop tabs.

`tests/sandbox_tab.cpp` exercises the GTK app's `BrowserWorker` on a loopback
server: redirected navigation, correctly sized pixel frames, link clicks,
fragment jumps, stale event rejection, Back/Forward with scroll restoration,
resize without refetching the document, and fail-closed behavior when the
helper is missing. The normal suite also exercises malformed metadata and
out-of-bounds link/anchor records.

## 16. Opt-in isolated click and timer execution

Static IDA evidence from the existing 1809 `edgehtml.dll` sample:

| Routine | Observed behavior |
| --- | --- |
| `CFastDOM::CWindow::Trampoline_setTimeout` at `0x180549c78`, `ev_c9bf82f5bfdec676b248b4d06899d84769fe7ff3c762cecb1e3aa7fbe39bb2` | Validates the script call and forwards to `CScriptTimerManager::SetTimeout`, throwing a DOM error on failure. |
| `CScriptTimerManager::SetTimeout` at `0x1804993bc`, `ev_caa0d5dcabc13eba136f783b9a0f471e8da7e3922a4befdf8f8c0c72978f9d7a` | Converts the delay, checks timer CSP and admission, packages callback arguments, initializes a timer, and delegates registration to `SetTimeoutHelper`. |
| `CEventMgr::DispatchClickEvent` at `0x18017daa8`, `ev_3dee30945ea22dde530fd51e560475febf53bc182f7eece1c530768635d3f341` | Builds native event parameters from the target and input message before calling `DispatchPointerEvent`; it returns that dispatch result. |

The Linux port follows the separation of input dispatch, callback scheduling and
painting, but does not reproduce WinRT/COM event machinery, Windows timer
admission, or CSP. A local diagnostic run of the pinned ChakraCore 1.11.24 Linux
binary faulted in its no-executable-page interpreter configuration even outside
Bubblewrap. Instead of relaxing the worker's no-executable-mapping policy,
the initial `msedge-script-content` used Duktape behind the shared DOM binding.
That interpreter was replaced by QuickJS-NG in §18. The static worker still
links no interpreter; the trusted local host still uses ChakraCore.

Only an explicit, per-tab, exact HTTP(S) origin opt-in selects the persistent
script worker; different-origin redirects and new tabs do not inherit it.
The child keeps its own DOM, hit-tests coordinates and returns validated
replacement frames plus a bounded timer delay and click-cancellation bit. It
cannot request navigation via IPC. The parent only follows an already checked
link from the user-clicked frame and honors cancellation. The child uses the
existing CSS/image broker when enabled; no script fetch API existed at that
milestone (§19 adds a bounded same-origin bridge). The
parent enforces per-event deadlines and discards an unresponsive session,
retaining its last checked frame. The worker has a 64 MiB interpreter heap cap
and OS resource limits. These are Linux design choices, not recovered Windows
policy. Loopback tests check pixel changes from both click and timer, retained
DOM state, default-off behavior, no permission spillover, and fail-closed timeout
recovery.

## 17. Startup-only external classic scripts

Static analysis of the same x64 1809 `edgehtml.dll` sample found these script
loading and scheduling boundaries:

| Routine | Observed behavior |
| --- | --- |
| `CScriptData::DownLoadScript` at `0x180416db8` (`ev_3d161daed67fb1e2dd1cbfb968fa182dcf4e1ca78b135980d4f019bc55025f24`) | Creates a network context, can block script execution while binding, and assigns the context back to script data. |
| `CMarkup::CommitQueuedScripts` at `0x18047db24` (`ev_4f57b636a9303ca45fddec36efbe9212d5d2a6132bfa87fa3bca8157a95b1a1a`) | Checks whether immediate execution is allowed before committing queued script data; has a separate path that blocks execution. |
| `CScriptElement::GetScriptData_defer` at `0x180476ff0` (`ev_2115c73dbb00374993733d74ece3a41b7ec3e079ae4894445fbb24703ffa23b0`) | In the recovered classic-script branch, the presence of `defer` alone is not enough: `src` must be present and `async` must not be set. The separate module branch is not ported. |

The isolated interpreter now snapshots classic scripts in document order and
uses a dedicated broker packet for source loading. This is a portable startup
queue inspired by the DLL evidence, not a reconstruction of the Windows binder
or parser suspension. The DOM is fully parsed first. Immediate jobs run in
order, then supported external deferred jobs in order, then `DOMContentLoaded`.
Inline contents of external scripts are ignored, and external async jobs,
modules, and integrity-tagged sources are skipped rather than treated as
verified synchronous scripts. No dynamic loading or script-exposed fetch API
was added at that milestone; §19 adds the fetch bridge.

The parent accepts script-source requests only during a successful opted-in
startup exchange before its first frame. It checks the final document origin,
accepts only classic JavaScript response MIME essences, disables redirects and
credentials, and applies a 512 KiB response cap, 2 MiB script budget and at most
16 script requests within the shared broker budget. CSS/image loading remains
an independent capability. These checks are deliberate Linux restrictions, not
claims about EdgeHTML's MIME policy or CSP. The loopback test checks ordered
startup execution, deferred work before `DOMContentLoaded`, charset handling,
and repaint after a click; the server verifies disallowed requests and redirects
were not followed. Retained static REA evidence:
`/tmp/opencode/msedge-external-script-evidence.json`.

## 18. Startup modules and promise jobs in isolated tabs

This milestone reuses the script loading and queue evidence from §17. In
particular, the observed `CScriptElement::GetScriptData_defer` has a separate
module branch; that is not evidence for QuickJS scheduling or Windows-compatible
module resolution. No new DLL behavior is claimed here.

The Linux script helper now embeds interpreter-only QuickJS-NG rather than
Duktape. It links the core `libqjs` library only, not QuickJS's standard
shell/OS bindings. The same Bubblewrap and seccomp restrictions remain in place,
including the deny rules for network sockets, writable path opens and
executable-memory allocation. A separate helper still serves static tabs; local trusted scripts
still run in ChakraCore. Remote JavaScript remains opt-in for one starting origin.

The helper evaluates entry modules and their static dependencies through the
existing startup script broker; duplicate URLs share the runtime's module
registry. The broker still enforces the final document origin, JavaScript MIME
and bounded requests, rejects credentials, and does not follow redirects.
Startup modules run with the deferred queue before `DOMContentLoaded`. The
helper drains a bounded number of promise jobs after evaluations, clicks and
timer callbacks while the parent retains its wall-clock deadline. Dynamic
imports are rejected; top-level await, import maps, and downloaded non-JavaScript
module types are outside this implementation.

The loopback fixture checks nested relative imports, a module imported by
multiple jobs, one-time entry evaluation, `nomodule` fallback selection, and
classic/module ordering. A click schedules a Promise that changes the DOM,
and the parent must accept a replacement frame with the expected pixels.
Cross-origin imports and non-JavaScript MIME are denied. This verifies the
portable implementation, not Windows runtime behavior.

## 19. Brokered same-origin GET fetch in isolated tabs

This is a portable browser API for the Linux QuickJS-NG helper, not a recovered
Windows `fetch` or CORS implementation. No new DLL analysis is claimed here.
The shared page binding installs `fetch` only when the isolated host exposes a
private bridge function; the local ChakraCore host does not.

During an opted-in script exchange, the helper may send a `GetFetch` packet to
the parent broker. The parent requires the exact final-document origin, rejects
credentials, forces HTTP(S) GET semantics, disables redirect following and
caching, and applies the existing per-response and aggregate broker byte/request
budgets. Only 2xx, 4xx and 5xx responses with a clean final URL and
Content-Type are returned; redirects and transport faults reject the Promise.
The helper validates the framed status, URL, MIME and body before returning a
bounded string to QuickJS. The JavaScript binding exposes `ok`, `status`, `url`,
`type: 'basic'`, `text()`, `json()` and a minimal `headers.get/has` limited to
`Content-Type`; `statusText` is empty. `init.method` accepts GET only and rejects
other methods locally before any broker request. Request bodies, streaming,
XHR, CORS, and arbitrary request headers are not implemented. Cookies were
outside this milestone; §21 adds bounded session cookies for top-level/form
navigation while this script-fetch broker remains credentialless.

Fetch is available in startup scripts, click handlers and timer callbacks, and
resolved Promise jobs repaint the same isolated DOM. It remains independent of
the CSS/image Web assets toggle, like the startup script-source broker.

The loopback regression checks first-party JSON, UTF-8 text, relative URLs,
404 status/body, Promise jobs, and fetch-triggered repaint from a click handler.
The server verifies that cross-origin URLs, same-origin redirects to another URL,
and POST requests produce no extra HTTP request. Default-off script behavior is
checked before origin opt-in.

## 20. Native HTML form submission in local and isolated tabs

This milestone implements portable HTML form controls and submission in
`lib/form.cpp`, wired through the shared DOM bindings, the content-frame wire
protocol and `BrowserTab`. No new DLL analysis is claimed here; the browser
policy is fail-closed Linux code, not a reconstruction of EdgeHTML form
internals.

The shared form logic resolves explicit `form=id` ownership and disabled
fieldsets, collects successful controls in document order, honors submitter
`formaction`/`formmethod`/`formenctype`, handles checkboxes, radios, selects,
textareas, hidden/default controls and image-input coordinates, and encodes
`application/x-www-form-urlencoded` data with UTF-8 and CRLF line-ending rules.
URLs, fields, values and bodies are capped (8 KiB action URL, 256 fields, 64 KiB
per value, 128 KiB body). `GET` appends the encoded controls to the resolved
action URL and `POST` sends them as a bounded URL-encoded body with an explicit
`Content-Type`.

`validate_form_submission` is shared by the local tab path and the isolated
parent. It accepts only HTTP(S) same-origin GET/POST targets, or GET back to the
same local file for local pages; it rejects credentials, control characters,
backslashes, malformed bodies, unsupported methods/content types and
cross-origin targets. Local pages serialize forms from their live DOM after
script click handlers. Isolated static pages receive validated submit-control
rectangles in `ContentFrame.forms`; isolated scripted pages compute a fresh
`FormRequest` after their click handlers and the parent accepts at most one such
packet during a matching click before validating it again. In both isolated
paths a rejected form causes no navigation and no HTTP request.

The unit and loopback suites cover URL encoding, control collection, disabled
and unsupported controls, submitter overrides, caps, cross-origin rejection,
same-document/GET/POST navigation, Back history, static isolated forms,
scripted isolated form mutations, `preventDefault()` cancellation, a missing
form helper error, and verification that `fetch` POST remains rejected while
form POST navigates. Multipart/text enctypes, file uploads, `dialog` methods
and programmatic `submit()`/`requestSubmit()` remain unsupported.

## 21. Bounded in-memory session cookies

No new DLL analysis is claimed for this milestone. This is portable Linux
browser policy in `include/edgehtml/net.h` and `lib/net.cpp`, not a
reconstruction of EdgeHTML's cookie store, WinINet cookie identity, or network
privacy policy.

`CookieJar` stores at most 256 cookies, 4096 bytes per name+value, and 64 KiB of
accounted name/value/domain/path bytes; an outgoing `Cookie` header is capped
at 8192 bytes. Expired entries are pruned and the oldest-created matching
entries are evicted when adding a cookie would exceed a cap. The parser handles
one `Set-Cookie` value at a time (bounded to 8192 bytes): token-valid ASCII
names and printable ASCII values, `Domain`, `Path`, `Secure`, `HttpOnly`,
`Max-Age` and the common `Wdy, DD Mon YYYY HH:MM:SS GMT` `Expires` form.
Control bytes, DEL, non-ASCII and malformed names/values are rejected. Invalid
domains reject the cookie; a portable multi-label suffix check replaces a full
Public Suffix List. Host-only cookies, domain-suffix matching, IP-host exact
matching, default-path calculation, path-prefix matching, HTTPS-only `Secure`
delivery, `Max-Age` precedence over `Expires`, zero/negative max-age deletion,
replacement by name/domain/path, and a 400-day future-expiry cap are enforced.
Matching cookies are emitted longest path first, then by creation sequence.
`HttpOnly` is recorded but there is no script-visible cookie API.

HTTP(S) fetches attach matching cookies and ingest response `Set-Cookie`
headers on both the custom transport path and the libcurl path.
`NetRequestOptions::allow_cookies = false` disables both behaviors and also
removes any caller-supplied `Cookie` header. Libcurl redirects are followed one
hop at a time so every 3xx response can store cookies and the next hop
recomputes its `Cookie` header from the jar. 301/302 POST and 303 (except HEAD)
rewrite to GET and drop the body/content headers; 307/308 preserve method and
body. Redirects to non-HTTP(S), credentials, unsafe characters or oversized
targets are rejected. `Referer`, `Cookie` and `Authorization` are cleared across
origins. The pre-existing explicit `NetRequestOptions::cookie_file` libcurl
passthrough remains a low-level option gated by `allow_cookies`; browser tabs
never set it, so all browser cookies are session-only and in memory.

`BrowserOptions::cookie_jar` lets tabs share a jar; the GTK desktop `App`
creates one per window and passes it to every tab, while a null option creates
a private jar per tab. The isolated content broker's script/asset/fetch
requests set `allow_cookies` false, preserving its credentialless boundary.
Top-level document loads and native form submissions run in the parent tab and
therefore use the shared jar. No `document.cookie`, disk persistence, SameSite
policy, site-for-cookies partitioning, or full public-suffix list is claimed.

The unit suite adds policy checks for host/path/Secure matching, rejected
domains and injection bytes, expiry and deletion, replacement, eviction/header
caps, transport injection/ingestion, credentialless header stripping, shared
and private tab jars. The loopback suite now gives the two fixture origins
different hosts (`127.0.0.2` and `127.0.0.1`) as well as ports, and drives
isolated desktop tabs through login cookie storage, host/path/Secure filtering,
per-hop redirect `Set-Cookie`, shared-tab visibility, form POST cookie delivery,
a login form POST followed by a 303 redirect with a fresh cookie and converted
GET, and a cross-origin redirect whose host-only cookie is neither sent to the
other host nor stored there.

## 22. Bounded resource cache and revalidation

No new DLL behavior is claimed for this milestone. `ResourceFetcher` now has a
portable, session-only cache for successful GET responses from HTTP(S) and local
files. It holds at most 32 entries, 2 MiB per response body and 8 MiB of cached
bodies in total, with least-recently-used eviction. `use_cache = false` bypasses
both lookup and storage; `force_revalidation` bypasses a fresh entry and sends
available `If-None-Match` and `If-Modified-Since` validators.

HTTP freshness uses `Cache-Control` `max-age`/`s-maxage`, `Expires`, `no-cache`,
`no-store` and `Vary: *`. A `304 Not Modified` response merges its headers into
the cached response and returns the cached body with status 200. Cache keys
include the request URL, method, user agent, referer, request-header/cookie
state, redirect policy and TLS-verification mode, so credentialed, variant or
differently verified responses do not share entries accidentally. Responses with
credentialed `Set-Cookie`, cross-origin final URLs or `Vary: *` are not retained.
Response headers are capped at 128 KiB and 256 fields, and cached header bytes
count toward the 8 MiB cache budget, so a hostile server cannot grow memory
without bound through headers. Conditional
headers are removed when a redirect changes origin. Page subresource and
isolated broker loaders that explicitly set `use_cache = false` retain their
bypass behavior. `BrowserTab` top-level GET document loads use the cache, and
`reload()` sets `force_revalidation` for conditional revalidation.

The unit suite covers fresh hits, forced and `no-cache` revalidation, `Vary`
variants, credential separation, TLS-verification separation, cross-origin
redirect refusal, LRU bounds, and browser-level cache reuse plus reload
revalidation.
These are portable Linux caching policies, not a reconstruction of WinINet's
cache or EdgeHTML's HTTP cache internals.

## 23. Recursive CSS `@import` loading

The CSS tokenizer and stylesheet parser already preserve `@import` at-rules and
their `String`/`Uri` URL tokens. `PageResources` now loads those imports
recursively for both `<style>` and linked stylesheets. Each import resolves
against the importing stylesheet's final URL, including after redirects, and
uses the existing media-query evaluator for optional import conditions.
Imported sheets are added before the importing sheet's own rules so the normal
cascade order is retained.

The active stylesheet stack suppresses direct and indirect cycles. The existing
64-load resource budget bounds nested imports, failed loads, and repeated
non-cyclic imports. Remote/local file permissions and response size limits are
inherited from the containing page; this is not a new CORS or CSS security
policy. CSS `url()` resources and import `layer`/`supports` modifiers remain
outside this milestone.

Tests cover local relative imports and a mocked nested HTTP import with
relative base URLs, a print-only import that is not requested, a cycle back to
the active parent sheet, and the expected three-request total and rendered
pixels.

## 24. CSS background images

No new DLL behavior is claimed for this milestone. The style engine now keeps
the first background-image layer from `background-image` and the `background`
shorthand, together with `background-repeat`, `background-position` and
`background-size` (`auto`, `cover`, `contain`, or one/two lengths and
percentages). Only `url()` values are modeled; gradients and multiple layers
are ignored, and `background-attachment`/`background-clip`/`background-origin`
are accepted but not applied.

`PageResources` resolves background URLs against the document base URL after
the cascade has run, shares the `<img>` decode cache, and loads them through the
same 64-load / 16-MiB-pixel budgets and network/file policy as other page
resources. The rasterizer paints the image over the background colour, clipped
to the border box, positioned within the padding box, tiled per
`background-repeat` with nearest-neighbour scaling (matching the existing
replaced-image path). `--no-images` disables background images as well.

Tests cover longhand and shorthand parsing, repeat/no-repeat, keyword
positioning, `cover` and explicit sizes, the load-images switch, and a
Bubblewrap broker page that paints a same-origin background image while
cross-origin URLs remain blocked.

## 25. CSS Grid layout

No new DLL behavior is claimed for this milestone. The style engine accepts
`display: grid`/`inline-grid`, `grid-template-columns`/`grid-template-rows`
(lengths, percentages, `fr`, `auto`/content keywords, bounded `repeat()`),
`grid-auto-rows` and `gap`. Track lists are capped at 64 entries and `repeat()`
nesting at four levels.

The layout engine treats grid containers as block-level boxes and auto-places
items row-major. Column tracks resolve fixed lengths first, then `fr` tracks
share the remainder (or `auto` tracks share it when no fraction is present).
Each item is laid out at its column width; row heights come from the tallest
item, explicit template rows, `grid-auto-rows`, or a share of a definite
container height for `fr` rows. Items are shifted into their cells and
auto-height items stretch to the row by default; `align-items: center`/`end`
are honored. White-space-only text runs no longer generate flex/grid items.
Explicit line/area placement, named lines, `minmax()`, subgrid and masonry are
not modeled, and `row-gap`/`column-gap` share the single stored gap.

Tests cover track parsing (`fr`, fixed, percentage, auto, `repeat()`, gap),
rendered pixel positions for fixed/`1fr` columns, column and row gaps, implicit
rows, and a Bubblewrap broker page that paints two grid cells at their expected
pixels.

## 26. Explicit CSS Grid placement

No new DLL behavior is claimed for this milestone. `grid-column`/`grid-row`
(and their `-start`/`-end` longhands) accept positive line numbers, negative
lines counted from the end of the explicit grid (-1 is the final line),
`span N`, and slash-separated start/end pairs. Named lines and named areas are
accepted syntactically but treated as auto.

Placement builds a bounded occupancy grid (64 columns, 1024 rows). Items with
definite positions are placed in document order, then auto items search
row-major from the placement cursor; fully auto items wrap at the explicit
column count, while a span wider than the grid or an explicit line can create
implicit columns. Spanned cells share the summed track widths and row heights,
and `align-items` stretch/center/end apply within the spanned row.

## 27. Named CSS Grid lines and areas

No new DLL behavior is claimed for this milestone. Track lists now accept
`[name ...]` line-name brackets (up to eight names per line), stored per line in
`grid_column_line_names`/`grid_row_line_names`. `grid-column`/`grid-row` (and
longhands) accept a named line in either half, resolved to the first matching
line. `grid-template-areas` parses string rows into a bounded name matrix (64
rows by 64 cells, `.` runs are null cells), and `grid-area: <name>` places an
item across the bounding rectangle of that name. `grid-area` also accepts the
four-value `row-start / column-start / row-end / column-end` form.

Line-name occurrence counts (`foo 2`), repeated names inside `repeat()`, the
`grid-template`/`grid` shorthands and implicit named lines are not modeled.

Tests cover bracket-name storage, area-matrix parsing, named start/end
placement, `grid-area` naming, rendered area rectangles spanning multiple
columns/rows, named-line track selection, and a Bubblewrap broker page that
places a cell through a named line.

## 28. Multipart/form-data and text/plain form encodings

No new DLL behavior is claimed for this milestone. Successful controls are now
collected first and serialized per enctype: URL-encoded (as before),
`multipart/form-data` with a deterministic, collision-checked boundary and
CR/LF/quote-escaped field names, or `text/plain` (`name=value\r\n`). GET
submissions always use URL encoding. The collected UTF-8 payload is bounded
before serialization, and the final body by the existing 128 KiB limit.

Untrusted submissions from isolated helpers are validated before navigation:
the content type must be exactly `application/x-www-form-urlencoded`,
`text/plain`, or `multipart/form-data` with a 1-70 character RFC 2046 boundary;
multipart bodies must start and end with the declared delimiters and contain
bounded, header-terminated parts. CR/LF are no longer rejected inside request
bodies on the sandbox wire (they are required by multipart), while URLs and
content types keep the strict control-byte check. `ContentFormAction` now
carries the content type so static isolated form rectangles preserve it, and
`BrowserTab::load` sends it as the POST `Content-Type`.

Tests cover longhand/shorthand enctype handling, multipart boundary and part
structure, text/plain serialization, GET forcing URL encoding, wire
round-trips, rejection of mismatched boundaries and header-injection content
types, and a Bubblewrap broker page that receives a multipart POST body.

## 29. document.cookie

No new DLL behavior is claimed for this milestone. The shared ES5 bindings
expose `document.cookie` through two host operations (`cookie`, `setCookie`).
`CookieJar` gained a script-facing view: the getter returns matching non-
HttpOnly cookies for the document URL, and the setter parses one assignment
with the existing bounded cookie parser while ignoring `HttpOnly` and refusing
to overwrite an HttpOnly cookie with the same name/domain/path. `Secure`,
`Domain`, `Path` and expiry handling are shared with `Set-Cookie`, and file
documents get no cookies.

Trusted local pages back the binding directly with the tab's shared jar. In the
sandbox, the helper has no jar: it sends a bounded `CookieRequest` over the
existing synchronous child/parent channel and the parent answers from the jar
for the isolated document's origin only (during document startup, clicks and
timers). The helper holds no cookie state, and asset/script/fetch broker
requests remain credentialless.

Tests cover HttpOnly hiding and overwrite refusal, script-created cookies,
path/domain/Secure scoping, file URL refusal, binding round-trips, the
fail-closed behavior without a jar, and a Bubblewrap scripted page whose
`document.cookie` assignment is read back and sent on the next HTTP request.

## 30. Content-Security-Policy enforcement and CORS validation

No new DLL behavior is claimed for this milestone. `csp.h`/`csp.cpp` implement a
bounded policy parser (8 KiB header, 8 policies, 32 directives, 64 sources) and
matcher for `default-src`, `script-src[-elem]`, `style-src[-elem]`, `img-src`,
`connect-src`, `font-src`, `media-src`, `object-src` and `frame-src`/`child-src`.
Sources support `'none'`, `'self'`, `'unsafe-inline'`, `*`, scheme sources and
host sources with optional scheme, port, path and `*.` wildcard. Every policy in
a combined header must allow a request; nonces, hashes, `'strict-dynamic'`,
report-only delivery and inline style attributes are not modeled.

The parent joins the document's CSP headers and passes them to the isolated
helper as a `csp\0markup` document payload. The helper enforces the policy for
inline and external scripts (including inline event handlers), inline `<style>`,
linked stylesheets and `@import`, `<img>`, CSS background images and script
`fetch`. Script `fetch` may now request cross-origin HTTP(S) URLs: the parent
sends an `Origin` header, stays credentialless and never follows redirects, and
only returns the response when `Access-Control-Allow-Origin` is `*` or exactly
the document origin. Other subresources remain restricted to the document
origin as a deliberate sandbox policy.

Tests cover directive fallback, `'none'`, `'self'`, wildcard hosts, scheme and
host/port/path sources, data: images, multiple-policy intersection, CORS header
matching, a Bubblewrap render where an inline style and cross-origin image are
blocked while same-origin CSS/image load, an isolated script page where inline
scripts and `connect-src` fetch are blocked while the external script runs, and
a cross-origin fetch that succeeds with ACAO and fails without it.

## 31. DOM mutation and event bindings

No new DLL behavior is claimed for this milestone; the bindings remain a
portable subset, not the EdgeHTML DOM ABI. The shared ES5 bootstrap now supports
`document.title` assignment (creating a title element when absent),
`document.createElement`, `document.querySelectorAll`, and on nodes
`appendChild`, `insertBefore`, `removeChild`, `children`, `firstElementChild`,
`classList` (`add`/`remove`/`toggle`/`contains`), `dispatchEvent(type)` and
`click()`.

The host implements these against the existing DOM: created and removed nodes
are retained in a bounded ownership pool (4096 entries, shared with detached
subtrees) so JavaScript handles stay valid, insertion rejects self/ancestor
cycles and non-container parents, and the handle table keeps its 4096-entry
cap. Event dispatch reuses the existing bubbling machinery, so listeners and
inline handlers work for arbitrary event types.

Tests cover title setting, element creation with attributes/text/classes,
insertion order, child enumeration, selector lists, custom event dispatch,
removal with handle retention, cycle rejection, and a Bubblewrap scripted page
whose appended element paints at the expected pixel.

## 32. CSP nonces, sha256 hashes and style attributes

No new DLL behavior is claimed. Directive sources now retain `'nonce-...'` and
`'sha256-...'` values. Inline elements are authorized by a matching nonce or by
the base64 SHA-256 of their exact UTF-8 text (a bounded in-tree SHA-256
implementation); per CSP, the presence of a nonce or hash source disables
`'unsafe-inline'` for that directive. `sha384`/`sha512`, `'unsafe-hashes'` and
report-only delivery remain unmodeled.

`<script>` elements pass their nonce through `PageScript`'s script policy, and
`<style>` elements are checked with their text and nonce. `style=""` attributes
are gated through `style-src-attr` -> `style-src` -> `default-src`; a blocked
attribute is ignored by the cascade while stylesheet rules still apply. Inline
event handlers continue to require `'unsafe-inline'` (nonces do not apply).

Tests cover nonce and hash authorization, wrong nonce/content rejection,
`'unsafe-inline'` suppression, attribute-chain fallback, a render where a style
attribute is blocked but an external stylesheet still applies, and a Bubblewrap
page where nonce and hash scripts run while unmarked inline scripts do not.

## 33. EdgeHTML DOCTYPE classification (`CMarkupVersion`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Pseudocode dump of the functions
below: `../source-material/ida/work/edgehtml.quirks.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CMarkupVersion::s_IsStandardsDoctypeDeclaration` | `0x1804D7E20` | `edgehtml::is_standards_doctype` |
| `CMarkupVersion::s_IsAlmostStandardsDoctypeDeclaration` | `0x1804D7D98` | `edgehtml::is_almost_standards_doctype` |
| `CHtml5TreeConstructor::HandleDoctypeToken` | `0x18041C460` | `edgehtml::is_quirky_public_id`, `is_quirky_system_id` |
| `CHtml5TreeConstructor::PushDoctype` | `0x18041C050` | serialization observed; not ported |
| `CMarkupVersion::SetDoctype` | `0x1804D7D40` | mode flags observed (`+24` quirks, `+27` standards, `+28` almost-standards, `+29` seen) |
| `CMarkupVersion::_ShouldUseQuirksLayoutEmulation` | `0x18033DD6C` | not ported (host-behaviour gated) |
| `CDocument::get_compatMode` | `0x180573FA0` | not ported |

Recovered behaviour:

* **Standards heuristic** - case-insensitive substring tests over the
  serialized DOCTYPE. Requires a 9-character `<!DOCTYPE` prefix, then accepts
  `DTD XHTML`, or `DTD HTML 4` together with `http://`; treats `DTD HTML 4.`
  as standards unless ` Transitional//` or ` Frameset//` follows; otherwise
  rejects ` HTML 2`, ` HTML 3`, ` HTML 4`, `DTD HTML//`, `DTD W3 HTML//`,
  `DTD HTML EXP`, ` HTML plus` and `DOCTYPE NETSC`. This is EdgeHTML's own
  heuristic, not the WHATWG doctype algorithm.
* **Almost-standards heuristic** - `DTD XHTML 1.0`, or `DTD HTML 4.0` plus
  `http://`, and then ` Transitional//` or ` Frameset//`.
* **Quirky identifiers** - the tree constructor checks case-insensitive
  equality against `-//W3O//DTD W3 HTML Strict 3.0//EN//`,
  `-/W3C/DTD HTML 4.0 Transitional/EN` and `HTML`, then scans 54 quirky
  PUBLIC-ID prefixes from `off_1812B43E8` when the identifier is at least 19
  characters. The prefix table was read verbatim from the image with
  `../source-material/ida/extract_quirky_prefixes.py` (no IDA). The IBM
  `ibmxhtml1-transitional.dtd` system identifier is also quirky.

Wiring: `lib/html_parser.cpp:doctype_is_quirks` now uses the recovered
predicates - almost-standards wins (CSS1Compat), then the explicit quirky
identifiers, then the standards heuristic, otherwise quirks. This changes one
observable behaviour: `-//W3C//DTD HTML 4.01 Transitional//EN` without a system
identifier is quirks (EdgeHTML only counts `DTD HTML 4.0` + `http://` as
almost-standards), where the previous WHATWG port called it limited-quirks.
`CMarkupVersion`'s vtable was resolved from the image without IDA:
`PushDoctype` calls slot 2 (`SetDoctype`, `0x1804D7D40`), and `SetQuirksMode`
calls slot 4 (`SetParserQuirksEmulation`, `0x180570790`) and slot 7
(`FinalizeQuirksEmulation`, `0x180561960`); vtable RVA `0x12271e0`.
`_ShouldUseQuirksLayoutEmulation` (`0x18033DD6C`) still gates quirks-layout
emulation for legacy document modes on host behaviour, which is not modeled.

Tests (`tests/test_main.cpp`) pin the three predicates: standards/non-standards
doctypes, almost-standards with and without a system identifier, the 54-prefix
list, the 19-character minimum, the equality list, the IBM system identifier,
and the divergence where EdgeHTML accepts arbitrary text containing
`DTD HTML 4.` as standards.

## 34. CSS selector parsing constraints (`CssSelectorParser`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Pseudocode dump:
`../source-material/ida/work/edgehtml.css-selectors.pseudocode.txt`.

| Function | Address | Observation |
|---|---|---|
| `CssSelectorParser::HandleAttributeSelector` | `0x180437890` | after the attribute name and operator, the value token must be a string (`23`) or identifier (`1`); after the value only whitespace may precede `]`. There is no `i`/`s` case flag. Namespace prefixes go through `GetNamespaceAndLocalName` / `LookupNamespaceAtomAndURI`. `[id=value]` is folded into the selector id via `SetIdOnSelector`. |
| `CssSelectorParser::HandlePseudoSelector` | `0x18034E2F0` | compared in §65 (`:not()` grammar) and §93 (`-ms-lang` alias). |
| `CssSelectorParser::HandleNthPseudoSelector` | `0x180469468` | accumulates only number, identifier (only directly after a number), `+`/`-`, dimension and whitespace tokens, then calls `CNthSelectorPart::LoadParam` on the text; `of S` cannot be expressed. |
| `CssSelectorParser::HandleLangPseudoSelector` | `0x1804F39E8` | dumped for reference; not yet compared in detail. |
| `CssSelectorParser::HandleSimpleSelectorSequenceAfterPseudoElement` | `0x1804E05B0` | dumped for reference; not yet compared in detail. |
| `CssParser::ParseKeyframeSelector` | `0x18041BDD0` | dumped for reference; not yet compared in detail. |

Ported this pass: `lib/css_parser.cpp:parse_attribute_selector` now accepts only a
string or identifier value and rejects `[attr=value i]` / `[attr=value s]`.
`MSEdge+` previously accepted numbers, dimensions, percentages and hashes as
values and the Selectors 4 case flags, none of which EdgeHTML 1809 parses.

Not yet ported: namespace-qualified attribute selectors (`[ns|attr]`,
`[*|attr]`, `[|attr]`) are handled by EdgeHTML but `AttributeSelector` has no
namespace field in `MSEdge+`.

## 35. `:nth-*()` argument parsing (`CNthSelectorPart::LoadParam`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Pseudocode dump:
`../source-material/ida/work/edgehtml.css-declarations.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CNthSelectorPart::LoadParam` | `0x1804695C0` | `lib/css_parser.cpp:parse_nth_expression` |
| `CssDeclarationParser::ParseOneDeclaration` | `0x18036D7A0` | dumped; not yet compared in detail |
| `CssDeclarationParser::ParseOneValueCore` | `0x18036E0F0` | dumped; not yet compared in detail |
| `CssDeclarationParser::ParseOneValue` | `0x18084EB5C` | dumped; not yet compared in detail |
| `CssParser::HandleDeclaration` | `0x18041B9EC` | dumped; not yet compared in detail |
| `CssParser::HandleInvalidDeclaration` | `0x18054B114` | dumped; not yet compared in detail |

Recovered grammar (state machine, not the WHATWG `<an+b>` algorithm): an
optional sign, digits, an optional `n`, optional whitespace, an optional sign and
digits. `odd`/`even` are matched case-insensitively as complete strings first.
Whitespace is accepted only after `n` and before the offset; the sign may be
followed by whitespace (`2n+ 1`). Accumulated integers saturate at
`0x7FFFFFFF` / `0x80000000`. A positive coefficient with a negative offset is
normalized (`2n-1` becomes `2n+1`).

Ported divergences: `MSEdge+` previously stripped all whitespace, so it accepted
`2 n`, `+ 2n` and leading whitespace; EdgeHTML rejects all three. It also
rejected integers above `100000000` instead of saturating. The selector call
site now reproduces the original token accumulation (a leading space is kept,
the trailing whitespace token is not appended). Tests cover the accepted and
rejected forms plus the saturation and normalization cases.

## 36. CSS declaration parsing (`CssDeclarationParser`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Pseudocode dump:
`../source-material/ida/work/edgehtml.css-declarations.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CssDeclarationParser::ParseOneDeclaration` | `0x18036D7A0` | property-token rule in `lib/css_parser.cpp:parse_declaration_list` |
| `CssDeclarationParser::ParseOneValueCore` | `0x18036E0F0` | Bang / `!important` rule |
| `CssDeclarationParser::ParseOneValue` | `0x18084EB5C` | dumped; not compared in detail |
| `CssParser::HandleDeclaration` | `0x18041B9EC` | dumped; not compared in detail |
| `CssParser::HandleInvalidDeclaration` | `0x18054B114` | dumped; not compared in detail |

Recovered behaviour:

* The property name is exactly one identifier token; whitespace may surround
  it, but a second identifier before the colon invalidates the declaration.
  Unknown properties and `--custom` properties are registered (expando /
  `RegisterProperty`), not rejected.
* Value collection stops at the first Bang token (regardless of nesting), at a
  top-level `;` or `}`, or at EOF.
* After a Bang: optional whitespace, the keyword `important`
  (case-insensitive), then only `;`, `}` or EOF. Anything else discards the
  whole declaration; success sets the important bit.
* `@font-face` / viewport / dialog declaration contexts reject `!important`
  (context != 0). Not ported: `parse_declaration_list` has no context
  parameter.

Ported divergences: `co lor: red` previously produced a `color` declaration;
`color: red !important x` and `color: red !foo` were previously kept as normal
declarations, while EdgeHTML discards them. Tests cover both rules, the nested
Bang case (`rgb(1 ! 2)`), and spaced `! important`.

## 37. HTML tree construction: InBody form and anchor start tags

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Pseudocode dump:
`../source-material/ida/work/edgehtml.treebuilder.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CInBodyInsertionMode::HandleStartForm` | `0x18018AE60` | `lib/html_parser.cpp` in-body form start tag |
| `CInBodyInsertionMode::ClosePIfOneIsInButtonScope` | `0x18018D428` | existing `close_p_element` call |
| `CInBodyInsertionMode::StartAnchor` | `0x18018E610` | in-body `<a>` start tag |
| `CInBodyInsertionMode::EndFormToken` | `0x18018EF50` | dumped; not ported |
| `CInBodyInsertionMode::EndBrToken` | `0x18031EF60` | dumped; tail call not recovered |

Recovered behaviour:

* `StartAnchor` reports a parse error when an `<a>` is present in the active
  formatting list after the last marker, then reconstructs the list, inserts the
  element and pushes it. It does **not** run the adoption agency algorithm or
  remove the existing element, so nested `<a>` elements are kept.
* `HandleStartForm` searches the open-elements stack for `template` (tag
  `135`). When the form pointer is set but no template is open it reports a
  parse error, then closes `p` in button scope, inserts the form, and replaces
  the pointer only when no template was open. Nested `<form>` elements are
  kept.

Tag-number note: the `ELEMENT_TAG` enum is empty in the saved type library, so
`135 = template` and `44 = form` are inferred from the spec-shaped branches
(`HandleStartForm`'s pointer rule uses the template condition, and
`EndFormToken`'s second branch pops until tag `44`). Confirmed numbers:
`2 = a`, `18 = body`, `87 = p`. The full enum dump is
`../source-material/ida/work/edgehtml.enums.txt` (1137 enums, produced from the
saved database by `../source-material/ida/dump_enums.py`).

Ported: both start-tag rules. `MSEdge+` previously followed the specification
(removing the prior `<a>` after the adoption agency, and ignoring `<form>` when
the pointer was set).

Not ported: `EndFormToken` - its template branch and `PopElementUntil` target
were not fully resolved; `EndBrToken` is a parse-error thunk whose tail call
Hex-Rays did not recover.

## 38. Adoption agency algorithm (`CInBodyInsertionMode`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Pseudocode dump:
`../source-material/ida/work/edgehtml.adoption.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CInBodyInsertionMode::AdoptionAgencyAlgorithm` | `0x18018E770` | `lib/html_parser.cpp:adoption_agency` (inner-loop cap, final insert) |
| `CInBodyInsertionMode::CloseUpToTargetAndClearUpToMarker` | `0x18018F680` | matches existing close/pop logic; no change |
| `CInBodyInsertionMode::CreateElementAndInsertMarker` | `0x18018F770` | matches existing reconstruct/insert/marker logic; no change |
| `CInBodyInsertionMode::CloseUpToTargetWithScope` (`CHtmTag*`) | `0x1804C13C0` | thunk |
| `CInBodyInsertionMode::CloseUpToTargetWithScope` (`ELEMENT_TAG`) | `0x1804C13D0` | dumped; pop-until-target logic not ported |

Recovered differences from the HTML adoption agency:

* the inner loop is capped at **three iterations** (the specification leaves it
  unbounded);
* the final insert of the last node uses the appropriate insertion place with
  the common ancestor as override target, so a table-related ancestor
  foster-parents instead of appending;
* a missing / not-in-scope / not-current formatting element produces parse
  errors but does **not** return early.

Ported: the three-iteration cap (replacing an earlier ad-hoc "remove after
three" behaviour) and the foster-parent decision. The existing adoption-agency
tests all pass. A targeted test could not be constructed: the foster branch
needs a table-related element directly below the formatting element, and the
table-context stack clearing makes that state hard to reach.

Not ported: the missing early returns.

## 39. InBody end tags: `</br>`, `</body>`, `</html>`

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump (with a forced disassembly for
`EndBrToken`): `../source-material/ida/work/edgehtml.endtags.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CInBodyInsertionMode::EndBrToken` | `0x18031EF60` | `lib/html_parser.cpp` end tag `br` |
| `CInBodyInsertionMode::EndBodyToken` | `0x1804C66A0` | end tag `body` |
| `CInBodyInsertionMode::EndHtmlToken` | `0x18031CA90` | end tag `html` |

Recovered behaviour:

* `EndBrToken` is not a noreturn thunk (Hex-Rays had failed on it): the
  disassembly shows `ParseError(1522)` at `0x18031EF87`, then
  `CreateEmptyElementAfterReconstruct` with an empty tag record. It is the
  `<br>` start-tag behaviour preceded by a parse error.
* `EndBodyToken` zeroes a flag, reports `1509` when `body` is not in scope,
  walks the open stack reporting `1521` for elements outside the allowed set
  when parse-error checking is enabled, then sets the insertion mode to
  after-body. Unlike the specification, it does **not** ignore the token when
  `body` is out of scope.
* `EndHtmlToken` calls `EndBodyToken` and, on success with the flag clear, sets
  the tree constructor's reprocess byte (`+105`).

Ported: the `</br>` parse error, and the unconditional switch to after-body for
`</body>`/`</html>` (an error is recorded when `body` is out of scope). Tests
assert the inserted `<br>` and the recorded error.

## 40. CSS custom properties and `var()`

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Pseudocode dump:
`../source-material/ida/work/edgehtml.css-declarations.pseudocode.txt`.

| Function | Address | Observation |
|---|---|---|
| `CssDeclarationParser::ParseOneValueCore` | `0x18036E0F0` | value tokens containing a `var` function set a flag (`v79`); for the style context the property-specific parser is bypassed |
| `CssDeclarationParser::ParseOneDeclaration` | `0x18036D7A0` | unknown property names are registered as expandos; `--*` names go through `IsCssVariableName` + `CssPropertyRegistry::RegisterProperty` |

Ported: `MSEdge+` now collects `--*` declarations from the cascade (inherited
by descendants) and substitutes `var(--name[, fallback])` in declaration values
before applying them. Unresolvable references and reference cycles (depth cap
8) drop the declaration, matching invalid-at-computed-value-time.
`ComputedStyle::custom_properties` carries the resolved map. Tests cover
inline use, inheritance from an ancestor, the fallback form and a cycle.

Not ported: the full typed value parser and the remaining
property-specific validation details.

## 41. `:lang()` parsing and matching (`HandleLangPseudoSelector`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Pseudocode dump:
`../source-material/ida/work/edgehtml.css-selectors.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CssSelectorParser::HandleLangPseudoSelector` | `0x1804F39E8` | `lib/css_parser.cpp` pseudo parsing and language matching |

Recovered behaviour:

* A second `:lang()` in the same compound selector is rejected (selector flag
  bit 2 at `a3+36`).
* The multi-range path builds a `CMsLangSelectorPart` from a comma-separated
  list of identifier tokens, skipping whitespace between them.
* The single-range path requires an identifier token and stores it in a
  `CLangSelectorPart`.
* The pseudo must terminate with `)` (token `18`).

Ported: duplicate-`:lang()` rejection and comma-list matching (a range list
matches when any range matches the element's language). Tests cover
`:lang(fr, en)`, a non-matching list, and the rejected duplicate.

## 42. Pseudo-classes after a pseudo-element

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Pseudocode dump:
`../source-material/ida/work/edgehtml.css-selectors.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CssSelectorParser::HandleSimpleSelectorSequenceAfterPseudoElement` | `0x1804E05B0` | `lib/css_parser.cpp:parse_compound_cursor` |

Recovered behaviour: after a pseudo-element the parser consumes following
colon sequences and accepts only the keywords `hover`, `active` and `checked`
(setting selector flags at `+37` bits `0x10`/`0x20` and `+38` bit `0x80`);
anything else is an error. A per-pseudo-element kind table gates whether the
sequence is parsed at all; its numeric kind mapping is not resolved, so
`MSEdge+` applies the rule to every pseudo-element.

Ported: `:hover`/`:active`/`:checked` acceptance after a pseudo-element and
rejection of other pseudo-classes or a second pseudo-element. Tests cover
`a::before:hover`, `a:before:checked`, `a::before:focus` (rejected) and
`a::before::after` (rejected).

## 43. `@keyframes` selector lists (`ParseKeyframeSelector`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Pseudocode dump:
`../source-material/ida/work/edgehtml.css-selectors.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CssParser::ParseKeyframeSelector` | `0x18041BDD0` | `lib/css_parser.cpp:parse_keyframe_selector_list` |

Recovered behaviour: a comma-separated list of keyframe selectors.
`from`/`to` are matched case-insensitively (0.0 / 1.0), percentages are divided
by 100, and a single preceding `-` negates the next number or percentage. Plain
numbers are accepted only when the caller's flag allows them. A leading,
trailing or doubled comma, an unknown keyword, a second minus, or any other
token invalidates the whole list. Accepted frames have their declarations parsed
into `CssKeyframeRule` entries.

Not resolved: the caller's boolean flag (allow plain numbers) -
`MSEdge+` passes false - and range clamping (EdgeHTML does not clamp: `150%`
becomes `1.5`).

Tests: from/to/percentage/negative parsing, declaration capture, and rejection
of a trailing comma, a plain number and an unknown keyword.

## 44. Pseudo-class name set (`AddPseudoFromPartMap`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Pseudocode dump:
`../source-material/ida/work/edgehtml.pseudomap.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CssSelectorParser::AddPseudoFromPartMap` | `0x18034E950` | `lib/css_parser.cpp:kPseudoPartMap` (§94) |
| `CssSelectorParser::VerifySelector` | `0x18051C1E0` | dumped; not yet compared in detail |

The map at `off_1812B1760` holds 63 `{WCHAR* name, handler}` entries, walked
linearly with case-insensitive comparison. Names extracted from the DLL
(no IDA): `link`, `visited`, `first-letter`, `first-line`, `first-child`, `focus`,
`before`, `after`, `active`, `hover`, `empty`, `last-child`, `only-child`,
`root`, `first-of-type`, `last-of-type`, `only-of-type`, `enabled`, `disabled`,
`checked`, `indeterminate`, `target`, `selection`, `-ms-keyboard-active`,
`-ms-input-placeholder`, `-webkit-input-placeholder`, `-ms-clear`,
`-webkit-search-cancel-button`, `-webkit-search-decoration`,
`-webkit-search-results-decoration`, `-webkit-search-results-button`,
`-ms-reveal`, `-ms-expand`, `-ms-browse`, `-ms-check`, `-ms-value`, `-ms-fill`,
`-ms-fill-lower`, `-ms-fill-upper`, `-ms-thumb`, `-webkit-slider-thumb`,
`-ms-ticks-after`, `-ms-ticks-before`, `-ms-track`, `-ms-tooltip`,
`-webkit-scrollbar`, `valid`, `invalid`, `required`, `optional`, `fullscreen`,
`-webkit-full-screen`, `backdrop`, `-webkit-autofill`, `-webkit-meter-bar`,
`-webkit-meter-inner-element`, `-webkit-meter-optimum-value`,
`-webkit-meter-suboptimum-value`, `-webkit-meter-even-less-good-value`,
`in-range`, `out-of-range`, `read-write`, `read-only`.

Ported: the names `MSEdge+` supports but EdgeHTML does not (`:is`, `:where`,
`:has`, `:matches`, `:any`, `:-webkit-any`, `:focus-within`, `:focus-visible`,
`:any-link`) are rejected by the selector parser, matching the original's
invalid-selector result. §94 extracts the handler of every entry and makes the
map the exact acceptance set.

Not yet ported: the pseudo-classes EdgeHTML has that `MSEdge+` lacks
(`indeterminate`, `selection`, the `-ms-*`/`-webkit-*` set, `valid`, `invalid`,
`required`, `optional`, `fullscreen`, `backdrop`, `autofill`, `in-range`,
`out-of-range`, `read-write`, `read-only`).

## 45. DOM attribute name matching (`Tree::Attribute`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Pseudocode dump:
`../source-material/ida/work/edgehtml.dom-attrs.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `Tree::Attribute::GetAttributeNode(ElementNode*, TextSpan)` | `0x1800D9554` | `lib/dom.cpp:Node::get_attribute` |
| `Tree::Attribute::RemoveAttribute(ElementNode*, TextSpan)` | `0x18004710C` | `Node::remove_attribute` |
| `Tree::Attribute::GetAttributeNodeNSLegacy` | `0x1800D95E0` | namespace-aware exact-name lookup rule |

Recovered: the non-atomized path builds a qualified name and calls the
namespace-aware legacy lookup, so attribute identity includes the namespace.
HTML attribute names are ASCII case-insensitive; foreign (SVG/MathML) names are
matched exactly.

Ported: `get_attribute`, `set_attribute` and `remove_attribute` compare
case-insensitively only for HTML-namespace elements; foreign elements match
exactly. Tests cover `ID` on a `div` and exact matching of `data-x` / `DATA-X`
on an `svg` element.

Not ported: the atom fast path selected by `byte_18170EE23` bit 2 (an internal
optimization), and the HTML parser's SVG foreign-attribute case adjustment
(attribute names arrive lowercased, so camelCase SVG names are stored
lowercase).

## 46. `:read-write` / `:read-only` (`CWritableSelectorPart`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dumps:
`edgehtml.formstate.pseudocode.txt`, `edgehtml.formstate-match.pseudocode.txt`,
`edgehtml.readwrite.pseudocode.txt`, `edgehtml.eligible.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CReadOnlySelectorPart::Match` | `0x18084DDF0` | `PseudoClassKind::ReadOnly` |
| `CReadWriteSelectorPart::Match` | `0x18084DE00` | `PseudoClassKind::ReadWrite` |
| `CWritableSelectorPart::MatchReadWriteOrReadOnlySelector` | `0x18084E30C` | the matching formula |
| `CInput::IsReadOnlyEligible` | `0x180087554` | input eligibility |

Recovered:

* `input`: eligible when its type is text-like-and-not-hidden or a date/time
  control; then read-write means the read-only flag is clear. An **ineligible**
  input (for example `checkbox`) matches **neither** pseudo-class, while the
  specification makes it `:read-only`.
* `textarea`: read-write means its read-only flag is clear.
* any other element: read-write equals content editability derived from the
  `contenteditable` attribute.
* `:read-only` is the complement of `:read-write` in each eligible case.

Ported with documented approximations: eligibility uses the type set
`text/search/url/tel/email/password/number/date/month/week/time/datetime-local`
(absent type = text); the read-only flag is modelled as the `readonly` or
`disabled` attribute; content editability is the element's own
`contenteditable` attribute (empty or `true`).

Not ported: `:required`/`:optional`/`:valid`/`:invalid` - their `Match`
methods dispatch to `ElementNode` vtable slots `+2872`/`+2880` (validity
state), which was not resolved.

## 47. `:required`/`:optional`/`:valid`/`:invalid` dispatch (not ported)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused
database: `../source-material/ida/work/edgehtml.i64`. Name index:
`../source-material/ida/work/edgehtml.names.txt` (249,744 named locations,
exported by `../source-material/ida/dump_names.py`).

`CValueRequiredSelectorPart::Match` (`0x18084DF30`) and
`CValueValidSelectorPart::Match` (`0x18084DF50`) call `ElementNode` vtable
slots `+2872`/`+2880` with a boolean; `CValueOptionalSelectorPart::Match`
(`0x18084DF10`) and `CValueInvalidSelectorPart::Match` (`0x18084DEF0`) call the
same slots with the opposite boolean.

Resolved vtable: `??_7ElementNode@Tree@@6B@` at `0x181149078` (288 entries
matched named `ElementNode` virtual methods). Slots 359 (`+0xB38`) and 360
(`+0xB40`) both point to `0x180575040`, a shared default implementation (named
`NeedsLegacyEventObject@DedicatedWorker` in the database). The real validity
override lives in a derived element vtable whose primary symbol was not
identified: there is no `??_7CInput@@6B@` entry in the name index.

Not ported: no function implementing the validity state was attributed, so
`MSEdge+` does not implement these pseudo-classes. The vtable address, slot
indices and resolved entry are recorded for the next pass.

## 48. Form-state pseudo-classes: vtable resolution, `:required`/`:optional` ported

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dumps:
`../source-material/ida/work/edgehtml.validity.pseudocode.txt` and
`edgehtml.isvaluevalid.pseudocode.txt`.

Vtable scan using the name index (no IDA for the scan): `??_7CInput@@6BCSite@@@`
at `0x181164C78`.

| Slot | Offset | Target |
|---|---|---|
| 359 | `+0xB38` | `CSite::MatchValidOrInvalidSelector` `0x1808C6090` |
| 360 | `+0xB40` | `CSite::MatchRequiredOrOptionalSelector` `0x1808C6030` |
| 362 | `+0xB50` | `CSite::IsValueValid` `0x180086B20` |
| 404 | `+0xCA0` | `CInput::IsValidationCandidate` `0x1802611D0` |

Recovered:

* `MatchRequiredOrOptionalSelector`: the tag must be `61` (input), `109`
  (select) or `113` (textarea); it matches when the `required` attribute's
  VARIANT_BOOL equals the requested state. Non-controls match neither.
* `MatchValidOrInvalidSelector`: ensures validation data, sets a validation
  flag, and then compares `IsValueValid(argument)` with the requested state;
  the flag is restored afterwards.
* `IsValueValid`: for validation candidates (or always for `:invalid`), obtains
  the validation result and returns false when it is non-zero.
* `IsValidationCandidate`: input type group not `0x10`/`0x80`/`0x40`, not
  disabled, and a flag at element `+368` bit 2 clear.

Ported: `:required`/`:optional` exactly (tests cover input, select, textarea and
a non-control `div`).

Not ported: `:valid`/`:invalid` - `GetValidationResult` (per-type, pattern,
min/max constraint validation) was not dumped, and the input-type bit mapping is
unresolved.

## 49. `:valid`/`:invalid` dispatch and the value-missing constraint

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dumps:
`edgehtml.validity.pseudocode.txt`, `edgehtml.isvaluevalid.pseudocode.txt`,
`edgehtml.getvalidationresult.pseudocode.txt`,
`edgehtml.dovalidation.pseudocode.txt`.

Resolved validation chain from the `CInput` `CSite` vtable at `0x181164C78`:

| Slot | Offset | Target |
|---|---|---|
| 397 | `+0xC68` | `CInput::GetMinLength` `0x180BC1D80` |
| 399 | `+0xC78` | `CInput::ValidatePatternConstraint` `0x180085E40` |
| 400 | `+0xC80` | `CInput::ValidateTypeConstraint` `0x1802E08A0` |
| 401 | `+0xC88` | `CInput::ValidateNumericConstraints` `0x1800D2900` |
| 405 | `+0xCA8` | `CInput::GetSupportedValidationContraints` `0x18026FB20` |
| 406 | `+0xCB0` | `CInput::GetValueForValidation` `0x180085F00` |

Recovered:

* `GetValidationResult` (`0x180086CC4`) calls `DoValidation` (`0x180086D18`),
  which fills a ValidityState word: value-missing when `required` is set and
  the value is empty; too-short from `GetMinLength`; numeric range bits from
  `ValidateNumericConstraints`; type mismatch from `ValidateTypeConstraint`;
  pattern mismatch from `ValidatePatternConstraint`.
* `IsValueValid` (`0x180086B20`) returns true for non-candidates on `:valid`
  and false for `:invalid`.
* `IsValidationCandidate` (`0x1802611D0`) excludes input types `button` (1),
  `hidden` (4) and `reset` (8), disabled controls, and a flag at element
  `+368` bit 2. The `_htmlInput` enum values come from the saved type library.

Ported: the candidate rules (input/select/textarea, disabled excluded, input
type exclusions) and the required/value-missing constraint. Tests cover
required+empty (invalid), required+value, no required, excluded types,
disabled, and a non-control.

Not ported: the type, pattern, numeric range and minlength constraints (the
six resolved methods above), which need their own dumps and value semantics.

## 50. Input constraint validation helpers

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.constraints.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CInput::ValidatePatternConstraint` | `0x180085E40` | dumped; not ported |
| `CInput::ValidateTypeConstraint` | `0x1802E08A0` | dumped; not ported |
| `CInput::ValidateNumericConstraints` | `0x1800D2900` | dumped; not ported |
| `CInput::GetMinLength` | `0x180BC1D80` | minlength rule |
| `CInput::GetValueForValidation` | `0x180085F00` | value extraction for checkbox/radio |

Recovered:

* `GetValueForValidation`: checkbox (type 2) and radio (type 7) yield
  `"Checked"` when checked (state bit `0x8000`); other types use
  `GetValueHelper`.
* `GetMinLength`: reads the `minLength` attribute; negative values become `-1`.
* `ValidatePatternConstraint`: splits multiple values on commas, strips
  whitespace and calls `ValidatePatternHelper` per item.
* `ValidateTypeConstraint`: URL types go through `CreateUri` (`0x3002B80`);
  email types through `ValidateEmail`, with the same multiple-value split.
* `ValidateNumericConstraints`: for range/date-time controls compares the
  numeric value with min/max/step and raises range-underflow (`0x10`),
  range-overflow (`0x20`), step-mismatch (`0x40`) or bad-input (`0x100`).

Ported: value extraction for checkbox/radio and the minlength too-short rule.
The type gating for minlength approximates `GetSupportedValidationContraints`,
which is not dumped.

Not ported: pattern, type (email/url) and numeric range/step constraints.
`ValidatePatternHelper`, `ValidateEmail`, `GetMinimumHelper`,
`GetMaximumHelper`, `GetStepHelper` and `GetSupportedValidationContraints`
still need dumps.

## 51. Numeric constraints and validation-helper resolution

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.validationhelpers.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CInput::GetMinimumHelper` | `0x1800D2E5C` | `min` and the range default |
| `CInput::GetMaximumHelper` | `0x1800D2EF4` | `max` and the range default |
| `CInput::GetStepHelper` | `0x1800D2FA0` | `step` parsing (`any`, positive numbers, default 1) |
| `CInput::GetSupportedValidationContraints` | `0x18026FB20` | per-type constraint gating |
| `CSite::ValidatePatternHelper` | `0x180085728` | dumped; not ported |
| `CInput::ValidateEmail` | `0x1802E099C` | dumped; not ported |

Recovered:

* `range` defaults are min 0, max 100, step 1; `min`/`max`/`step` attributes
  override only when they parse as numbers.
* `step=any` disables the step check; steps `<= 0` are ignored.
* Result bits: range-underflow `0x10`, range-overflow `0x20`,
  step-mismatch `0x40`, bad-input `0x100`.
* Supported-constraint masks by type: checkbox/file/radio `1`;
  text/password `0x20D`; url/email `0x20F`; number `0x171`;
  range and date/time `0x71`.
* `ValidateEmail` is a small state machine over atext/period, `@`, LDH labels
  and dots.

Ported: number/range numeric constraints - min, max, step with base = min or 0,
the original `2.22e-16` tolerance, and bad-input for non-numeric values -
with nine tests.

Not ported: email/URL type mismatch and pattern matching.

## 52. Email type mismatch

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.validationhelpers.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CInput::ValidateEmail` | `0x1802E099C` | `lib/css_parser.cpp:edge_validate_email` |
| `CSite::ValidatePatternHelper` | `0x180085728` | not ported |

Recovered: `ValidateEmail` is a five-state machine - local part of
atext/period, `@`, then LDH labels separated by `.`, ending in a domain-label
state. Consequences kept: a domain without a dot (`a@b`) is valid; empty input
is invalid; a second `@`, a space in the local part and a dot immediately after
the domain dot are invalid. With the `multiple` attribute the value is split on
commas, whitespace-stripped, and each non-empty part validated.

Ported: email type mismatch with the `multiple` split. Tests cover a normal
address, the dotless domain, a leading `@`, a space in the local part, a valid
multiple list and an invalid one.

Not ported: URL type mismatch (Edge uses the Windows `CreateUri` parser in
`ValidateTypeConstraint` `0x1802E08A0`) and pattern matching
(`ValidatePatternHelper` delegates to the document's script-engine regex via
`EnsurePatternRegex`, which the style matcher cannot reach).

## 53. `contenteditable` inheritance and read-only eligibility

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.rwexact.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `Tree::ElementNode::ContentEditabilityFromAttribute` | `0x180476AD4` | `contenteditable` inheritance in the `:read-write` matcher |
| `CInput::IsTextAndNotHiddenInternal` | `0x1800897D0` | eligible-type mask (not ported exactly) |
| `CInput::IsDateTimeControl` | `0x180089410` | date/time type group |

Recovered:

* `ContentEditabilityFromAttribute` resolves `contenteditable` to an
  `htmlEditable` enum; `inherit` walks to the parent (the parent's attribute,
  or the parent's char format for design-mode markup), and the result maps
  through `ContentEditabilityFromHtmlEditableEnum`.
* `IsTextAndNotHiddenInternal` accepts the `_htmlInput` values in mask
  `0x1F1100` (bits 8, 12, 16, 17, 18, 19, 20); `IsDateTimeControl` adds type
  groups `0x150..0x190`.

Ported: `contenteditable` inheritance - the nearest ancestor value wins,
`true`/empty is editable, `false` is not, an invalid value inherits - with
three tests.

Not ported: the exact eligible-type mask. `0x1F1100` sets bit 8 (`reset` in the
saved `_htmlInput` enum) and clears bit 6 (`password`), which does not match the
readonly-eligible set implied by the specification. The enum mapping is
unresolved, so the existing text-like list is kept.

## 54. Quirks-mode body min-height (`ApplyQuirksBodyMinHeightSizing`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.quirkslayout.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `Layout::SBoxModel::ApplyQuirksBodyMinHeightSizing` | `0x1802E76D8` | `lib/layout.cpp` body block sizing |
| `Tree::ElementNode::IsQuirksZeroTopBottomChildMargins` | `0x1804536F0` | dumped; not ported |
| `Tree::ElementNode::IsQuirksBodyElement` | `0x180450150` | dumped; not ported |

Recovered: when the measure is not `0x3FFFFFFF`, the box's height field is
raised to `max(current, measure - vertical box edges - two extra arguments)`.
The function is called for the body element in quirks mode.

Ported: `Viewport` carries the document's quirks flag; for the HTML `body`
element the content height is raised to the viewport height minus the body's
vertical margins, borders and padding. Tests assert `600 - 16` for an
`800x600` viewport (default 8 px body margins) and that standards mode keeps
the content height.

Not ported: `IsQuirksZeroTopBottomChildMargins` (zeroing first/last child
margins for body and tags 112/115) and `IsQuirksBodyElement`, because their
consumers were not recovered.

## 55. CSP host-source validation

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.csp.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CContentSecurityPolicyParser::NextSource` | `0x180058750` | dispatcher observed |
| `CContentSecurityPolicyParser::TryAsHostSource` | `0x180058080` | `lib/csp.cpp:edge_valid_host_source` |
| `CContentSecurityPolicyParser::CreateSourceUri` | `0x1800582F8` | dumped; URI construction not ported |

Recovered from `TryAsHostSource`:

* a scheme is only recognised when the token is longer than 5 characters and
  `://` follows it;
* the host must be non-empty; a leading `*` is allowed but must be followed by
  `.`, the end, a port or a path;
* host characters are letters, digits and `-`, with `.` handled separately:
  no leading, repeated or trailing dots;
* after the host, an optional `:` port of digits (at least one) or `*`; after
  the port (or host) only end-of-token or `/` is allowed.

Ported into the host-source branch of `add_source`: malformed hosts are
dropped like in the original. Tests cover `*example.test`, `trailing.test.`,
`double..test`, `port.test:abc` rejected while `https://good.test` is kept.

Not ported: `CreateSourceUri`'s URI construction, the port wildcard (`*`,
source type 10), and the mode-1024 path where `NextSource` skips host
validation.

## 56. CSP port wildcard

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.csp.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CContentSecurityPolicyParser::TryAsHostSource` | `0x180058080` | `lib/csp.cpp` port parsing and matching |

Recovered: a `:` port of `*` sets the wildcard flag (`v5`) and source type 10
(`CreateSourceUri` is called with the port offset); digit ports keep type 9.

Ported: `Source::wildcard_port`; matching ignores the effective port for such
sources while still enforcing scheme, host and path. Tests cover two different
ports matching and the path still being enforced.

## 57. `textContent` concatenation (`ElementNode::GetTextContent`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.textcontent.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `Tree::ElementNode::GetTextContent` | `0x180140800` | `lib/dom.cpp:Node::text_content` |
| `Tree::ElementNode::SetTextContent` | `0x180115CB0` | observed; setter not exposed in `MSEdge+` |

Recovered: `GetTextContent` walks preorder **text** nodes (`GetNextPreorderTextNode`)
and appends each text span. A comment node's own `textContent` is its data, but
comments are not part of an ancestor's text content.

Ported: `Node::text_content` now skips comment children when concatenating.
Previously a `<p>a<!--c-->b</p>` returned `acb`; it now returns `ab`, while the
comment node itself still returns `c`. Tests cover both.

Observed but not ported: `SetTextContent` removes the children and only creates
a text node when the new text is non-empty (the specification creates an empty
text node for `""`). `MSEdge+` does not expose a `textContent` setter yet.

## 58. `textContent` setter (`ElementNode::SetTextContent`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.textcontent.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `Tree::ElementNode::SetTextContent` | `0x180115CB0` | `lib/dom.cpp:Node::set_text_content` |

Recovered: the node's children are removed, and a text node is created only
when the supplied span is non-empty. The specification instead always creates
one text node, even for `""`.

Ported: `Node::set_text_content` with the EdgeHTML behavior. Tests cover
replacing children with `hello` and setting `""` (zero children, not one empty
text node).

## 59. CSS-wide keywords (`ParseValueFromCharactersNative`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.valueparsers.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CssValueParser::ParseValueFromCharactersNative` | `0x18036BBA0` | CSS-wide keyword handling in `lib/style.cpp` |
| `CssValueParser::ParseValueFromTokenStreamNative` | `0x18043BE90` | dumped; not compared in detail |

Recovered: the value parser first matches `inherit` (7 characters),
`initial` (7) and `unset` (5) case-insensitively. `inherit` and `unset` set a
keyword enum stored through `ExpandAndStoreCssKeyword`; `initial` is stored
immediately as keyword 2.

Ported: `inherit`, `initial` and `unset` are now handled uniformly for the
inherited properties the cascade models plus `display` (`unset` means inherit
for inherited properties and initial otherwise). Tests cover `unset`
inheriting `color`, `initial` resetting `color`, and `unset` resetting
`display`.

Not ported: `ExpandAndStoreCssKeyword`'s full property coverage (its enum
storage was not dumped) and per-property initial values outside the table.

## 60. Form end tag (`CInBodyInsertionMode::EndFormToken`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.treebuilder.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CInBodyInsertionMode::EndFormToken` | `0x18018EF50` | `lib/html_parser.cpp` form end tag |

Recovered: when no `template` is on the stack the form pointer is cleared; if
the pointer element is in scope the parser generates implied end tags, reports
an error when the current node is not that element, and pops the **current**
node. With a `template` on the stack it checks form scope and pops until
`form`.

Ported: the non-template branch now pops the current node instead of erasing
the form from the middle of the stack. Test: `<form><div>x</form>y` produces
`<form><div>x</div>y</form>`.

## 61. Real-page render check (Wikipedia Main_Page)

Command:

```
msedge+ render https://en.wikipedia.org/wiki/Main_Page --network \
  --out wiki.png --width 1024 --height 768
```

Result: `rendered 1024x768 -> wiki.png (content height 768)`, a 2,360,312-byte
PNG in 8.1 s (a second run took 7.2 s). A local 2000 px block renders as
`1024x2016` with `--full-page`, so the flag works; Wikipedia's computed content
height stays at the viewport height, which indicates that its modern skin's
flex/grid container heights are not propagated by the portable layout engine.
This is a layout-fidelity observation, not a DLL-derived claim.

## 62. Out-of-scope block end tags (`CloseUpToTargetWithScope`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.adoption.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CInBodyInsertionMode::CloseUpToTargetWithScope(CHtmTag*)` | `0x1804C13C0` | thunk |
| `CInBodyInsertionMode::CloseUpToTargetWithScope(ELEMENT_TAG)` | `0x1804C13D0` | parse-error part in `lib/html_parser.cpp` |

Recovered: the target is checked in scope (`p` uses button scope, `noembed`
uses its own scope, other tags walk the stack until the target or a special
element). When it is not in scope EdgeHTML reports parse error 1509 and then
keeps popping: implied end tags first, then every element up to the target.

Ported: the parse error, recorded in the tree-error list. Tests parse
`<span>x</div>y` and assert the span survives and an error is recorded.

Not ported: the continued popping. It can dismantle the open-elements stack
when the tag is absent, and `PopElement`'s failure behaviour at the root was not
resolved, so `MSEdge+` keeps the safe early return.

## 63. Full-page render cap (portable renderer)

No DLL claim. `lib/page.cpp` previously clamped both viewport dimensions and
the full-page height to 4096 px. The viewport cap stays at 4096; full-page
expansion now allows up to 16384 px (64 MiB framebuffer at 1024 wide).

Verification: `msedge+ render wiki.html --full-page --out wiki_full.png
--width 1024` on a saved copy of Wikipedia Main_Page now produces a
1024x12890 PNG (39.6 MB) in 0.68 s, where it previously failed with
`full-page height exceeds 4096 pixels`. The layout content height is 12889.9 px.

Follow-up to §61: the saved HTML rendered locally (without the external
stylesheets) lays out at 12,889.9 px, while the URL render applies Wikipedia's
real CSS and collapses to the 768 px viewport. The gap is flex/grid height
propagation in the portable layout engine, not fetching: the URL-rendered page
contains the expected Wikipedia navigation text.

## 64. Scrollable overflow in content height (portable layout)

No DLL claim. `LayoutResult::content_height` previously used only the root
border box bottom. Out-of-flow descendants (absolute/fixed, floats) can extend
below it, so full-page rendering clipped them: with Wikipedia's real CSS the
root was 768 px while content reached 21,817.7 px.

`content_height` is now the maximum border-box bottom over the whole box tree,
and the full-page cap was raised from 16384 to 32768 px (128 MiB at 1024 wide).

Verification: `msedge+ render https://en.wikipedia.org/wiki/Main_Page
--network --full-page --width 1024` produces a 1024x21818 PNG. A unit test
places an absolutely positioned 400 px box at `top:500px` and asserts
`content_height >= 900`.

## 65. `:not()` argument grammar (`HandlePseudoSelector`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.css-selectors.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CssSelectorParser::HandlePseudoSelector` | `0x18034E2F0` | `:not()` argument parsing in `lib/css_parser.cpp` |

Recovered: for `:not(...)` the original calls `CreateSimpleSelector` with the
"inside :not" flag and then requires the closing `)`. That is exactly one
simple selector sequence: no comma-separated list and no combinator.

Ported: `:not()` now parses one compound selector and rejects trailing tokens.
Tests: `:not(.a)` accepted; `:not(a, b)` and `:not(a b)` rejected. Previously
MSEdge+ accepted a full selector list there.

## 66. Color function grammar (`TryConsumeColorFunction`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.colortext.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CssValueParsingHelpers::TryConsumeColorFunction` | `0x18036A3F0` | `lib/style.cpp` `rgb()`/`hsl()` parsing |
| `CssValueParsingHelpers::TryConsumeColorText` | `0x18043D860` | observed (hash prefix, `NoTrim`) |

Recovered:

* `rgb`, `rgba`, `hsl` and `hsla` only; components are comma separated
  (`TryConsumeCommaSeparator` after each).
* `hsl` hue is a number taken modulo 360 with negative wrap; saturation and
  lightness are percentages.
* `rgb` components accept numbers or percentages.
* alpha is parsed only for `rgba`/`hsla`, as a plain number, clamped to
  `[0, 1]` (NaN preserved).
* hex/hash tokens get a `#` prefix before `CColorValue::FromHtmlString` with
  `NoTrim` and optional `HexFallback`.

Ported: the legacy comma grammar. `MSEdge+` now rejects space-separated
components, `/` alpha, angle units (`deg`/`rad`/`grad`/`turn`), a fourth
`rgb()` component and percentage alpha; it previously accepted all of these
CSS Color 4 forms. Tests cover accepted and rejected forms.

## 67. Foreign attribute case adjustment (portable parser fix)

No DLL claim. The HTML tokenizer lowercases attribute names, and the HTML5
parser's "adjust foreign attributes" step restores the canonical spelling for
SVG/MathML. `MSEdge+` stored the lowercased names, so `viewBox` was
inaccessible as written.

The adjustment table (SVG camelCase names plus MathML
`definitionurl` -> `definitionURL`) is now applied when inserting a non-HTML
element. Tests check `viewBox` and `preserveAspectRatio` on an `<svg>` element
and that the lowercase forms no longer match.

Not covered: namespaced attributes (`xlink:href`, `xml:lang`, `xmlns`).

## 68. Namespace-qualified attribute selectors

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.css-selectors.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CssSelectorParser::HandleAttributeSelector` | `0x180437890` | namespace parsing and matching in `lib/css_parser.cpp` |

Recovered: after `[`, the parser accepts an optional namespace component:
`|` (no namespace), `*` `|` (any namespace), or an identifier `|` (a prefix
resolved through `LookupNamespaceAtomAndURI` against the namespace context).
The element name follows.

Ported: `AttributeSelector` stores `namespace_kind`/`namespace_prefix`;
matching splits the DOM attribute name on `:` and applies the namespace rule
(`[attr]` and `[|attr]` require no prefix, `[*|attr]` accepts any, `[ns|attr]`
compares the prefix); serialization round-trips the prefix. Tests cover all
forms including a value match.

Not ported: `@namespace` declarations and URI-based prefix resolution
(prefixes are compared literally).

## 69. `@namespace` and type-selector namespace resolution

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.namespace.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CssSelectorParser::HandleNamespaceAndElementName` | `0x1803700D0` | `parse_compound_cursor` namespace component in `lib/css_parser.cpp` |
| `CssSelectorParser::LookupNamespaceAtomAndURI` | `0x180843E80` | prefix lookup through `NamespaceContext` |

Recovered:

* The type selector accepts `name`, `*`, `ns|name`, `ns|*`, `*|name` and
  `|name`. The prefix is converted to an atom and resolved with
  `CStyleSheetNamespaceContext::FindNamespaceFromPrefix`; an undeclared prefix
  makes the selector invalid.
* With a namespace context and no prefix, the default namespace is applied
  (universal selector included): `SetElementNameNS` receives the default
  namespace. `*|` calls `SetElementNameAllNamespaces`; `|` resolves to the
  empty prefix.
* Without any namespace context, unprefixed names are resolved against the
  known HTML/SVG/MathML tag tables and carry no namespace constraint.

Ported: `NamespaceContext` (default URI + prefix map) is collected from
`@namespace` rules (optional prefix, `url()` or string URI); prefixes and the
default namespace are resolved while parsing type selectors and stored on
`CompoundSelector`; matching compares against the element namespace URI
(XHTML/SVG/MathML); `@namespace` after any other rule except `@charset`/`@import`
is ignored; serialization round-trips the prefix. Tests cover prefix/default/
`*|`/`|` matching in a real stylesheet and the late-`@namespace` case.

Not ported: namespace URI resolution for attribute selectors (their prefix is
still compared literally), and the full known-tag table.

## 70. Namespace context lookup (`FindNamespaceFromPrefix`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.namespace2.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CStyleSheetNamespaceContext::FindNamespaceFromPrefix` | `0x18084FD1C` | `NamespaceContext::lookup` in `include/edgehtml/css_parser.h` |
| `CStyleSheet::AddNamespaceRule` | `0x1808330A0` | thunk to `CSharedStyleSheet::AddNamespaceRule` |
| `CSharedStyleSheet::AddNamespaceRule` | `0x180845474` | `@namespace` handling in `lib/css_parser.cpp` |

Recovered:

* Lookup is a hash-table search keyed by `4 * atom + 4` (atom `-1`, i.e. the
  empty prefix, uses key `-4` and holds the default namespace). The entry
  stores the URI pointer at `+72`, URI length at `+96` and the atom at `+104`;
  a missing entry or a null URI returns false.
* `AddNamespaceRule` lazily allocates an `0x88`-byte namespace context, creates
  a `CAtNamespaceRule` from (prefix, prefix length, URI, URI length), inserts it
  into the rule manager and registers it in the context. Prefixes are atom
  table identifiers, so they are case-sensitive.

Ported: prefix matching for attribute selectors is now case-sensitive
(`[XLINK|href]` no longer matches a `xlink:href` attribute); the default
namespace stays separate from prefixed entries. Tests updated.

## 71. `EndFormToken` template branch

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.treebuilder.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CInBodyInsertionMode::EndFormToken` | `0x18018EF50` | `lib/html_parser.cpp` `</form>` handling |

Recovered:

* If no `template` element is on the stack: clear the form element pointer;
  if the form is non-null and in scope, generate implied end tags, report a
  parse error when the current node is not the form, and pop the current node;
  otherwise report an error.
* If a `template` is on the stack: do not touch the form pointer; if the form
  is not in scope report an error and return; otherwise generate implied end
  tags, report a parse error unless the current node is the form, and pop
  until the form element.

Ported: the missing parse error in the template branch (the non-template
branch was already ported in §37). Tests cover an erroring case
(`<template><form><span>x</form></template>`) and a clean case.

## 72. Constraint validation dispatch and the `pattern` constraint

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dumps:
`../source-material/ida/work/edgehtml.dovalidation.pseudocode.txt`,
`edgehtml.isvaluevalid.pseudocode.txt`,
`edgehtml.getvalidationresult.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CSite::GetValidationResult` | `0x180086CC4` | `:valid`/`:invalid` in `lib/css_parser.cpp` |
| `CSite::DoValidation` | `0x180086D18` | validation checks including `pattern` |
| `CSite::EnsureValidationData` | `0x180086F04` | lazily allocated `0x30`-byte validation data |
| `CSite::IsValueValid` | `0x180086B20` | candidate gate for `:valid`/`:invalid` |
| `CInput::IsValidationCandidate` | `0x1802611D0` | candidate test |

Recovered:

* `DoValidation` asks vtable slot 405 for the applicable-check flags, then:
  value-missing (bit 1) when required and the value is empty; too-short
  (bit `0x200`) via slot 397 when the flags allow it; type-specific errors
  via slot 401 when `flags & 0x170`; type mismatch via slot 400 when
  `flags & 2` (error bit 2); `pattern` via slot 399 when `flags & 4`
  (error bit 4). There is no custom-validity call in this function.
* `IsValidationCandidate` excludes the input types whose `(flags & 0x1F0)`
  is `0x10`, `0x40` or `0x80`. The `_htmlInput` enum has button=1, hidden=4,
  reset=8, so the field is `type << 4` and the excluded set is exactly
  button/hidden/reset. Disabled controls and a flag bit at `+368` also
  disqualify.
* `IsValueValid` consults `GetValidationResult` only for candidates (or when
  explicitly asked) and treats a non-zero result as invalid.

Ported: the `pattern` constraint (anchored implicitly, text-like input types
only, non-empty value, invalid patterns ignored) and candidate-set regression
tests for submit/image (candidates) versus reset/button/hidden.

Not ported: the exact JScript regular-expression dialect (`std::regex`
ECMAScript is used instead). Custom validity is a separate script-facing
ValidityState flag, not part of `DoValidation`.

## 73. `ValidatePatternConstraint` (multiple-value pattern)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.constraints.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CInput::ValidatePatternConstraint` | `0x180085E40` | `pattern` handling in `lib/css_parser.cpp` |

Recovered:

* Fetch the value; if it is non-null and non-empty:
  * when `SupportMultiple` is true and the `multiple` attribute is
    VARIANT_TRUE, split on commas, strip whitespace from each token and run
    `ValidatePatternHelper` on each non-empty token (empty tokens are
    skipped; the loop stops at the first failure);
  * otherwise run `ValidatePatternHelper` on the whole value.
* The same dump contains `ValidateTypeConstraint` (`0x1802E08A0`): URL
  inputs use `CreateUri` (type field `0x100`), email inputs use
  `ValidateEmail` (type field `0x110`), with comma splitting for `multiple`;
  `ValidateNumericConstraints` (`0x1800D2900`) reads the range defaults and
  min/max/step helpers; `GetValueForValidation` (`0x180085F00`) special-cases
  checkbox and radio.

Ported: the multiple-value pattern split (previously the whole comma list was
checked as one string). Tests cover per-token matching, a pattern that matches
the whole list but no token, skipped empty tokens and whitespace trimming.

Not ported: URL validation through `CreateUri`, radio-group traversal in
`GetValueForValidation`, and the exact JScript regex dialect.

## 74. Foreign attribute namespaces and `[ns|attr]` URI matching

No DLL claim: this follows the HTML5 "adjust foreign attributes" step.
`MSEdge+` previously restored the camelCase spelling of foreign attributes
(§67) but discarded their namespaces.

`DomAttribute` now carries `namespace_uri`, assigned for SVG/MathML content:
`xlink:actuate|arcrole|href|role|show|title|type` →
`http://www.w3.org/1999/xlink`, `xml:lang|space` →
`http://www.w3.org/XML/1998/namespace`, `xmlns` and `xmlns:xlink` →
`http://www.w3.org/2000/xmlns/`.

Attribute selectors resolve `[ns|attr]` prefixes through the `@namespace`
context (§69/§70) and compare the resolved URI against the attribute's
namespace; without a context the prefix is still compared literally.
Tests cover `xlink:href` / `xml:lang` on an SVG element, a mismatching
namespace URI, and the literal fallback.

## 75. URL type constraint (`ValidateTypeConstraint`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.constraints.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CInput::ValidateTypeConstraint` | `0x1802E08A0` | URL branch in `lib/css_parser.cpp` |

Recovered: for URL inputs (type field `0x100`) a non-empty value is passed to
`CreateUri(value, 0x3002B80, 0, &uri)`. The flags do not include
`URI_CREATE_ALLOW_RELATIVE`, so a relative or schemeless value is rejected.
`E_INVALIDARG` and one `INET_E_*` code mark the control invalid; another
`INET_E_*` code is treated as valid; other failures propagate.

Ported: the URL branch using MSEdge+'s portable absolute-URI parser (`Uri`
requires a scheme), so `http://example.com/` and `about:blank` are valid while
`abc` is invalid; empty values are skipped. Tests cover all four cases.

Not ported: urlmon's exact `CreateUri` acceptance rules and its per-HRESULT
error mapping; §99 ports the forwarding chain, flag validation and HTML URI
preprocessing.

## 76. Duplicate `html`/`body` start tags and nested `button`

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.tree2.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CInBodyInsertionMode::MergeAttrsForBody` | `0x180C45590` | `lib/html_parser.cpp` duplicate `<body>` |
| `CInBodyInsertionMode::MergeAttrsForHtml` | `0x180C45650` | `lib/html_parser.cpp` duplicate `<html>` |
| `CInBodyInsertionMode::StartButton` | `0x180246EE0` | `lib/html_parser.cpp` `<button>` |

Recovered:

* `MergeAttrsForBody` and `MergeAttrsForHtml` report a parse error (1514 /
  1513); the actual merge happens in the caller and adds only attributes the
  element does not already have.
* `StartButton` reports a parse error (1518) when a `button` is in scope,
  reconstructs the active formatting elements, inserts the element and clears
  the frameset-ok flag.

Ported: the three missing parse errors (the merge-only-missing behavior and
frameset-ok clearing were already implemented). Tests check that existing
attributes win over the duplicate tag's attributes, that new ones are added,
and that the errors are recorded.

## 77. Character tokens in body (`HandleCharacterToken`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Reused database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`../source-material/ida/work/edgehtml.chars.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CInBodyInsertionMode::HandleCharacterToken` | `0x1804FB550` | `lib/html_parser.cpp` `handle_in_body` |
| `CAfterHeadInsertionMode::HandleCharacterToken` | `0x18052C550` | after-head whitespace handling |
| `CBeforeHtmlInsertionMode::HandleCharacterToken` | `0x180570F70` | before-html reprocessing |
| `CAfterBodyInsertionMode::AnythingElse` | `0x18031215C` | error after body |

Recovered from the in-body handler:

* A character token whose first code unit is U+0000 is a parse error (1507);
  the NUL is not inserted.
* Reconstruct the active formatting elements, then insert the characters.
* The "ignore next line feed" flag drops one leading `\n` and is cleared by
  the first character token.
* Characters use foster parenting when the current node is table-like.
* A non-whitespace token clears frameset-ok.

Ported: the missing leading-NUL parse error (NULs were already dropped from
the inserted text). Tests feed an explicit `u16string` containing a NUL and
check the error and the resulting text.

Not changed: the line-feed flag, foster parenting and frameset-ok already
matched.

## 78. Read-only eligibility for `:read-write` / `:read-only`

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Dumps:
`../source-material/ida/work/edgehtml.eligible.pseudocode.txt`,
`../source-material/ida/work/edgehtml.rwexact.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CInput::IsReadOnlyEligible` | `0x180087554` | eligibility in `lib/css_parser.cpp` |
| `CInput::IsTextAndNotHiddenInternal` | `0x1800897D0` | text-like type mask |
| `CInput::IsDateTimeControl` | `0x180089410` | date-time type range |

Recovered:

* `IsReadOnlyEligible` is true when the input is text-like or a date-time
  control.
* `IsTextAndNotHiddenInternal` tests type bitmask `2035776` = `0x1F1040`, i.e.
  `_htmlInput` 6 (password), 12 (text), 16-20 (url, email, number, tel,
  search).
* `IsDateTimeControl` is `(type << 4) >= 0x150 && (type << 4) <= 0x190`
  (five date-time types).

Verified: MSEdge+'s eligible list matches the mask and range. Added tests for
password (writable), hidden (neither), date (writable) and disabled
(`:read-only`, not `:read-write`).

## 79. Radio groups in `GetValueForValidation`

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64` (2026-12-20, 9 segments,
100502 functions). Dumps: `edgehtml.radiogroup.pseudocode.txt`,
`edgehtml.radio_cb.asm.txt`, `edgehtml.radio_cb2.asm.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CInput::TraverseGroup` | `0x180BC6830` | radio-group lookup in `lib/css_parser.cpp` |
| `CMarkup::MarkupTraverseGroup` | `0x1808907B4` | document-wide element walk |
| radio callback | `0x180BC1670` | checked-member test |
| `CInput::GetValueForValidation` | `0x180085F00` | `:valid`/`:invalid` value |

Recovered:

* A named radio calls `TraverseGroup`, which walks the document's element
  collection (or the associated form) and, for `input` elements whose `name`
  matches case-insensitively (`_wcsicmp`) with type radio (field `0x70`),
  invokes a callback on the checked bit (`0x8000`).
* The callback stores the first checked group member in the out parameter and
  stops the walk; `GetValueForValidation` then reports `"Checked"` when a
  member was found, else an empty value.
* An unnamed radio (and a checkbox) uses its own checked bit.

Ported: the named-radio group check (previously only the element's own
`checked` attribute was considered). Tests cover a checked member in another
case variant of the name, an unchecked group, and unnamed radios.

Not ported: form-scoped traversal (`CFormElement::FormTraverseGroup`) and the
walk's layout/visibility filter.

## 80. Read-write matching, pattern regex and the calc gate

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dumps:
`edgehtml.pattern_rw.pseudocode.txt`,
`edgehtml.pattern_regex.pseudocode.txt`,
`edgehtml.readonly.pseudocode.txt`,
`edgehtml.calc.pseudocode.txt`.

| Function | Address | Result |
|---|---|---|
| `CWritableSelectorPart::MatchReadWriteOrReadOnlySelector` | `0x18084E30C` | matches MSEdge+ |
| `CInput::IsReadOnly` | `0x1801305E4` | eligible && flag bit 1 |
| `CInput::GetAAreadOnly` | `0x180083508` | reads the `readonly` attribute |
| `CSite::ValidatePatternHelper` | `0x180085728` | matches MSEdge+ (engine approximated) |
| `CSite::EnsurePatternRegex` | `0x18008C5454` | caches the compiled regex |
| `CCss3CalcUnitValue::FromTokenizer` | `0x18005DD90` | `calc()` gate |

Recovered:

* The read-write matcher returns `(want_writable == writable)`. For `input`,
  writable requires `IsReadOnlyEligible` and a clear read-only flag
  (`+368` bit 1); for `textarea`, a clear flag (`+284` bit 5); other elements
  use content editability. `IsReadOnly` is eligibility and the same flag.
* `ValidatePatternHelper` compiles the raw pattern once per element
  (`EnsurePatternRegex`, cached in the validation data) and runs the markup
  regex engine against the value; the anchoring is not applied in these
  functions.
* `calc()` / `-webkit-calc()` is accepted only when the property descriptor
  has flag `0x4000`, and is then parsed by `Css3Calc::Create`
  (`0x18080B6EC`); otherwise the token is read as a plain unit value.

No code change: the read-write, read-only and pattern behavior matches
MSEdge+. Not implemented: `calc()` expressions (`Css3Calc`), which MSEdge+
currently rejects as invalid values.

## 81. `calc()` expression grammar (`Css3Calc`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dumps:
`edgehtml.calc.pseudocode.txt`, `edgehtml.calc2.pseudocode.txt`,
`edgehtml.calc3.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CCss3CalcUnitValue::FromTokenizer` | `0x18005DD90` | `calc()` gate in `lib/style.cpp` |
| `Css3Calc::Create` | `0x18080B6EC` | `parse_calc_at` |
| `Css3Calc::ParseFunction` | `0x18041F724`, `0x180420664` | token loop |
| `CssCalcExpressionHelpers::ParseAndCreateExpression` | `0x1804200FC` | shunting-yard loop |
| `CssCalcExpressionHelpers::HandleValue` | `0x1804202F8` | operand handling |
| `CssCalcExpressionHelpers::HandleUnit` | `0x180420400` | unit operands |
| `CssCalcExpressionHelpers::HandlePossibleUnaryOp` | `0x180420498` | unary sign rule |
| `CssCalcExpressionHelpers::HandleOp` | `0x180420524` | operator precedence |
| `CssCalcExpressionHelpers::HandleRParen` | `0x1802D4788` | parenthesis popping |
| `CssCalcExpressionHelpers::PopRemainingOps` | `0x1804205D8` | final pop |
| `CssCalcExpressionHelpers::HandleNumber` | `0x1802DCC90` | numeric operand |
| `Css3Calc::ValidatePostfixExpression` | `0x18041F780` | result type checks |

Recovered:

* Operands are number, percentage and dimension tokens; `CssTokenType` values
  match MSEdge+'s tokenizer (`2` number, `37` percentage, `38` dimension).
* Operators and precedence in `HandleOp`: `(` = 1, `+` = 2, `-` = 3, `*` = 4,
  `/` = 5, `mod` = 6 (a bare `mod` identifier). The stack is popped while the
  top is `>=` the new operator and the new operator is not `(`, so the result
  is left-associative with `mod` binding tightest.
* Parentheses and nested `calc()` both push `(`; `)` pops to the matching `(`;
  the expression ends at the `)` that closes the outer `calc()`.
* `+`/`-` are unary when the token stream has no following whitespace, in which
  case the sign is folded into the operand text (so `-5px` parses negative),
  and binary otherwise.
* `ValidatePostfixExpression` checks the result against the property's
  "number allowed" / "number required" treatment flags.

Ported: `parse_calc_at` in `lib/style.cpp`, called from `parse_length_at` for
`calc()` and `-webkit-calc()`. It implements the token set, precedence,
parentheses, nested `calc()`, `mod`, unary signs and postfix evaluation, and
returns a `Length` when the result is single-unit. Tests cover arithmetic,
precedence, parentheses, `mod`, nesting, negative operands and `em`.

Not ported: the typed-value simplification in `Css3Calc::SimplifyPostfixExpression`,
the per-property calc flag `0x4000`, and the exact whitespace-sensitive
unary/binary decision (MSEdge+ works on whitespace-stripped tokens). Mixed-unit
results are ported in §82 and arbitrary unit groups in §97.

## 82. Mixed-unit `calc()` results

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Grammar from
§81 (`edgehtml.calc2/calc3.pseudocode.txt`); the typed-value model comes from
`Css3Calc::ValidatePostfixExpression` (`0x18041F780`) and
`Css3Calc::SimplifyPostfixExpression`.

EdgeHTML keeps calc operands as typed values with a unit component and a
percentage component, and validates the postfix result against the property's
number treatment flags. MSEdge+ previously could only return single-unit
results.

Ported:

* `Length` gained `percent_value`; `resolve()` returns the primary unit
  resolved plus `percent_value%` of the basis (`resolve_without_percent` keeps
  the old switch).
* `parse_calc_at` now works on terms `{unit, value, percent}`: percentages
  become a percent component, `+`/`-` combine equal units or merge a pure
  percentage with a length unit, `*`/`/` scale both components by a pure
  number (or divide equal units to a number), `mod` stays single-unit.
  A pure-percent result is still stored as `Unit::Percent`.
* Percentage-aware consumers use `has_percent()`: `allow_percent`
  enforcement, `finalize_style` (leaves the length for layout), border-radius
  (keeps the absolute part) and font-size (resolves against the parent font
  size).
* `Length::to_string()` serializes a mixed value as `calc(-20px + 100%)`.
* The negative-value check for properties such as `width` only rejects a
  definitely negative result (no percentage component).

Tests: `calc(100% - 20px)` computes as `Px -20 + 100%`, serializes as
`calc(-20px + 100%)`, and lays out to 280px inside a 300px container.

Still limited: no division by a percentage, and no calc for number-only
properties. The fixed two-unit representation described here was replaced by
arbitrary unit components in §97.

## 83. Form-scoped radio groups (`FormTraverseGroup`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`edgehtml.formgroup.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CFormElement::FormTraverseGroup` | `0x180E7639C` | radio-group scope in `lib/css_parser.cpp` |

Recovered: when the radio has a form owner, `TraverseGroup` walks the form's
elements collection instead of the document. The collection contains the
form-associated elements owned by that form, and the callback filter is the
same as the document path (`input` tag, non-null name compared with
`_tcsicmp`, type field radio `0x70`), forward or backward by direction.

Ported: the radio-group scan now filters candidates by `form_owner()` when
the element has a form owner (this also covers the `form=` attribute), and
stays document-wide otherwise, exactly matching the two traversal paths. This
closes the form-scoping gap noted in §79. Tests cover radios in separate
forms, a `form=`-associated radio, and an unowned radio.

## 84. Supported validation constraints per input type

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`edgehtml.supported.pseudocode.txt`.

| Function | Address | Result |
|---|---|---|
| `CInput::GetSupportedValidationContraints` | `0x18026FB20` | flags consumed by `DoValidation` |

The type field (`(flags & 0x1F0) = type << 4`) selects a bitmask:

| Type field | Input types | Mask | Checks enabled |
|---|---|---|---|
| `0x20`, `0x30` | checkbox, file | `1` | required |
| `0x70` | radio | `1` | required |
| `0x60`, `0xC0` | password, text | `0x20D` | required, type, pattern, minlength |
| `0x100`, `0x110` | url, email | `0x20F` | the above plus type-specific |
| `0xD0`, `0xE0` | tel, search | `0x20D` | required, type, pattern, minlength |
| `0xF0` | range | `0x71` | required, numeric |
| `0x120` | number | `0x171` | required, numeric, bad-input |
| `0x150..0x190` | date-time controls | `0x71` | required, numeric |

Others (hidden, button, reset, submit, image, color) get `0`.

Correction to §72: the resolved vtable table in §49 is authoritative, so slot
`399` is `ValidatePatternConstraint` (error bit 4) and slot `400` is
`ValidateTypeConstraint` (error bit 2), with numeric constraints on slot
`401`. There is no custom-validity call in `DoValidation`.

MSEdge+ already gates `pattern`, `minlength` and numeric checks by the same
type sets for the ported types; no code change was needed.

## 85. Multi-unit calc stack groups

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dumps:
`edgehtml.simplify.pseudocode.txt`, `edgehtml.simplify2.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `Css3Calc::SimplifyPostfixExpression` | `0x18041FF18` | calc postfix evaluation |
| `CssCalcExpressionHelpers::SimplifyBinaryOp` | `0x18041F8A0` | binary operator rules |
| `CssCalcExpressionHelpers::MergeCalcStackGroups` | `0x18041FA3C` | per-unit component merge |
| `CssCalcExpressionHelpers::ApplyScalarToCalcStackGroup` | `0x18041F804` | multiply/divide by a scalar |
| `CssCalcExpressionHelpers::IsCalcStackGroupANumber` | `0x18041F9AC` | number test |
| `CssCalcExpressionHelpers::IsCalcStackGroupValid` | `0x18041F9D8` | stack shape validation |

Recovered:

* A calc stack group is a list of 16-byte entries `{unit byte, CTypedValue float}`.
  `MergeCalcStackGroups` sorts them by unit and sums entries with the same
  unit, producing one entry per distinct unit, so EdgeHTML supports any number
  of absolute units plus a percentage component.
* `+`/`-` merge two groups (subtraction negates the right group); `*`/`/`
  apply a scalar to a group and require the other side to be a number (or
  divide equal single-unit groups); `mod` requires matching single-unit
  groups. `IsCalcStackGroupValid` checks the postfix shape (one value group
  followed by operator entries).

Ported: `Length` gained a second absolute component (`extra_unit`,
`extra_value`) and `parse_calc_at` now evaluates per-unit component lists,
merging units for `+`/`-` and scaling all components for `*`/`/`. `resolve()`
sums every component, and `finalize_style` collapses absolute components when
no percentage remains. Tests: `calc(1em + 2px)` (18px), the same expression
with `50%` (kept as `Em 1 + Px 2 + 50%`), `calc((1em + 2px) * 2)` (36px), and
rejection of a third absolute unit.

Still limited: `Length` holds at most two absolute units plus one percentage,
and the exact sorted serialization order of EdgeHTML's stack entries is not
reproduced.

## 86. `getAttributeNS` / `hasAttributeNS`

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dumps:
`edgehtml.attrlookup.pseudocode.txt`, `edgehtml.dom-attrs.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `Tree::ElementNode::ie9_getAttributeNodeNSInternal` | `0x1800D96B8` | `Node::get_attribute_ns` in `lib/dom.cpp` |

Recovered: the lookup takes a namespace URI (length), a local name (length)
and a case-sensitivity flag. It first maps the namespace/local name to a
`PROPERTYDESC` and DISPID; an unknown name returns S_OK with a null attribute.
Known names go through `HasAttributeNSInternal` and
`GetExistingAttributeNodeNS`, so attributes are identified by
(namespace URI, local name), not by the qualified name text.

Ported: `Node::get_attribute_ns` / `has_attribute_ns` split the stored
qualified name at `:`, compare the local name (lowercased first for HTML
elements) and the attribute's namespace URI (empty for HTML attributes). The
native bridge exposes `attrNS` / `hasAttrNS`, and `getAttributeNS` /
`hasAttributeNS` were added to the JS node bindings. Tests cover
`xlink:href` vs plain `href` on SVG, `xml:lang`, a colon in an HTML attribute
name, and the HTML lowercase rule.

Not ported: the property-descriptor/DISPID mapping, and `setAttributeNS` /
`removeAttributeNS`.

## 87. `setAttributeNS` / `removeAttributeNS`

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`edgehtml.attrns.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `Tree::ElementNode::ie9_removeAttributeNSInternal` | `0x180047268` | `Node::remove_attribute_ns` |
| `Tree::ElementNode::CreateDOMAttributeNS` | `0x1800487C4` | `Node::set_attribute_ns` |
| `Tree::ElementNode::GetExistingAttributeNodeNS` | `0x180046BE0` | existing-attribute update |

Recovered: attributes are identified by (namespace URI, local name). Removal
finds the namespaced attribute (`CAttrArray::PrivateFindNSEx`) and removes it
through its `PROPERTYDESC`, queueing a mutation record and dispatching
`DOMAttrModified` when observers/events are active. Creation builds a
`CAttribute` from the property descriptor and stores the prefix/namespace on
the attribute node; an existing (namespace, local name) is updated in place.

Ported: `Node::set_attribute_ns` / `remove_attribute_ns` (prefix split from
the qualified name, HTML qualified-name lowercasing, in-place update, and the
DOM namespace validation for a prefix without a namespace, `xml` and
`xmlns`), plus native ops `setAttrNS` / `removeAttrNS` and the
`setAttributeNS` / `removeAttributeNS` JS bindings. Tests cover insertion,
lookup by namespace and by qualified name, in-place update, removal,
empty-namespace attributes and prefix rejection.

Not ported: the JS bridge for `DOMAttrModified` (native dispatch is §98),
and the `PROPERTYDESC`/DISPID mapping. Mutation observers are ported in §95.

## 88. Attribute-selector namespace and case matching

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`edgehtml.attrmatch.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CAttributeSelectorPart::Match` | `0x18033CBF0` | attribute matching in `lib/css_parser.cpp` |

Recovered:

* A candidate attribute matches when the part's "any namespace" flag
  (`+28` bit 3, set by `*|attr`) is set, or the selector's namespace atom
  equals the attribute's namespace atom, or the selector's namespace atom is
  negative (no prefix written) and the attribute has namespace atom 0.
  So `[attr]` matches attributes without a namespace, `[|attr]` likewise,
  and `[*|attr]` matches any namespace.
* The local name comparison is case-sensitive unless
  `IsCaseSensitiveForAttributes(element)` is false (HTML elements), where the
  lowercase atoms are compared.
* The value comparison uses `MatchValueCI` or `MatchValueCS` depending on
  `CHTML5AttributeSelectorCI::ShouldMatchCI(element, attribute)`.

Ported: attribute selector names are no longer lowercased while parsing, and
matching now compares them case-sensitively for non-HTML elements and
case-insensitively for HTML ones. Tests cover `[viewBox]` matching an SVG
`viewBox` attribute, `[viewbox]` not matching, and the existing HTML
`[DATA]` case. The namespace rules matched the existing implementation.

## 89. `VerifySelector` part limit

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`edgehtml.pseudomap.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CssSelectorParser::VerifySelector` | `0x18051C1E0` | 64-part cap in `parse_complex_cursor` |

Recovered: the function walks each complex selector's linked list of parts
(next part at `+16`) and accepts at most `0x40` parts, returning `E_FAIL`
beyond that. It also inspects the selector's pseudo-element flag
(`+37` bit 7): when a pseudo-element part (`+36` bit 4) is present it records
whether that part is "simple" (tag id `0x10000`, no flag bits, no attribute
name/value, namespace atom `-1`), and if so sets bit 0 of `+38` on every part.
That flag propagation is internal bookkeeping with no observable matching
effect in MSEdge+'s selector model.

Ported: the 64-part limit (MSEdge+ accepted arbitrarily long selectors).
Tests check that a 64-part selector parses and a 65-part one is rejected.

## 90. Type-selector case sensitivity (`CNamespaceSelectorPart::Match`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`edgehtml.nsmatch.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CNamespaceSelectorPart::Match` | `0x180184480` | type-selector matching in `lib/css_parser.cpp` |

Recovered: the matcher first compares the element's tag id against the part's
stored id (a fast path for known tags). Otherwise it compares the element's
namespace string with the part's namespace string, case-insensitively only
when the element is not case-sensitive for attributes (HTML), and then checks
the namespace atom through the element lookaside or
`KnownNamespaceMatches`. When the namespace strings differ it falls back to
composite tag-name matching (`CTagNameSelectorPart::CompositeTagMatches`).

Ported: type selector names keep their original case (they were lowercased),
and matching now compares exactly for non-HTML elements while keeping the
case-insensitive comparison for HTML. Tests cover `svg`/`SVG` on an SVG
element and HTML `div`/`DIV`.

Not ported: `KnownNamespaceMatches` and the lookaside namespace atom (our
elements always carry an explicit `Namespace`), composite tag-name matching,
and SVG element-name canonicalization (camelCase names such as
`linearGradient` are still stored lowercase).

## 91. SVG element-name canonicalization and HTML integration points

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`edgehtml.foreign.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CHtml5TreeConstructor::InsertAForeignElement` | `0x18018C9D0` | foreign element creation in `lib/html_parser.cpp` |
| `CHtml5ForeignContentHelper::AdjustForeignAttributes` | `0x18018D4A0` | already ported (§67/§74) |

Recovered: foreign elements are created from `EtagFromNameNS(name, len,
namespace URI, uriLen, false, markup)`; an unknown name becomes tag `238`
and is atomized from strings. Element identity is therefore a tag id whose
canonical name comes from the tag tables, which is why SVG elements are
exposed with camelCase names such as `foreignObject` and `linearGradient`
(our `is_special` already tested `foreignObject` with that spelling).

Ported:

* The HTML "adjust SVG tag names" table (37 entries) is applied when inserting
  an SVG element.
* SVG HTML integration points (`foreignObject`, `desc`, `title`): a start tag
  there is reprocessed once with the HTML rules (a one-shot flag prevents the
  foreign dispatch from looping), so `<foreignObject><div>` creates an HTML
  `div`.
* Combined with §90, type selectors are case-sensitive for foreign elements,
  so `linearGradient` matches and `lineargradient` does not.

Tests cover the canonical element name, selector matching, and the integration
point. SVG element names were previously stored lowercase.

## 92. MathML integration points

No DLL claim: this follows the HTML parsing algorithm for foreign content,
extending the SVG integration points of §91.

* MathML text integration points (`mi`, `mo`, `mn`, `ms`, `mtext`) process
  start tags with the HTML rules, except `mglyph` and `malignmark`, which stay
  in the MathML namespace.
* `annotation-xml` is an HTML integration point when its `encoding` attribute
  is `text/html` or `application/xhtml+xml` (case-insensitive); otherwise its
  children stay MathML.

The integration-point test is now one helper covering SVG and MathML.
Tests check an HTML `div` inside `mtext`, `mglyph` staying MathML, and
`annotation-xml` with `text/html` versus `application/xml`.

## 93. `-ms-lang` pseudo-class alias

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`edgehtml.css-selectors.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CssSelectorParser::HandlePseudoSelector` | `0x18034E2F0` | `parse_pseudo` in `lib/css_parser.cpp` |

Recovered: for a function token the identifier is compared against
`-ms-lang` first, then `lang`, `not` and (when the legacy XPath flag is set)
`-xpath-any`. `-ms-lang(...)` therefore builds the same language selector as
`lang(...)`.

Ported: `-ms-lang` is normalized to `lang` while parsing, so it shares the
matching, the comma-list grammar and the duplicate-`:lang()` rejection. Tests
cover matching and non-matching language values.

## 94. Exact pseudo-name acceptance from the part map

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dump: `dump_pseudomap.py` reading
`off_1812B1760`, output `edgehtml.pseudomap_names.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CssSelectorParser::AddPseudoFromPartMap` | `0x18034E950` | `kPseudoPartMap` / `find_pseudo_part` in `lib/css_parser.cpp` |
| `CssSelectorParser::HandlePseudoSelector` | `0x18034E2F0` | `parse_pseudo` in `lib/css_parser.cpp` |

Recovered: each of the 63 map entries is `{name, handler}`. 33 entries use
`SetPseudoElementPart` and create a pseudo-element part; the other 30 create
pseudo-class parts. `HandlePseudoSelector` handles function tokens only for
`-ms-lang`/`lang`, `not`, `-xpath-any` (when the legacy XPath flag is set) and
`nth-child`, `nth-last-child`, `nth-of-type`, `nth-last-of-type`; any other
function pseudo fails with `E_FAIL`. When the token followed `::`, the
selector's pseudo-element flag must be set, so a pseudo-class entry after `::`
is invalid.

Ported:

* An ident pseudo is accepted only when it is a map entry. `:before`,
  `:selection`, `:-ms-input-placeholder` and the other element entries create a
  pseudo-element (legacy single-colon form); `:indeterminate`, `:in-range`,
  `:-ms-keyboard-active`, `:fullscreen` and the other class entries are
  accepted as pseudo-classes.
* Unknown names are invalid: `:foo`, `::foo`, `:foo(bar)`, `::hover`,
  `::nth-child(2n)`, and ident forms of function-only names (`:nth-child`,
  `:lang`).
* Function pseudos outside the recovered set are invalid, which also rejects
  `:is()`, `:where()` and `:has()` without a separate blocklist.

Tests cover accepted class/element entries, the pseudo-element classification,
and the rejected forms.

## 95. Mutation observers

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`edgehtml.attrns.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `Tree::ElementNode::ie9_removeAttributeNSInternal` (caller) | `0x180047268` | `Node::remove_attribute_ns` / `queue_mutation_record` |
| `CDOMNode::IsObservingMutations` | called from `0x180047268` | observer registration matching |
| `CDOMNode::QueueMutationRecord` | called from `0x180047268` | `MutationObserver` record queue |
| `CMutationOldValue::GetOldValue` | called from `0x180047268` | pre-mutation old-value capture |

Recovered: before the attribute is removed, the DLL asks
`IsObservingMutations(EObserverFlags 2)` and then calls `QueueMutationRecord`
with the old-value accessor; `CMutationOldValue::GetOldValue` reads the value
from the attribute that is about to disappear. Attribute records are therefore
queued before the mutation and carry the pre-mutation value. The dump shows
flag value 2 for attributes.

Ported: a C++ `MutationObserver` API in `include/edgehtml/dom.h` /
`lib/dom.cpp` with `MutationObserverInit` (childList, attributes,
characterData, subtree, old-value options, attribute filter),
`MutationRecord` (type, target, added/removed nodes, sibling positions,
attribute local name and namespace, old value), per-observer record queues,
transient registrations for removed subtrees, and delivery at a microtask
checkpoint (`deliver_mutation_records`). Hooks exist for attribute
set/remove (including namespaced), child-list append/insert/remove/
remove-all, and character data through `Node::set_data`.

No DLL claim for the option semantics: subtree matching, attribute filters,
old-value attachment, transient observers and delivery order follow the DOM
standard. The `EObserverFlags` values are `childList` 1, `attributes` 2 (shown
by the dump) and `characterData` 4.

Limitations: direct writes to `Node::data` or `Node::attributes` bypass the
hooks, and records reference removed nodes that must stay alive until
delivery.

Tests cover attribute records with and without old values, filters, subtree
matching, child-list added/removed nodes and siblings, character data,
namespaced attributes, `disconnect()`, transient observers and callback
delivery.

## 96. Custom validity (`setCustomValidity` / `customError` / `validationMessage`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dumps: `edgehtml.dovalidation.pseudocode.txt`,
`edgehtml.getvalidationresult.pseudocode.txt`, `edgehtml.isvaluevalid.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CSite::DoValidation` | `0x180086D18` | validity bits; `:invalid` fold in `lib/css_parser.cpp` |
| `CSite::GetValidationResult` | `0x180086CC4` | `Node::custom_error` / `validation_message` |
| `CSite::IsValueValid` | `0x180086B20` | any nonzero validity bit is invalid |
| `CInput::IsValidationCandidate` | `0x1802611D0` | `:valid`/`:invalid` candidate rule (§49) |

Recovered: the validation data holds a 16-bit bitfield (offset 40).
`DoValidation` clears it and sets a bit when the stored custom-message `CStr`
is non-empty; the same dump shows `0x200` set for a value shorter than
`minlength`. `GetValidationResult` returns the bitfield, `IsValueValid`
treats any nonzero bitfield as invalid, and `MatchValidOrInvalidSelector`
asks the site for its validity and compares it with the requested selector
kind.

Ported:

* `Node` stores the custom message: `set_custom_validity`,
  `custom_error`, `validation_message`.
* The `:valid`/`:invalid` matcher folds `custom_error()` into its result, so a
  custom error makes a validation candidate invalid regardless of the other
  constraints.
* JS bindings: `setCustomValidity()`, `validity.customError`,
  `validity.valid` and `validationMessage`, backed by the native ops
  `setCustomValidity`, `customError`, `validityValid` and
  `validationMessage`. `validity.valid` is `!matches(':invalid')`, so barred
  controls (disabled or non-candidate types) are valid.
* `Node::matches(selector list)` exposes the matcher.

No DLL claim: the per-type default message strings are not ported
(`validationMessage` returns the custom message only), and `ValidityState`
exposes only `customError` and `valid`. Tests cover the DOM API and the
Chakra script bindings.

## 97. Arbitrary unit components in `calc()`

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dumps:
`edgehtml.calc.pseudocode.txt`, `edgehtml.calc2.pseudocode.txt`,
`edgehtml.calc3.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CssCalcExpressionHelpers::MergeCalcStackGroups` | `0x18041FA3C` | `Length::extra_terms` |
| `CssCalcExpressionHelpers::ParseAndCreateExpression` | `0x1804200FC` | `parse_calc_at` |

Recovered: a calc operand is a stack group of per-unit entries and
`MergeCalcStackGroups` sorts and sums those entries; the group has one entry
per unit, not a single value plus one extra. The grammar itself was ported in
§81 and the typed-value model in §82.

Ported:

* `Length` now carries `std::vector<Component> extra_terms` instead of the
  fixed `percent_value` / `extra_value` / `extra_unit` fields. A percentage is
  an ordinary component with `Unit::Percent`.
* `resolve()` sums every component through `length_unit_to_px`;
  `resolve_without_percent()` skips percentage components.
  `has_percent()`, `percent_value()` and `max_extra_value()` replaced the old
  fields, and `to_string()` serializes any number of components.
* `parse_calc_at` no longer rejects a third length unit, and its final
  conversion copies every unit-group entry plus the percentage.

Tests: `calc(1em + 2px + 3vw + 50%)` keeps four components and serializes back
as `calc(1em + 2px + 3vw + 50%)`; `calc(1em + 2px + 3vw)` resolves to 42px at an
800px viewport; `calc(100% - 20px + 2em)` lays out to 312px inside a 300px box.

Still limited: no division by a percentage, and no calc for number-only
properties. The operand rules of `SimplifyPostfixExpression` are ported in
§101.

## 98. `DOMAttrModified` dispatch

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`edgehtml.attrns.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `Tree::ElementNode::ie9_removeAttributeNSInternal` | `0x180047268` | `Node::remove_attribute_ns` hook |
| `CEventMgr::DispatchDOMAttrModified` | called from `0x180047268` (its own address is not in the dump) | `Node::dispatch_event` with the MutationEvent payload |

Recovered: after a namespaced attribute is removed, the DLL calls
`DispatchDOMAttrModified(this, name, propdesc, namespace, oldAttribute,
oldValue, 3u, false)`. `3` is MutationEvent's `REMOVAL` attrChange, the old
attribute is the related node and the old value is `prevValue`. The meaning of
the trailing `3u`/`false` arguments is not resolved.

Ported:

* A native event model in `include/edgehtml/dom.h` / `lib/dom.cpp`: `Event`
  (type, target, currentTarget, phase, bubbles, cancelable,
  `preventDefault`, `stopPropagation`, `stopImmediatePropagation`), the
  MutationEvent payload (`attributeName`, `attributeNamespace`,
  `attrChange`, `prevValue`, `newValue`), and listener registration on
  `Node` with handle-based removal.
* Dispatch follows the DOM event path: capture from the root to the parent,
  target (capture then bubble listeners), then bubbling.
* Attribute hooks dispatch `DOMAttrModified` after set/add/remove (including
  namespaced mutations) with attrChange `1` (modification), `2` (addition) or
  `3` (removal). No event is built when nothing listens.

No DLL claim: the event path and phases follow DOM Level 2 Events; only the
removal-path call and attrChange `3` come from the dump.

The JS binding layer is now bridged as well: `setAttribute`, `removeAttribute`,
`setAttributeNS` and `removeAttributeNS` read the previous value, perform the
native mutation, and dispatch a bubbling `MutationEvent` with `attrName`
(local name), `attrChange` 1/2/3, `prevValue`, `newValue` and `namespaceURI`.
Dispatch is skipped when no `DOMAttrModified` listener is registered. Remaining
gap: native-originated mutations (parser, layout, C++ code) still do not reach
JS listeners, because the binding layer has no native-to-JS callback channel.

Tests cover capture/target/bubble order, attrChange and prev/new values,
namespaced name and URI, listener removal, `stopPropagation()` at the target,
a non-bubbling event, and the `preventDefault()` return value.

## 99. CreateUri forwarding, flag validation and HTML URI preprocessing

Target: `urlmon.dll` / `iertutil.dll` from the same system image. Saved
databases: `../source-material/ida/work/urlmon.i64`,
`../source-material/ida/work/iertutil.i64`. Dumps:
`urlmon.createuri2.pseudocode.txt`, `iertutil.createuri.pseudocode.txt`,
`iertutil.preprocesshtmluri.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `urlmon!CreateUri` (export 165) | `0x18006AD40` | jump thunk through IAT `0x180132a78` |
| `iertutil!CreateUri` (export 116) | `0x180012020` | implementation entry |
| `iertutil!CreateUriPriv` | `0x180012060` | flag validation / preprocessing gate |
| `PreProcessHTMLURI` | `0x1800327B8` | `preprocess_html_uri` in `lib/uri.cpp` |

Recovered:

* `urlmon!CreateUri` is only a forwarder: it jumps through the IAT to
  `iertutil!CreateUri` (`CreateUriPriv` in turn).
* `CreateUriPriv` rejects mutually exclusive flag groups with
  `E_INVALIDARG`: both bits of `0x110`, `0xC0`, `0x600`, `0x1800` or `0x6000`,
  or any bit in `0xFC0000`. Missing group bits receive defaults
  (`0x100`, `0x40`, `0x200`, `0x800`, `0x4000`).
* When bit `0x1000` is clear, a URI with leading/trailing code units `<= 0x20`
  or an embedded tab/LF/CR is copied and passed through `PreProcessHTMLURI`:
  trim leading and trailing `<= 0x20`, drop tab (9), LF (10) and CR (13), then
  parse the cleaned string.
* `CInput::ValidateTypeConstraint` (`0x1802E08A0`) treats `E_INVALIDARG`
  (`0x80070057`) and `0x800C0002` as invalid and `0x800C000E` as valid for the
  URL type; other failures propagate.

Ported: `Uri(text, flags = 0)` validates the flag groups and applies
`preprocess_html_uri` when bit `0x1000` is clear. Tests cover trimming and
tab/CR/LF removal, the `0x1000` opt-out, a rejected flag group, and the URL
validation flag set `0x3002B80`.

Not ported: the rest of `CUri::Init`; the `0x800C000E` producing branch is
resolved in §100.

## 100. CreateUri error classification (`0x800C000E`)

Target: `iertutil.dll` from the same system image. Saved database:
`../source-material/ida/work/iertutil.i64`. Dump:
`iertutil.curiinit.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CUri::Init` | `0x180011390` | `Uri::create_uri_result` in `lib/uri.cpp` |
| `CUri::ValidateComponents` | `0x18000F7E0` | inspected; does not produce `0x800C000E` |
| `CInput::ValidateTypeConstraint` | `0x1802E08A0` | URL branch in `lib/css_parser.cpp` |

Recovered:

* `CUri::Init` sets `INET_E_SECURITY_PROBLEM` (`0x800C000E`) when the parsed
  scheme is HTTP or HTTPS (scheme ids 2 and 11), userinfo is present, and the
  `FEATURE_HTTP_USERNAME_PASSWORD_DISABLE` check is not 1. The id-to-scheme
  mapping (2 = http, 11 = https) is inferred from that feature name.
* It returns the same code for an unknown scheme (id 0) whose text starts with
  `URL` (first three characters, case-insensitive) when flag `0x2000` is set.
  The dump builds the scheme text and length into `pszStr1`/`v97` before this
  comparison.
* A parse result of `INET_E_INVALID_URL` (`0x800C0002`) is remapped to
  `E_INVALIDARG` (`0x80070057`).
* `ValidateTypeConstraint` treats `E_INVALIDARG` and `0x800C0002` as invalid
  and `0x800C000E` as valid; any other failure propagates.

Ported:

* `Uri::create_uri_result()` returns `0` or `kInetSecurityProblem`, and
  `UriFormatError` carries a `create_uri_result` code (default
  `INET_E_INVALID_URL`).
* The URL type constraint implements the three-code mapping instead of
  treating every parse failure as invalid.

* The legacy `URL:` prefix branch: `Uri` reports the security problem for a
  scheme starting with `url` when flag `0x2000` is set.

Tests: HTTP and HTTPS userinfo report the security problem, FTP userinfo and
plain URLs report `0`, `URL:http://example.com/` reports it only with flag
`0x2000`, a rejected URI carries `INET_E_INVALID_URL`, and
`<input type=url value='http://user:secret@example.com/'>` and
`<input type=url value='URL:http://example.com/'>` match `:valid`.

Still open: the runtime default of the HTTP username/password feature.

## 101. `calc()` operand simplification (`SimplifyBinaryOp`)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dumps:
`edgehtml.simplify.pseudocode.txt`, `edgehtml.simplify2.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `Css3Calc::SimplifyPostfixExpression` | `0x18041FF18` | `parse_calc_at` evaluation |
| `CssCalcExpressionHelpers::SimplifyBinaryOp` | `0x18041F8A0` | `apply()` in `lib/style.cpp` |
| `CssCalcExpressionHelpers::MergeCalcStackGroups` | `0x18041FA3C` | per-unit term merge |
| `CssCalcExpressionHelpers::ApplyScalarToCalcStackGroup` | `0x18041F804` | scalar `*`, `/`, `mod` |
| `CssCalcExpressionHelpers::GetCalcStackGroupFloatSum` | `0x1800155A90` | numeric divisor |
| `CssCalcExpressionHelpers::IsCalcStackGroupANumber` | `0x18041F9AC` | numeric operand test |
| `CssCalcExpressionHelpers::IsCalcStackGroupValid` | `0x18041F9D8` | group shape |

Recovered:

* A stack group holds value entries followed by separator entries. A group is
  a "number" when its value entries have `CTypedValue` type 12 or 13.
* `SimplifyBinaryOp` applies a scalar per value entry for `*`, `/` and `mod`
  (`ApplyScalarToCalcStackGroup`: multiply, divide or `fmod`). The right
  operand of `/` and `mod` must be a number group, and its float sum must not
  be close to zero (`AreCloseF`).
* `+`/`-` require both operands to agree on number-ness, then
  `MergeCalcStackGroups` sorts the entries, sums equal units and appends the
  separators.

Ported: `/` and `mod` with a numeric right operand now apply the scalar to
every entry of the left group, percentages included (`mod` by a number was
previously rejected). A near-zero divisor is rejected with
`|value| <= 1e-6` because `AreCloseF` (`0x1803B3010`) is not dumped.

Tests: `calc(10px + 2em mod 3)` is `42px` (`mod` binds tighter than `+`),
`calc(10px / 4)` is `2.5px`, and a zero `mod` divisor or a group/group
division is not a valid length.

The `CTypedValue` types 12/13 and the `AreCloseF` tolerance are resolved in
§103; the same-unit `/` and `mod` fallbacks were then removed.

## 102. Legacy `:-xpath-any()` selector

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`edgehtml.xpathany.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CssSelectorParser::HandleXPathAnySelectorPart` | `0x180843CDC` | `parse_pseudo` in `lib/css_parser.cpp` |
| `CssSelectorParser::HandlePseudoSelector` | `0x18034E2F0` | the `this+74` gate |

Recovered: the function is only reached when the parser byte at `+74` is set.
It allocates a `CAnySelectorPart` holding an array of `CStyleSelector`, skips
whitespace, and repeatedly parses one simple selector sequence
(`CreateSimpleSelector`). After each item the current token must be a comma
(then commas and whitespace are skipped) or `)`, otherwise it fails with
`E_FAIL`. An empty argument list is valid and yields an empty any-part, which
matches nothing; a trailing comma is accepted.

Ported:

* `SelectorParseOptions::legacy_xpath_any` is threaded from the public parse
  functions down to `parse_pseudo`.
* `:-xpath-any(...)` parses each comma-separated item as a compound selector
  and stores them in a `SelectorList` on an `Is`-kind pseudo-class
  (`CAnySelectorPart` matches any listed selector). Complex selectors are
  rejected, and the default options keep the pseudo rejected.

Tests: rejection by default, acceptance with the flag, matching against
`div` and `.x`, an empty list matching nothing, a combinator rejected, and a
trailing comma accepted. The flag's setter in the DLL is not identified, so
callers opt in explicitly.

## 103. `CTypedValue` type table and `AreCloseF`

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dumps:
`edgehtml.typedvalue.pseudocode.txt`; the type table is
`edgehtml.typedvalue_types.txt`, read by `dump_typedvalue_table.py` from
`0x1812B1B60`.

| Function | Address | Reconstruction |
|---|---|---|
| `AreCloseF` | `0x1803B3010` | `are_close_f` in `lib/style.cpp` |
| `CTypedValue::GetFloatValueInternal` | `0x1803DBBB0` | type/scale model |
| `CTypedValue::SetFloatValueHelper` | `0x18052E450` | type/scale model |
| `CTypedValue::GetValueHelper` | `0x180508F80` | type/scale model |
| `CTypedValue::IsEqualHelper` | `0x1804FB4B0` | type equality |

Recovered:

* `CTypedValue` is `{int value; byte type; byte is_float}`. When `is_float` is
  not set, `GetFloatValueInternal` divides the integer by a per-type scale from
  the table at `0x1812B1B60`.
* The table names its entries: `pt`, `pc`, `in`, `cm`, `mm`, `em`, `ex`, `zzz`,
  `px`, `%`, `*`, `float`, then viewport/font/angle/time units. `px` is type 8
  and `%` is type 9. The entries accepted by `IsCalcStackGroupANumber`, types
  12 and 13, are unnamed dimensionless entries (scales 10000 and 1), so a
  dimension or percentage group is never a number operand.
* `AreCloseF(a, b)` is true when both absolute values are below `1e-4`, and
  otherwise when `|a - b| < 1%` of `max(|a|, |b|)`.

Ported:

* `are_close_f` is now exact and used for the `calc()` divisor check.
* `/` and `mod` no longer accept a dimension right operand (the same-unit
  fallbacks are removed).
* `+`/`-` no longer merge a number with a percentage-only group.

Tests: `10px mod 4px` and `100% + 2` are invalid, `10px / 0.00005` is invalid
while `10px / 0.001` is 10000px, and `100% / 4` is 25%.

## 104. PROPERTYDESC lookup mechanism

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dumps:
`edgehtml.propdesc.pseudocode.txt`,
`edgehtml.propdesclookup.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `Tree::ElementNode::GetPropDescAndDispIDFromNodeNameNS` | `0x1803DCEE0` | name split and case mode |
| `CBase::FindPropDescForName` | `0x18034A320` | `PropertyDescriptorTable::find` |
| `VTableDescToString` | `0x18034A580` | descriptor name |
| `VTABLEDESC::SlowGetPropDesc` | `0x18034A740` | owner selection |
| `CPtrBagVTableAggregate::GetCs` | `0x18034E170` | bag lookup |
| `HashStringCi` | `0x1803501C0` | `hash_string_ci` in `lib/dom.cpp` |

Recovered:

* A node name is split at the first `:`, and the part after it is looked up.
* Lookup walks `CPtrBagVTableAggregate` bags, open-addressed hash tables keyed
  by `HashStringCi`: per code unit `(c & 0xDF) + rotate-right 7`. The same
  folded hash is used for the case-insensitive probe.
* `VTABLEDESC` entries carry owner flags; `SlowGetPropDesc(owner 1)` selects
  the HTML-owned descriptor, and `VTableDescToString` resolves the entry name
  from the pointed structure (slot 1 or 2 depending on the flags).
* The element decides whether node names are compared case-sensitively
  (`EnsureCaseSensitiveForAttributesChecked`, flag bit 4).
* `PROPERTYDESC` stores flags at `+44` and the DISPID at `+48`.

Ported: `hash_string_ci`, `property_lookup_name` and
`PropertyDescriptorTable` (owner-tagged descriptors, case-sensitive or
case-insensitive lookup) in `include/edgehtml/dom.h` / `lib/dom.cpp`.

Not ported: the VTABLEDESC/PROPERTYDESC tables themselves (large static data
that has not been extracted), the OM-versioned descriptor selection
(`VTableDescToOMVersionedDesc`) and the vtable-bag layout. The lookup algorithm
is available for when the tables are extracted.

Tests: hash values (`""` = 0, `"a"` = 0x41, `"ab"` = 0x82000042), case folding,
seed dependence, the first-colon split (`xlink:href` -> `href`,
`a:b:c` -> `b:c`), and case-sensitive versus case-insensitive table lookup.

## 105. PROPERTYDESC name lookup decision rules

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dumps:
`edgehtml.propdesc.pseudocode.txt`,
`edgehtml.propdesclookup.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `Tree::ElementNode::GetPropDescAndDispIDFromNodeNameNS` | `0x1803DCEE0` | `resolve_dom_property` in `lib/dom.cpp` |

Recovered and ported:

* The node name is split at the first `:`; the lookup uses the part after it.
* In the case-sensitive XHTML path a descriptor found by the case-folded
  lookup is rejected when the original name contains an ASCII uppercase
  letter.
* A namespace prefix or an explicit namespace argument discards the found
  descriptor, but the DISPID already taken from it is kept.
* Unknown names receive an expando DISPID from the atom-table allocator.

Tests cover a plain descriptor hit, prefix and namespace-argument discarding
(with the DISPID retained), expando allocation, the uppercase rejection and
the case-insensitive path.

Table extraction status: no VTABLEDESC/PROPERTYDESC subset is claimed. A
structural scan (`dump_property_table.py`) of the loaded segments resolved
about 1,370 names, but 248 of them mapped to conflicting DISPIDs and core
names such as `value`, `href` and `id` were absent, so the result is not
trustworthy. An anchor probe (`probe_property_anchor.py`) found only code
xrefs for the `href` string and no `accesskey` string. The tables are not
symbolically named, and their name pointers are not consistently reachable
through the `VTableDescToString` path, so a reliable extraction needs a
different approach (for example runtime instrumentation).

Not ported: the SVG attribute-name adjustment, the descriptor flag checks
(`0x180`, `0x8000`, virtual slot 200), OM-versioned descriptor selection, and
the table data itself.

## 106. VTABLEDESC/PROPERTYDESC extraction for `CInput`

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Script:
`dump_class_property_table.py`; output
`edgehtml.class_property_table.txt`. Dumps:
`edgehtml.classdesc.pseudocode.txt`,
`edgehtml.propdesclookup.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CInput::GetClassDesc` | `0x18021E1D0` | anchor: `CInput::s_classdescText` and the other input class descriptors |
| `CBase::GetStringTableAggregate` | `0x1804DF5A0` | `CLASSDESC + 40` -> pointer -> `+8` aggregate |
| `CPtrBagVTableAggregate::GetCs` | `0x18034E170` | bag walk |
| `VTableDescToString` | `0x18034A580` | entry name |
| `VTABLEDESC::SlowGetPropDesc` | `0x18034A740` | owner-1 descriptor |
| `CBase::FindPropDescFromDispID` | `0x1804DF680` | inverse lookup, same `+48` field |

Recovered path: a class descriptor (one per input type from `GetClassDesc`)
has a pointer at `+40` whose `+8` is a null-terminated array of bags. A bag holds
the bucket array at `+0`, a `WORD` bucket count at `+10` and a `WORD` mask at
`+12`; buckets hold `VTABLEDESC` entries. Names resolve through
`VTableDescToString`, the HTML-owned descriptor through
`SlowGetPropDesc(owner 1)`, and the DISPID is at `+48`. The inverse
`FindPropDescFromDispID` reads the same field.

Extraction result: 308 class descriptor symbols, 420 bags and 36,429
name/descriptor pairs. Self-consistency: within a class no name mapped to two
DISPIDs, and alias property pairs (`onpointermove`/`onmspointermove`,
`onanimationend`/`onmsanimationend`) share one DISPID.

Shipped subset: the 33 entries of `CInput::s_classdescText` whose DISPIDs fall
in the contiguous input-interface block 2000..2044 (`type` 2000, `size` 2002,
`maxLength` 2003, `readOnly` 2005, `indeterminate` 2007, `checked` 2008,
`alt` 2010, `src` 2011, ...). They populate
`html_input_text_property_table()` in `lib/dom.cpp`.

§109 applies OM-version selection and ships the `0x8001xxxx` group; the
other classes are still not shipped. Names are property names, not attribute
names.

Tests: table size 33, known DISPIDs, case-insensitive versus exact lookup, and
integration with `resolve_dom_property` including the uppercase rejection.

## 107. `CTextArea` interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table.txt`, produced by §106's
`dump_class_property_table.py` from the same `edgehtml.dll` (11.00.17763.9623,
same SHA-256 as §9).

The `CTextArea::s_classdesc` symbol has 216 resolved names; 7 of them carry a
small positive interface DISPID:

| Name | DISPID |
|---|---|
| `maxLength` | 2003 |
| `placeholder` | 2034 |
| `minLength` | 2044 |
| `rows` | 7001 |
| `cols` | 7002 |
| `wrap` | 7003 |
| `readOnly` | 7004 |

`rows`..`readOnly` is the contiguous `IHTMLTextAreaElement` block 7001..7004;
the other three are shared input/form interface entries (the same values appear
for the text input in §106).

Ported: `html_textarea_property_table()` in `lib/dom.cpp`.

Tests: table size 7, every extracted DISPID, case-insensitive lookup
(`ROWS`), exact-case rejection of a differently-cased name, and integration
with `resolve_dom_property`.

Limits are those of §106: `0x8001xxxx` DISPIDs are excluded, OM-version
selection is not applied, and the names are property names rather than
attribute names.

## 108. `CButton` interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table.txt` from §106 for the same `edgehtml.dll`
(11.00.17763.9623, same SHA-256 as §9).

The three button class descriptors (`s_classdescTagButton`,
`s_classdescButtonSubmit`, `s_classdescButtonReset`) each resolve 215 names and
share the same six small positive interface DISPIDs:

| Name | DISPID |
|---|---|
| `type` | 2000 |
| `formaction` | 2036 |
| `formenctype` | 2037 |
| `formmethod` | 2038 |
| `formnovalidate` | 2039 |
| `formtarget` | 2040 |

`type` is the `IHTMLInputElement`/button type entry; 2036..2040 are the
contiguous form-override block also seen for the text input in §106.

Ported: `html_button_property_table()` in `lib/dom.cpp`.

Tests: table size 6, every extracted DISPID, case-insensitive lookup
(`FORMACTION`), exact-case rejection, and integration with
`resolve_dom_property`.

Limits are those of §106: `0x8001xxxx` DISPIDs are excluded, OM-version
selection is not applied, and the names are property names rather than
attribute names.

## 109. OM-versioned descriptor selection and the `0x8001xxxx` DISPID group

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dumps:
`edgehtml.omversion.pseudocode.txt`,
`edgehtml.tempdispid.pseudocode.txt`. Extraction refreshed with
`dump_class_property_table.py`.

| Function | Address | Reconstruction |
|---|---|---|
| `CPtrBagVTable::VTableDescToOMVersionedDesc` | `0x18034A530` | `om_versioned` in `dump_class_property_table.py` |
| `VTABLEDESC::FastGetPropDesc` | `0x1804DF9D8` | owner-1 descriptor |
| `CMarkup::IsTemporaryDISPID` | `0x18033A0F8` | documented classification |

Recovered:

* A `VTABLEDESC` stores an OM version in flag bits 20-25 and the next version
  in the chain at `+16`. `VTableDescToOMVersionedDesc(desc, requested)` maps a
  request of 0 to 1, returns the entry whose version equals the request,
  otherwise the newest entry with a version `<=` the request, otherwise null.
  Entries without a version tag are returned unchanged.
* `FastGetPropDesc`: for bit 28 entries, owner 0 takes `*data` and owner 1
  takes `*(data + 1)`.
* Applying OM version 1 to the extraction leaves 35,535 entries; 895 bucket
  heads exist only for later OM versions.
* The `0x8001xxxx` group: 34,368 entries share the exact prefix `0x80010000`;
  11 bucket entries are `0xFFFFxxxx` sentinels. The low 16 bits form
  contiguous interface blocks (element properties from `0x3E8`, events from
  `0x1770`, CSS properties from `0x1389`), and `FindPropDescFromDispID`
  compares this same `+48` field. `IsTemporaryDISPID` classifies a subset as
  temporary: the event range `0x8001177D`..`0x800117B3`, specific values, and
  low values 125-127, 143-144, 151 and 154-155.

Ported: `html_input_text_property_table()` now holds all 246 OMVersion-1
entries of `CInput::s_classdescText`, including the `0x8001xxxx` group.

Tests: table size 246, the earlier plain DISPIDs, and `id` `0x800103EA`,
`class` `0x800103E9`, `style` `0x800103EB`, `tabIndex` `0x8001000F`, `title`
`0x80010045`, `disabled` `0x8001004C`, `onclick` `0x80011778`.

The meaning of the `0x8001` group prefix is resolved in §111 (the internal
member DISPID range).

## 110. `CAnchorElement` interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table.txt` (OMVersion 1, §109) for the same
`edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

`CAnchorElement::s_classdesc` resolves 220 names. The 13 whose DISPID is a
plain interface id are:

| Name | DISPID |
|---|---|
| `href` | 0 |
| `target` | 1003 |
| `rel` | 1005 |
| `rev` | 1006 |
| `urn` | 1007 |
| `Methods` | 1008 |
| `charset` | 1023 |
| `coords` | 1024 |
| `hreflang` | 1025 |
| `shape` | 1026 |
| `type` | 1027 |
| `download` | 1028 |
| `ping` | 1029 |

`target`..`ping` is the `IHTMLAnchorElement` interface block 1003..1029.
`href` resolves to DISPID 0 in the table (kept as extracted; 0 is not a usable
interface id, so the entry may be a wrapper descriptor).

Ported: `html_anchor_property_table()` in `lib/dom.cpp`.

Tests: table size 13, every extracted DISPID (including `href` = 0),
case-insensitive `methods` versus exact-case rejection, and integration with
`resolve_dom_property`.

Limits are those of §106/§109: the other classes and the `0x8001` group prefix
meaning remain open, and the names are property names rather than attribute
names.

## 111. Internal DISPID group (`0x80010000` prefix)

Target: `edgehtml.dll` 11.00.17763.9623 (same SHA-256 as §9). Rebuilt database:
`../source-material/ida/work/edgehtml.i64`. Dump:
`edgehtml.dispid.pseudocode.txt`.

| Function | Address | Reconstruction |
|---|---|---|
| `CBase::GetInternalNextDispID` | `0x1807F685C` | `is_internal_dispid` in `lib/dom.cpp` |
| `CMarkup::AddElementToIdentifierTableByDispid` | `0x1805425B8` | `identifier_kind_for_dispid` |
| `CMarkup::IsTemporaryDISPID` | `0x18033A0F8` | documented in §109 |

Recovered:

* `GetInternalNextDispID` treats a DISPID as internal when
  `(dispid & 0xFFFF0000) == 0x80010000` or when it is `-1`, and enumerates it
  through `NextMember` with an OM version of at least 2. Expando DISPIDs take a
  separate path (`IsExpandoDISPID` / `GetNextDispIDExpando`).
* `AddElementToIdentifierTableByDispid` switches on the DISPID:
  `0x800103EA` registers the element in the id table, `0x80010000` in the name
  table, and every other value in the unique-name table. It also registers the
  corresponding case-insensitive atom.

Ported: `kNameDispId`, `kIdDispId`, `is_internal_dispid` and
`identifier_kind_for_dispid` in `include/edgehtml/dom.h` / `lib/dom.cpp`.

Tests: prefix membership for `id`, `name` and an event DISPID, non-membership
of `2000` and `-1`, the identifier-table split, and the shipped input table's
`id` entry.

This confirms that the `0x8001` prefix is the internal member DISPID base with
a low 16-bit member index; §109's temporary-DISPID set is a narrower
classification inside it.

## 112. `CImgElement` interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table.txt` (OMVersion 1) for the same `edgehtml.dll`
(11.00.17763.9623, same SHA-256 as §9).

`CImgElement::s_classdesc` resolves 231 names; 19 carry plain interface
DISPIDs:

| DISPID | Name | DISPID | Name |
|---|---|---|---|
| 1002 | `alt` | 1159 | `x-ms-playtopreferredsourceuri` |
| 1003 | `src` | 1160 | `crossorigin` |
| 1004 | `border` | 1161 | `srcset` |
| 1005 | `vspace` | 1162 | `sizes` |
| 1006 | `hspace` | 2002 | `isMap` |
| 1007 | `lowsrc` | 2008 | `useMap` |
| 1008 | `vrml` | 2019 | `longDesc` |
| 1009 | `dynsrc` | | |
| 1011 | `loop` | | |
| 1013 | `start` | | |
| 1157 | `x-ms-playtodisabled` | | |
| 1158 | `x-ms-playtoprimary` | | |

Ported: `html_image_property_table()` in `lib/dom.cpp`.

Tests: table size 19, a representative DISPID from each block, and
case-insensitive `ismap` versus exact `isMap`.

`CSelectElement` was examined first: its 212 resolved names do not include the
`IHTMLSelectElement` members (`options`, `selectedIndex`, `value`, `length`,
`form`, `type`), because those entries' `VTABLEDESC` name slots do not resolve
through `VTableDescToString`. No select subset is shipped, since it would omit
the class's core members.

Limits are those of §106/§109: entries whose names don't resolve are absent,
and the names are property names rather than attribute names.

## 113. Native-originated `DOMAttrModified` delivery to page scripts

No new DLL claim or IDA session: this extends the ported event manager
(`dispatch_attr_modified`, documented in §98) so that mutations made by C++
code reach JavaScript listeners, not only the ones the JS binding made itself.

Design:

* `Node::set_attr_mutation_collection` / `record_attr_mutation` /
  `take_attr_mutations` in `lib/dom.cpp`. The queue lives on the root document
  node, is enabled while at least one `DOMAttrModified` listener exists, is
  bounded at 1024 entries, and is dropped when collection is disabled.
* Every attribute mutation that the DOM dispatches (addition, modification,
  removal, named or namespaced) is recorded with its target, local name,
  namespace, change code, previous and new value - the same fields the native
  `Event` carries.
* `PageScript` exposes two host operations in `lib/page_script.cpp`:
  `attrEvents 1|0` toggles collection and `takeAttrEvent` returns the queued
  mutations as a JSON array. `lib/page_bindings.inc` enables collection when the
  first listener is added, disables it when the last one is removed, drains the
  queue after every mutating binding operation (`setAttribute`,
  `removeAttribute`, `setAttributeNS`, `removeAttributeNS`) and at the start of
  a timer tick, and dispatches each entry as a bubbling `DOMAttrModified`
  event.

Limit at the time: pull delivery at binding boundaries. §153 adds the
DOM-to-engine dispatcher callback, so native mutations are now delivered
synchronously; only mutations made while script is executing stay queued for
the next boundary (to avoid re-entering the engine).

Tests:

* Unit: the queue records only while enabled, preserves order and values,
  reports the three change codes, drains once, and drops undelivered events
  when disabled.
* Page script: a script registers a listener, C++ code then changes an
  attribute on the same element, and the next `tick()` delivers
  `data-native:2:>n1` to the JavaScript listener (the existing script-driven
  expectations are unchanged because they now flow through the same queue).

## 114. `CLinkElement` interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table.txt` (OMVersion 1) for the same `edgehtml.dll`
(11.00.17763.9623, same SHA-256 as §9).

`CLinkElement::s_classdesc` resolves 217 names; 11 carry plain interface
DISPIDs, forming the `IHTMLLinkElement` block:

| DISPID | Name | DISPID | Name |
|---|---|---|---|
| 1005 | `href` | 1018 | `charset` |
| 1006 | `rel` | 1019 | `hreflang` |
| 1007 | `rev` | 1020 | `integrity` |
| 1008 | `type` | 1021 | `crossorigin` |
| 1016 | `media` | 1022 | `as` |
| 1017 | `target` | | |

Ported: `html_link_property_table()` in `lib/dom.cpp`.

Tests: table size 11, every DISPID, case-insensitive `HREF` versus exact-case
rejection, `resolve_dom_property` integration, and a comparison recording that
the anchor class resolves `href` to 0 while the link class resolves it to the
real interface DISPID 1005 (§110's caveat).

Limits are those of §106/§109: entries whose names don't resolve are absent,
and the names are property names rather than attribute names.

## 115. `CFormElement` interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table.txt` (OMVersion 1) for the same `edgehtml.dll`
(11.00.17763.9623, same SHA-256 as §9).

`CFormElement::s_classdesc` resolves 213 names; 6 carry plain interface
DISPIDs:

| DISPID | Name |
|---|---|
| 1001 | `action` |
| 1003 | `encType` |
| 1004 | `method` |
| 1006 | `target` |
| 1011 | `accept-charset` |
| 1015 | `novalidate` |

Ported: `html_form_property_table()` in `lib/dom.cpp`.

Tests: table size, every DISPID, case-insensitive `enctype` versus exact-case
rejection, and `resolve_dom_property` integration for `method`.

Limits are those of §106/§109: entries whose names don't resolve are absent,
and the names are property names rather than attribute names.

## 116. `COptionElement` interface descriptors

Same dump and target as §115.

`COptionElement::s_classdesc` resolves 209 names; 3 carry plain interface
DISPIDs: `selected` 1001, `value` 1002, `label` 1007.

Ported: `html_option_property_table()` in `lib/dom.cpp`.

Tests: table size, every DISPID, case-insensitive `SELECTED` versus exact-case
rejection. Limits as above.

## 117. `CScriptElement` interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table.txt` (OMVersion 1) for the same `edgehtml.dll`
(11.00.17763.9623, same SHA-256 as §9).

`CScriptElement::s_classdesc` resolves 216 names; 10 carry plain interface
DISPIDs:

| DISPID | Name | DISPID | Name |
|---|---|---|---|
| 1001 | `src` | 1010 | `charset` |
| 1004 | `for` | 1012 | `async` |
| 1005 | `event` | 1013 | `crossorigin` |
| 1007 | `defer` | 1014 | `integrity` |
| 1009 | `type` | 1015 | `nomodule` |

Ported: `html_script_property_table()` in `lib/dom.cpp`.

Tests: table size, every DISPID, `noModule` resolving case-insensitively,
`NO_MODULE` rejected (not a name variant), and `resolve_dom_property`
integration for `src`.

Limits are those of §106/§109: entries whose names don't resolve are absent,
and the names are property names rather than attribute names.

## 118. `CTable` interface descriptors

Same dump and target as §117.

`CTable::s_classdesc` resolves 224 names; 8 carry plain interface DISPIDs:
`cols` 1001, `border` 1002, `rules` 1003, `frame` 1004, `cellSpacing` 1005,
`cellPadding` 1006, `dataPageSize` 1017, `summary` 1039.

Ported: `html_table_property_table()` in `lib/dom.cpp`.

Tests: table size, every DISPID, case-insensitive `cellspacing` versus
exact-case rejection. Limits as above.

## 119. `CHTML5AttributeSelectorCI` descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table.txt` (OMVersion 1) for the same `edgehtml.dll`
(11.00.17763.9623, same SHA-256 as §9).

`CHTML5AttributeSelectorCI::s_classdesc` (the classdesc type is `1`, not
`ElementNode`) resolves 46 names, and its plain interface DISPIDs are exactly
the contiguous range 1001..1046 - one entry per known HTML attribute name:

`accept` 1001, `accept-charset` 1002, `align` 1003, `alink` 1004, `axis` 1005,
`bgcolor` 1006, `charset` 1007, `checked` 1008, `clear` 1009, `codetype` 1010,
`color` 1011, `compact` 1012, `declare` 1013, `defer` 1014, `dir` 1015,
`direction` 1016, `disabled` 1017, `enctype` 1018, `face` 1019, `frame` 1020,
`hreflang` 1021, `http-equiv` 1022, `lang` 1023, `language` 1024, `link` 1025,
`media` 1026, `method` 1027, `multiple` 1028, `nohref` 1029, `noresize` 1030,
`noshade` 1031, `nowrap` 1032, `readonly` 1033, `rel` 1034, `rev` 1035,
`rules` 1036, `scope` 1037, `scrolling` 1038, `selected` 1039, `shape` 1040,
`target` 1041, `text` 1042, `type` 1043, `valign` 1044, `valuetype` 1045,
`vlink` 1046.

Ported: `html5_attribute_selector_property_table()` in `lib/dom.cpp`.

Tests: table size 46, the range endpoints, entries from the middle of each
decade, case-insensitive `ACCEPT` versus exact-case rejection, and
`resolve_dom_property` integration for `type` (1043 here, unlike the image
class's 2000-block `type`).

Limits are those of §106/§109: these are property names, not attribute names,
and the class is a selector helper rather than a DOM element.

## 120. `CSelectElement` interface descriptors and the owner-0 path

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) ran
`probe_select_names.py`, a probe that prints every VTABLEDESC of
`CSelectElement::s_classdesc` with its raw name slot, PROPERTYDESC and DISPID.
It showed that `size` (1002) and `multiple` (1003) are the only entries
resolved through the owner-1 path, while `options`, `selectedIndex`, `value`,
`type`, `length` and `form` exist with `v2 = 2` and no `0x4000000` flag.

`VTABLEDESC::SlowGetPropDesc` (`0x18034A740`) has two owner modes:

* owner 0 returns `*(PROPERTYDESC**)this` for `v2 & 2` entries;
* owner 1 returns it only when `flags & 0x4000000`.

§106-§119's extractor only asked for owner 1, so owner-0 members were missing
from every class table. Reading the select aggregate directly from
`edgehtml.dll` (`probe_classdesc_chain.py`, no IDA) with both modes gives:

| DISPID | Name | DISPID | Name |
|---|---|---|---|
| 1002 | `size` | 1012 | `type` |
| 1003 | `multiple` | 1500 | `length` |
| 1005 | `options` | 1503 | `add` |
| 1010 | `selectedIndex` | 1504 | `remove` |
| 1011 | `value` | | |

`item` resolves to DISPID 0 and `form` to the internal `0x800107D4`; both are
recorded here but not shipped in the subset (same rule as §110-§119).

Ported: `html_select_property_table()` in `lib/dom.cpp`.

Tests: table size, every DISPID, case-insensitive `SELECTEDINDEX` versus
exact-case rejection, and `resolve_dom_property` integration.

Known follow-up: because the extractor used owner 1 only, the earlier class
subsets can be incomplete. A zero-IDA re-mine of the saved table shows extra
positive owner-0 DISPIDs for `CInput` (25), `CAnchorElement` (20),
`CImgElement` (24), `CTextArea` (8) and `CLinkElement` (9); those tables have
not been changed yet.

## 121. Owner-0 re-mine of the shipped class tables

No new DLL claim or IDA session: `dump_class_property_table_dll.py` reads
`edgehtml.dll` directly (PE mapping, no IDA) starting from the `s_classdesc`
addresses in `edgehtml.names.txt`, and applies `VTABLEDESC::SlowGetPropDesc`
(`0x18034A740`) with both owner enums. Output:
`edgehtml.class_property_table_owner0.txt` (53,333 name/descriptor pairs).

Rules applied:

* an entry that resolves under owner 1 keeps its owner-1 DISPID (the shipped
  value);
* a name that resolves only under owner 0 is added when its DISPID is a
  positive interface id (`0 < dispid < 0x80000000`);
* internal `0x8001xxxx` entries are unchanged, so the input table keeps the
  §109 set.

Added owner-0-only entries:

| Table | Added | Entries |
|---|---|---|
| input text | 5 | `status` 2001, `select` 2004, `createTextRange` 2006, `defaultChecked` 2008, `complete` 2018 |
| textarea | 4 | `type` 2000, `status` 2001, `select` 7005, `createTextRange` 7006 |
| button | 2 | `status` 8001, `createTextRange` 8002 |
| anchor | 10 | `host` 1012 `hostname` 1013 `pathname` 1014 `port` 1015 `protocol` 1016 `search` 1017 `hash` 1018 `mimeType` 1030 `protocolLong` 1031 `nameProp` 1032 |
| image | 11 | `complete` 1010, `msPlayToDisabled` 1157, `msPlayToPrimary` 1158, `mimeType` 2010, `fileSize` 2011, `fileCreatedDate` 2012, `fileModifiedDate` 2013, `fileUpdatedDate` 2014, `protocol` 2015, `href` 2016, `nameProp` 2017 |
| link | 1 | `styleSheet` 1014 |
| form | 12 | `encoding` 1003 `elements` 1005 `submit` 1009 `reset` 1010 `acceptCharset` 1011 `appendNameValuePair` 1012 `appendNameFilePair` 1013 `appendItemSeparator` 1014 `length` 1500 `tags` 1502 `urns` 1505 `namedItem` 1506 |
| option | 4 | `defaultSelected` 1003, `text` 1004, `index` 1005, `form` 1006 |
| script | 2 | `htmlFor` 1004, `text` 1006 |
| table | 20 | `refresh` 1015 `rows` 1016 `nextPage` 1018 `previousPage` 1019 `tHead` 1020 `tFoot` 1021 `tBodies` 1024 `caption` 1025 `createTHead` 1026 `deleteTHead` 1027 `createTFoot` 1028 `deleteTFoot` 1029 `createCaption` 1030 `deleteCaption` 1031 `insertRow` 1032 `deleteRow` 1033 `firstPage` 1035 `lastPage` 1036 `cells` 1037 `moveRow` 1038 |
| select | 3 | `tags` 1502, `urns` 1505, `namedItem` 1506 |

Reconciliation: 10 name pairs resolve differently under the two owners, all
for `checked` on `CInput` classes (owner 0 gives a non-interface value, owner 1
gives 2008). The owner-1 value is kept; the owner-0 value is treated as a
different descriptor sharing the name.

Tests: updated table sizes (251, 11, 8, 23, 30, 12, 18, 7, 12, 28, 12) and new
spot checks for owner-0-only entries in the anchor, image, form, table and
select tables.

## 122. `CDocument` interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

`CDocument::s_classdesc` yields 87 positive interface DISPIDs, 1001..1141 -
the classic `IHTMLDocument2` surface: `Script` 1001, `all` 1003, `body` 1004,
`activeElement` 1005, `anchors` 1007, `links` 1009, `forms` 1010,
`images` 1011, `title` 1012, `designMode` 1014, `selection` 1017,
`readyState` 1018, `frames` 1019, `URL` 1025, `location` 1026,
`referrer` 1027, `domain` 1029, `cookie` 1030, `charset` 1032,
`parentWindow` 1034, `write` 1054, `writeln` 1055, `open` 1056,
`execCommand` 1065, `createElement` 1067, `createTextNode` 1074,
`documentElement` 1075, `getElementsByName` 1086,
`getElementsByTagName` 1087, `getElementById` 1088, `focus` 1089,
`createEventObject` 1094, `URLUnencoded` 1097, `doctype` 1098,
`createAttribute` 1100, `createComment` 1101, `compatMode` 1102,
`documentMode` 1104 and `msCapsLockWarningOff` 1141.

Ported: `html_document_property_table()` in `lib/dom.cpp`.

Tests: table size 87, representative DISPIDs from the start, middle and end,
case-insensitive `GETELEMENTBYID` versus exact-case rejection, and
`resolve_dom_property` integration for `cookie`.

## 123. `CSVGSVGElement` interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

`CSVGSVGElement::s_classdesc` yields 60 positive interface DISPIDs,
1001..1092 - the `SVGSVGElement` surface: `className` 1001,
`nearestViewportElement` 1002, `getBBox` 1004, `getCTM` 1005,
`getScreenCTM` 1006, `requiredFeatures` 1010, `xmllang` 1017,
`viewBox` 1021, `preserveAspectRatio` 1023, `zoomAndPan` 1025, `base` and
`xmlbase` 1032 (alias pair), `ownerSVGElement` 1033, `focusable` 1035,
`x` 1051, `width` 1055, `height` 1057, `contentScriptType` 1059,
`pixelUnitToMillimeterX` 1062, `currentScale` 1068,
`currentTranslate` 1069, `suspendRedraw` 1070, `pauseAnimations` 1074,
`getCurrentTime` 1077, `getIntersectionList` 1079, `createSVGPoint` 1087,
`createSVGMatrix` 1088, `createSVGNumber` 1084 and `getElementById` 1092.

Ported: `svg_svg_element_property_table()` in `lib/dom.cpp`.

Tests: table size 60, representative DISPIDs from across the range, the
`base`/`xmlbase` alias sharing 1032, case-insensitive `VIEWBOX` versus
exact-case rejection, and `resolve_dom_property` integration for `viewBox`.

## 124. `CWindow` / `COmWindowProxy` interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

Both `CWindow::s_classdesc` and `COmWindowProxy::s_classdesc` resolve the
same 58 positive entries, so one table serves both:

`history` 2, `close` 3, `opener` 4, `navigator` 5, `moveTo` 6, `name` 11,
`parent` 12, `open` 13, `location` 14, `self` 20, `top` 21, `window` 22,
`closed` 23, `navigate` 25, `length` 1001, `frames` 1100,
`defaultStatus` 1101, `status` 1102, `setTimeout` 1103,
`clearTimeout` 1104, `alert` 1105, `confirm` 1110, `prompt` 1111,
`document` 1151, `event` 1152, `_newEnum` 1153, `showModalDialog` 1154,
`showHelp` 1155, `screen` 1156, `focus` 1158, `blur` 1159, `scroll` 1160,
`clientInformation` 1161, `setInterval` 1162, `clearInterval` 1163,
`offscreenBuffering` 1164, `execScript` 1165, `toString` 1166,
`scrollBy` 1167, `scrollTo` 1168, `external` 1169, `screenLeft` 1170,
`screenTop` 1171, `print` 1174, `clipboardData` 1175,
`showModelessDialog` 1176, `createPopup` 1180, `frameElement` 1181,
`sessionStorage` 1192, `localStorage` 1193, `maxConnectionsPerServer` 1194,
`postMessage` 1196, `toStaticHTML` 1197, `msWriteProfilerMark` 1198,
`performance` 1203.

Ported: `window_property_table()` in `lib/dom.cpp`; a zero-IDA comparison
confirms the two class descriptors are identical.

Tests: table size 58, representative DISPIDs from the low and high blocks,
case-insensitive `SETTIMEOUT` versus exact-case rejection, and
`resolve_dom_property` integration for `location`.

## 125. `CEventObj` interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

`CEventObj::s_classdesc` yields 51 positive entries, 1001..1058 - the
`IHTMLEventObj` surface:

`srcElement` 1001, `altKey` 1002, `ctrlKey` 1003, `shiftKey` 1004, `x` 1005,
`y` 1006, `returnValue` 1007, `cancelBubble` 1008, `fromElement` 1009,
`toElement` 1010, `keyCode` 1011, `button` 1012, `type` 1013,
`qualifier` 1014, `reason` 1015, `clientX` 1020, `clientY` 1021,
`offsetX` 1022, `offsetY` 1023, `screenX` 1024, `screenY` 1025,
`srcFilter` 1026, `propertyName` 1027, `bookmarks` 1031, `recordset` 1032,
`dataFld` 1033, `boundElements` 1034, `repeat` 1035, `srcUrn` 1036,
`dataTransfer` 1037, `contentOverflow` 1038, `shiftLeft` 1039,
`altLeft` 1040, `ctrlLeft` 1041, `imeCompositionChange` 1042,
`imeNotifyCommand` 1043, `imeNotifyData` 1044, `keyboardLayout` 1045,
`imeRequest` 1046, `imeRequestData` 1047, `behaviorCookie` 1048,
`behaviorPart` 1049, `nextPage` 1050, `wheelDelta` 1051, `url` 1052,
`origin` 1053, `data` 1054, `source` 1055, `issession` 1056,
`buttonID` 1057, `actionURL` 1058.

Ported: `event_object_property_table()` in `lib/dom.cpp`.

Tests: table size 51, representative DISPIDs across the range,
case-insensitive `SRCELEMENT` versus exact-case rejection, and
`resolve_dom_property` integration for `keyCode`.

## 126. `CDOMWheelEvent` interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

`CDOMWheelEvent::s_classdesc` yields 47 positive entries. 42 of them
(1001..1074) are the DOM Level 3 `Event` + `MouseEvent` interface and are
identical to `CDOMMouseEvent`'s 42 entries and to the common part of
`CDOMDragEvent` (44 = the same 42 plus 2 drag members):

`bubbles` 1001, `cancelable` 1002, `currentTarget` 1003,
`defaultPrevented` 1004, `eventPhase` 1005, `target` 1006,
`timeStamp` 1007, `type` 1008, `initEvent` 1009, `preventDefault` 1010,
`stopPropagation` 1011, `stopImmediatePropagation` 1012, `isTrusted` 1013,
`cancelBubble` 1014, `srcElement` 1015, `view` 1026, `detail` 1027,
`initUIEvent` 1028, `screenX` 1051, `screenY` 1052, `clientX` 1053,
`clientY` 1054, `ctrlKey` 1055, `shiftKey` 1056, `altKey` 1057,
`metaKey` 1058, `button` 1059, `relatedTarget` 1060,
`initMouseEvent` 1061, `getModifierState` 1062, `buttons` 1063,
`fromElement` 1064, `toElement` 1065, `x` 1066, `y` 1067,
`offsetX` 1068, `offsetY` 1069, `pageX` 1070, `pageY` 1071,
`layerX` 1072, `layerY` 1073, `which` 1074.

The wheel-specific members are `deltaX` 1101, `deltaY` 1102, `deltaZ` 1103,
`deltaMode` 1104 and `initWheelEvent` 1105.

Ported: `wheel_event_property_table()` in `lib/dom.cpp`.

Tests: table size 47, representative DISPIDs from the shared and
wheel-specific blocks, case-insensitive `DELTAY` versus exact-case rejection,
and `resolve_dom_property` integration for `deltaY`.

## 127. `CDOMDragEvent` interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

`CDOMDragEvent::s_classdesc` yields 44 positive entries: the same 42-entry
DOM `Event` + `MouseEvent` block as §126 (1001..1074), plus the drag-specific
`dataTransfer` 1401 and `initDragEvent` 1402.

Ported: `drag_event_property_table()` in `lib/dom.cpp`.

Tests: table size 44, shared-block DISPIDs equal to the wheel table's,
the two drag-specific DISPIDs, case-insensitive `DATATRANSFER` versus
exact-case rejection.

## 128. `CDOMMouseEvent` interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

`CDOMMouseEvent::s_classdesc` yields exactly the 42-entry DOM `Event` +
`MouseEvent` block already described in §126 (1001..1074), with no
class-specific members. Shipping it keeps each class descriptor's table
complete on its own.

Ported: `mouse_event_property_table()` in `lib/dom.cpp`.

Tests: table size 42, shared-block DISPIDs equal to the wheel and drag
tables', and the absence of wheel/drag members (`deltaX`, `dataTransfer`).

## 129. `CDOMKeyboardEvent` interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

`CDOMKeyboardEvent::s_classdesc` yields 32 positive entries: the
`Event` block 1001..1015 (`bubbles`, `target`, `preventDefault`,
`srcElement`, ...), the `UIEvent` members `view` 1026, `detail` 1027 and
`initUIEvent` 1028, and the keyboard members `key` 1151, `location` 1152,
`ctrlKey` 1153, `shiftKey` 1154, `altKey` 1155, `metaKey` 1156,
`repeat` 1157, `getModifierState` 1158, `initKeyboardEvent` 1159,
`keyCode` 1160, `charCode` 1161, `which` 1162, `ie9_char` 1163,
`locale` 1164.

The mouse members (1051..1074) are not part of this class.

Ported: `keyboard_event_property_table()` in `lib/dom.cpp`.

Tests: table size 32, representative DISPIDs from the Event, UIEvent and
keyboard blocks, absence of the mouse members, and case-insensitive
`KEYCODE` versus exact-case rejection.

## 130. `CSVGPathElement` and `CSVGTextElement` interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

`CSVGPathElement::s_classdesc` yields 44 positive entries: a shared SVG
element block (`transform` 1008, `getBBox` 1004, `base`/`xmlbase` 1032, ...)
plus the path API - `d` 1051, `pathSegList` 1052, `pathLength` 1053, the 18
`createSVGPathSeg*` factories 1054..1072, `getTotalLength` 1073,
`getPointAtLength` 1074, `getPathSegAtLength` 1075 and the normalized and
animated segment lists 1076..1078.

`CSVGTextElement::s_classdesc` yields 36 positive entries: the same shared
block plus the text API - `lengthAdjust` 1050, `textLength` 1052,
`getNumberOfChars` 1054, `getComputedTextLength` 1055, `getSubStringLength`
1056, `getStartPositionOfChar` 1057, `getEndPositionOfChar` 1058,
`getExtentOfChar` 1059, `getRotationOfChar` 1060,
`getCharNumAtPosition` 1061, `selectSubString` 1062, `x` 1070, `y` 1072,
`dx` 1074, `dy` 1076, `rotate` 1078.

Ported: `svg_path_property_table()` and `svg_text_property_table()` in
`lib/dom.cpp`.

Tests: table sizes 44 and 36, representative DISPIDs from each specific
block, the base block shared, and case-insensitive `GETBBOX` versus
exact-case rejection.

## 131. `CVideoElement` and `CAudioElement` interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

`CVideoElement::s_classdesc` yields 35 positive entries and
`CAudioElement::s_classdesc` 32 - the `HTMLMediaElement` surface:

`error` 1000, `src` 1001, `currentSrc` 1002, `networkState` 1003,
`preload` 1004, `buffered` 1005, `load` 1006, `canPlayType` 1007,
`seeking` 1009, `currentTime` 1010, `initialTime` 1011, `duration` 1012,
`paused` 1013, `defaultPlaybackRate` 1014, `playbackRate` 1015,
`played` 1016, `seekable` 1017, `ended` 1018, `autoplay` 1019, `loop` 1020,
`play` 1021, `pause` 1022, `controls` 1023, `volume` 1024, `muted` 1025,
`autobuffer` 1026, `msPlayToDisabled`/`x-ms-playtodisabled` 1033,
`msPlayToPrimary`/`x-ms-playtoprimary` 1034,
`x-ms-playtopreferredsourceuri` 1038, `crossorigin` 1039.

The video class adds `videoWidth` 1050, `videoHeight` 1051 and `poster` 1052;
the audio class has none of them, and a zero-IDA comparison confirms the rest
is identical.

Ported: `media_video_property_table()` and `media_audio_property_table()` in
`lib/dom.cpp`.

Tests: table sizes 35 and 32, representative DISPIDs, the
`msPlayToDisabled`/`x-ms-playtodisabled` alias pair sharing 1033, the
video-only members absent from the audio table, and case-insensitive
`VIDEOHEIGHT` versus exact-case rejection.

## 132. `CAutoRange` and `CDomRange` interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

`CAutoRange::s_classdesc` (the legacy TextRange) yields 37 positive
entries: `moveToElementText` 1001, `htmlText` 1003, `text` 1004,
`parentElement` 1006, `duplicate` 1008, `moveToBookmark` 1009, `inRange` 1010,
`isEqual` 1011, `scrollIntoView` 1012, `collapse` 1013, `expand` 1014,
`move` 1015, `moveStart` 1016, `moveEnd` 1017, `compareEndPoints` 1018,
`findText` 1019, `moveToPoint` 1020, `getBookmark` 1021, `select` 1024,
`setEndPoint` 1025, `pasteHTML` 1026, `queryCommandSupported` 1027,
`queryCommandEnabled` 1028, `queryCommandState` 1029,
`queryCommandIndeterm` 1030, `queryCommandText` 1031,
`queryCommandValue` 1032, `execCommand` 1033, `execCommandShowHelp` 1034,
`offsetTop` 1035, `offsetLeft` 1036, `boundingTop` 1037,
`boundingLeft` 1038, `boundingWidth` 1039, `boundingHeight` 1040,
`getClientRects` 1041, `getBoundingClientRect` 1042.

`CDomRange::s_classdesc` (DOM Level 2 Range) yields 24 positive entries:
`startContainer` 1001, `startOffset` 1002, `endContainer` 1003,
`endOffset` 1004, `collapsed` 1005, `commonAncestorContainer` 1006,
`setStart` 1007, `setEnd` 1008, `setStartBefore` 1009, `setStartAfter` 1010,
`setEndBefore` 1011, `setEndAfter` 1012, `collapse` 1013, `selectNode` 1014,
`selectNodeContents` 1015, `compareBoundaryPoints` 1016,
`deleteContents` 1017, `extractContents` 1018, `cloneContents` 1019,
`insertNode` 1020, `surroundContents` 1021, `cloneRange` 1022,
`toString` 1023, `detach` 1024.

Ported: `text_range_property_table()` and `dom_range_property_table()` in
`lib/dom.cpp`.

Tests: table sizes 37 and 24, representative DISPIDs from each table, and
case-insensitive `TEXT` versus exact-case rejection.

## 133. Printing helper interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

`CPrintManagerTemplatePrinter::s_classdesc` yields 59 positive entries and
`CTemplatePrinter::s_classdesc` 50; the manager is a strict superset. The
shared part is the print pipeline: `startDoc` 1, `stopDoc` 2,
`printBlankPage` 3, `printPage` 4, `ensurePrintDialogDefaults` 5,
`showPrintDialog` 6, `showPageSetupDialog` 7, `printNonNative` 8,
`printNonNativeFrames` 9, `framesetDocument` 10, `frameActive` 11,
`frameAsShown` 12, `selection` 13, `selectedPages` 14, `currentPage` 15,
`currentPageAvail` 16, `collate` 17, `duplex` 18, `copies` 19,
`pageFrom` 20 and the rest of the IPrintManager members.

The manager adds the preview and print-task members: `startPrint` 501,
`drawPreviewPage` 502, `setPageCount` 503, `invalidatePreview` 504,
`getPrintTaskOptionValue` 505, `endPrint` 506, `showHeaderFooter` 507,
`shrinkToFit` 508 and `percentScale` 509.

Ported: `print_manager_property_table()` and `template_printer_property_table()`
in `lib/dom.cpp`.

Tests: table sizes 59 and 50, representative DISPIDs from the shared and
manager-only blocks, the manager-only members absent from the base table,
and case-insensitive `STARTPRINT` versus exact-case rejection.

## 134. Further SVG element interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | Specific members (beyond the shared SVG base block) |
|---|---|---|
| `CSVGTSpanElement` | 29 | `x` 1070, `y` 1072, `dx` 1074, `dy` 1076, `rotate` 1078 |
| `CSVGTextPathElement` | 28 | `selectSubString` 1062, `startOffset` 1070, `method` 1072, `spacing` 1074 |
| `CSVGRectElement` | 26 | `width` 1055, `height` 1057, `rx` 1059, `ry` 1061 |
| `CSVGLineElement` | 24 | `x1` 1051, `y1` 1053, `x2` 1055, `y2` 1057 |

All four share the common SVG element members (`className` 1001,
`base`/`xmlbase` 1032, ...); `getBBox` 1004 is present on the rect and line
classes but not on the text classes.

Ported: `svg_tspan_property_table()`, `svg_text_path_property_table()`,
`svg_rect_property_table()` and `svg_line_property_table()` in `lib/dom.cpp`.

Tests: each table size, specific members, the shared `getBBox` DISPID equal
across all SVG tables, and case-insensitive `RX` versus exact-case rejection.

## 135. Four more SVG element interface descriptors

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | Representative members |
|---|---|---|
| `CSVGFEConvolveMatrixElement` | 24 | `base` 1032, `orderX_Property` 1057, `preserveAlpha` 1069 |
| `CSVGTextContentElement` | 24 | `className` 1001, `focusable` 1035, `selectSubString` 1062 |
| `CSVGImageElement` | 23 | `nearestViewportElement` 1002, `viewBox` 1021, `height` 1056 |
| `CSVGPatternElement` | 23 | `className` 1001, `base` 1032, `height` 1062 |

Ported: `svg_fe_convolve_matrix_property_table()`,
`svg_text_content_property_table()`, `svg_image_property_table()` and
`svg_pattern_property_table()` in `lib/dom.cpp`.

Tests: each table size and the representative DISPIDs above (taken from the
extracted data, not assumed), plus case-insensitive `HEIGHT` versus
exact-case rejection on the pattern table.

## 136. Seven DOM event class descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | Largest-DISPID member |
|---|---|---|
| `CSVGZoomEvent` | 23 | `newTranslate` 1280 |
| `CDOMTextEvent` | 22 | `locale` 1129 |
| `CDOMCompositionEvent` | 21 | `locale` 1178 |
| `CDOMMutationEvent` | 21 | `initMutationEvent` 1231 |
| `CDOMStorageEvent` | 21 | `initStorageEvent` 1356 |
| `CDOMFocusEvent` | 20 | `initFocusEvent` 1252 |
| `CDOMMSManipulationEvent` | 21 | `initMSManipulationEvent` 1528 |

All seven contain the shared Event block (`bubbles` 1001, `target` 1006,
`preventDefault` 1010, ...), which the tests assert.

Ported: `svg_zoom_event_property_table()`,
`dom_text_event_property_table()`, `dom_composition_event_property_table()`,
`dom_mutation_event_property_table()`, `dom_storage_event_property_table()`,
`dom_focus_event_property_table()` and
`dom_ms_manipulation_event_property_table()` in `lib/dom.cpp`.

Tests: per table, the size, the largest-DISPID member (values generated from
the extracted data) and `bubbles` = 1001.

## 137. Six more class descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | First / middle / last member |
|---|---|---|
| `CSVGUseElement` | 23 | `nearestViewportElement` 1002, `href` 1026, `animatedInstanceRoot` 1060 |
| `CMSPerformanceTiming` | 22 | `navigationStart` 1000, `responseStart` 1011, `toString` 1021 |
| `CSVGAElement` | 22 | `className` 1001, `hasExtension` 1016, `target` 1051 |
| `CAttribute` | 21 | `nodeName` 1000, `lastChild` 1010, `cloneNode` 1020 |
| `CSVGClipPathElement` | 21 | `className` 1001, `systemLanguage` 1014, `clipPathUnits` 1050 |
| `CSVGMarkerElement` | 21 | `className` 1001, `focusable` 1035, `setOrientToAngle` 1064 |

`CAttribute` is the Attr node, so its block is the shared Node interface.

Ported: `svg_use_property_table()`, `ms_performance_timing_property_table()`,
`svg_a_property_table()`, `attribute_property_table()`,
`svg_clip_path_property_table()` and `svg_marker_property_table()` in
`lib/dom.cpp`.

Tests: per table, the size and three members (lowest, middle and highest
DISPID), all values generated from the extracted data.

## 138. Eight more SVG element descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | First / middle / last member |
|---|---|---|
| `CSVGDefsElement` | 20 | `className` 1001, `systemLanguage` 1014, `focusable` 1035 |
| `CSVGEllipseElement` | 20 | `nearestViewportElement` 1002, `hasExtension` 1016, `ry` 1057 |
| `CSVGForeignObjectElement` | 20 | `nearestViewportElement` 1002, `hasExtension` 1016, `height` 1053 |
| `CSVGGElement` | 20 | `className` 1001, `systemLanguage` 1014, `focusable` 1035 |
| `CSVGSwitchElement` | 20 | `className` 1001, `systemLanguage` 1014, `focusable` 1035 |
| `CSVGCircleElement` | 19 | `nearestViewportElement` 1002, `systemLanguage` 1014, `r` 1055 |
| `CSVGFilterElement` | 19 | `className` 1001, `focusable` 1035, `filterResY_Property` 1058 |
| `CSVGMaskElement` | 19 | `className` 1001, `xmlbase` 1032, `height` 1060 |

Ported: eight `svg_*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and three members (lowest, middle and highest
DISPID), all values generated from the extracted data.

## 139. Eight more SVG class descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | First / middle / last member |
|---|---|---|
| `CSVGLinearGradientElement` | 15 | `className` 1001, `focusable` 1035, `y2` 1076 |
| `CSVGRadialGradientElement` | 16 | `className` 1001, `gradientUnits` 1050, `fy` 1078 |
| `CSVGMatrix` | 17 | `a` 1000, `translate` 1008, `skewY` 1016 |
| `CSVGFEBlendElement` | 13 | `base` 1032, `y` 1051, `mode` 1057 |
| `CSVGFEColorMatrixElement` | 13 | `base` 1032, `y` 1051, `values` 1057 |
| `CSVGFEImageElement` | 13 | `externalResourcesRequired` 1019, `viewportElement` 1034, `result` 1054 |
| `CSVGFEOffsetElement` | 13 | `base` 1032, `y` 1051, `dy` 1057 |
| `CSVGFESpotLightElement` | 13 | `base` 1032, `y` 1051, `limitingConeAngle` 1057 |

Ported: eight `svg_*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and three members (lowest, middle and highest
DISPID), all values generated from the extracted data.

## 140. Eight more SVG class descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | First / middle / last member |
|---|---|---|
| `CSVGElement` | 5 | `base` 1032, `ownerSVGElement` 1033, `focusable` 1035 |
| `CSVGStyleElement` | 9 | `xmllang` 1017, `ownerSVGElement` 1033, `media` 1052 |
| `CSVGSymbolElement` | 11 | `className` 1001, `preserveAspectRatio` 1023, `focusable` 1035 |
| `CSVGViewElement` | 10 | `externalResourcesRequired` 1019, `xmlbase` 1032, `viewTarget` 1051 |
| `CSVGGradientElement` | 11 | `className` 1001, `ownerSVGElement` 1033, `spreadMethod` 1054 |
| `CSVGTitleElement` | 8 | `className` 1001, `xmlbase` 1032, `focusable` 1035 |
| `CSVGScriptElement` | 8 | `externalResourcesRequired` 1019, `ownerSVGElement` 1033, `type` 1051 |
| `CSVGDescElement` | 8 | `className` 1001, `xmlbase` 1032, `focusable` 1035 |

Ported: eight `svg_*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and three members (lowest, middle and highest
DISPID), all values generated from the extracted data.

## 141. Eight SVG filter class descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | First / middle / last member |
|---|---|---|
| `CSVGFECompositeElement` | 17 | `base` 1032, `height` 1053, `k4` 1061 |
| `CSVGFESpecularLightingElement` | 17 | `base` 1032, `height` 1053, `kernelUnitLengthY_Property` 1061 |
| `CSVGFETurbulenceElement` | 17 | `base` 1032, `height` 1053, `type` 1061 |
| `CSVGFEDiffuseLightingElement` | 16 | `base` 1032, `height` 1053, `kernelUnitLengthY_Property` 1060 |
| `CSVGFEDisplacementMapElement` | 15 | `base` 1032, `width` 1052, `yChannelSelector` 1059 |
| `CSVGFEMorphologyElement` | 15 | `base` 1032, `width` 1052, `radiusY_Property` 1059 |
| `CSVGFEGaussianBlurElement` | 14 | `base` 1032, `width` 1052, `stdDeviationY_Property` 1058 |
| `CSVGFEComponentTransferElement` | 11 | `base` 1032, `x` 1050, `in` 1055 |

Ported: eight `svg_fe_*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and three members (lowest, middle and highest
DISPID), all values generated from the extracted data.

## 142. Eight SVG list and path-segment descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | First / middle / last member |
|---|---|---|
| `CSVGNumberList` | 8 | `numberOfItems` 1000, `insertItemBefore` 1004, `appendItem` 1007 |
| `CSVGPointList` | 8 | same list interface |
| `CSVGLengthList` | 8 | same list interface |
| `CSVGStringList` | 8 | same list interface |
| `CSVGPathSegList` | 8 | same list interface |
| `CSVGPathSegArcAbs` | 9 | `pathSegType` 1000, `r1` 1022, `sweepFlag` 1026 |
| `CSVGPathSegArcRel` | 9 | `pathSegType` 1000, `r1` 1022, `sweepFlag` 1026 |
| `CSVGElementInstance` | 8 | `correspondingElement` 1000, `firstChild` 1004, `nextSibling` 1007 |

The five list classes share the SVG list interface (`numberOfItems` 1000,
`clear` 1001, `initialize` 1002, `getItem` 1003, `insertItemBefore` 1004,
`replaceItem` 1005, `removeItem` 1006, `appendItem` 1007).

Ported: eight `svg_*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and three members (lowest, middle and highest
DISPID), all values generated from the extracted data.

## 143. `COmNavigator` and seven more path-segment tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

`COmNavigator::s_classdesc` yields 20 positive entries: `appCodeName` 1,
`appName` 2, `appVersion` 3, `userAgent` 4, `plugins` 5, `mimeTypes` 6,
`javaEnabled` 7, `cookieEnabled` 8, `taintEnabled` 9, `language` 10,
`toString` 11, ..., `userProfile` 20.

The path-segment classes:

| Class | Entries | First / middle / last member |
|---|---|---|
| `CSVGPathSegCurvetoCubicAbs` | 8 | `pathSegType` 1000, `x1` 1022, `y2` 1025 |
| `CSVGPathSegCurvetoCubicRel` | 8 | same |
| `CSVGPathSegCurvetoQuadraticAbs` | 6 | `pathSegType` 1000, `y` 1021, `y1` 1023 |
| `CSVGPathSegCurvetoQuadraticRel` | 6 | same |
| `CSVGPathSegLinetoAbs` | 4 | `pathSegType` 1000, `x` 1020, `y` 1021 |
| `CSVGPathSegLinetoRel` | 4 | same |
| `CSVGPathSegMovetoAbs` | 4 | same |

Ported: `navigator_property_table()` and seven
`svg_path_seg_*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and three members (lowest, middle and highest
DISPID), all values generated from the extracted data.

## 144. Eight further class descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | First / middle / last member |
|---|---|---|
| `COptionsHolder` | 19 | `document` 1503, `findText` 1512, `secureConnectionInfo` 1521 |
| `CStyleSheet` | 19 | `title` 1001, `addRule` 1010, `isPrefAlternate` 1152 |
| `CHTMLSelection` | 16 | `anchorNode` 1001, `selectAllChildren` 1009, `toString` 1016 |
| `CAreaElement` | 15 | `shape` 1001, `pathname` 1009, `ping` 1018 |
| `CHTMLDlg` | 15 | `dialogArguments` 25000, `minimize` 25008, `unadorned` 25016 |
| `CScreen` | 14 | `colorDepth` 1001, `fontSmoothingEnabled` 1008, `systemYDPI` 1014 |
| `COmLocation` | 11 | `protocol` 1, `search` 6, `toString` 11 |
| `CMarquee` | 10 | `scrollDelay` 6000, `vspace` 6005, `stop` 6011 |

Ported: eight new `*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and three members (lowest, middle and highest
DISPID), all values generated from the extracted data.

## 145. Eight more class descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | First / middle / last member |
|---|---|---|
| `CTableCell` | 9 | `rowSpan` 2001, `axis` 2005, `scope` 2009 |
| `TextNode` | 9 | `data` 1000, `substringData` 1004, `replaceData` 1008 |
| `CCommentElement` | 9 | `text` 1001, `substringData` 1005, `replaceData` 1009 |
| `COpsProfile` | 9 | `addRequest` 1, `setAttribute` 5, `doWriteRequest` 9 |
| `CTableRow` | 7 | `rowIndex` 1000, `insertCell` 1003, `chOff` 1010 |
| `CStorage` | 7 | `length` 1001, `setItem` 1004, `clear` 1007 |
| `CRulesAppliedCollection` | 7 | `length` 1001, `propertyCount` 1004, `propertyInheritedTraceLength` 1007 |
| `CTraversalNodeIterator` | 7 | `root` 1000, `expandEntityReferences` 1003, `detach` 1012 |

Ported: eight new `*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and three members (lowest, middle and highest
DISPID), all values generated from the extracted data.

## 146. Eight smaller class descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | First / middle / last member |
|---|---|---|
| `CDataTransfer` | 5 | `setData` 1001, `clearData` 1003, `effectAllowed` 1005 |
| `CElementCollection` | 5 | `length` 1500, `tags` 1502, `namedItem` 1506 |
| `CTrackElement` | 5 | `kind` 1000, `srclang` 1002, `default` 1004 |
| `COMRect` | 4 | `left` 1001, `right` 1003, `bottom` 1004 |
| `COmHistory` | 4 | `length` 1, `forward` 3, `go` 4 |
| `CParamElement` | 4 | `name` 1001, `type` 1003, `valueType` 1004 |
| `CSpanElement` | 3 | `nofocusrect` 1000, `cite` 1001, `dateTime` 1002 |
| `CStyleElement` | 3 | `type` 1002, `styleSheet` 1004, `media` 1006 |

Ported: eight new `*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and three members (lowest, middle and highest
DISPID), all values generated from the extracted data.

## 147. Eight more class descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | First / middle / last member |
|---|---|---|
| `CBodyElement` | 6 | `link` 2010, `createTextRange` 2013, `marginHeight` 2015 |
| `CMetaElement` | 6 | `http-equiv` 1001, `url` 1003, `scheme` 1020 |
| `CDocumentType` | 6 | `name` 1000, `publicId` 1003, `internalSubset` 1005 |
| `CFrameSetSite` | 6 | `rows` 1000, `borderColor` 1003, `frameSpacing` 1005 |
| `CSourceElement` | 6 | `src` 1000, `msKeySystem` 1003, `sizes` 1005 |
| `CTableSection` | 6 | `rows` 1000, `moveRow` 1003, `chOff` 1005 |
| `CSelectionObject` | 6 | `createRange` 1001, `type` 1004, `typeDetail` 1006 |
| `CRulesApplied` | 6 | `element` 1001, `propertyIsInline` 1004, `hasInheritableProperty` 1006 |

Ported: eight new `*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and three members (lowest, middle and highest
DISPID), all values generated from the extracted data.

## 148. Eight more class descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | Members |
|---|---|---|
| `CHTMLPopup` | 4 | `show` 27001, `document` 27003, `isOpen` 27004 |
| `CHTMLStyleSheetRulesAppliedCollection` | 4 | `length` 1001, `propertyAppliedTrace` 1004, `propertyAppliedTraceLength` 1005 |
| `CWebGeolocation` | 3 | `getCurrentPosition` 1001, `watchPosition` 1002, `clearWatch` 1003 |
| `CTimeRanges` | 3 | `length` 1000, `start` 1001, `end` 1002 |
| `CMSPerformance` | 3 | `navigation` 1000, `timing` 1001, `toString` 1002 |
| `CMSPerformanceNavigation` | 3 | `type` 1000, `redirectCount` 1001, `toString` 1002 |
| `CLabelElement` | 3 | `for`/`htmlFor` 1000 (alias pair), `form` 1002 |
| `CTableCol` | 3 | `span` 1001, `ch` 1002, `chOff` 1003 |

Ported: eight new `*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and three members (lowest, middle and highest
DISPID), all values generated from the extracted data.

## 149. Eight more class descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | Members |
|---|---|---|
| `CBaseElement` | 2 | `href` 1003, `target` 1004 |
| `CGenericElement` | 2 | `recordset` 1001, `namedRecordset` 1002 |
| `CBlockElement` | 2 | `cite` 1001, `width` 1002 |
| `CHeaderElement` | 2 | `cite` 1001, `width` 1002 |
| `COListElement` | 2 | `compact` 1001, `start` 1003 |
| `CParaElement` | 2 | `cite` 1001, `width` 1002 |
| `CPhraseElement` | 2 | `cite` 1001, `dateTime` 1002 |
| `CProcessingInstruction` | 2 | `target` 1000, `data` 1001 |

Ported: eight new `*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and three members (lowest, middle and highest
DISPID), all values generated from the extracted data.

## 150. Eight more class descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | First / middle / last member |
|---|---|---|
| `CDOMProgressEvent` | 19 | `bubbles` 1001, `preventDefault` 1010, `initProgressEvent` 1554 |
| `CSVGPolylineElement` | 18 | `nearestViewportElement` 1002, `systemLanguage` 1014, `animatedPoints` 1052 |
| `CSVGPolygonElement` | 18 | same as polyline |
| `CDOMUIEvent` | 18 | `bubbles` 1001, `preventDefault` 1010, `initUIEvent` 1028 |
| `CDOMMSTransitionEvent` | 18 | `bubbles` 1001, `preventDefault` 1010, `initMSTransitionEvent` 1478 |
| `CDOMMSAnimationEvent` | 18 | `bubbles` 1001, `preventDefault` 1010, `initMSAnimationEvent` 1503 |
| `CDOMSiteModeEvent` | 17 | `bubbles` 1001, `initEvent` 1009, `actionURL` 1302 |
| `CDOMCustomEvent` | 17 | `bubbles` 1001, `initEvent` 1009, `initCustomEvent` 1202 |

Ported: eight new `*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and three members (lowest, middle and highest
DISPID), all values generated from the extracted data.

## 151. Eight more class descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | First / middle / last member |
|---|---|---|
| `CDOMCloseEvent` | 17 | `bubbles` 1001, `initEvent` 1009, `initCloseEvent` 1529 |
| `CDOMBeforeUnloadEvent` | 16 | `bubbles` 1001, `initEvent` 1009, `returnValue` 1376 |
| `CDOMEvent` | 15 | `bubbles` 1001, `type` 1008, `srcElement` 1015 |
| `CTraversalTreeWalker` | 12 | `root` 1000, `firstChild` 1022, `nextNode` 1027 |
| `CSVGFEFuncRElement` | 12 | `base` 1032, `tableValues` 1051, `offset` 1057 |
| `CSVGFEFuncGElement` | 12 | same |
| `CSVGFEFuncBElement` | 12 | same |
| `CSVGFEFuncAElement` | 12 | same |

Ported: eight new `*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and three members (lowest, middle and highest
DISPID), all values generated from the extracted data.

## 152. Eight more class descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | First / middle / last member |
|---|---|---|
| `CSVGFETileElement` | 11 | `base` 1032, `x` 1050, `in` 1055 |
| `CSVGFEMergeElement` | 10 | `base` 1032, `x` 1050, `result` 1054 |
| `CSVGFEFloodElement` | 10 | `base` 1032, `x` 1050, `result` 1054 |
| `CSVGFEPointLightElement` | 8 | `base` 1032, `focusable` 1035, `z` 1052 |
| `CSVGStopElement` | 7 | `className` 1001, `ownerSVGElement` 1033, `offset` 1050 |
| `CSVGFEDistantLightElement` | 7 | `base` 1032, `viewportElement` 1034, `elevation` 1051 |
| `CSVGPathSegCurvetoCubicSmoothRel` | 6 | `pathSegType` 1000, `y` 1021, `y2` 1023 |
| `CSVGPathSegCurvetoCubicSmoothAbs` | 6 | same |

Ported: eight new `*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and three members (lowest, middle and highest
DISPID), all values generated from the extracted data.

## 153. Synchronous native `DOMAttrModified` delivery

No new DLL claim or IDA session. This closes the pull-based limit recorded in
§113.

Recovered design (from §98's `dispatch_attr_modified` and §109's
`SlowGetPropDesc`/event-manager evidence): Edge dispatches `DOMAttrModified`
from the mutation site, synchronously, into the script engine.

Port:

* `Node::set_attr_mutation_dispatch` in `lib/dom.cpp` installs a
  `std::function<bool(const DomAttrMutation&)>` on the root document node.
  `record_attr_mutation` offers each mutation to it first and queues only when
  it declines or none is registered; `set_attr_mutation_collection(false)`
  clears both the dispatcher and the queue.
* `PageScript` registers the dispatcher when the bindings enable collection
  (`attrEvents 1`) and clears it on `attrEvents 0`. `dispatch_attr_sync`
  refuses to run while any script evaluation is active (`in_script_` in
  `lib/page_script.cpp`), which prevents re-entering the engine from inside a
  host call or a listener; those mutations stay queued and are drained at the
  next binding boundary.
* `lib/page_bindings.inc`: `__msedgePage.attr(obj)` fires one mutation and then
  flushes the queue (`flushAttr`, bounded at 1024 rounds), so mutations made
  by listeners during the synchronous dispatch are delivered in the same
  turn, as in Edge's recursive dispatch.

Tests:

* Unit: a dispatcher that accepts `sync` mutations records them and leaves
  the queue empty; a mutation it declines stays queued; disabling clears the
  dispatcher.
* Page script: C++ code sets `data-native` on an element whose script
  listener writes the value into another element, and the test reads the new
  text *before* any timer tick.

## 154. Twelve smaller class descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | Highest-DISPID member |
|---|---|---|
| `CSVGLength` | 6 | `convertToSpecifiedUnits` 1005 |
| `CSVGFEMergeNodeElement` | 6 | `in` 1050 |
| `CSVGAngle` | 6 | `convertToSpecifiedUnits` 1005 |
| `CAreasCollection` | 6 | `namedItem` 1506 |
| `CSVGMetadataElement` | 5 | `focusable` 1035 |
| `CSVGRect` | 4 | `height` 1003 |
| `CSVGPathSegMovetoRel` | 4 | `y` 1021 |
| `CSVGPathSegCurvetoQuadraticSmoothRel` | 4 | `y` 1021 |
| `CSVGPathSegCurvetoQuadraticSmoothAbs` | 4 | `y` 1021 |
| `CAttrCollectionator` | 4 | `removeNamedItem` 1503 |
| `CSVGPoint` | 3 | `matrixTransform` 1002 |
| `CSVGPathSegLinetoVerticalRel` | 3 | `y` 1020 |

`CSVGRect` here is the geometry object, not `CSVGRectElement`.

Ported: twelve new `*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and the highest-DISPID member, all values
generated from the extracted data.

## 155. Twelve small class descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | Highest-DISPID member |
|---|---|---|
| `CWebGeopositionError` | 2 | `message` 1002 |
| `CWebGeoposition` | 2 | `timestamp` 1002 |
| `CStyleSheetRule` | 2 | `readOnly` 1002 |
| `CStyleSheetPage` | 2 | `pseudoClass` 1002 |
| `CSVGPreserveAspectRatio` | 2 | `meetOrSlice` 1001 |
| `CSVGPathSegClosePath` | 2 | `pathSegTypeAsLetter` 1001 |
| `CSVGPathSeg` | 2 | `pathSegTypeAsLetter` 1001 |
| `CSVGElementInstanceList` | 2 | `item` 1001 |
| `CSVGAnimatedTransformList` | 2 | `animVal` 1001 |
| `CSVGAnimatedString` | 2 | `animVal` 1001 |
| `CSVGAnimatedRect` | 2 | `animVal` 1001 |
| `CSVGAnimatedPreserveAspectRatio` | 2 | `animVal` 1001 |

Ported: twelve new `*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and the highest-DISPID member, all values
generated from the extracted data.

## 156. Twelve more small class descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | Highest-DISPID member |
|---|---|---|
| `CSVGAnimatedNumberList` | 2 | `animVal` 1001 |
| `CSVGAnimatedNumber` | 2 | `animVal` 1001 |
| `CSVGAnimatedLengthList` | 2 | `animVal` 1001 |
| `CSVGAnimatedLength` | 2 | `animVal` 1001 |
| `CSVGAnimatedInteger` | 2 | `animVal` 1001 |
| `CSVGAnimatedEnumeration` | 2 | `animVal` 1001 |
| `CSVGAnimatedBoolean` | 2 | `animVal` 1001 |
| `CSVGAnimatedAngle` | 2 | `animVal` 1001 |
| `CProgressElement` | 2 | `position` 1001 |
| `CFontSizeOptions` | 2 | `forFont` 1503 |
| `CDOMException` | 2 | `message` 1001 |
| `CUListElement` | 1 | `compact` 1001 |

Ported: twelve new `*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and the highest-DISPID member, all values
generated from the extracted data.

## 157. Twelve more class descriptor tables

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entries | Highest-DISPID member |
|---|---|---|
| `CSVGPathSegLinetoVerticalAbs` | 3 | `y` 1020 |
| `CSVGPathSegLinetoHorizontalRel` | 3 | `x` 1020 |
| `CSVGPathSegLinetoHorizontalAbs` | 3 | `x` 1020 |
| `CDOMImplementation` | 1 | `hasFeature` 1000 |
| `CDOMParser` | 1 | `parseFromString` 1000 |
| `CDOMXmlSerializer` | 1 | `serializeToString` 1000 |
| `CDOMChildrenCollection` | 1 | `length` 1500 |
| `CStaticNodeList` | 1 | `length` 1500 |
| `CStyleSheetArray` | 1 | `length` 1001 |
| `CStyleSheetPageArray` | 1 | `length` 1001 |
| `CStyleSheetRuleArray` | 1 | `length` 1001 |
| `COMRectCollection` | 1 | `length` 1500 |

Ported: twelve new `*_property_table()` functions in `lib/dom.cpp`.

Tests: per table, the size and the highest-DISPID member, all values
generated from the extracted data.

## 158. The remaining eleven classdescs

No new DLL claim or IDA session: this mines
`edgehtml.class_property_table_owner0.txt` (§121, both VTABLEDESC owner
paths) for the same `edgehtml.dll` (11.00.17763.9623, same SHA-256 as §9).

| Class | Entry | | Class | Entry |
|---|---|---|---|---|
| `CSVGNumber` | `value` 1000 | | `CHeadElement` | `profile` 1001 |
| `CMapElement` | `areas` 1002 | | `CHRElement` | `noShade` 1001 |
| `CMSHTMLWebViewElement` | `src` 1001 | | `CFontNameOptions` | `length` 1501 |
| `CListElement` | `compact` 1001 | | `CDivElement` | `nofocusrect` 1000 |
| `CLIElement` | `value` 1001 | | `CDListElement` | `compact` 1001 |
| `CHtmlElement` | `version` 1001 | | | |

Correction to the scope of this batch: variant classdescs are separate symbols
and are not all covered yet. `s_classdescText@CInput` and
`s_classdescTagButton@CButton` are shipped, but the other input variants
(`s_classdescBtn`, `Checkbox`, `File`, `Hidden`, `Image`, `Password`, `Range`,
`Reset`, `Submit`; 38 positive entries each) and the other button variants
(`s_classdescButtonSubmit`, `s_classdescButtonReset`; 8 each) are still
unshipped - 11 classdescs.

Also checked this turn (no DLL claim changes): `edgehtml.dll`'s resource
section has no `STRINGTABLE` (6) or `MESSAGETABLE` (11) resources - its types
are 1, 2, 3, 10, 12, 14, 16 plus the custom 11392, 11420 and 11850 - and a scan
of the whole image for UTF-16 text finds no default validation messages.
They are therefore not available from this binary and remain unported; the
custom-validity message (`CDOMNode::setCustomValidity`) is the only one
`validation_message()` can return faithfully.

## 159. Variant classdescs resolve the shipped tables

No new DLL claim or IDA session: this compares
`edgehtml.class_property_table_owner0.txt` (§121) with the shipped tables.

The 13 variant classdesc symbols resolve exactly the descriptor sets already
shipped:

* `s_classdescBtn`, `Checkbox`, `File`, `Hidden`, `Image`, `Password`,
  `Range`, `Reset`, `Submit` and `Text` (`CInput`) all resolve the same
  38 positive entries, and every one of them is in
  `html_input_text_property_table()`.
* `s_classdescTagButton`, `ButtonSubmit` and `ButtonReset` (`CButton`) all
  resolve the same 8 positive entries (`type` 2000, `formaction` 2036,
  `formenctype` 2037, `formmethod` 2038, `formnovalidate` 2039,
  `formtarget` 2040, `status` 8001, `createTextRange` 8002), and all are in
  `html_button_property_table()`.

No duplicate tables were added: the shipped tables already serve every
variant. Tests now assert all 38 input entries and all 8 button entries
against the shipped tables, with the expected values generated from the
extracted data.

## 160. ValidityState reason model

No new DLL claim or IDA session. The constraint checks ported in §106-§159
previously collapsed into one `invalid` boolean inside the `:valid`/`:invalid`
matcher. They now fill a `ValidityState` per reason, which is what
`CSite::MatchValidOrInvalidSelector` (`0x1808C6090`) and
`IsValueValid` (`0x180086B20`) operate on (a nonzero error bit means invalid).

Ported in `include/edgehtml/dom.h`, `lib/css_parser.cpp` and `lib/dom.cpp`:

* `struct ValidityState` with `value_missing`, `type_mismatch`,
  `pattern_mismatch`, `too_long`, `too_short`, `range_underflow`,
  `range_overflow`, `step_mismatch`, `bad_input`, `custom_error` and
  `valid()`. A `barred` field records that a control is not a validation
  candidate: it has no bits and matches neither `:valid` nor `:invalid`.
* `validity_state(const Node&)` is the extracted matcher body; `:valid` /
  `:invalid` now call it, so both selectors and the model share one
  implementation.
* The range check is split: `range_underflow` for `min`, `range_overflow` for
  `max` (previously one combined flag).
* `Node::validation_message()` returns the custom message only when
  `custom_error` is set. Default per-type messages stay unported because the
  strings are absent from `edgehtml.dll` (§158).
* `too_long` is present but never set: no `maxlength` constraint appears in
  the ported validation code, so it is left unrecovered rather than guessed.

Tests cover every reason with a control that fails exactly that constraint
(required, minlength, pattern, bad number, min, max, step, URL, email), a
barred disabled control (no bits, neither pseudo-class), a fully valid control,
and a custom validity message driving both the bit and `validationMessage()`.

## 161. `CSite::ValidateMaxLength`

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CSite::ValidateMaxLength` (`0x1808C65B0`) and `CInput::GetMaxLength`
(`0x180BC1BD0`); `work/edgehtml.maxlength.pseudocode.txt`.

Recovered:

```c
__int64 CSite::ValidateMaxLength(CSite *this, int a2, int a3) {
  if (a2 < 0 || (a3 != -1 && a2 < a3)) return 0x80700001;
  return 0;
}
```

Call sites were located with a zero-IDA byte scan for the relative call
(two sites: `0x1809A87B7`, `0x180BC7336`) and disassembled only in those
windows. At `0x180BC7336` the second argument is the `minLength` property
(the `PROPERTYDESC` at `0x1812D7DF0` names `minLength`, read straight from the
DLL), and the first is `VarToInt` (`0x180500800`) of the script argument. The
error code is returned from that method (`jne` to the epilogue).

Conclusion: this function cross-checks the `maxlength` attribute value; it is
not the `tooLong` validity bit. `tooLong` therefore stays unrecovered in
`ValidityState` (§160), and `too_long` is never set.

Ported: `max_length_attribute_error` in `dom.h`/`dom.cpp` with the exact
recovered comparison and a truth-table test. Its argument roles are inferred
from the call sites, not from a named signature.

## 162. `CSite::DoValidation` error bits

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CSite::IsValueValid` (`0x180086B20`) and `CSite::DoValidation`
(`0x180086D18`): `work/edgehtml.dovalidation.pseudocode.txt`.

Recovered: `DoValidation` accumulates a WORD of error bits in the validation
data at `+20` (`*((_WORD *)*(this + 29) + 20)`):

| Bit | Condition |
|---|---|
| `1` | `required` and the value length is 0 |
| `0x80` | the stored custom validity message is non-empty (customError) |
| `0x200` | `minlength` (vtable slot 397) is not -1 and the value is shorter |
| `v15` | OR'd from vtable slot 401 |
| `2` | slot 400 reports a pattern mismatch |
| `4` | slot 399 reports a mismatch |

`IsValueValid` calls `CSite::GetValidationResult` and reports invalid when the
WORD is nonzero.

No `tooLong` bit is set by `DoValidation` itself. The remaining candidates are
the mask returned by slot 401 or `CSite::GetValidationResult`, so resolving
`tooLong` needs another bounded session on those.

The port's `ValidityState` (§160) agrees with the recovered bits it can
express - `value_missing` (1), `too_short` (0x200), `custom_error` (0x80) -
and keeps `too_long` unset. No code changed this turn, so no build ran.

## 163. Validity error bits and the CSite vtable slots

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CSite::GetValidationResult` (`0x180086CC4`, `work/edgehtml.getvalidationresult.pseudocode.txt`):
it only calls `DoValidation` and copies the WORD at validation data `+40`.

The remaining slots were then resolved with zero IDA: the CInput `CSite`
subobject vtable is `??_7CInput@@6BCSite@@@` at `0x181164C78` (saved names
file), read straight from `edgehtml.dll`:

| Slot | Function |
|---|---|
| 397 | `CInput::GetMinLength` `0x180BC1D80` |
| 399 | `CInput::ValidatePatternConstraint` `0x180085E40` |
| 400 | `ValidateTypeConstraint` `0x1802E08A0` |
| 401 | `ValidateNumericConstraints` `0x1800D2900` |
| 405 | `0x18026FB20` |
| 406 | `CInput::GetValueForValidation` `0x180085F00` |

A short objdump window (zero IDA) on the `validity.tooLong` binding
(`Trampoline_Get_tooLong` `0x180A0AE78`) shows it tests error bit `0x8`
(`CSite::TestError`-style call at `0x1808C5F5C`), and the neighbouring
`tooShort` binding tests `0x200` - matching §162's `0x200` tooShort.

So `tooLong` is error bit `0x8`, and `DoValidation` never sets it: bits are
only OR'd from valueMissing (1), customError (0x80), tooShort (0x200),
slot 400 (2), slot 399 (4) and slot 401's mask. Slot 401 is
`ValidateNumericConstraints`, so the last open carrier is that mask; all other
paths are excluded with evidence.

No code changed this turn (the port already leaves `too_long` unset), so no
build ran; `PKGBUILD` stays at 154.

## 164. The validity bit layout and `tooLong`

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CInput::ValidateNumericConstraints` (`0x1800D2900`):
`work/edgehtml.numconstraints.pseudocode.txt`.

It sets only `0x10` (range underflow), `0x20` (range overflow), `0x40`
(step mismatch) and `0x100` (bad input) in the error WORD.

Combined with §162/§163, every writer of the WORD is now accounted for:

| Bit | Reason | Set by |
|---|---|---|
| `0x1` | valueMissing | `DoValidation` |
| `0x2` | typeMismatch | `DoValidation` from slot 400 (`ValidateTypeConstraint`) |
| `0x4` | patternMismatch | `DoValidation` from slot 399 (`ValidatePatternConstraint`) |
| `0x8` | tooLong | **no producer** |
| `0x10` | rangeUnderflow | slot 401 (`ValidateNumericConstraints`) |
| `0x20` | rangeOverflow | slot 401 |
| `0x40` | stepMismatch | slot 401 |
| `0x80` | customError | `DoValidation` |
| `0x100` | badInput | slot 401 |
| `0x200` | tooShort | `DoValidation` |

The `validity.tooLong` getter tests `0x8`, but nothing in the recovered
validation path sets it, so in this build `tooLong` is never true for these
controls. The port therefore keeps `too_long` unset.

Ported: the bit constants and `ValidityState::error_bits()` in
`dom.h`/`dom.cpp`; the `validityBits` host operation in `page_script.cpp`;
the individual `validity.*` getters in `page_bindings.inc`.

Tests: each reason check now also asserts its exact bit, the barred and valid
controls have 0 bits, and the page-script fixture asserts
`tooShort|tooLong|valueMissing|valid` = `true|false|true|false`.

## 165. The validation capability mask and the input type enum

Investigation only - no code changed, no build (see the end).

`CInput::GetSupportedValidationContraints` (`0x18026FB20`, CSite vtable slot
405; saved dump `work/edgehtml.validationhelpers.pseudocode.txt`) returns a
capability mask derived from the input type field
(`(dword[91] & 0x1F0) >> 4`):

* `0x20..0x30` -> `1`; `0x60`/`0xC0` -> `0x20D`; `0x70` -> `1`;
* `0xF0` -> `0x71` (number/range, the same value `ValidateNumericConstraints`
  branches on);
* `0x100..0x110` -> `2`; `0x120` -> `0x100`; `0x140..0x190` -> `0x71`.

`CSite::ValidatePatternHelper` (`0x180085728`) and
`CSite::EnsurePatternRegex` (`0x1808C5454`) show the pattern is compiled once
by the script engine and cached in the validation data, then tested through a
RegExp-like call - consistent with the port's anchored `^(?:pattern)$`
approximation, which stays because the regex engine is the JS engine.

Unresolved: the mapping from `htmlInput` enum values to type names. One
bounded IDA session on `CInput::SetAAtype` (`0x180BC54A4`) showed it is only an
attribute wrapper (`CAttrArray::SetSimple` on DISPID 2000), and the .rdata
type-name run at `0x18154D1B8` is element-tag indexed (`htmlarea`, `textarea`,
`select-one`, ...), not the input enum. Without that mapping the port keeps its
documented text-like type lists, so `too_short` may be broader than Edge's
`type == 3` condition in `DoValidation` (§162).

No code changed this turn, so no build ran; `PKGBUILD` stays at 155.

## 166. `CInput::GetAAtype` and the type-name table

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CInput::GetAAtype` (`0x1800842F4`, `work/edgehtml.getaatype.pseudocode.txt`):
it returns the stored enum from the `type` attribute (DISPID 2000), and
**defaults to 12 when the attribute is absent** - so 12 is the text/default
`htmlInput` value.

A zero-IDA scan of `.rdata` found a table of type-name pointers at
`0x181165980`, with entries `{name, flags, id}`:
`button` 1, `checkbox` 2, `file` 3, `hidden` 4, `image` 5, `password` 6,
`radio` 7, `reset` 8, `select-one` 9, `select-multiple` 10, `submit` 11,
`text` 12, `textarea` 13, `htmlarea` 14, `range` 15, followed by `url`,
`email`, `number`, `search`, `date`, `month`, `week`, `time`,
`datetime-local`, `color`.

The ids are sequential, so this is the element tag-name table, not the
`htmlInput` enum: `text` 12 coincides with `GetAAtype`'s default, but `file`
would be 3 - and `DoValidation`'s tooShort guard is `type == 3`, which
would then apply minlength to file inputs only. That is implausible, so the
alignment is not assumed.

Unresolved: the `htmlInput` enum values. No code changed; `PKGBUILD` stays at
155.

## 167. `validity.valid` follows `CSite::IsValueValid`

No new DLL claim or IDA session: this uses §162's dump of
`CSite::IsValueValid` (`0x180086B20`):

```c
if (slot404(this) != 0 || a2 == 0) {          // candidate, or forced check
  CSite::GetValidationResult(this, &word, true);
  if (word != 0) return false;
}
return true;
```

A barred control (not a validation candidate) skips the check and is
therefore valid - unlike `:valid`/`:invalid`, which `MatchValidOrInvalidSelector`
(`0x1808C6090`) returns false for on both sides of a barred control.

Previously the page binding computed `validity.valid` from `:invalid`, so a
disabled required input reported `valid: false`. Now:

* `ValidityState::is_value_valid()` (`barred || valid()`) in `dom.h`;
* the `isValueValid` host operation in `page_script.cpp`;
* `validity.valid` in `page_bindings.inc` uses it.

Tests: a barred control is valid while `:valid` still does not match it, an
invalid required control is not valid, and the page-script fixture checks
`validity.valid` for a disabled required input (`true`).

Ported: `is_value_valid` in `dom.h`, `isValueValid` in `page_script.cpp`,
the binding in `page_bindings.inc`.

## 168. The `htmlInput` enum and the validation capability mask

No new IDA session this turn: the enum anchor was found in the DLL directly
and verified against §166's `GetAAtype` dump.

`s_propdescCInputtype` (`0x181190AA0`) has `PROPERTYDESC::HandleEnumProperty`
at `+0`, the default value `12` at `+0x18`, DISPID 2000, and at `+0x48` the
enum table at `0x181165980`. Its entries are `{name, flags, id}`:

`button` 1, `checkbox` 2, `file` 3, `hidden` 4, `image` 5, `password` 6,
`radio` 7, `reset` 8, `select-one` 9, `select-multiple` 10, `submit` 11,
`text` 12, `textarea` 13, `htmlarea` 14, `range` 15, `url` 16, `email` 17,
`number` 18, `tel` 19, `search` 20, `date` 21, `month` 22, `week` 23,
`time` 24, `datetime-local` 25, `color` 26 (`_Last` = 26).

`text` = 12 matches `GetAAtype`'s default (§166), which anchors the table to
the `htmlInput` enum rather than to the tag table (the tag table is a
different run with its own ids).

Ported: the `kInputType*` constants, `input_type_id` and
`supported_validation_constraints` in `dom.h`/`dom.cpp`, from
`CInput::GetSupportedValidationContraints` (`0x18026FB20`):

| Type ids | Mask |
|---|---|
| checkbox, file, radio (2, 3, 7) | `0x1` |
| password, tel, text, search, date, month, week, time, datetime-local (6, 12, 19, 20, 21..25) | `0x20D` |
| url, email (16, 17) | `0x20F` |
| number (18) | `0x171` |
| range (15) | `0x71` |
| hidden, button and the rest | `0` |

The pattern gate in `css_parser.cpp` now uses mask bit `0x4` instead of a
hand-written type list (an absent type is the default text id 12), which is
the same set but expressed as the DLL does it.

Tests: every name-to-id pair used, case-insensitive lookup, unknown names 0,
the mask for each class of type, and the pattern-gate bit.

Open: the `tooShort` gate (`0x200`) is set for the `0x20D` and `0x20F` groups,
which includes the date/time types that the port's minlength list omits;
aligning it is a separate change.

## 169. Aligning the tooShort gate with the capability mask

No new DLL claim or IDA session: this closes §168's open item using the mask
from `CInput::GetSupportedValidationContraints` (`0x18026FB20`) and the enum
table at `0x181165980`.

`cs_parser.cpp`'s minlength check now requires the control's mask to have bit
`0x200`, exactly as `CSite::DoValidation` (`0x180086D18`) does:

* textarea keeps its own branch (tag 113);
* input elements use `supported_validation_constraints(type_id) & 0x200`, with
  an absent type mapped to the default text id 12.

The practical difference: date/time types now participate in too-short
(their mask is `0x20D`), while checkbox/file/radio (`0x1`), number
(`0x171`) and range (`0x71`) do not.

Tests: a date input with `minlength=20` and a 10-character value reports
`too_short`, while a checked checkbox with the same minlength has no bits.

The `type_id` is now computed once and shared with the pattern gate.

## 170. `CInput::GetValueForValidation` confirmed

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CInput::GetValueForValidation` (`0x180085F00`):
`work/edgehtml.getvalue.pseudocode.txt`.

Recovered:

* checkbox (type bits `0x20`): the value is `Checked` when the checked flag
  (`dword[91] & 0x8000`) is set;
* radio (`0x70`): a named radio traverses its same-name group
  (`TraverseGroup` + `GetCheckedInput`) and reports `Checked` when any member
  is checked; an unnamed one uses its own flag;
* every other type returns `GetValueHelper(this, a2, 1, 1, ...)` - the value
  attribute, textarea text, etc.

This is exactly what `css_parser.cpp`'s value computation already does
(checkbox/radio branch, textarea text, otherwise the `value` attribute), so no
code changed and no build ran; `PKGBUILD` stays at 158. The dump is kept as
the evidence for the existing port.

## 171. Validation before form submission

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CFormElement::DoSubmit` (`0x1801AB474`) and `CFormElement::submit`
(`0x180E78150`): `work/edgehtml.dosubmit.pseudocode.txt`.

The submission guard in `DoSubmit` is:

```c
if (a2 == nullptr || CFormElement::GetFormNoValidate(this, a2) ||
    (ValidateSubmittableControls(this, true, &all_valid) == 0 && all_valid)) {
  ... proceed with the submission ...
}
```

So a user-initiated submit (a2 = the submitter) is canceled when a control
fails validation, unless the form has `novalidate` or the submitter has
`formnovalidate`.

Ported:

* `form_validation_passes(document, form, submitter)` in `form.h`/`form.cpp`:
  no submitter is always allowed; `novalidate`/`formnovalidate` bypass;
  otherwise every `input`/`select`/`textarea` owned by the form is checked
  with `validity_state(...).is_value_valid()` (a barred control is valid,
  §167).
* `browser_tab.cpp` calls it on a clicked submit control and cancels the
  navigation when it fails.

Tests: a required empty input blocks the submit; `novalidate`,
`formnovalidate`, a disabled required control and a filled required control
all pass; a null submitter passes.

Not ported: focusing or reporting the first invalid control, and the rest of
the `DoSubmit` pipeline (post data, target, CSP checks), which needs further
sessions.

## 172. The `onsubmit` gate

No new IDA session: this reads the §171 dump of
`CFormElement::DoSubmit` (`0x1801AB474`,
`work/edgehtml.dosubmit.pseudocode.txt`), line 134:

```c
if (a3 == 0 || (unsigned int)CElement::Fire_onsubmit((CElement *)this) != 0)
  ... proceed with EnsureSubmitData / GetActionUri / CSP / post data ...
```

`a3` distinguishes a script-initiated `form.submit()` (which does not fire the
event) from a user submit; a canceled `submit` event aborts the submission.
It runs after the validation guard of §171.

Ported:

* `PageScript::dispatch_submit(form)` in `page_script.h`/`page_script.cpp`
  (same shape as `dispatch_click`), backed by `__msedgePage.submit(id)` in
  `page_bindings.inc`;
* `browser_tab.cpp` fires it for a clicked submit control after validation
  and cancels the navigation when `preventDefault()` was called.

Tests: an inline `onsubmit='return false'` cancels, `return true` does not, and
an `addEventListener('submit', e => e.preventDefault())` cancels.

Not ported from the same region: `GetActionUri`/`ExpandUri` details, the
`form-action` CSP check (`CheckPolicyOnMarkupContext`, directive `0x4000`),
`CPostData` accumulation and `CDwnPost`.

## 173. `form-action` CSP check

No new IDA session: this reads the §171 dump of `CFormElement::DoSubmit`
(`0x1801AB474`, `work/edgehtml.dosubmit.pseudocode.txt`), which checks the
expanded action URI with `CMarkup::CheckPolicyOnMarkupContext(...,
(CSPDirectiveType)0x4000, ppCombinedUri, ...)` before building the post data.

Ported:

* `CspResource::FormAction` in `csp.h`; in `csp.cpp` it looks up
  `form-action` and, per CSP3, has no `default-src` fallback (an absent
  directive allows the submission).
* `BrowserOptions::csp` (`browser_tab.h`) carries the document policy.
* `browser_tab.cpp` checks `csp->allows(CspResource::FormAction,
  submission.url)` after the submission is built and before navigating,
  reporting `Blocked by Content Security Policy: form-action` as the error.

Tests: `form-action 'self' https://pay.test` allows same-origin and
`pay.test` URLs and blocks another origin; a policy with only
`default-src 'none'` still allows form actions. A click-through test drives
`BrowserTab` with `form-action 'none'`: clicking the submit button issues no
network request, keeps the URL, and sets
`Blocked by Content Security Policy: form-action`.

## 174. `CFormElement::GetActionUri` and `GetFormNoValidate`

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CFormElement::GetActionUri` (`0x1801ABDF4`) and
`CFormElement::GetFormNoValidate` (`0x180E769C0`):
`work/edgehtml.actionuri.pseudocode.txt`.

Recovered:

* `GetActionUri` starts from the form's `action`, lets an input (tag 61) or
  button (tag 20) submitter override it with `formaction` when
  `ControlSupportsFormAttributes` says so, and if the result is non-empty
  calls `CreateUri(action, 0x3002B81, ...)`; an empty/absent action falls
  back to the markup's own URI (`CMarkup::GetUri`).
* The `0x3002B81` flags differ from the URL type constraint's `0x3002B80` by
  the lowest bit, consistent with the action being allowed to stay relative
  until `CMarkup::ExpandUri` resolves it (an inference, not a named flag).
* `GetFormNoValidate` is true when `novalidate` is VARIANT_TRUE or the
  submitter has `formnovalidate`.

This matches what the port already does in `build_form_submission`
(submitter `formaction` override, action resolved against the document URL)
and `form_validation_passes` (§171), so no code changed and no build ran;
`PKGBUILD` stays at 161. The saved dump is the evidence for the existing port.

## 175. `CTemplatePrinter::DecimalWCHARToFixed`

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CTemplatePrinter::DecimalWCHARToFixed` (`0x180B0276C`):
`work/edgehtml.decimalfixed.pseudocode.txt`.

Recovered rule: skip leading spaces (`0x20` only), accumulate decimal digits
into a 32-bit int (wrapping, no overflow check), and if a `.` is followed by
more text, consume up to five fraction digits; pad the result with zeros to
exactly five fraction digits unless five were already consumed. Trailing
non-digits are ignored, and a sign is not accepted (`-5` parses as 0).

Ported: `decimal_wchar_to_fixed` in `dom.h`/`dom.cpp` (using `uint32_t`
internally so the wrap is deterministic), with the fixed-point scale of
1/100000.

Tests: `12` -> 1200000, `12.5` -> 1250000, `  7.25` -> 725000, `.5` -> 50000,
`12.` -> 1200000, `1.234567` -> 123456 (five digits consumed, rest ignored),
`5x` -> 500000, `abc`/`-5`/empty/spaces -> 0.

This is a print-pipeline helper only; the printing path itself
(`CTemplatePrinter::PrintPage` and its GDI/DEVMODE dependencies) remains
unported.

## 176. The type-constraint gate

No new IDA session: uses §168's capability mask and §162's `DoValidation`
dump. `DoValidation` runs `ValidateTypeConstraint` (slot 400) only when
`(v5 & 2) != 0`, and only `url` (16) and `email` (17) have bit `0x2` in their
mask (`0x20F`).

The url and email checks in `css_parser.cpp` are now one block gated by
`supported_validation_constraints(type_id) & 0x2`, dispatching internally on
the type - the same shape as the DLL. Behavior is unchanged for url/email;
a `text` input with a URL-looking value is not type-checked.

Tests: a `type=text` input with `value='abc'` stays valid with no
`type_mismatch`, alongside the existing url/email cases.

## 177. The required (value-missing) gate

No new IDA session: uses §168's capability mask and §162's `DoValidation`
dump. `DoValidation` sets bit `0x1` only when `(v5 & 1) != 0`, the
`required` attribute is VARIANT_TRUE and the value is empty.

The input value-missing check in `css_parser.cpp` is now gated by
`supported_validation_constraints(type_id) & 0x1` (select/textarea keep the
unconditional check, since the mask is `CInput`'s). Text-like, checkbox,
file, radio, number, range and url/email types have the bit; `hidden`,
`button`, `reset`, `submit` and `image` do not.

That corrects two earlier expectations: `<input type=submit required>` and
`<input type=image required>` are candidates with a zero mask, so they are
valid and `:invalid` does not match them (the tests now assert `:valid`).
`<input type=button|hidden|reset required>` stay barred (neither matches).

Tests: the text required control still reports `value_missing`, a barred
disabled control does not, and the submit/image expectations are updated.

## 178. `CInput::GetValueHelper` dispatch

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped the three
`CInput::GetValueHelper` overloads (`0x180085F98`, `0x180085FDC`,
`0x1800861AC`): `work/edgehtml.getvaluehelper.pseudocode.txt`.

The `(CStr*, int, int, int)` overload dispatches on the `htmlInput` enum
(`(dword[91] >> 4) & 0x1F`) and writes the validation value:

* `text` 12, `password` 6, `file` 3, `hidden` 4, `submit` 11, `reset` 8,
  `url` 16, `email` 17, `number` 18, `search` 20 and the date/time types
  21..25 go through the normal value path;
* `checkbox` 2 and `radio` 7 report `on` unless a value is stored or the
  type is scripted;
* `range` 15 reads a stored range value;
* `color` 26 reads another stored value;
* `email` is post-processed by `SanitizeEmailValue(value, multiple)`;
* `number` is normalized by `IsEmptyOrIsValidNumber`.

So the remaining normalization rules live in two callees,
`CInput::SanitizeEmailValue` and `CInput::IsEmptyOrIsValidNumber`, which have
not been dumped yet. The port already strips whitespace around comma-separated
email parts and parses numbers with `strtod`; it does not reproduce their
exact normalization. No code changed and no build ran; `PKGBUILD` stays 165.

## 179. `CInput::IsValidNumber`

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CInput::IsEmptyOrIsValidNumber` (`0x1800D30B0`), `CInput::IsValidNumber`
(`0x1800D30E8`) and `CInput::SanitizeEmailValue` (`0x1802DD94C`):
`work/edgehtml.numemail.pseudocode.txt`.

`IsValidNumber(text, strict, normalized, value)`:

* an empty string is invalid (the empty case is handled by
  `IsEmptyOrIsValidNumber`);
* in non-strict mode a leading space is rejected; strict mode skips leading
  spaces (`IsCharSpaceW`);
* `wcstod` must consume at least one character and the result must be finite
  (`_HUGE` is rejected);
* strict mode skips trailing spaces before requiring the end of the string;
  non-strict mode requires the number to end the string;
* `normalized` receives the number text trimmed of surrounding spaces when any
  were present.

Ported: `is_valid_number` in `dom.h`/`dom.cpp` (HTML whitespace approximates
`IsCharSpaceW`), and the numeric-constraint code in `css_parser.cpp` now uses
it instead of a `strtod` + end-of-string lambda. The practical difference:
`type=number value=' 12 '` is accepted (and `12x` still is not).

Tests: `12`, ` 12 ` (normalized `12`), `1e3`, `  7.5  ` (normalized `7.5`),
rejection of `12x`, `x12`, empty and infinite `1e999`, and the non-strict
rejection of a trailing space.

`SanitizeEmailValue` was dumped too; its whitespace/comma cleanup is not
ported yet.

## 180. `CInput::SanitizeEmailValue`

No new IDA session: this reads the §179 dump
(`work/edgehtml.numemail.pseudocode.txt`).

Recovered rule (`0x1802DD94C`): walk the value; whitespace runs are held back
and written only between two kept characters, preserving the run length; with
`multiple` a run is also dropped next to a comma (before it, and after it
because the comma resets the "previous kept" flag). Leading and trailing
whitespace therefore disappear.

Ported: `sanitize_email_value(u16string&, bool multiple)` in
`dom.h`/`dom.cpp`, used by the email type constraint in `css_parser.cpp`
before splitting on commas (the DLL also runs `StripWhiteSpace` on each part,
which the port keeps).

Tests: `" a@b , c@d "` -> `a@b,c@d` (multiple), `" a@b  c "` -> `a@b  c`
(single, run preserved), `"a , b"` -> `a , b` (single), `"a \t, b"` ->
`a,b` (multiple), and an all-space value -> empty.

## 181. Min/max/step attribute parsing

No new IDA session: reads the §179-era dump
`work/edgehtml.validationhelpers.pseudocode.txt` for
`CInput::GetMinimumHelper` (`0x1800D2E5C`), `GetMaximumHelper`
(`0x1800D2EF4`) and `GetStepHelper` (`0x1800D2FA0`).

The value itself is parsed strictly (`IsValidNumber(value, true)` from
`ValidateNumericConstraints`), but the three attributes are parsed
non-strictly (`IsValidNumber(attr, false)`): a leading or trailing space makes
the attribute invalid and it is ignored. Range defaults are min `0`, max
`100`; `step=any` (case-insensitive) disables the step check, and a step is
used only when it parses and is positive.

Ported: `css_parser.cpp` now uses a non-strict `parse_attribute_number` for
`min`, `max` and `step`.

Tests: `type=number min=' 5' value=3` and `type=number step='2 ' value=3` are
valid (the padded attributes are ignored), while the existing min/max/step
cases still fail as before.

## 182. The validation-candidate rules

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped the three
`IsValidationCandidate` overrides: `work/edgehtml.candidate.pseudocode.txt`.

* `CInput::IsValidationCandidate` (`0x1802611D0`): false when the type is
  button (1), reset (8) or hidden (4), when disabled, or when bit 2 of byte
  `+368` is set (that flag's meaning is not recovered).
* `CButton::IsValidationCandidate` (`0x180BEBBc0`): false when the button
  type is button or reset, or when disabled.
* `CSite::IsValidationCandidate` (`0x18031CFC0`): true for select or textarea
  (tags 101/113) when not disabled.

Ported: the input branch now uses the `htmlInput` enum for the three excluded
types, and a new `button` branch admits `<button>` elements unless their type
is button/reset or they are disabled (default type is submit). Select and
textarea were already correct.

Tests: a plain `<button>` matches `:valid`, while `type=button` and
`type=reset` buttons match neither `:valid` nor `:invalid`.

Recorded limit: the `+368` bit is not modeled, so a control with it set would
be treated as a candidate by the port but not by Edge.

## 183. The read-only candidate flag

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CInput::IsReadOnly` (`0x1801305E4`): `work/edgehtml.isreadonly.pseudocode.txt`.

```c
if (CInput::IsReadOnlyEligible(this)) return (*((_BYTE *)this + 368) & 2) != 0;
return false;
```

This identifies the `+368` bit 2 left open in §182: it is the read-only flag.
`CInput::IsValidationCandidate` requires it to be clear, i.e. a read-only
input is barred from constraint validation. The zero-IDA byte scan of
`edgehtml.dll` corroborates it: the same `test byte ptr [reg+0x170], 2` appears
in `IsReadOnly`, `IsSpellCheckable`, `OnTextChange` and other editability
checks, and `Init2`/`PrivateInit2` clear it.

Ported: the input candidate test now also requires the absence of the
`readonly` attribute. The button and select/textarea rules are unchanged,
since their DLL overrides do not test the flag.

Tests: `<input readonly required>` matches neither `:valid` nor `:invalid`
and reports `barred`.

## 184. Read-only eligibility

No new IDA session: `work/edgehtml.readonlyeligible.pseudocode.txt` (§183's
session) shows `IsReadOnlyEligible = IsTextAndNotHiddenInternal(type) ||
IsDateTimeControl(this)`, and two objdump windows of `edgehtml.dll` resolve
both:

* `IsTextAndNotHiddenInternal` (`0x1800897D0`): `type <= 20 && ((0x1F1040 >>
  type) & 1)` - types 6, 12, 16, 17, 18, 19, 20 (`password`, `text`, `url`,
  `email`, `number`, `tel`, `search`);
* `IsDateTimeControl` (`0x180089410`): type bits in `0x150..0x190` - ids
  21..25 (`date`, `month`, `week`, `time`, `datetime-local`).

Ported: the candidate test applies the read-only exclusion only to those
types. A `<input type=checkbox readonly required>` therefore stays a
candidate and is invalid when empty.

Tests: as above, `v15` (text) is barred while `v16` (checkbox) matches
`:invalid`.

## 185. Print margin storage

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CTemplatePrinter::ensurePrintDialogDefaults` (`0x180B07AE0`) and the four
margin getters (`0x180B08150..0x180B08210`):
`work/edgehtml.printmargin.pseudocode.txt`.

Recovered:

* the margins live in four dwords at `+5256..+5268` (left 1314, top 1315,
  right 1316, bottom 1317 word indices);
* each getter returns `stored / 1000` (truncating integer division), and
  `E_INVALIDARG` (`0x80070057`) when the out pointer is null;
* `ensurePrintDialogDefaults` returns `E_POINTER` for a null argument,
  writes `-1` when the dialog settings already exist, and otherwise calls
  `GetPrintDialogSettings` - the Windows print dialog, which is not portable.

The stored unit is the 1/1000-inch convention shared with DEVMODE margins
(an inference from the 1000 divisor and the print context, not a named
constant in the dump).

Ported: `print_margin_inches` in `dom.h`/`dom.cpp`, next to the
`DecimalWCHARToFixed` helper (§175).

Tests: 2540 -> 2, 1000 -> 1, 999 -> 0, 0 -> 0, -1500 -> -1 (truncation toward
zero).

## 186. More CTemplatePrinter getters

Zero-IDA: four `objdump` windows over `edgehtml.dll` at `0x180B08370`
(`get_orientation`), `0x180B083F0` (`get_pageHeight`), `0x180B08450`
(`get_pageWidth`) and `0x180B08490` (`get_resolution`), plus the neighbouring
`get_pageFrom` (`0x180B083D0`) and `get_pageTo` (`0x180B08430`).

Recovered layout (dwords unless noted): `+0x1480` page width, `+0x1484` page
height, `+0x1488..+0x1494` left/top/right/bottom margins (§185), `+0x149A` and
`+0x149C` (words) the page-from/page-to values.

* `get_pageHeight`/`get_pageWidth` return `stored / 10` (magic
  `0x66666667`, `sar 2`, sign fix = truncating signed division).
* `get_orientation` returns the BSTR `"landscape"` (`0x1815631D0`) when the
  width dword is greater than the height dword, else `"portrait"`
  (`0x1815631B8`); the strings were read from `.rdata` directly.
* `get_resolution` returns the signed minimum of `+0x1490` and `+0x1494`.
* `get_pageFrom`/`get_pageTo` copy the 16-bit fields; every getter returns
  `E_POINTER` (`0x80004003`) for a null out-parameter. (Correction to §185:
  the margin getters return `E_POINTER`, not `E_INVALIDARG`; the constant was
  misread.)

Ported: `print_page_extent`, `print_is_landscape` and `print_resolution` in
`dom.h`/`dom.cpp`.

Tests: 11000 -> 1100, 999 -> 99, -15 -> -1, -5 -> 0; orientation truth table;
resolution minima including a negative pair.

Open item: `get_resolution` reads the same dwords as `marginRight`/
`marginBottom`, which is semantically surprising. The arithmetic is ported
exactly, but whether these members are reused or the getters see different
interface subobjects is not resolved.

## 187. Pattern validation and SupportMultiple

No new IDA session. `work/edgehtml.constraints.pseudocode.txt` holds
`CSite::ValidatePatternHelper` (`0x180085728`) and
`work/edgehtml.validationhelpers.pseudocode.txt` holds
`CInput::ValidatePatternConstraint` (`0x180085E40`); a zero-IDA objdump window
resolves `CInput::SupportMultiple` (`0x180085704`).

Recovered:
* `SupportMultiple` is true only for type bits `0x110` or `0x30`, i.e. email
  (17) and file (3).
* `ValidatePatternConstraint` sets valid = true, returns immediately for a
  null or empty value, and for a multiple-capable control with the `multiple`
  attribute splits on `,`, whitespace-strips each token, skips empty tokens
  and stops at the first failing token. Otherwise the whole value is checked.
* `ValidatePatternHelper` treats a missing or empty pattern as valid, and
  performs the match through the script engine's RegExp; a pattern that fails
  to compile leaves the value valid.

Ported: the token branch now tests the exact `SupportMultiple` predicate
(email or file) plus attribute presence instead of the email-only
approximation. File inputs are still excluded later by the pattern capability
mask, so observable behavior is unchanged, but the code now states the DLL
rule.

Recorded limit (unchanged): the RegExp engine is approximated with
`std::regex` ECMAScript; anchoring `^(?:...)$` follows the HTML rule, which is
an inference since `EnsurePatternRegex` has not been dumped.

## 188. EnsurePatternRegex and StripWhiteSpace

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CCharPreprocess::StripWhiteSpace` (`0x180BC66E4`) and the two
`StringStripWhitespace` helpers: `work/edgehtml.stripws.pseudocode.txt`.
`EnsurePatternRegex` (`0x1808C5454`) came from the existing
`work/edgehtml.pattern_regex.pseudocode.txt`.

EnsurePatternRegex:
* compiles the pattern **as-is with flags 0** through the script engine
  (`vtable+528`) and caches the result in the site's validation data;
* a missing script engine leaves the pattern uncompiled and the value valid;
* on success it adds a reference to the cached regex.

The match itself is a dispatch through the engine object's vtable slot
`0x218` with `(regex, context, string, 1, &count)`, and the value is accepted
when `count == 1`. The vtable target is not statically resolvable (the call
goes through a `jmp *%rax` guard stub), so whether that call anchors the match
is **not resolved**. The port's `^(?:...)$` follows the HTML rule and remains
an inference. Compile failure leaving the value valid is ported.

StripWhiteSpace:
* allocates `max(64, length + 1)` WCHARs (reusing the caller buffer), scans
  `IsCharSpaceW` from both ends and copies the remaining range, NUL-terminated;
* `IsCharSpaceW` is imported from
  `api-ms-win-core-shlwapi-legacy-l1-1-0.dll` (objdump: `iswspace` at
  `0x18106BD28` jumps through that IAT slot), i.e. CRT `isspace` in the C
  locale: `0x09..0x0D` and `0x20` - including the vertical tab, unlike
  HTML/CSS whitespace.

Ported: `strip_char_space_w` in `dom.h`/`dom.cpp`, now used for the
`multiple` pattern tokens (previously the CSS whitespace set, which omitted
`0x0B`).

Tests: vertical-tab trimming, mixed whitespace, all-whitespace and empty
strings, and NBSP left intact.

Also resolved with zero IDA: the `get_orientation` string call (§186) is
`OLEAUT32!SysAllocString` (ordinal 2), confirming that getter returns a BSTR.

## 189. InputDateTimeState::ValidateNumericConstraints

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`InputDateTimeState::ValidateNumericConstraints` (`0x1800D32CC`):
`work/edgehtml.datetime.pseudocode.txt`. Zero-IDA objdump windows resolved
`_GetMinimumForStep` (`0x180BE2414`), `_GetMaximumForStep` (`0x180BE2318`)
and `_GetStepBase` (`0x180BE3884`).

Recovered:
* the function clears the caller's bit mask and only runs when the state flag
  at `+0x14`... (observed `+20` byte) is set and `_GetValueInternal` succeeds
  and a vtable `+96` conversion returns non-zero;
* value < min -> bit `0x10` (rangeUnderflow), value > max -> bit `0x20`
  (rangeOverflow), and when the allowed step is non-zero,
  `(step_base - value) % step != 0` -> bit `0x40` (stepMismatch);
* the values are Windows `DateTime` FILETIME ticks (100 ns). `_GetStepBase`
  prefers the minimum, then the current value when present, and otherwise
  uses `0x19DB1DED53E8000` = 116444736000000000 ticks, the 1601->1970 epoch
  offset, i.e. the Unix epoch.

Ported: `datetime_numeric_error_bits` in `dom.h`/`dom.cpp` (integer modulo
truncates toward zero exactly like the DLL's `idiv`).

Tests: underflow, overflow, both at once, inclusive bounds, step mismatch with
positive/negative bases, step 0 disabled, and FILETIME-scale day alignment.

Recorded limits: how the min/max/step CSS values are fetched through the COM
value interface (`vtable+96/0x60`, `_GetAllowedStep`'s `vtable+0x18` scaling)
is not reconstructed, and MSEdge+ has no date/time value model yet, so the
helper is not wired into `validity_state`.

## 190. InputDateTimeState value plumbing

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`InputDateTimeState::SetValue` (`0x1800D1AB8`), `_GetValueInternal`
(`0x180BE392C`) and `GetValueAsNumber` (`0x180BE0EF4`):
`work/edgehtml.datetime2.pseudocode.txt`. A zero-IDA objdump window covered
`_GetStepAttribute` (`0x1800D1DD0`) and `_GetStepBase` (`0x180BE3884`).

Recovered:
* `SetValue` asks the interface at `this+8` (`vtable+8`) to parse the text into
  a `Windows::Foundation::DateTime`; on success it calls `_SetValueInternal`
  with the parsed value and the original string, otherwise
  `_SetInvalidValueInternal`.
* `_GetValueInternal` is just `_EnsureCalendar()->GetDateTime(&v)`; text
  parsing is delegated to a `Windows.Globalization.Calendar`-backed
  implementation.
* `GetValueAsNumber` returns NaN unless the state flag at `+20` is set,
  `_GetValueInternal` succeeds and the interface at `this+8`
  (`vtable+64`) converts the DateTime; otherwise it returns the tick count
  cast to double.
* `_GetStepBase` prefers min, then the current value, then the Unix epoch
  constant; the result is then normalized through the CSS value interface.
* The step attribute path feeds `IsValidNumber` (`0x1800D30E8`) and a
  clamp helper, with a `0.5` constant involved in a default computation; the
  surrounding CSS value machinery was not reconstructed.

Ported: `kDateTimeUnixEpochTicks` and `datetime_step_base` in
`dom.h`/`dom.cpp`, complementing `datetime_numeric_error_bits` (§189).

Tests: epoch constant value, min/value/epoch precedence, and day alignment.

Blocked / deferred: wiring date/time validation into `validity_state`
requires a full text parser and a replacement for the Windows Globalization
Calendar - a multi-turn effort, not one port. MSEdge+ has no date/time value
model yet, so the helpers remain unwired.

## 191. CDOMMutationEvent payload

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped the three
`CEventMgr::DispatchDOMAttrModified` overloads (`0x18107AE8C`, `0x18107AF50`,
`0x18107B04C`): `work/edgehtml.attrmod.pseudocode.txt`. Zero-IDA call-site
scans and objdump windows located their callers; the shipped classdesc
extraction supplied the member DISPIDs.

Recovered:
* Each overload allocates a `CDOMMutationEvent`, calls
  `CDOMEvent::initFromPropDesc` with `s_propdescCIE9EventListDOMAttrModified`,
  fills the payload and calls `CEventMgr::Dispatch(event, element, false, -1,
  nullptr, false)` synchronously, then releases.
* Payload fields: related node (attribute / `CNSAttr`), attribute name
  (falling back to `PROPERTYDESC+8` when the explicit name is null),
  attrChange, previous and new value, and a flag byte at `+216`.
* attrChange values from callers: `1` modification, `2` addition, `3`
  removal (`removeAttributeNodeInternal` passes 3; `NotifyAfterAttributeChange`
  computes 3 for old-only, 1 for old+new, and preserves 2 for new-only).
* `CDOMMutationEvent` shipped members: `relatedNode` 1226, `prevValue` 1227,
  `newValue` 1228, `attrName` 1229, `attrChange` 1230.

MSEdge+ already ports attrChange 1/2/3 with tests (§153 and the attribute
mutation tests), and exposes attrName, attrChange, prevValue, newValue and
namespaceURI to script.

Recorded limits: `relatedNode` is null because MSEdge+ has no Attr node
objects; the `+216` flag is not decoded; and CSSOM-driven style mutations
(which in Edge dispatch this event with the CSS property name) have no target
in MSEdge+ yet because its bindings expose no `style.setProperty`.

## 192. Minimal @page page box

No new IDA session: the `GetPageMarginFromRule` dump from §186's session
(`work/edgehtml.pagemargin.pseudocode.txt`) plus zero-IDA objdump windows over
the four `getPageMargin*Important` methods.

Recovered:
* `GetPageMarginFromRule` (`0x180B031A4`) clears the out VARIANT and the
  `short*` flag, QIs the page rule for `IHTMLStyleSheetPagePrivate`, calls its
  first method with `(propertyId, index, &variant, &short)` and copies the
  results on success.
* The internal property ids passed by the getters are consecutive:
  `0x800113AD` top (`0x180B07C80`), `0x800113AE` right (`0x180B07C20`),
  `0x800113AF` bottom (`0x180B07B60`), `0x800113B0` left (`0x180B07BC0`).
  Every getter passes index 0.

Ported in `css_parser.h`/`css_parser.cpp`:
* the four id constants and `PageMargin { value, important }`;
* `find_page_rule`: the first top-level `@page` block (Edge cascades every
  matching `@page`, including `:first/:left/:right` selectors - a limit);
* `page_margin_from_rule`: maps the id to a longhand, expands the `margin`
  shorthand (1-4 values) and applies the in-block cascade (`!important`
  wins, otherwise the later declaration wins).

Tests: two-value shorthand across all four ids, an `!important` longhand,
three-value shorthand, a later normal declaration losing to an earlier
`!important` one, an unknown property id, and a sheet without `@page`.

Limits: page selectors and multiple `@page` cascade are not modeled; the
returned value is raw declaration text (no CSS unit resolution), and the
`IHTMLStyleSheetPagePrivate` interface itself is not reconstructed.

## 193. Print margin setters

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped the four
`put_margin*` methods (`0x180B08AF0..0x180B08B80`):
`work/edgehtml.putmargin.pseudocode.txt`.

Recovered (identical in all four):
* a negative value returns `E_INVALIDARG` (`0x80070057`) without storing;
* otherwise the field is set to `1000 * value` - a plain 32-bit multiply with
  no overflow check, so it wraps for large inputs;
* the fields are the same dwords the getters divide by 1000 (§185), so the
  round trip is exact for representable values.

Ported: `print_margin_thousandths` in `dom.h`/`dom.cpp` (unsigned multiply
then cast, to reproduce the wrap without C++ signed-overflow UB).

Tests: 0/1/2 inches, negative rejection leaving the value untouched, round
trips through `print_margin_inches`, and the wrapped result for 2147484
inches.

Not ported: converting the `@page` margin text (§192) into these thousandths.
That requires the CSS value/length machinery (`CUnitValue`), which MSEdge+
has no parser for yet, so the page box stays raw text.

## 194. The shipped CSS unit table

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CUnitValue::FromString` (`0x180369E50`) and `CUnitValue::NumberFromString`
(`0x18036C520`): `work/edgehtml.unitvalue.pseudocode.txt`. The tables they
use were then read directly from `edgehtml.dll` (zero IDA).

Recovered:
* `CTypedValue::TypeNames` (`0x1812B1B50`) is an array of 24-byte records:
  UTF-16 unit name, `UNITVALUETYPE` id, a match length, a storage scale and
  flags. Names: `pt pc in cm mm em ex (zzz) px % * float vh vw vmin vmax ch
  rem fr rad deg grad turn ms s`. Scales: `1000` for pt/in/cm, `100` for
  pc/mm/em/ex/px/%/vh/vw/vmin/vmax/ch/rem/ms/s, `10000` for float/fr, `1`
  for the angle units.
* `SearchOptimizedTypeNames` (`0x1816DA190`) is an 18-entry permutation of
  those records used for fast unit matching.
* `FromString` accepts a value only when the first non-space character is a
  digit, `+`/`-`, `.` or `*`, and otherwise falls back to an enum lookup.
* `NumberFromString` accumulates digits with an exact 32-bit overflow check:
  keep while `v < 0x19999999` or `v == 0x19999999 && digit <= 5`, otherwise
  set the overflow flag and leave `v` unchanged (the result is later clamped
  to INT_MAX/INT_MIN by sign).

Ported: the unit table with `find_css_unit` (ASCII case-insensitive exact
match; the internal `zzz` sentinel is omitted) and `css_accumulate_digit` in
`css_parser.h`/`css_parser.cpp`.

Tests: representative type/scale lookups, case folding, the sentinel and
empty string rejected, and the saturation boundary (`4294967295` accepted,
the next digit overflowing without changing the value).

Limits: the physical conversion factors live in `CUnitInfo` (pixels per inch,
font metrics) and are not recovered, so `@page` margin text still cannot be
converted to inches/thousandths; the table only supplies unit identity and
storage scale.

## 195. CUnitValue::NumberFromString integer path

No new IDA session: this reads the dump saved in §194
(`work/edgehtml.unitvalue.pseudocode.txt`, `0x18036C520`).

Recovered from the pseudocode:
* the numeric text is first matched by `ParseValueAndType` against
  `SearchOptimizedTypeNames` (value + unit in one pass);
* the digit loop skips an `IsCharSpaceW` prefix, accepts one `-`/`+`, then
  accumulates digits; the accumulator sets a "saw digit" flag (bit 2), an
  overflow flag (bit 4) and a negative flag (bit 1);
* an alphabetic character immediately after the digits aborts the parse;
* without any digit the parse fails;
* the accumulated unsigned value is clamped by sign: negative accepts up to
  `0x80000000` (negating to `INT_MIN`) and otherwise yields `INT_MIN`;
  positive accepts up to `0x7FFFFFFF` and otherwise yields `INT_MAX`;
  overflow clamps the same way.

Ported: `css_parse_integer` in `css_parser.h`/`css_parser.cpp` (reusing
`css_accumulate_digit`, with a local `IsCharSpaceW` and C-locale `iswalpha`).

Tests: plain, leading-space and signed values, leading zeros, trailing space,
empty/sign-only/alpha text rejected, `12px` rejected, and the four clamp
boundaries (`2147483648`, `4294967295`, `4294967296` overflow,
`-2147483648`, `-2147483649`, `-4294967296` overflow).

Limits: the fractional-digit truncation/rounding path (the `TruncatedDigits`
logic near the end of the function) is not ported; unit matching
(`ParseValueAndType`) is only covered by the unit table itself (§194).

## 196. ParseValueAndType: value scan and unit matching

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`ParseValueAndType` (`0x18036CBB0`):
`work/edgehtml.parsevaluetype.pseudocode.txt`.

Recovered:
* a scan state machine (0 start, 1 after `.`, 2 after `e/E`, 3 exponent,
  4 after the value) that copies sign, digits and (optionally) the decimal
  point into the caller's buffer and records `has_digits`, `has_sign`,
  `digit_count`, `buffer_len`, `neg_exponent` and the exponent accumulator
  (a 32-bit multiply with no overflow check);
* after the value, the remainder is matched against the `TypeDesc` array in
  order (the caller passes `SearchOptimizedTypeNames`, 18 entries):
  case-insensitive compare with asymmetric folding (upper-case the *name*
  first, else the *text*), a name must fit the remainder, and in strict mode
  a longer remainder may only continue with a space when treatment
  flag `42 & 1` allows skipping spaces;
* on no match, `E_INVALIDARG` (`0x80070057`) only when treatment
  `41 & 4` or `42 & 2` is set, otherwise success with no unit type;
* `unit_type` (+44) is in/out - an unmatched unit leaves the incoming value.

Ported: `css_unit_search_order` (the recovered permutation
`px % pt pc in cm mm em ex * float vh vw vmin vmax ch rem fr`),
`CssParseTreatment` (raw flag bytes), `NumericValueParseContext` (field
offsets documented) and `parse_value_and_type` in
`css_parser.h`/`css_parser.cpp`, transliterated label-for-label from the
pseudocode.

Tests: `12px` and `12PX`, `.5em` with and without the dot, exponents `1e3`,
`1e-3`, `1e+3`, no-unit text, space-separated text (matching runs but finds
no unit), a bare `%` (unit without digits), strict trailing space (error
without flag `42&1`, match with it, non-strict match), a unit prefix
followed by a letter, `.` followed by a non-digit with flag `41&4` (error),
the in/out `unit_type`, and the buffer capacity limit.

Limits: the 16-bit index arithmetic of the DLL is not reproduced (inputs
over 65535 code units); treatment flag meanings beyond the bits tested are
not decoded; `SNumericValueParseContext` fields beyond the ones read/written
here are unknown.

## 197. SetLegacyShiftedAndMaskedValue and the full TypeNames table

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`SetFloatFromString` (`0x18048FFF0`) and `SetLegacyShiftedAndMaskedValue`
(`0x18053BAEC`): `work/edgehtml.setfloat.pseudocode.txt`.

Recovered:
* `SetLegacyShiftedAndMaskedValue(packed)`: `type = packed & 0xF` is stored in
  the object's unit byte (+4); `value = packed >> 4` (arithmetic). If the
  object holds a float (+5 == 1) the stored float is
  `value / TypeNames[type].float_scale`, or `0.0f` when that scale is 0;
  otherwise the int value is stored raw.
* `TypeNames[type].float_scale` lives at record offset 16, i.e.
  `qword_1812B1B60[3 * type]` - the same table as §194, indexed by type id.
* `SetFloatFromString` is a thin wrapper over three callees that are not
  recovered yet (`ConvertFloatNumber`, `ExponentShiftFloatNumber`,
  `IsLegalToHaveNoUnitType`), so it is not ported this round.

Ported (zero-IDA table read of all 32 records + the dumped function):
* `CssUnitInfo` gained `float_scale`; the table now holds all 32 records
  (index == type id), including the null record 0 ("null", scale 0), the
  internal `zzz` sentinel (scale 1), the unnamed records 13-15/23/28 and the
  empty-named record 29. `find_css_unit` skips unnamed records and the `zzz`
  sentinel (it is absent from `SearchOptimizedTypeNames`); `css_unit_by_type`
  indexes the table by id.
* `UnitValueStorage` (the 8-byte CUnitValue layout: value at +0, unit type at
  +4, float flag at +5) and `set_legacy_shifted_and_masked_value`.

Tests: integer and float storage for `0x25` (2 mm), float `0x33` (3 in),
type 0 (scale 0 gives 0.0f), type 8 (scale 1), a negative packed value
(`-156` -> value -10, type 4, -0.01f; raw -10 for integers), `css_unit_by_type`
bounds, and the record 0 name lookup.

Limits: `SetFloatFromString` waits on its three callees; the `packed >> 4`
arithmetic shift is implementation-defined in C++ (all supported compilers
shift arithmetically for signed int).

## 198. ExponentShiftFloatNumber and IsLegalToHaveNoUnitTypeSpecifier

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`SetFloatFromString` (`0x18048FFF0`), `IsLegalToHaveNoUnitTypeSpecifier`
(`0x1804900BC`), `ExponentShiftFloatNumber` (`0x180490100`) and
`ConvertFloatNumber` (`0x180490124`):
`work/edgehtml.setfloat2.pseudocode.txt`.

Recovered and ported:
* `ExponentShiftFloatNumber(value, shift, mode)`: mode != 0 divides by 10 up
  to `shift` times, stopping when the value reaches 0; mode == 0 multiplies by
  10 `shift` times (a negative shift does nothing). The decompiled constants
  are doubles, so the port computes in double and rounds back to float.
* `IsLegalToHaveNoUnitTypeSpecifier(treatment, ctx_ok, tiny)`:
  - starts as true; with treatment `41 & 4` set, a non-negative treatment
    byte, `ctx_ok == 0`, a non-tiny value and `41 & 0x19 == 0`, the result
    becomes `treatment[40] & 1`;
  - with treatment `42 & 4` set and a tiny value, the result is
    `ctx_ok ? result : false`;
  - otherwise the result stands.

Tests: multiply/divide shifts, zero shift, zero value, a negative shift,
`1.5f * 10`, `1.0f / 10`; and each branch of the legality check (flag-driven
downgrade, `ctx_ok`, tiny value, `41 & 0x19`, a negative signed treatment
byte, `42 & 4`).

Not ported (blocked, not guessed): `ConvertFloatNumber` calls
`GetFloatStringRepresentation` and `_wtof`, and `SetFloatFromString` calls
`ConvertFloatNumber`; neither callee is dumped yet, so the float-string
conversion and its wrapper stay unported. The Hex-Rays output of
`SetFloatFromString` also leaves `v13` (the unit byte) uninitialized - a
decompiler artifact that must be resolved from the assembly before porting.

## 199. GetFloatStringRepresentation, ConvertFloatNumber and SetFloatFromString

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`GetFloatStringRepresentation` (`0x180490178`):
`work/edgehtml.getfloatstr.pseudocode.txt`. The remaining callees were
resolved with zero-IDA `objdump` windows.

Recovered:
* `GetFloatStringRepresentation`: terminates the normalized buffer at
  `min(buffer_len, capacity - 1)`, skips leading '0's (stopping at the
  terminator, so an all-zero buffer yields a pointer to its last '0'), and
  reports the first non-zero character; always returns 0.
* `ConvertFloatNumber` (assembly at `0x180490124`): starts the result at
  `0.0f`, calls the above, and only when it succeeded and the bool is set
  converts the string with the CRT `_wtof`; the result is always stored.
* `SetFloatFromString` (assembly at `0x18048FFF0`): unit type 13 maps to 12;
  on success it requires a non-empty value or unit `*` (11), applies the
  exponent shift, computes `tiny = |value| < 0.0001f` (absolute value in
  double per the assembly) and requires `IsLegalToHaveNoUnitTypeSpecifier`
  (§198). It then stores the unit byte and the float. The Hex-Rays listing
  leaves the unit byte uninitialized - the assembly shows it is the mapped
  unit type.
* `CTypedValue::SetFloatValueHelper` (`0x18052E450`) stores the float directly
  when the object's float flag is set - the only way `SetFloatFromString` is
  reached (its caller checks that flag first).

Ported: `get_float_string_representation`, `convert_float_number` and
`set_float_from_string` in `css_parser.h`/`css_parser.cpp`. `_wtof` is
modeled with `strtod` over an ASCII copy of the buffer: the buffer can only
hold a sign, digits and '.', and both runtimes convert correctly rounded.

Tests: leading-zero skipping, `123`, capacity clamping, the all-zero buffer,
an empty buffer, unit storage, 13 -> 12, exponent shifting, `*` with an empty
value, an empty value with a normal unit rejected, and the treatment
`41 & 4` rejection with and without `40 & 1`.

Limits: `SetFloatValueHelper`'s integer branch (not reachable from this call
site) is not ported - it scales by the unit's float scale and rounds through
an unidentified helper (`0x1805C0C62`); the `_wtof` substitution assumes the
CRT and glibc agree on correct rounding.

## 200. ClampToRange and ClampFloatToRange

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`ClampFloatToRange` (`0x180803FB0`) and `ClampToRange` (`0x180804014`):
`work/edgehtml.clamp.pseudocode.txt`. The accessors they call were resolved
with zero-IDA `objdump` windows.

Recovered:
* `ClampToRange(limit)`: float storage routes to `ClampFloatToRange`;
  otherwise, when the limit is not `INT_MIN` (`0x80000000`), the stored int is
  raised to `limit >> 4` only when it is strictly smaller (`GetValueHelper`
  returns the raw int for int storage, assembly at `0x180508F80`).
* `ClampFloatToRange(limit)`: ignored for `INT_MIN`; the current value (NaN
  for unit type 0) scaled by the unit's float scale is compared with
  `(float)(limit >> 4)`, and when the limit is strictly larger the stored
  float becomes `limit_scaled / scale`. `GetFloatValueInternal` returns the
  raw float for float storage (assembly at `0x1803DBBB0`), and
  `SetFloatValueHelper` stores it directly (§199).

Ported: `clamp_to_range` and `clamp_float_to_range` in
`css_parser.h`/`css_parser.cpp`.

Tests: int raise, strict less-than boundary, negative packed limit, INT_MIN
ignored; float raise with a scale-1 unit, boundary equality, an exact
scale-100 case (`0.015625f * 100 == 1.5625f` -> `0.02f`), no lowering,
INT_MIN, and unit type 0 (NaN comparison) leaving the value untouched.

Limits: `GetValueHelper`/`GetFloatValueInternal`'s int-to-float conversion
paths are not ported (unreachable from these branches); a unit type outside
0..31 is guarded instead of reproducing the DLL's out-of-bounds table read.

## 201. CTypedValue::SetFloatValueHelper

No new IDA session: zero-IDA `objdump` windows over `0x18052E450`, the
12-byte helper it calls (`0x1805C0C62`, a thunk to the CRT `fmodf`) and the
comparison constant (`0x18154B09C` = `0.5f`).

Recovered:
* float storage: the value is stored as a float and nothing else happens;
* int storage: `scaled = v * TypeNames[unit].float_scale`;
  `t = cvttss2si(scaled)` (NaN and out-of-range give `INT_MIN`);
  `eax = t + 1`; then `comiss xmm0, 0.5f` + `cmovb` keep `t` when
  `fmodf(scaled, 1.0f) < 0.5f` or the fraction is unordered (NaN), and take
  `t + 1` otherwise. The `+ 1` wraps for `INT_MAX` (32-bit add).

Ported: `set_float_value_helper` in `css_parser.h`/`css_parser.cpp`, with a
`truncate_float_to_int32` helper mirroring `cvttss2si`. `set_float_from_string`
and `clamp_float_to_range` now call it, matching the DLL call sites.

Tests: float storage; exact scale-100 cases (`0.015625f` -> 2, `0.0125f` ->
1); exact half rounds up (`2.5f` -> 3) while `-2.5f` and `-2.7f` keep the
toward-zero truncation (-2); `3e9f` and NaN give `INT_MIN`.

Limits: none for this function - both branches are recovered. The
`cvttss2si` boundary is modeled as `[-2^31, 2^31)` on the float input, which
matches the ISA for every representable float.

## 202. GetTruncatedDigits

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`GetTruncatedDigits` (`0x180294EC4`):
`work/edgehtml.truncdigits.pseudocode.txt`.

Recovered:
* 0 when the text is empty or its first character is below `'5'` - no
  rounding is needed;
* otherwise `i` = the run of leading `'9'`s, increased by one when the
  character after the run is `'8'` and the next one is `'5'` or more (a carry
  from `8.5..8.9` behaves like one extra 9);
* the result is `i + 1` for `i <= 3`, else 5.

So the enum is "0 = no round, 1..4 = round with 0..3 guaranteed carries,
5 = 4+ carries" - which is why NumberFromString's thresholds require more
significant digits for small values and always round at 5.

Ported: `get_truncated_digits` in `css_parser.h`/`css_parser.cpp`.

Tests: empty, a first digit below 5, single digits 5/8/9, the `84` vs `85`
carry difference, runs of 9s (2/3/4/5), and `99984` vs `99985`.

Still open: wiring it into NumberFromString's rounding. That code counts
digits into a variable Hex-Rays shows holding the buffer length, so the
starting count must be settled from the assembly before porting - the
threshold policy itself is now fully known.

## 203. NumberFromString rounding tail

No new IDA session: zero-IDA `objdump` of `NumberFromString`
(`0x18036C520`, already saved as pseudocode in §194/§195).

Recovered:
* the digit counter used by the rounding thresholds is `%r15d`, which is
  zeroed at `0x18036C824` right before the rounding block - the Hex-Rays
  listing appeared to reuse the buffer-length variable, but that was a
  merged-variable artifact. The count is simply the decimal digit count of
  the (already signed) value, and only for a positive value;
* thresholds at `0x18036CAC1`: class 1 needs >= 7 digits, 2 >= 6, 3 >= 5,
  4 >= 4 (`0x18063CC14`), 5 always rounds, other classes never;
* the step (`0x18036CB4F`, cold `0x18063CC23`): increment unless the buffer
  starts with '-', saturating at `INT_MAX`/`INT_MIN`.

Ported: `css_round_truncated(value, truncated_digits, sign)` in
`css_parser.h`/`css_parser.cpp`, combined with `get_truncated_digits` (§202)
this is the complete rounding policy.

Tests: every threshold at its boundary, class 0, the always-round class
(including the `0 -> 1` quirk), the negative value having digit count 0, the
'+'/'-'/no-sign step directions, and both saturation limits.

Limits: this is the rounding decision as a helper; it is not yet wired into a
complete `NumberFromString` port (the surrounding buffer reconstruction and
treatment policy are only partly ported).

## 204. GetStringRepresentation

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`GetStringRepresentation` (`0x18030411C`):
`work/edgehtml.getstrrepr.pseudocode.txt`.

Recovered:
* a positive exponent (when `neg_exponent == 0` and there is room after the
  unit length) consumes trailing characters from the buffer and reduces
  `ctx.exponent` by the consumed amount;
* the end index is `unit_length + digit_count`, clamped to `capacity - 1`
  (a 16-bit index in the DLL), and the tail from there to `buffer_len` is
  classified with `GetTruncatedDigits` (§202) when it is in range;
* the buffer is terminated at that index, padded with `'0'` when the index is
  past the written length, leading zeros are skipped (stopping at the
  terminator, so an all-zero buffer points at its last `'0'`), and the first
  non-zero character is returned (null when empty).

Ported: `get_string_representation` in `css_parser.h`/`css_parser.cpp`.

Tests: plain termination and tail class 0, unit-length-adjusted truncation
(tail "5" -> 1), exponent consumption with the context updated
(`1 -> 0` and `5 -> 4` with one char of room), zero padding, the all-zero
buffer, leading-zero skipping, and the capacity clamp.

Limits: the 16-bit index arithmetic is reproduced only where reachable with
the real buffer sizes; the caller's unit-length and exponent policy is not
wired into a complete NumberFromString port.

## 205. LookupEnumString

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped both
overloads (`0x1803587B8`, `0x18025CBB4`):
`work/edgehtml.lookupenum.pseudocode.txt`.

Recovered:
* the 3-argument overload computes the text length (null counts as 0,
  otherwise up to the terminating zero) and forwards to the 4-argument one;
* the 4-argument overload returns `E_INVALIDARG` when the treatment's
  `ENUMDESC*` is null, otherwise calls `ENUMDESC::EnumFromString` (with
  treatment `41 & 4` as a flag) and, when that fails with `E_INVALIDARG` and
  treatment `41 & 2` is set, falls back to `ttol_with_error`.

Ported: `enum_lookup_length` in `css_parser.h`/`css_parser.cpp` - the only
part of the wrapper with no unresolved callees.

Tests: null, empty, a normal name, and an embedded zero (stops at the first
terminator).

Blocked: the lookup itself needs `ENUMDESC::EnumFromString` and
`ttol_with_error`, neither recovered yet; both are queued for the next
bounded session. The `ENUMDESC` table data in the DLL can then be mined
directly.

## 206. LookupEnumString, EnumFromString and ttol_with_error

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped the four
overloads (`0x180368840`, `0x180083D44`, `0x18046FD9C`, `0x18046FD74`):
`work/edgehtml.enumstr.pseudocode.txt`. `_wcsMatches` (`0x18028E9E0`) was
resolved with a zero-IDA `objdump` window.

Recovered:
* `_wcsMatches(text, text_len, name, name_len)`: equal lengths, then a
  case-sensitive character compare.
* `ENUMDESC::EnumFromString`: records are searched from the **last** one
  backwards. Exact mode uses `_wcsMatches`; otherwise the raw lengths must be
  equal (a stored `-1` length only resolves to the name length after that
  check) and the text is compared case-insensitively, folding the **text**
  character first and the name character second (the opposite order to the
  unit matching in §196). On a match the record value is written and 0
  returned; otherwise `E_INVALIDARG`.
* `ttol_with_error`: a lone "0" returns 0 directly, empty text is invalid; an
  optional `IsCharSpaceW` prefix and one sign are skipped; digits saturate
  with the same `0x19999999` rule as §195; an alpha character after the
  digits is an error (leaving the out value at 0); the result clamps by sign
  to `INT_MIN`/`INT_MAX`.
* `LookupEnumString`: a null descriptor is `E_INVALIDARG`; exact mode is
  treatment byte `+40 & 4`; a failed lookup falls back to the decimal parse
  when `+40 & 2` is set.

Ported in `css_parser.h`/`css_parser.cpp`: `EnumDescEntry`, `EnumDesc`,
`wcs_matches`, `enum_from_string`, `ttol_with_error` and
`lookup_enum_string` (the Length overload's rule was already ported in
§205).

Tests: last-record-wins search, case-insensitivity, exact-mode case
sensitivity, untouched out value on failure, the raw `-1` length quirk,
`_wcsMatches` length/case behavior; saturated decimals for both signs, sign
and space prefixes, trailing space, alpha rejection and empty text; and the
lookup's null descriptor, match and decimal-fallback paths.

Limits: a null text pointer (the DLL substitutes an empty string) is
represented as an empty view; the `-1` text length path is unreachable from
a view.

## 207. @page margin text to thousandths of an inch

No new IDA session: this wires already-ported pieces (`parse_value_and_type`
§196, `convert_float_number` §199, `exponent_shift_float_number` §198 and
`set_float_value_helper` §201) to the @page page box (§192) and the margin
setters (§193).

Ported in `css_parser.h`/`css_parser.cpp`:
* `css_length_to_thousandths`: parses the margin text (dot allowed, strict),
  requires a matched unit, converts the buffer to a float, applies the
  exponent shift, and converts to inches for the units whose ratio is fixed
  by the CSS definitions (`in` 1, `cm` 1/2.54, `mm` 1/25.4, `pt` 1/72,
  `pc` 1/6). The inches are then stored as thousandths with the recovered
  `SetFloatValueHelper` rounding using the `in` record (float scale 1000).
* `page_margin_thousandths`: the same for a `PageMargin` from
  `page_margin_from_rule`.

Tests: `1in` 1000, `0.5in` 500, `2cm` 787, `25.4mm` 1000, `72pt` 1000,
`6pc` 1000, `1e3pt` 13889 (exponent path), and rejection of `10px`, `1em`,
`auto`, empty text and a unitless number; plus the end-to-end `@page {
margin: 2cm; }` -> 787 path.

Limits (why only absolute units): `px` and every relative unit need
`CUnitInfo` (device DPI, font metrics), which is not recovered; the ratios
used are the CSS definitions rather than DLL-derived constants, and the
DLL's own conversion (`ConvertToWorkerT` with `CUnitInfo`) is still
unrecovered.

## 208. BasicConversions conversion table

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CUnitValue::ConvertFloatTo` (`0x18053AAD0`) and the `CUnitInfo` accessors
`GlobalFromLayoutFl` (`0x18023444C`) and `ApplyOpticalZoom` (`0x180234220`):
`work/edgehtml.convert.pseudocode.txt`. The table itself was then read
directly from the DLL (zero IDA).

Recovered:
* `ConvertFloatTo` rejects unit types 0, 10..15; converts the source unit to
  a base type (px and the 100%-related units go through
  `72 / pixels-per-inch` from `CUnitInfo`, viewport units through the
  viewport size, font-relative units through `SLengthsToResolveUnitValue`),
  does the same for the target, then scales by
  `BasicConversions[(from-1)*6 + (to-1)]` as a numerator/denominator pair in
  double arithmetic.
* `CUnitInfo::GlobalFromLayoutFl` and `ApplyOpticalZoom` read the layout
  DPI (fields +192/+196) and the optical zoom (+208 float, +224 flag) and
  round with `floor(x + 0.5)`.
* `BasicConversions` (`0x18154CC60`) is a 6x6 matrix of int32
  {numerator, denominator} pairs for base types 1..6 (pt pc in cm mm em);
  e.g. in->pt `72/1`, in->cm `254/100`, cm->in `100/254`, em->in `1/1440`
  (the "em" base is the 1/1440-inch reference used for font-relative units).

Ported: `CssConversionFactor`, `find_basic_conversion` and
`apply_basic_conversion` in `css_parser.h`/`css_parser.cpp`, and
`css_length_to_thousandths` now converts through this table instead of the
CSS-definition ratios of §207.

Tests: table lookups for in->pt, in->cm, cm->in and em->in, out-of-range
types, and the applied conversions (in->pt 72, pt->in 1, in->pc 6, cm->mm 10,
pc->in 1/6); all §207 @page margin expectations still hold through the table.

Limits: the px/relative-unit part of `ConvertFloatTo` needs the runtime
`CUnitInfo` values (device DPI, viewport, fonts), so it is not ported; the
base-unit conversion is.

## 209. ConvertToWorkerT and GetPixelValueT (pixel conversion)

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`ConvertToWorkerT<21,8,1,1,1>` (`0x18021C500`) and `GetPixelValueT<1,6,0,1>`
(`0x180A508F0`): `work/edgehtml.templ.pseudocode.txt`.

Recovered:
* `ConvertToWorkerT`: `v3 = 10 * mult * value * (int64)dpi / 1440000` - the
  `10 * mult * value` product is 32-bit (wrapping), then the 64-bit multiply
  and divide by 1440000 (= 1440 * 100, the reference units per inch times the
  storage scale). Positive values clamp to `0x3FFFFFFF`; values <= 0 clamp to
  `-1073741823` (`0xC0000001`) from below.
* `GetPixelValueT`: `TypeNames[unit].float_scale * stored_float`, truncated,
  then rounded half-up (`fmodf(x, 1.0f) < 0.5f` keeps the truncation), then
  converted by `ConvertToWorkerT`.
* `CUnitInfo` field 0 is the DPI this conversion uses.

Ported: `convert_to_worker` and `get_pixel_value` in
`css_parser.h`/`css_parser.cpp` (the `cvttss2si` helper moved up for reuse).

Tests: 144000 reference-hundredths = 1 inch -> 96 px at 96 DPI, half an inch,
the multiplier, the <= 0 path, both clamps (including the 32-bit wrap in the
first product), 1440 em-reference units -> 96 px, and half-up rounding
(2.5 -> 3, 2.4 -> 2) via the multiplier.

Limits: only this one instantiation is ported; the template parameters of the
other instantiations select different source units, and the `CUnitInfo` DPI
is a caller-provided value (the runtime accessors are not reconstructed).

## 210. CUnitInfo accessors: GlobalFromLayoutFl and ApplyOpticalZoom

No new IDA session: both functions were already dumped in §208's bounded
session (`work/edgehtml.convert.pseudocode.txt`).

Recovered and ported:
* `CUnitInfoFields` - the fields read so far: +192 `layout_unit`, +196
  `layout_shift`, +208 `optical_zoom` (float) and the +224 zoom flag.
* `GlobalFromLayoutFl`: `v2 = layout_unit / 2^layout_shift` as float; when the
  zoom flag is set the value is first `floor(value * zoom + 0.5)`; result
  `value * v2`.
* `ApplyOpticalZoom`: zoom when the flag is set, then `floor(x + 0.5)`.

Tests: layout factor with and without a shift, zoomed flooring (`2.5 -> 2`,
`5.0 -> 5`), a negative value, and `floor(x + 0.5)` for positive, half and
negative inputs with and without zoom.

Limits: `CUnitInfo` is a runtime structure; only these fields are modeled,
and the layout factor's exact DPI meaning is not established.

## 211. ConvertToWorkerT and GetPixelValueT (point-thousandths shape)

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`GetPixelValueT<1,7,0,1>` (`0x180A5095C`), `ConvertToWorkerT<1,8,1,1,1>`
(`0x1802501F8`) and `ConvertToWorkerT<20,8,1,1,1>` (`0x180A50894`):
`work/edgehtml.templ2.pseudocode.txt`.

Recovered:
* the `GetPixelValueT` rounding is shared by both dumped instantiations
  (`TypeNames[unit].float_scale * stored`, truncated, half-up via
  `fmodf(x, 1.0f) < 0.5f`), only the `ConvertToWorkerT` target differs;
* `ConvertToWorkerT<1,8,1,1,1>` is `value * dpi / 72000` (the value is in
  thousandths of a point, 1 inch = 72000) with the same clamps as §209; the
  multiplier parameter is unused;
* `ConvertToWorkerT<20,8,1,1,1>` has the same body as §209's
  `<21,8,1,1,1>` (`10 * mult * value * dpi / 1440000`), confirming the shape
  is shared by the viewport unit ids.

Ported: `convert_to_worker_points`, `get_pixel_value_points`, and the shared
`round_scaled_unit_value` helper now used by both `GetPixelValueT` ports.

Tests: 1 inch in thousandths of a point -> 96 px at 96 DPI, half an inch,
144 DPI, the <= 0 path, both clamps, and the `pt`-record pixel conversion
(72.0 pt -> 96 px, 36.0 -> 48).

Limits: the mapping between template parameters and units is only partly
established (the `21`/`20` shapes are identical, the `1` shape drops the
multiplier); the remaining instantiations (`$06`, `$01`, `$02`, `$04`, `$08`,
`$0BE` in `GetPixelValueT`'s family) are not ported yet.

## 212. CUnitInfo coordinate conversions

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CUnitInfo::DocumentFromDisplay` (`0x18012BE94`) and
`CUnitInfo::LayoutFromDocument` (`0x1801A5B0C`):
`work/edgehtml.unitinfo.pseudocode.txt`.

Recovered:
* `DocumentFromDisplay(rect)`: factor `field[+176] / 2^field[+180]`, applied
  to each of the four rect floats;
* `LayoutFromDocument(size)`: factor `field[+64] / 2^field[+68]`, each size
  component multiplied and floored after `+ 0.5`, stored as integers
  (bit-cast into the float `D2D_SIZE_F` fields).

Ported: `RectF`, `SizeI`, `document_from_display` and
`layout_from_document`; `CUnitInfoFields` gained the four offsets.

Tests: a 96-scaled rect, the same factor from `192 / 2^1`, a zero factor,
integer sizes, exact halves, the `floor(x + 0.5)` rounding boundary
(`96.576 -> 97`, `96.48 -> 96`) and negative values (`-134`, `-230`).

Limits: the offsets' physical meaning is not established beyond the names of
the functions that read them, and the DLL's bit-cast of the ints into float
fields is modeled as integer outputs.

## 213. CDOMMutationEvent relatedNode and the +216 flag

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`SetRelatedNode` (`0x1801CD0BC`) and `get_relatedNode` (`0x18108A130`):
`work/edgehtml.relatednode.pseudocode.txt`. The dispatch writes were read
from the saved §191 dump (`work/edgehtml.attrmod.pseudocode.txt`).

Recovered:
* `SetRelatedNode`: releases the previous relationship at event +144, stores
  the node and re-initializes the relationship base (reference counting).
* `get_relatedNode`: a null out-parameter is `E_INVALIDARG`; an unset node
  yields null; otherwise the node is QI'd for `IDispatch` and returned.
* `+216` is a byte flag: the `CElement` overload writes its bool argument,
  the Tree overload writes 0. Its caller-level meaning is not established,
  so it is kept as `mutation_flag_216`.

Ported: `Event::related_node` and `Event::mutation_flag_216` in `dom.h`,
and `get_related_node` in `dom.cpp`.

Tests: the null out-parameter returning `E_INVALIDARG`, the default event
yielding a null related node with success, and the flag defaulting to false.

Limits: attribute nodes are not modeled, so the dispatcher never sets a
related node; the `IDispatch` QI and the relationship refcounting are not
reproduced.

## 214. CTypedValue accessors: GetValueHelper and GetFloatValueInternal

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped both
accessors (`0x180508F80`, `0x1803DBBB0`):
`work/edgehtml.accessors.pseudocode.txt`.

Recovered:
* `GetValueHelper`: int storage returns the raw int; float storage returns
  `TypeNames[unit].float_scale * stored`, truncated, rounded half-up (the same
  rule as the pixel conversions, §211).
* `GetFloatValueInternal`: unit type 0 returns 0; float storage returns the
  stored float; int storage returns `(float)value / float_scale` (0 when the
  scale is 0).

Ported: `get_value_helper` and `get_float_value_internal` in
`css_parser.h`/`css_parser.cpp`. This closes the accessor paths §200 recorded
as unported.

Tests: raw int storage, unit type 0 (both storage forms), int storage divided
by the scale (`250 / 100 = 2.5`), float storage with half-up rounding
(`1.5625 -> 2`, `2.5 -> 3`, `2.4 -> 2`) and the raw float return.

Limits: none for these two functions - both branches are recovered.

## 215. GetFloatValueInDocPixels (partial)

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`GetFloatValueInDocPixels` (`0x180157878`):
`work/edgehtml.docpixels.pseudocode.txt`.

Recovered dispatcher on the unit type:
* 0: returns 0.0;
* `%` (10): `(float)(internal * a5) / 100.0`;
* 13: the internal float;
* 23 (calc): px -> zzz via `ConvertFloatTo`, then `GetCalcPixelValueFloat`,
  then zzz -> px via `ConvertFloatTo`;
* default: `GetFloatValueInUnits(this, 9, ...)`;
* any failure of the last two hits `Abandonment::AssertionFailed`.

Ported: `get_float_value_in_doc_pixels` in `css_parser.h`/`css_parser.cpp`
covering unit 0, `%` and 13; it returns false for the others.

Tests: unit 0, `0.5 * 200% -> 1.0`, unit 13 returning the internal float, and
the false return for units 3 and 23.

Blocked: the default and calc branches need `GetFloatValueInUnits`
(`0x18053AA88`) and `GetCalcPixelValueFloat` (`0x1808041E4`), neither dumped
yet - queued for the next bounded session.

## 216. ConvertFloatTo completed; GetFloatValueInUnits and GetCalcPixelValueFloat

This iteration reused the saved dumps only (no IDA session):
`ConvertFloatTo` (`0x18053AAD0`) from `work/edgehtml.convert.pseudocode.txt`,
`GetFloatValueInUnits` (`0x18053AA88`) and `GetCalcPixelValueFloat`
(`0x1808041E4`) from `work/edgehtml.fvinunits.pseudocode.txt`, and
`GetFloatValueInDocPixels` (`0x180157878`) from
`work/edgehtml.docpixels.pseudocode.txt`.

Recovered:
* `ConvertFloatTo` in full: rejects unit types 0 and 10..15; the px -> zzz
  shortcut when the CUnitInfo +8 field equals +0; the source switch (em +0,
  ex +4, ch +8, rem +12, vh +16, vw +20, vmin/vmax clamping between +16 and
  +20, zzz and px through 72 / CUnitInfo, 100%-related units through
  `100 * DPI`); the target switch doing the same in reverse; and the final
  `BasicConversions[(from-1)*6 + (to-1)]` scaling. The result is
  `numerator / denominator * value` in double, stored as a float.
* `GetFloatValueInUnits`: the internal float (NAN for unit type 0) passed to
  `ConvertFloatTo` with the unit's own type as the source.
* `GetCalcPixelValueFloat`: 0 for every unit but 23; for 23 it calls
  `Css3Calc::EvaluateToLayoutFloat(GetValueHelper(this), ...)`.
* `GetFloatValueInDocPixels` is now complete except the calc evaluation: the
  default branch converts through `GetFloatValueInUnits(..., px, ...)`, the
  calc branch converts the percentage base px -> zzz, evaluates the calc,
  then converts zzz -> px.

Ported: `LengthsToResolveUnitValue` (six int fields), `CUnitInfoFields::dpi`
(+0) and `field_8` (+8), `convert_float_to`, `get_float_value_in_units`,
`get_calc_pixel_value_float`, and the completed
`get_float_value_in_doc_pixels` in `css_parser.h`/`css_parser.cpp`.

Tests: identity, rejection of units 0/10/15, in->pt 72, pt->in 1, in->cm
2.54, 96px->72pt, 1in->96px, the zzz->px shortcut and its loss when +8
differs (factor 2), em/ex/ch/rem through their length fields, vh->px 1080
from 108000/192000 hundredths, vmin->pt 810, the vmin identity, and the
recovered quirks (viewport targets from pt and ch/rem targets return
E_INVALIDARG); plus the NAN path of `GetFloatValueInUnits`, the
`GetCalcPixelValueFloat` zero and unit-23 paths, and the doc-pixels paths
(0, %, 13, px identity, 2in -> 192px, calc stopping at the missing
evaluation).

Limits: the six `SLengthsToResolveUnitValue` fields and CUnitInfo +8 keep
offset names - their physical meanings and scales are not established.
`Css3Calc::EvaluateToLayoutFloat` (`0x18080B7BC`) is not recovered, so unit
23 still returns false.

## 217. Css3Calc::EvaluateToLayoutFloat post-processing

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`Css3Calc::EvaluateToLayoutFloat` (`0x18080B7BC`):
`work/edgehtml.calceval.pseudocode.txt`.

Recovered:
* `CalcFromIndex(a1)` maps the int stored in the calc unit value to a
  `Css3Calc`;
* `Css3Calc::EvaluateToLayout(calc, &result, element, (int)percentage, fancy,
  charFormat, ...)` writes a `CUnitValue` result;
* the calc's clamp field (+16) is then applied: float results through
  `ClampFloatToRange`, int results raised to `field >> 4` when smaller - the
  same dispatch as `CUnitValue::ClampToRange` (already ported, §...);
* a limit of `0x80000000` is ignored;
* the return is `GetFloatValueInternal(result)`, or `NAN` when the result's
  unit type is 0.

Ported: `layout_float_from_calc(UnitValueStorage, int clamp_field)` in
`css_parser.h`/`css_parser.cpp` - the wrapper after the layout evaluation,
reusing `clamp_to_range`, `get_float_value_internal` and the unit table.

Tests: a float px result below its limit (unchanged), one raised by the
limit (`0.01` scaled to 1 -> limit 5 -> `0.05`), the ignored `0x80000000`
limit, an int result raised to 5 and one left at 2, and a unit-0 result
returning NAN.

Limits: the layout evaluation itself is not ported - `EvaluateToLayout`
(`0x180260104`) and `CCssCalcHolder::CalcFromIndex` (`0x180260298`) remain
undumped, so `get_calc_pixel_value_float` still returns false for unit 23.

## 218. Calc layout evaluation chain (not ported)

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`Css3Calc::EvaluateToLayout` (`0x180260104`) and
`CCssCalcHolder::CalcFromIndex` (`0x180260298`):
`work/edgehtml.calceval2.pseudocode.txt`.

Recovered:
* `EvaluateToLayout`: clears the result `CUnitValue`, builds a 0x30-byte
  `SCalcEvalCtx` (percentage bits at +24, element node at +32), and when an
  element node is passed calls `Css3Calc::GetStats` (`0x180155540`) and
  `CssCalcExpressionHelpers::GetCalcCtxFromNode` (`0x180155E8`). If the calc's
  +44 field is 1 it stores
  `GetPixelsFromUnitValue(ctx, calc->value(+32))` (`0x180155AF4`) as a unit-8
  value with `CUnitValue::SetValue`; otherwise it runs
  `Css3Calc::EvaluateExpression` (`0x1802601BC`) and stores 0 as unit 8 when
  that returns non-zero.
* `CalcFromIndex`: a TLS data-cache lookup (`CDataCacheBase::Elem`) that
  abandons on a null entry - it has no portable state beyond index -> calc.

No code change: the evaluation needs `SCalcEvalCtx`/`SCalcStats` built from a
live element node, the fancy/char formats and the calc opcode stack, none of
which are recovered. MSEdge+ evaluates `calc()` at parse time
(`parse_calc_at`, §81-82), so the layout-time path behind unit 23 has no
counterpart yet. The wrapper after the evaluation is already ported (§217).

What a faithful port would still need: the context construction
(`GetStats`, `GetCalcCtxFromNode`), the opcode evaluator
(`EvaluateExpression` and its `SCalcExprStackElement`/`SCalcEvalCtx`
helpers), `GetPixelsFromUnitValue` and `CUnitValue::SetValue`.

## 219. GetPixelsFromUnitValue dispatcher; EvaluateExpression mapped

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`Css3Calc::EvaluateExpression` (`0x1802601BC`) and
`CssCalcExpressionHelpers::GetPixelsFromUnitValue` (`0x180155AF4`):
`work/edgehtml.evalexpr.pseudocode.txt`.

Recovered:
* `GetPixelsFromUnitValue` dispatches on the unit type: `%` (10) scales the
  internal float by the context percentage (+24) over 100; 12/13 return the
  internal float; 8 returns the internal float for float storage and
  `(float)GetValueHelper` otherwise; 1..7 and 16..21 call
  `GetFloatValueInUnits(..., 8  /*zzz*/, ctx, CUnitInfo, &out)`; 23 calls
  `GetCalcPixelValueFloat`; 9 (px) calls `GetPixelValueCore(..., 0, 1, false)`
  when the CUnitInfo (+32) is non-null (otherwise `IsValueZero` gates an
  `InvalidArguments` abandonment, and the zero case returns an uninitialized
  float); 0, 11, 14, 15 and 22 abandon.
* `EvaluateExpression`: for a single-value calc (+44 == 1) it copies the
  stored `CUnitValue`; otherwise it copies the opcode array into a
  `CImplAry` and runs `EvaluatePostfixStack` with
  `EvaluateBinaryOp`, then copies the stack result out (or `E_INVALIDARG`
  when the result is not a single value).

Ported: `CalcEvalContext` (the context fields read: the six lengths, the
percentage at +24, the CUnitInfo at +32) and `get_pixels_from_unit_value` in
`css_parser.h`/`css_parser.cpp`, reusing `get_float_value_internal`,
`get_value_helper`, `get_float_value_in_units` and
`get_calc_pixel_value_float`.

Tests: `%` with a 200% base (`0.5 -> 1.0`), units 12 and 13, unit 8 in both
storage forms (42), in -> zzz 96 at 96 DPI, vh -> zzz 1080, and the false
returns for px, calc and the abandoning units 0/11/14/15/22.

Limits: the px branch needs `GetPixelValueCore` and `IsValueZero`, and the
DLL's zero-value return there is an uninitialized float (a Hex-Rays
artifact), so it stays unresolved. `EvaluateExpression` is not ported: it
needs `EvaluatePostfixStack`, `EvaluateBinaryOp` and the opcode stack
element helpers.

## 220. EvaluatePostfixStack and EvaluateBinaryOp

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`Css3Calc::EvaluatePostfixStack` (`0x18041FF80`) and
`CssCalcExpressionHelpers::EvaluateBinaryOp` (`0x1801559C0`):
`work/edgehtml.postfix.pseudocode.txt`. `CImplAry::DeleteMultiple`
(`0x180558088`) was read directly from the DLL with `objdump` (zero IDA).

Recovered:
* `EvaluatePostfixStack`: an empty stack is E_FAIL; every element's +12 group
  length is cleared; each operator element (nonzero +0) computes its right
  group start as `i - element[i-1].group_length - 1` and the left one from
  that, abandons (result 2) when the boundaries are inconsistent, otherwise
  calls the binary-op callback. When the callback succeeds and consumed fewer
  elements than the output group, it deletes
  `[left + consumed, i]` (inclusive), adjusts the count and resumes at
  `left + consumed`. Only result 2 returns E_FAIL; other callback results
  still return success.
* `DeleteMultiple(size, start, end)`: from the assembly,
  `new_count = count - (end - start + 1)` and a memmove of the tail from
  `end + 1` - the end index is inclusive.
* `EvaluateBinaryOp`: opcode 2 add, 3 subtract, 4 multiply, 5 divide,
  6 `fmodf` (left op right), others abandon; the result unit is 12 when both
  groups are numbers and 8 otherwise, the value goes through
  `SetFloatValueHelper`, and one element is consumed. The group sums come from
  `GetCalcStackGroupFloatSum` and the number test from
  `IsCalcStackGroupANumber` (both not dumped).

Ported: `CalcStackElement` (16-byte layout), the `CalcBinaryOp` callback type,
`evaluate_postfix_stack` and `evaluate_binary_op` in
`css_parser.h`/`css_parser.cpp`, reusing `set_float_value_helper`.

Tests: an empty stack (E_FAIL), `[number, number, op]` collapsing to one
element through a stub callback, an operator with no operands (E_FAIL), a
callback result of 1 (success) and 2 (E_FAIL), the five arithmetic opcodes,
a non-number group forcing unit 8, an unknown opcode, and int storage scaling
by the result unit (4.0 -> 40000 at unit 12).

Limits: the callback's group sums and number tests are not recovered, so
`evaluate_binary_op` takes them as arguments; the `CImplAry` container
semantics and the `SCalcEvalCtx` construction remain unported.

## 221. Calc stack group helpers and the full binary op

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CssCalcExpressionHelpers::GetCalcStackGroupFloatSum` (`0x180155A90`) and
`IsCalcStackGroupANumber` (`0x18041F9AC`):
`work/edgehtml.groupsum.pseudocode.txt`.

Recovered:
* `IsCalcStackGroupANumber(group, count)`: true when every element's unit
  type is 12 or 13 (an empty group counts as a number).
* `GetCalcStackGroupFloatSum(group, count, ctx)`: the sum of
  `GetPixelsFromUnitValue(&element[+4], ctx)` over the elements whose +0 kind
  is 0 (operators are skipped); Hex-Rays renders the count loop as a pointer
  walking down by one.
* With both, `EvaluateBinaryOp` is complete: it takes the two group number
  tests and the two group sums, switches on the operator's +0 dword, writes
  the result into the left element (+4 value, +8 unit) and consumes 1.

Ported: `is_calc_stack_group_a_number`, `get_calc_stack_group_float_sum` and
`evaluate_binary_op_groups` in `css_parser.h`/`css_parser.cpp`, reusing
`get_pixels_from_unit_value`, `evaluate_binary_op` and
`set_float_value_helper`.

Tests: the empty/12/13/non-number group tests, a sum of 4.0, operator
skipping (1.5), the empty sum, the unresolved px element, add and multiply
through the group form (2.5 + 1.5 = 4.0 at unit 12; 42 * 1.5 = 63 stored as
int at unit 8), an unknown opcode, and the end-to-end
`evaluate_postfix_stack` collapse using the real callback
(`[2.5, 1.5, +]` -> one element with 4.0 at unit 12).

Limits: the px branch of `get_pixels_from_unit_value` is still unresolved, so
a group containing px returns false; the `SCalcEvalCtx` construction remains
unported.

## 222. GetPixelValueCore and IsValueZero

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CUnitValue::GetPixelValueCore` (`0x180429970`) and `IsValueZero`
(`0x18037ABB0`): `work/edgehtml.pxcore.pseudocode.txt`.

Recovered:
* `IsValueZero`: int storage compares with 0; float storage compares
  `|value|` (sign bit masked) with `0.0001f`.
* `GetPixelValueCore`: the stored value is first normalized (float storage
  scaled and rounded half-up, int storage raw). Unit 9 (px) short-circuits to
  the clamp when `100 * CUnitInfo+8 == +0`, otherwise `ConvertToWorker`;
  units above 19 and 1..7 use `ConvertToWorker`; 0 and 15 return 0;
  8/13/14 return the value unclamped; 11 is `a3 * value / 100`; 12 is
  `MulDiv(value, a4 * DPI, 14400000)`; 10 is `GetPercentValue` then either
  the clamp or `SnapLayoutToDocument`; 16..19 are
  `a3 * GetValueHelper / 10000`. The clamp is
  `max(v, -1073741823)` below zero and `min(v, 0x3FFFFFFF)` above.

Ported: `is_value_zero` and `get_pixel_value_core` (recovered branches) in
`css_parser.h`/`css_parser.cpp`; `get_pixels_from_unit_value`'s px branch now
uses the core conversion when a CUnitInfo is present.

Tests: zero/non-zero int, the `0.0001f` float threshold including a negative
value; the px shortcut (50, and 0x3FFFFFFF for 2e9), the px scale mismatch,
units 0/15 (0), 8 (42), 14 (unclamped -3), 11 (`50 * 200 / 100 = 100` and
-100), 16 (`10000 * 5 / 10000 = 5`), and the false returns for units 3,
10 and 12.

Limits: `ConvertToWorker`, `GetPercentValue`, `CUnitInfo::SnapLayoutToDocument`
and `MulDiv` are not recovered, so units 1..7, unit 9 with a scale mismatch,
units above 19, 10 and 12 stay unresolved; `a4`/`a5` are only read there.

## 223. ConvertToWorker, SnapLayoutToDocument and GetPercentValue

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CUnitValue::ConvertToWorker` (`0x1803A9420`), `GetPercentValue`
(`0x18023EDB8`) and `CUnitInfo::SnapLayoutToDocument` (`0x180804444`):
`work/edgehtml.convtoworker.pseudocode.txt`.

Recovered:
* `ConvertToWorker`: maps the source unit to a base pair (em/ch/rem use
  `a4`, ex half of it, zzz and px `72000` over DPI or the +8 scale, viewport
  units over `100 * scale` and the viewport lengths), does the same for the
  target, then scales the pair by `BasicConversions` (the -14 index offset
  in the dump is the same table) times the unit scales, and divides in
  64-bit with a half-element rounding for non-zzz targets, the ±clamps, and
  a final layout->document snap for zzz targets.
* `SnapLayoutToDocument`: when CUnitInfo+4 <= 400, scales by +144, shifts
  by (+148 - 1), increments and halves, multiplies by +64 and shifts by +68;
  otherwise returns the value.
* `GetPercentValue`: `basis * GetValueHelper` over 100 (or 10000 for '%')
  when the flag is set; the flag-clear paths call `MulDiv`.

Ported: `snap_layout_to_document`, `convert_to_worker_value` and the
recovered `get_percent_value` paths in `css_parser.h`/`css_parser.cpp`;
`get_pixel_value_core` now uses them, so only its unit-12 (`MulDiv`) branch
remains unresolved.

Tests: px->zzz 1 and zzz->px 100 at 96 DPI, em->pt 8 from a 16-unit em, a
zero denominator (0), in->zzz truncating to 0, the snap running (default
fields -> 0) or not (threshold 401, or the a8 flag), the snap arithmetic
(6, 2, -4 for a negative value, 3 after a +68 shift of 1), and the percent
paths (250 * 40 / 100 = 100, -100, `%` 0.5 -> 1) with the MulDiv path
reported as false.

Limits: `MulDiv` is not recovered (unit 12 in the pixel core and the
flag-clear percent paths); the CUnitInfo field meanings beyond their roles
here are still not established.

## 224. SetValue, AssignmentHelper and the calc context chain

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CUnitValue::SetValue` (`0x180441180`), `CTypedValue::AssignmentHelper`
(`0x180508F30`), `Css3Calc::GetStats` (`0x180155540`) and
`GetCalcCtxFromNode` (`0x1801555E8`):
`work/edgehtml.calcchain.pseudocode.txt`.

Recovered and ported:
* `SetValue`: stores the unit type, then either the raw int or
  `value / float_scale` (0 when the scale is 0) for float storage.
* `AssignmentHelper`: equal storage kinds copy the eight value bytes;
  otherwise the unit type comes from the source and the value is converted
  with `GetFloatValueInternal` or `GetValueHelper` for the destination's
  storage kind.
Ported as `set_unit_value` and `assignment_helper` in
`css_parser.h`/`css_parser.cpp`.

Tests: int storage (42), float storage 50 / scale 100 = 0.5, the zero-scale
case, a same-kind copy, and both cross-kind conversions
(2.5 -> 250 for an int destination, 42 -> 42.0 for a float one).

Not ported:
* `GetStats`: iterates the calc's opcode elements (count at +44, array at
  +32) and calls `SCalcStats::SetOnUnitType` for operand elements - that
  setter is not dumped.
* `GetCalcCtxFromNode`: builds the evaluation context from the element's
  font heights, viewport units and ancestor markup, so it needs the layout
  and DOM model rather than a self-contained algorithm.

`MulDiv` is not part of the target at all - it is a Win32 import, absent
from `edgehtml.dll`, so no `.i64` session can recover it. The unit-12 pixel
branch and the flag-clear percent paths stay unresolved until its exact
rounding is established from another binary.

## 225. SetOnUnitType and GetStats

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`SCalcStats::SetOnUnitType` (`0x18015558C`) and a third
`GetPixelValueT<1,20,0,1>` instantiation (`0x180A509C8`):
`work/edgehtml.stats.pseudocode.txt`.

Recovered:
* `SetOnUnitType` sets one byte per unit kind: 10 -> +0, 6 -> +1, 7 -> +2,
  20 -> +3, 21 -> +4, 16 -> +5, 17 -> +6; vmin/vmax write the word at +5
  (both vh and vw); any other unit sets nothing.
* `GetStats` walks the opcode array (count at +44, data at +32) and calls
  `SetOnUnitType` for every operand element (kind +0 == 0) with its unit
  type at +8. The stats are not cleared first - `EvaluateToLayout` zeroes
  them.
* `GetPixelValueT<1,20,0,1>` is the same shared rounding as §209/§211 plus
  the already-ported `ConvertToWorkerT<20,8,1,1,1>` - no new code.

Ported: `CalcStats` (seven flags), `set_on_unit_type` and `get_calc_stats`
in `css_parser.h`/`css_parser.cpp`.

Tests: each flag set individually (vw still clear after vh), vmin setting
both, an unrelated unit setting nothing, and a mixed opcode array where the
operator element is ignored.

## 226. ViewportUnitInLayout and GetHeightInTwips

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`Tree::ElementNode::ViewportUnitInLayout` (`0x1802B5C64`) and
`CCharFormat::GetHeightInTwips` (`0x180478580`):
`work/edgehtml.viewport.pseudocode.txt`.

Recovered:
* `ViewportUnitInLayout` asks the document layout for a width/height pair
  (a vtable call at +256) and selects: vh -> height, vw -> width,
  vmin -> min, vmax -> max, anything else 0.
* `GetHeightInTwips`: when bits 0x30 of the flags at +2 are not 0x20 it
  returns the height at +8; the HTML-size path uses
  `ConvertTwipsToHtmlSize`, a size table and `MulDiv`.

Ported: `viewport_unit_in_layout` (the layout pair passed in) and
`get_height_in_twips` (the recovered branch) in
`css_parser.h`/`css_parser.cpp`.

Tests: vh/vw/vmin/vmax against 800x600 and a swapped pair, an unrelated unit,
and the height branch for flags 0x10 and 0x00 with the HTML-size path
reported as false.

Limits: the document-layout query and the HTML-size conversion are not
modeled; the latter also needs `MulDiv`, which is a Win32 import absent from
the DLL.

## 227. Font-height context helpers (not ported)

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CCharFormat::GetFontHeightInTwips` (`0x180158CF0`) and
`Tree::ElementNode::GetFontHeightInTwips` (`0x1805087A0`):
`work/edgehtml.fontheight.pseudocode.txt`.

Recovered:
* `CCharFormat::GetFontHeightInTwips`: units 8..19 return 1; em (6) repeats
  the §226 height logic (flags 0x30, the HTML-size table, `MulDiv`); ex (7)
  and ch (20) build an `SFontSizeContext` from the markup and call
  `GetExHeightInTwips` / `GetChWidthInTwips` (0 without markup); other units
  return 1.
* `Tree::ElementNode::GetFontHeightInTwips`: resolves the char format (or
  text-scaled format) for em/ex/ch, walks to the root node and runs the same
  size conversion; unit 21 delegates to `GetRootFontHeightInTwips`; other
  units return 1.

No code change: both are built on the live layout model - `CCharFormat`,
`CMarkup`, TLS font caches, `SFontSizeContext` - and their real work is in
`ConvertTwipsToHtmlSize`, the size table and `MulDiv`, none of which are
recovered. The unit guard and dispatch alone carry no behavior worth a
separate port.

Note on the calc chain: `GetCalcCtxFromNode` and these helpers all need the
same layout model, so the layout-time calc evaluation cannot be completed
without porting that model first. MSEdge+ keeps its parse-time `calc()`
evaluation (§81-82) in the meantime.

## 228. ConvertTwipsToHtmlSize and the HTML size table

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`ConvertTwipsToHtmlSize` (`0x180321060`):
`work/edgehtml.htmlsize.pseudocode.txt`. The size table and the merged
variables of `GetHeightInTwips` were resolved from the DLL directly
(`objdump`, zero IDA).

Recovered:
* The size table at `0x18154CC10` is `{151, 200, 240, 271, 360, 480}`; the
  loop bound Hex-Rays shows as `FLOAT_9_223372e18` is just its end address.
* `ConvertTwipsToHtmlSize` returns the 1-based index of the first entry
  `>= twips`, or 7 past the last.
* In `GetHeightInTwips` the merged variables resolve to: the compared
  field is the height at +8, and the lower bound is the flags-test result
  (1 in this path). The matched table entry selects its neighbour
  (`size - 1`, clamped to 1..7); the no-match fallback is
  `MulDiv(height, 5, 6)`. A size of 7 indexes one dword past the table
  (`0x18154CC28 = 720`), which the port models as a seventh entry.

Ported: `convert_twips_to_html_size` and the extended
`get_height_in_twips` in `css_parser.h`/`css_parser.cpp`.

Tests: size boundaries for every table entry (151/152, 200/201, 271/272,
360/361, 480/481), 0 and negative heights, and the height path
(240 -> 200, 200 -> 151, 720 -> 480, with 152 and 151 falling back to the
unresolved `MulDiv`).

Limits: the `MulDiv` fallback is a Win32 import, not part of the DLL.

## 229. MulDiv and the font-size context helpers

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CCharFormat::GetExHeightInTwips` (`0x180158DDC`),
`CCharFormat::GetChWidthInTwips` (`0x180158E44`) and
`SFontSizeContext::Init` (`0x1804429A0`):
`work/edgehtml.fontctx.pseudocode.txt`. `MulDiv` was disassembled from
Wine's `kernelbase.dll` (Proton, installed on this machine; zero IDA).

Recovered:
* `GetExHeightInTwips`: `ex = MulDiv(ctx[1], height, ctx[0])` when ctx[0] > 0,
  then `2 * max(ex, height / 2)`.
* `GetChWidthInTwips`: `ch = MulDiv(ctx[2], height, ctx[0])`, returning it
  when positive and `height / 2` otherwise.
* `SFontSizeContext::Init`: fills the context from the base CCS of the font
  cache - layout-bound, not portable.
* `MulDiv(number, numerator, denominator)` (kernelbase): -1 for a zero
  denominator; a negative denominator negates both operands; the 64-bit
  product is rounded half away from zero (`+/- denominator / 2` before the
  truncated division); a quotient outside [-0x7FFFFFFF, 0x7FFFFFFF] is -1.

Ported: `mul_div`, `ex_height_in_twips` and `ch_width_in_twips` in
`css_parser.h`/`css_parser.cpp`, and the paths it unblocked -
`get_height_in_twips` (`MulDiv(height, 5, 6)`), `get_percent_value` (both
flag-clear paths) and `get_pixel_value_core` unit 12.

Tests: MulDiv exact (25), half rounding in both signs (1, -1), 0.33 -> 0,
0.67 -> 1, a negative denominator (-25), zero denominator and overflow (-1);
ex height 50, the height/2 fallback 100 and the rounding case 2; ch width 25
and its 50 fallback; the height path 152 -> 127 and 151 -> 126; the percent
flag-clear path (1); and unit 12 (1000000 -> 7).

Limits: the MulDiv rounding is Wine's implementation, not Microsoft's - the
DLL only imports it. `SFontSizeContext::Init` needs the layout/font model.

## 230. EvaluateExpression over the opcode array

This iteration reused the saved dump (no IDA session):
`EvaluateExpression` (`0x1802601BC`) from
`work/edgehtml.evalexpr.pseudocode.txt`, with the ported
`AssignmentHelper`, `EvaluatePostfixStack` and `EvaluateBinaryOp`.

Recovered:
* A calc whose opcode count (+44) is 1 assigns the value of its single
  element (+32, the CUnitValue at +4) with `AssignmentHelper`, regardless of
  the element's kind.
* Otherwise the opcode array is copied into a `CImplAry`, evaluated by
  `EvaluatePostfixStack` with `EvaluateBinaryOp`, and, when that succeeds and
  one element remains, its value is assigned; a different count is
  `E_INVALIDARG`. The stack error is returned unchanged.

Ported: `evaluate_expression(elements, ctx, result)` in
`css_parser.h`/`css_parser.cpp`, modeling the `CImplAry` with a vector and
mapping an unresolved binary-op group to the error result 2.

Tests: a single element assigned through a storage-kind change
(2.5 px -> 250), `[2.5, 1.5, +]` -> 40000 at unit 12, a one-element array
that is an operator still assigned, two leftover results (E_INVALIDARG) and
an empty array (E_FAIL).

Limits: the binary-op group sums still depend on `get_pixels_from_unit_value`
(whose px branch needs `GetPixelValueCore`, now ported except for unit 12) and
the `SCalcEvalCtx` construction is still not ported.

## 231. The whitespace-strip state machine

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`DetermineStripState` (`0x1804AA138`):
`work/edgehtml.stripstate.pseudocode.txt`; the callers come from the saved
`edgehtml.stripws.pseudocode.txt`.

Recovered:
* The state machine (0 start, 1 skip leading, 2 copy, 3 collapse an interior
  run, 4 skip trailing, 5 done): start classifies the first code unit
  (space, tab..CR -> skip, else copy); copy scans ahead and returns collapse
  when a non-space follows, otherwise skip-trailing; collapse returns to
  copy; skip-trailing ends. The `flags` argument is never read.
* `StringStripWhitespace` runs the machine in place over `length` code units:
  skips leading/trailing space, copies text, collapses interior runs to one
  space (only while the destination is before the end), updates the length,
  writes the terminator when the result shrank and the scan stopped on one,
  and returns whether anything changed.
* `SzStringStripWhitespace` passes `wcslen + 1` (the terminator included).

Ported: `StripState`, `determine_strip_state`, `string_strip_whitespace` and
`sz_string_strip_whitespace` in `css_parser.h`/`css_parser.cpp`.

Tests: every state transition, `"  a  b  "` -> `"a b"` (length 3), the
unchanged `"abc"`, all-spaces -> length 0 with a terminator, `"a  b"` ->
`"a b"`, a null buffer and a zero length returning false, and the
null-terminated wrapper.

Limits: the meaning of the strip flags is not established - the recovered
machine ignores them.

## 232. Css3Calc string serialization entry points

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped both
`Css3Calc::GetString` overloads (`0x18080B8B4`, `0x18080B8F0`):
`work/edgehtml.calcstr.pseudocode.txt`.

Recovered:
* `GetString(this)` calls `EnsureSimplifiedAndSerialized(this, nullptr)` and
  returns the serialized string pointer at +24.
* `GetString(buffer, size)` calls that virtual, then
  `StringCchCopyW(buffer, 0x80, string)` - the capacity is hardcoded to 0x80
  and the size argument is ignored.
* `StringCchCopyW` is itself inside the DLL (`0x180358110`), not an import.

No code change: the actual serialization lives in
`EnsureSimplifiedAndSerialized` and the bounded copy in `StringCchCopyW`,
both undumped, so only wrappers are recovered. A future session should dump
those two functions to finish `FormatBuffer` (§: the calc serializer).

## 233. StringCchCopyW and the calc serializer

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`Css3Calc::EnsureSimplifiedAndSerialized` (`0x18005E16C`) and
`StringCchCopyW` (`0x180358110`):
`work/edgehtml.serializer.pseudocode.txt`.

Recovered:
* `EnsureSimplifiedAndSerialized`: once per calc (a flag at +121) it
  simplifies the postfix expression, starts the string at +24 with
  `calc(`, appends every operand (kind +0 == 0) as ` + `-separated formatted
  values (unit 8 converted first), closes with `)`, and sets the flag.
* `StringCchCopyW(destination, size, source)`: a zero capacity returns
  E_INVALIDARG without writing; a capacity above 0x7FFFFFFF writes only the
  null and returns E_INVALIDARG; otherwise it copies while capacity remains,
  stopping at the source null, and when the capacity runs out it backs up one
  code unit, terminates and returns STRSAFE_E_INSUFFICIENT_BUFFER
  (0x8007007A). It always terminates the destination.

Ported: `string_cch_copy_w` in `css_parser.h`/`css_parser.cpp` (the fixed
0x80 capacity is applied by its caller).

Tests: a short copy, an exactly fitting copy, truncation (`abcd` into 4 ->
`abc` plus the error), a capacity of 1, and a zero capacity leaving the
buffer untouched.

Limits: the serializer itself needs `SimplifyPostfixExpression` (ported at
parse time, §81-97, but not as a standalone step),
`CUnitValue::ConvertToUnitType` and `CUnitValue::FormatCStrAppend`, which
are not dumped; the `CStr` string builder is modeled by the port's strings.

## 234. ConvertToUnitType, IsScalerUnit and FormatCStrAppend

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CUnitValue::ConvertToUnitType` (`0x1803A9280`) and
`CUnitValue::FormatCStrAppend` (`0x18005E29C`):
`work/edgehtml.fmt.pseudocode.txt`. `IsScalerUnit` (`0x1803A9398`) was read
from the DLL with `objdump` (zero IDA).

Recovered:
* `IsScalerUnit`: `unit <= 9 || unit == 12 || 16 <= unit <= 21`.
* `ConvertToUnitType`: an equal unit is a no-op; unit 0 is first set to
  `100 * a5` px; a target of 0 stores 0. Then, when both units are "scaler"
  it converts with `ConvertTo`; a scaler source to '%' (10) or '*' (11)
  stores 10000 or 100; a non-scaler source to '%'/'*' is
  `MulDiv(GetValueHelper, 10000, 100)` / `MulDiv(..., 100, 10000)`; other
  combinations abandon.
* `FormatCStrAppend`: formats into a 128-code-unit buffer with capacity 0x80
  and appends it, abandoning on a negative result.

Ported: `string_cch_copy_w` (from §233's dump), `is_scaler_unit` and the
recovered `convert_to_unit_type` paths in `css_parser.h`/`css_parser.cpp`,
reusing `set_unit_value`, `get_value_helper` and `mul_div`.

Tests: the predicate over all its ranges; the equal-unit no-op; target 0;
0 -> 0; 0 -> 3 initializing to 200 px then reporting the unresolved scaler
path; scaler -> '%'/'*' (10000, 100) and the abandoning target 22;
non-scaler (fr 1.0) -> '%' (1000000 stored as 10000.0 in float storage) and
'*' (1.0); and the merged-value and abandoning paths.

Limits: the both-scaler path needs `ConvertTo`, the non-scaler -> scaler path
has a merged source value Hex-Rays lost, and `FormatCStrAppend` needs
`CUnitValue::FormatBuffer` (`0x180357730`), all undumped.

## 235. ConvertTo and the completed ConvertToUnitType scaler path

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CUnitValue::ConvertTo` (`0x1803A93C0`) and `CUnitValue::FormatBuffer`
(`0x180357730`): `work/edgehtml.fmtbuf.pseudocode.txt`.

Recovered:
* `ConvertTo`: equal units return the value; px -> zzz (8) when
  `100 * CUnitInfo+8 == +0` clamps to [-1073741823, 0x3FFFFFFF] instead of
  converting; every other pair is `ConvertToWorker`.
* `FormatBuffer`: a dispatcher over the unit type - 0 writes an empty
  string; 11 writes `*` then formats the number; 13/14 format the number
  (14 with a leading `+`); 15 formats an enum string; 23 copies the calc's
  serialized string; the default path formats a float or shifted number with
  the unit's format strings, optionally suppressing the unit for the legacy
  value.

Ported: `convert_to` in `css_parser.h`/`css_parser.cpp`, and
`convert_to_unit_type` now takes the full context
(`info, target, a5, a6, a7, a8`) and completes the both-scaler path with it.

Tests: equal units, px -> zzz through `ConvertToWorker` (100 -> 1), the
scale-equal clamp (50, 0x3FFFFFFF, -1073741823, -1); and the scaler path
0 -> 3 (200 px -> 21 pt), scaler -> '%'/'*' (10000, 100), the abandoning
target 22, the non-scaler '%'/'*' conversions and the unresolved
non-scaler -> scaler path.

Limits: `FormatBuffer` needs `Format`, `FormatFloatNumber`,
`FormatShiftedNumber` and `ENUMDESC`, which are not dumped; the
non-scaler -> scaler path of `ConvertToUnitType` still has a merged source
value.

## 236. FormatShiftedNumber and the Format family

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`FormatFloatNumber` (`0x18026638C`), `FormatShiftedNumber` (`0x180357980`)
and `Format` (`0x180357B80`): `work/edgehtml.format.pseudocode.txt`.

Recovered:
* `Format(buffer, capacity, "<0d>", value)`: terminates the last slot, runs
  `VFormatWorker` over an OutputStream and clears the stream on error - the
  format engine itself is a subsystem.
* `FormatFloatNumber`: normalizes non-finite values to +/-FLT_MAX and -0 to
  0, then either prints with `%g` (plus the unit name) or, when the value has
  at most four fractional digits and the scaled value fits an int, calls
  `FormatShiftedNumber`.
* `FormatShiftedNumber`: takes the decimal text of the value, splits a leading
  '-', inserts the point from the descriptor's decimal count, pads or
  truncates to it, trims trailing zeros and a trailing point, and appends the
  unit when asked - every write bounded by the capacity.

Ported: `format_shifted_number` in `css_parser.h`/`css_parser.cpp`, taking
the decimal text as an argument (the `<0d>` step is the unresolved input).

Tests: `21` with 2 decimals -> `0.21`, with 1 -> `2.1`, `-5` -> `-0.5`,
`100` -> `1` (trim), `5` with 0 -> `5`, `5` with 1 and unit -> `0.5px`,
`100` -> `1px`, and a capacity of 3 truncating `12345` to `12`.

Limits: `Format`/`VFormatWorker` (the `<0d>` engine) and the `%g` path of
`FormatFloatNumber` are not ported; the latter would also need to match
MSVC's printf exactly.

## 237. VFormatWorker, the format engine

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`VFormatWorker` (`0x180357BE0`): `work/edgehtml.vformat.pseudocode.txt`.

Recovered:
* The arguments are first copied out of the variadic list in 80-byte
  batches (the `a1 & 0x40` flag skips the copy).
* A format string below 0x10000 is first resolved with
  `LoadStringW(GetMUIHInst(), ...)` - a resource string id - otherwise it is
  used directly.
* The interpreter copies literal text, treats `<` as an escape: `<X` emits X,
  and `<NNK>` parses a two-digit width and a kind letter (`C` color, `c`
  color, `d` decimal, `g` GUID, `i` resource, `p` plural, `s` string,
  `x` hex), dispatching to the matching `Format*` function with the argument
  at the parsed width; a missing closing `>` or an unknown kind is E_FAIL.
* After the string it writes `(a1 & 0xF) + 1` null code units to the stream.

Consequence for §236: in `<0d>` the width digit is `0`, so
`format_shifted_number` receives the plain decimal text of the value (no
padding) - `FormatDecimal` is called with width 0.

No code change: `FormatDecimal`, `OutputStream::Put` and the other `Format*`
functions are not dumped, so the engine cannot be ported yet. The next
targets are `FormatDecimal` and `OutputStream::Put`.

## 238. OutputStream::Put and FormatDecimal

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`FormatDecimal` (`0x18051CAA0`) and both `OutputStream::Put` overloads
(`0x180357EDC`, `0x1805229B0`): `work/edgehtml.decimal.pseudocode.txt`.

Recovered:
* `OutputStream` is a text sink: free slots at +0, total capacity at +4,
  a growable flag at +8, the write pointer at +16 and the buffer at +24.
  `Put(wchar)` writes while a slot remains; when full it grows the buffer by
  128 (only when allowed) and continues, otherwise returns E_FAIL.
* `FormatDecimal`: an optional `u` selects the unsigned form, an optional
  single digit is a zero-pad width, then the argument is written in base 10
  (`_ltow_s`/`_ultow_s`). `width - length` zeros are emitted before the
  digits (so the pad precedes a minus sign), and the format pointer advances
  past the consumed characters.

Correction to §237: the two digits in `<NNK>` are the **argument index**
(the `Format*` functions receive `&args[index]`), not a width - the width
FormatDecimal understands comes after the kind letter (e.g. `<0d5>`).

Ported: `OutputBuffer`, `output_put_char` and `format_decimal` in
`css_parser.h`/`css_parser.cpp` (the decimal text via `std::to_string`).

Tests: the sink writing while slots remain, E_FAIL when full and not
growable, growth by 128 when allowed; `21` with no width, width 5 (`00042`),
width 3 on -5 (`0-5`, pad before the sign) and the unsigned form
(`4294967295`).

Limits: the argument-list copy and the other `Format*` functions are not
ported; `OutputStream::Put(string)` is the same sink loop over a string.

## 239. FormatHex, FormatString and the string sink

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`FormatHex` (`0x1802ABE10`) and `FormatString` (`0x180522990`):
`work/edgehtml.format2.pseudocode.txt`; the string sink comes from §238's
saved dump.

Recovered:
* `OutputStream::Put(string)`: E_FAIL for a null pointer, otherwise the
  same write/grow loop as the single-character overload over the string.
* `FormatHex`: the argument as unsigned hex (`_ultow_s`, base 16), padded
  with zeros to eight digits (no padding once it is eight or more), then
  written. It does not advance the format pointer.
* `FormatString`: the argument string, or `(null)` when it is null.

Ported: `output_put_string`, `format_hex` (hex text via `snprintf("%x")`)
and `format_string` in `css_parser.h`/`css_parser.cpp`.

Tests: the string sink writing and its null/full-buffer E_FAILs; hex
`0x1A2B` -> `00001a2b`, `0` -> `00000000` and `0xFFFFFFFF` -> `ffffffff`;
string `hi` and `(null)`.

Limits: the `FormatColor`, `FormatGuid`, `FormatPound3`, `FormatPlural` and
`FormatRsrc` consumers remain undumped.

## 240. FormatColor, FormatPound3 and FormatPlural

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`FormatColor` (`0x1807F1A30`), `FormatPound3` (`0x1807F1C30`) and
`FormatPlural` (`0x1807F1B70`): `work/edgehtml.format3.pseudocode.txt`.

Recovered:
* `FormatColor`: writes `#`, then the 24-bit color with its red and blue
  bytes swapped, as lowercase hex zero-padded to six digits.
* `FormatPound3`: writes `#`, then a packed 12-bit value
  (`(v & 0xF) << 8 | ((v & 0xF00 | (v >> 12) & 0xF0) >> 4)`) as lowercase hex
  padded to three digits.
* `FormatPlural`: the remaining format text begins with a separator; a count
  of 1 emits the text up to the next separator (singular), anything else
  emits the text after it (plural), and the pointer advances past the used
  part.

Ported: `format_color`, `format_pound3` and `format_plural` in
`css_parser.h`/`css_parser.cpp` (hex via a shared padded-hex helper).

Tests: `0x332211` -> `#112233`, `0x123456` -> `#563412`, `0x0000FF` ->
`#ff0000`; pound-3 `0x123456` -> `#642` and `0` -> `#000`; and plural
`/one/two` with counts 1 (`one`) and 2 (`two`, pointer at the end).

Limits: `FormatGuid` and `FormatRsrc` remain undumped.

## 241. FormatGuid and FormatRsrc

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`FormatGuid` (`0x1807F1B00`) and `FormatRsrc` (`0x1807F1D10`):
`work/edgehtml.format4.pseudocode.txt`.

Recovered:
* `FormatGuid`: `StringFromGUID2(guid, sz, 40)` (assertion on failure) and
  the result to the stream. `StringFromGUID2` is an ole32 import; the local
  `StringFromGUID2_0` is only an IAT thunk (read with `objdump`, zero IDA).
* `FormatRsrc`: `LoadStringW(module, id, &length, &text)` (the DLL's own
  helper at `0x1804A01BC`) and then `length` code units to the stream.

Ported: `format_guid` in `css_parser.h`/`css_parser.cpp` (reusing the
existing `Guid` from `types.h`), following the documented
`{XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX}` uppercase form since the real
`StringFromGUID2` is not in the DLL.

Tests: the well-known GUID
`6BA7B810-9DAD-11D1-80B4-00C04FC32260` -> `{6BA7B810-9DAD-11D1-80B4-00C04FC32260}`.

Limits: `FormatRsrc` is not ported - it needs the MUI string resources,
which are not on this machine (§158); the GUID text format is the documented
contract rather than a DLL-read implementation.

## 242. The LoadStringW helper

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped the
DLL's `LoadStringW` helper (`0x1804A01BC`):
`work/edgehtml.loadstr.pseudocode.txt`.

Recovered:
* The RT_STRING block `(id >> 4) + 1` is fetched with
  `GetResource(hinst, block, 6, nullptr)`.
* Within the block, `id & 0xF` length-prefixed strings are skipped
  (`p += *p + 1`), then the length and the text after it are returned.
* A missing block or an empty string yields E_FAIL (the length/text outputs
  are still written).

Ported: `load_string_from_block` in `css_parser.h`/`css_parser.cpp`, taking
the block as an argument since `GetResource` is not modeled.

Tests: the first and second strings of a small block (`a`, `xy`), an empty
third string failing, and a null block giving E_FAIL with length 0 and a
null text.

Limits: `GetResource` is not ported, and the MUI string resources are not
on this machine (§158), so `FormatRsrc` stays unresolved.

## 243. GetResource

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`GetResource` (`0x1804A0248`): `work/edgehtml.getresource.pseudocode.txt`.

Recovered:
* `FindResourceExW(module, type, name, 0)` -> `LoadResource` ->
  `LockResource`, returning null on any miss;
* after `InitOnceExecuteOnce` of a device-family check, the resource size is
  taken with `SizeofResource` - directly when the device-family flag is set,
  otherwise only after validating the locked memory with `VirtualQuery`:
  the region must be committed, readable (no guard, execute-only or
  inaccessible protection), contain the locked pointer, the remaining size
  must not underflow, must be at most 0xFFFFFFFF and must hold the resource.

Ported: `resource_region_is_valid` in `css_parser.h`/`css_parser.cpp`, the
pure validation predicate with the `VirtualQuery` result passed in.

Tests: a valid committed read-only region; the failures for an uncommitted
region, no-access and guard protection, zero protection, a locked pointer
below the base, a region smaller than the offset, a resource larger than the
remainder and a remainder above 0xFFFFFFFF.

Limits: the Win32 resource lookup and the device-family check are not
modeled (MSEdge+ has no PE resource loader), and the MUI resources are not on
this machine (§158).

## 244. FormatFloatNumber

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`StringCchPrintfW` (`0x18046B060`):
`work/edgehtml.cchprintf.pseudocode.txt`; `FormatFloatNumber`
(`0x18026638C`) came from §236's saved dump.

Recovered:
* `StringCchPrintfW` is a `_vsnwprintf` wrapper: a zero or oversized
  capacity is E_INVALIDARG (a zero capacity writes nothing), a truncated or
  failed format writes a terminator at `size - 1` and returns
  STRSAFE_E_INSUFFICIENT_BUFFER (0x8007007A), an exact fit terminates and
  succeeds. Its capacity rules match the ported `string_cch_copy_w`.
* `FormatFloatNumber`: normalizes the value (non-finite to +/-FLT_MAX, -0 to
  0), prints with `%g` (plus the unit) when the fractional part is >= 0.0001,
  the magnitude is < 0.0001 or the scaled value leaves the int range, and
  otherwise calls `FormatShiftedNumber` with `scale * (int)value`.

Ported: `format_float_number` in `css_parser.h`/`css_parser.cpp`, reusing
`format_shifted_number` and `string_cch_copy_w` for the capacity handling.

Tests: `1.5` -> `1.5`, `0.5` with the unit -> `0.5px`, `2.0` shifted by 2
digits -> `2`, `1.0` shifted by 1 with the unit -> `10px`, and `1e6` with a
65535 scale leaving the int range -> `1e+06`.

Limits: the `%g` text comes from the platform CRT (`snprintf`), not from
MSVC's `_vsnwprintf` - exponent fields and some rounding edges differ (MSVC
prints `1e+006` for the last case). `StringCchPrintfW` itself is not ported:
it exists only as MSVC's wide printf plus the capacity rules above.

## 245. ConvertToUnitType: the merged source value resolved

No new IDA session: this reads the assembly of `ConvertToUnitType`
(`0x1803A9280`) from `edgehtml.dll` with `objdump` (zero IDA), completing
the limit §234 recorded.

Recovered:
* The prologue homes the non-volatile registers into the shadow space, so the
  first stack argument (`a5`) sits at `rsp+0x70`; the call to
  `ConvertToWorker` loads it into `ecx` (`mov %r10d,%ecx` at `0x18064fa4e`
  with `r10d` from `0x70(%rsp)`).
* Therefore, for a non-scaler source and a scaler target, the converted
  value is the `a5` argument itself: `ConvertToWorker(a5, 8, target, a6,
  info, 1, 1, false)` for targets other than 8, or `a5` directly for zzz,
  stored with `SetValue` under the target unit.

Ported: the non-scaler -> scaler path of `convert_to_unit_type`, so it now
only returns false where the DLL abandons.

Tests: converting the `a5` argument to zzz (300), px (30000), pt (3125) and
the '%' target (`MulDiv` of the stored helper, 312500).

Limits: none for this path.

## 246. NumberFromString's exponent adjustment

No new IDA session: this reads the saved `NumberFromString` dump
(`work/edgehtml.unitvalue.pseudocode.txt`, `0x18036C520`) from §194.

Recovered:
* When the exponent is to be applied by division, the mantissa is divided
  by 10 once per exponent digit, stopping early once it reaches 0.
* Otherwise it is multiplied by 10 up to `exponent` times, and the moment
  the mantissa exceeds 214748364 the result saturates to INT_MAX (checked
  before each multiplication).

Ported: `adjust_mantissa` in `css_parser.h`/`css_parser.cpp`.

Tests: two divisions (`12345 -> 123`), two multiplications (`5 -> 500`), the
saturation (`214748364` doubled -> INT_MAX), the pre-multiplication break
(`214748365` with one exponent -> INT_MAX), the early stop at zero and a
zero exponent.

Limits: this is one piece of the fractional tail - the digit buffer
assembly and the threshold decision around `css_round_truncated` (§202-203)
are still not wired into a full `NumberFromString` port.

## 247. The CMarkupVersion mode state machine

No new IDA session: this reads the saved quirks dump
(`work/edgehtml.quirks.pseudocode.txt`).

Recovered and ported (the state is modeled as raw bytes with the DLL's
offsets, since the fields' meanings are only partly established):
* `StopLookingForDoctype`: once (+29 unset), marks (+29) and, if not
  finalized (+25), sets the quirks mode (+24) from the layout-emulation
  decision.
* `SetInitialState`: the same quirks assignment when not finalized, then
  marks (+26).
* `Reset`: clears the qword at +8, the dword at +16, the byte at +22 and the
  word at +40.
* `Finalize`: the quirks assignment when not finalized.
* `FinalizeQuirksEmulation`: Finalize, then (+28) when quirks mode is set,
  and marks finalized (+25).
* `SetParserQuirksEmulation`: stores (+30) while not finalized.
* `InheritModeForCreateMarkup`: when asked and (+17) is clear, copies the
  parent's (+24) into (+16) and marks (+17); the DLL asserts when it is
  already set, which the port reports as false.

`_ShouldUseQuirksLayoutEmulation` itself is not portable - it needs the
markup object and the web-platform host behavior.

Tests: the doctype-stop with and without a finalized state, the initial
state, Reset clearing exactly its four ranges, Finalize and
FinalizeQuirksEmulation with quirks set and clear, the parser-emulation store
and its finalized guard, and inheritance including the assertion case.

## 248. CTemplatePrinter margin accessors

No new IDA session: this reads the saved
`work/edgehtml.printmargin.pseudocode.txt` and
`work/edgehtml.putmargin.pseudocode.txt`.

Recovered:
* The four page margins are stored in thousandths of an inch at dword
  offsets 5256 (left), 5260 (top), 5264 (right) and 5268 (bottom).
* `get_marginTop/Bottom/Left/Right` divide by 1000 into the out parameter,
  returning E_POINTER (0x80004003) for a null pointer.
* `put_marginTop/Bottom/Left/Right` reject a negative value with E_INVALIDARG
  (0x80070057) and otherwise store `1000 * value`.

Ported: `TemplatePrinterMargins`, `MarginSide`, `get_margin` and `put_margin`
in `css_parser.h`/`css_parser.cpp` (one function per direction, dispatching
on the side, documented against the eight DLL functions).

Tests: the zero default, put/get round trips for all four sides, integer
division (5999 -> 5), the negative rejection leaving the value unchanged, and
the null out pointer.

Limits: these are the stored-margin accessors only; the `@page` rule lookup
(`GetPageMarginFromRule`, §207) is already ported separately.

## 249. CStr::Set and CStr::Append

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CStr::Set(text, length)` (`0x180388EE0`) and `CStr::Append(text)`
(`0x18041D440`): `work/edgehtml.cstr.pseudocode.txt`.

Recovered:
* `CStr` is a heap string whose text pointer is preceded by an 8-byte header
  holding the length in bytes (Append reads `header / 2` as the char length
  and appends at `text + header`, so it is a length, not a capacity).
* `Set`: a no-op when the source is the current text with the same length;
  an arithmetic-overflow guard at `0x7FFFFFFFFFFFFFF5`; otherwise realloc or
  allocate `2 * length + 10` bytes, store `2 * length`, copy and terminate.
* `Append`: null or empty text is ignored; an overflow guard; the
  allocation grows by the appended length and the header becomes
  `2 * (old + new)`.

Ported: `CStrModel` (`Set`, `Append`, `text`, `length`) in
`css_parser.h`/`css_parser.cpp` over a `std::u16string`, keeping the
observable behavior (the header arithmetic is an allocator detail).

Tests: an empty start, `abc`, the same-pointer no-op, replacement, `xy` +
`zw`, null and empty appends ignored, and a null source copying nothing.

Limits: the header/length allocator is modeled rather than reproduced, so
the no-op and overflow paths are documented rather than observable.

## 250. ENUMDESC::StringPtrFromEnum and FormatBuffer's unit-15 path

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`ENUMDESC::StringPtrFromEnum` (`0x1803581F0`):
`work/edgehtml.enumdesc.pseudocode.txt`.

Recovered:
* An `ENUMDESC` is a count (word at +0) followed by 24-byte entries: the
  name pointer at entry +0 and the value dword at entry +16.
* `StringPtrFromEnum`: the name of the first entry whose value matches, or
  null (also when the count is 0).
* `FormatBuffer`'s unit-15 case: the enum string is copied into the buffer
  with its capacity; a missing name or a failed copy abandons.

Ported: `EnumEntry`, `string_ptr_from_enum` and `format_buffer_enum` in
`css_parser.h`/`css_parser.cpp`.

Tests: the first and second entries, a missing value, an empty descriptor,
a successful copy (`blue`), a missing name, and a truncated copy (capacity 2
leaves `r`).

Limits: the other FormatBuffer cases still need the property-descriptor
treatment object, which is not modeled.

## 251. NumberFromString's digit-buffer assembly

No new IDA session: this reads the saved `NumberFromString` dump
(`work/edgehtml.unitvalue.pseudocode.txt`, `0x18036C520`) in full.

Recovered:
* With a positive exponent and text left after the unit name, the exponent
  is absorbed into the digit run: `n = min(exponent, len - unit_len -
  digit_count)`, the unit offset grows by `n` and the rest stays for the
  mantissa adjustment.
* The cut position is `digit_count + unit_offset`, or `capacity - 1` when
  that does not fit.
* The truncated-digit class is taken from the text at that position (0 when
  the position is outside the text or the text exceeds the capacity), the
  text is terminated there, a shorter text is zero-padded up to it, and
  leading zeros are skipped keeping one.

Ported: `NumberBuffer` and `assemble_number_buffer` in
`css_parser.h`/`css_parser.cpp`, reusing `get_truncated_digits`.

Tests: `12.5px` -> `12.5` (the dropped `px` classifies as 1 because `p` is
above `5`), exponent absorption (`1.5e` stays with 0 left), clamping
(3 left of 5), a negative exponent keeping the text at `1.` with class 1, the
leading-zero skip (`000.5` -> `0.`), and zero-padding a short text (`1` ->
`10` at capacity 4).

Every first expectation of mine was wrong because I misread where the buffer
is cut; the port follows the recovered rules and the tests now assert them.

Limits: the surrounding NumberFromString control flow (the rounding decision
that consumes this buffer) is still not ported as a whole.

## 252. NumberFromString's storage gate

No new IDA session: this reads the saved `NumberFromString` dump
(`work/edgehtml.unitvalue.pseudocode.txt`, `0x18036C520`) from §194.

Recovered:
* The rounding decision itself is the already-ported `css_round_truncated`
  (§202-203): the digit count is taken from the positive mantissa, the
  threshold depends on the truncated-digit class, and the value is
  incremented (or decremented for a '-') only when the class qualifies.
* The storage gate: the treatment byte at +41 can veto a non-zero value
  without a unit (bit 2 set, byte positive, bits 0x19 clear) unless the byte
  at +40 has bit 0; a +42 byte with bit 2 also vetoes a zero value without a
  unit.

Ported: `should_store_number` in `css_parser.h`/`css_parser.cpp`.

Tests: the default store, the +41 veto and its +40 override, the unit and
zero-value escapes, a negative +41 byte, the 0x19 bits, and the +42 veto for
a zero value with the unit and non-zero escapes.

Limits: this is the last clearly separated piece - the whole
NumberFromString body still interleaves the buffer, sign and exponent
variables in ways the Hex-Rays listing merges, so a full port would need
more assembly reading.

## 253. GetRootFontHeightInTwips (not ported)

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`Tree::ElementNode::GetRootFontHeightInTwips` (`0x180158A60`):
`work/edgehtml.rootfont.pseudocode.txt`.

Recovered:
* The default is 240 twips (12 pt), returned when the node has no markup or
  no root font.
* Otherwise it walks the tree preorder to the root font element (checking
  the element-type table at `0x181167680`, 14 dwords per tag), flushes tree
  changes, validates the formats, resolves the ICF, and returns
  `CCharFormat::GetFontHeightInTwips` for the resulting char format.

No code change: everything after the 240 default is tree/format-cache/TLS
machinery (`CFormatCache`, `CCharFormat`, `TreeChangeManager`,
`ComputeFormatsHelper`) that this port does not model. The same boundary
was hit by §227, §232 and the calc layout chain: the remaining functions
live in the layout model, and a faithful port of them needs that model
first.

Next direction to consider: return to a self-contained subsystem (e.g. the
HTML parser's in-body head handling or the form-validation helpers) rather
than continuing down the layout model.

## 254. CloseHeader's element family resolved

No new IDA session: the `CInBodyInsertionMode::CloseHeader` body comes from
the saved `work/edgehtml.tree2.pseudocode.txt`, the tag table and family list
were read from the DLL with direct section reads (zero IDA), and a call-
encoding scan of the executable sections found no direct caller.

Recovered:
* The element table at `0x181167680` holds 56-byte records: a flag dword at
  +0, a function pointer at +8, the lowercase name at +24 and the uppercase
  name at +32.
* The family list at `0x1814C2838` is `{47, 48, 49, 50, 51, 52, 0}`, which is
  `h2, h3, h4, h5, h6, head`. `h1` (46) is not in it and has different flags
  (bit 1 clear, like `frameset`), while `h2..h6` and `head` share
  `flag0 = 0x008800d2`.
* `CloseHeader` scans the open-element stack, marks the family, breaks on the
  first element whose +0 flag has bit 2, reports parse errors 1509 (none
  found) and 1508 (current node is not the token's tag), then pops elements
  until a family member is popped.
* MSEdge+'s in-body end-tag handling for `h1..h6` already matches the heading
  part (in-scope test, implied end tags, pop until a heading). The `head`
  family member would make `</head>` in body pop through `head` as well, but
  the caller is dispatched indirectly (no direct call was found), so that
  behavior is not ported without confirmation.

No code change: the only new behavior would be the unconfirmed `</head>`
case.

## 255. CloseHeader's </head> behavior ported

No new IDA session: the `CloseHeader` body is from the saved tree2 dump, the
dispatch table was read from the DLL directly (zero IDA, §254).

Recovered:
* The tag-id dispatch table at `0x13ecc80` holds {tag id, handler} pairs;
  ids 47..52 (`h2..h6`, `head`) all map to `CInBodyInsertionMode::CloseHeader`
  (`0x18018D1D0`), which confirms `</head>` reaches it.
* `CloseHeader` pops elements until one of that family has been popped,
  stopping when `PopElement` refuses (the root).

Ported: the `</head>` end tag in `handle_in_body` (`lib/html_parser.cpp`)
now pops until `head` or `h2..h6` was popped, never past the root. The
parse errors 1509/1508 are not modeled (the port reports no errors).

Tests: `<html><body><p id=a>x</head><p id=b>y` leaves the later `<p>` under
`html`, because `</head>` collapsed the stack to the root - the EdgeHTML
behavior, where the modern HTML5 algorithm would ignore the stray end tag.

Limits: the `h1` end tag uses a different handler (`0x1804C13C0`, shared
with several tags), which the port does not model; its existing HTML5
handling is unchanged.

## 256. CloseUpToTargetWithScope

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped the
`CHtmTag` overload (`0x1804C13C0`):
`work/edgehtml.h1.pseudocode.txt`; the real `ELEMENT_TAG` overload
(`0x1804C13D0`) was read from the DLL with `objdump` (zero IDA).

Recovered:
* The `CHtmTag` overload only forwards `*((_DWORD *)tag + 1)` - the token's
  tag id - to `CloseUpToTargetWithScope(ELEMENT_TAG)`.
* The real routine special-cases tag ids 67 (0x43) and 87 (0x57,
  frameset), scans the open-element stack from the top for the tag
  (`element[+0x78] >> 16`, the same field `CloseHeader` reads), compares
  the current node's 16-bit tag id with it, and then calls the pop routine at
  `0x1804C1610`. The cold branches (parse errors) were not decoded.

No code change: this is the generic "close up to the target with scope
checks" algorithm that MSEdge+'s existing end-tag path already implements;
nothing in the window adds a behavior the port lacks.

## 257. PopElement and TryConsumeColorValue

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CHtml5TreeConstructor::PopElement` (`0x1804C1610`):
`work/edgehtml.poprtn.pseudocode.txt`. `TryConsumeColorValue` comes from
the saved `work/edgehtml.trycolor.pseudocode.txt` (zero IDA for it).

Recovered:
* `PopElement` pops the top open element and then does tree bookkeeping:
  the hpX pop when the element is the hpx element, selection-boundary
  updates, a `CNotification` (type 44) for elements whose descriptor has
  bit 0x200000, container-length adjustment, cycle batching and the
  after-body pointer. Nothing in it is a self-contained algorithm - it is
  all the live tree/selection model.
* `TryConsumeColorValue` dispatches on the current token kind: ident (1),
  hash (24) and 57 go to the text parser, function (42) to the function
  parser, number (2) and dimension (38) only when flag bit 0 is set, and
  anything else is rejected.

Ported: `ColorConsumeTarget` and `try_consume_color_value_target` in
`css_parser.h`/`css_parser.cpp`.

Tests: every dispatched kind, the flag gating of number and dimension, and
an unknown kind.

No port for `PopElement`: its behavior is the tree/selection model, which
this port does not model (the same boundary as §227, §253 and §256).

## 258. TryConsumeColorText

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`TryConsumeColorText` (`0x18043D860`) and `TryConsumeColorFunction`
(`0x18036A3F0`): `work/edgehtml.colortext.pseudocode.txt`.

Recovered:
* `TryConsumeColorText` takes the current token: when it carries string
  data the text is its span (prefixed with `#` for hash (24) and kind 57),
  otherwise the token's own text. The color is parsed with ParsingFlags
  `4 * (bit 0) + 8` - that is `NoTrim` plus `HexFallback` when bit 0 is set -
  only when the length fits 0x7FFFFFFF, and the token is consumed on success.
* `TryConsumeColorFunction` parses `rgb`/`rgba`/`hsl`/`hsla`, converting each
  component with `UnitValueToRgb` / `UnitValueToHslPercent` (hsl goes through
  `GetRGBFromHSL`), packing the result and clamping the alpha to 0..1.

Ported: `try_consume_color_text` in `css_parser.h`/`css_parser.cpp`,
reusing the existing `CColorValue::from_html_string`.

Tests: the `red` ident, hash `ff0000` -> `#ff0000`, kind 57 with bit 0,
a rejected number token and a rejected unknown name (never consumed).

Limits: `TryConsumeColorFunction` needs `TryConsumeUnitValueOrReducibleFunction`,
`UnitValueToRgb`, `UnitValueToHslPercent` and `GetRGBFromHSL`, none dumped.

## 259. The HSL/RGB helpers

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`UnitValueToRgb` (`0x180369F40`), `GetRGBFromHSL` (`0x180306CE4`) and
`UnitValueToHslPercent` (`0x18030696C`):
`work/edgehtml.rgbhsl.pseudocode.txt`. `GetRGBFromHue` (`0x180306D94`) was
read from the DLL with `objdump` (zero IDA).

Recovered:
* `UnitValueToHslPercent`: `MulDiv(GetValueHelper, 10, 100)` clamped to
  [0, 1000].
* `GetRGBFromHue`: the hue is normalized to [0, 360); below 60 the channel is
  `min + MulDiv(max - min, 6 * hue, 360)`, below 180 it is `max`, below 240
  `min + MulDiv(max - min, 6 * (240 - hue), 360)`, otherwise `min`; the
  result is `MulDiv(channel, 255, 1000)`.
* `GetRGBFromHSL`: with saturation, `max` is `MulDiv(l, s + 1000, 1000)` below
  lightness 500 and `l + s - MulDiv(l, s, 1000)` otherwise, `min = 2l - max`,
  and the three channels use the hue offsets +120, 0, -120; zero saturation
  gives `MulDiv(l, 255, 1000)` on all three.
* `UnitValueToRgb`: `%` goes through `GetPercentValue(value, 255, false)`,
  other units through `GetUnscaledUnitValue`; the result is clamped to
  0..255.

Ported: `unit_value_to_hsl_percent`, `get_rgb_from_hue`, `get_rgb_from_hsl`
and the `%` path of `unit_value_to_rgb` in `css_parser.h`/`css_parser.cpp`.

Tests: hsl percent (25, clamped 0 and 1000), the hue channel at 0/60/120/180/
240 with normalization (-120, 400 -> 170), gray 128, pure red, and
`UnitValueToRgb` for 50% (128), 100% (255) and the unresolved non-`%` unit.

Limits: `GetUnscaledUnitValue` is not recovered, so `unit_value_to_rgb`
returns false for every non-`%` unit.

## 260. GetUnscaledUnitValue

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CUnitValue::GetUnscaledUnitValue` (`0x180369F80`):
`work/edgehtml.unscaled.pseudocode.txt`.

Recovered:
* unit type 0 returns 0;
* int storage uses the low 16 bits of the TypeNames integer scale: 0 when
  that is 0, else `value / scale` (a separate `/ 10000` for scale 10000);
* float storage truncates the float and rounds half-up
  (`fmodf(v, 1.0f) < 0.5f` keeps the truncation) - the unit scale is not
  applied on this path.

Ported: `get_unscaled_unit_value` in `css_parser.h`/`css_parser.cpp`, and
`unit_value_to_rgb` now uses it, so that function is complete.

Tests: unit 0 (0), px int 250 (2), px float 2.5 (3) and 2.4 (2), unit 12
int 25000 (2), zzz 42, and the rgb path for px float 100.0 (100).

Limits: none for this function - both storage kinds are recovered.

## 261. TryConsumeUnitValueOrReducibleFunction's decision

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`TryConsumeUnitValueOrReducibleFunction` (`0x18036A8B0`):
`work/edgehtml.consumeuv.pseudocode.txt`.

Recovered for number (2) and percentage (37) tokens:
* treatment+40 bit 3 sets the result value's float flag;
* treatment+42 bit 0 skips leading whitespace;
* the numeric path applies when the first remaining char is a digit, '+'/'-',
  '.'/'-' or '*'/'+' (`(c-'0') <= 9 || (c-'-') <= 1 || (c-'*') <= 1`), and a
  failed `NumberFromString` does not fall back;
* otherwise the enum path runs when a descriptor is present
  (`EnumFromString`, then `SetValue(..., 15)`).

Function tokens (42) go to `TryConsumeReducibleFunctionValue`; everything
else to `TryConsumeTypedValue<CUnitValue>`.

Ported: `UnitValueTextTarget`, `UnitValueTextResult` and
`unit_value_text_target` in `css_parser.h`/`css_parser.cpp`.

Tests: digits, a sign, a leading '.', '*', the space-skip with and without
the skip bit (the latter recording the float flag), an ident, a missing
descriptor and an empty text.

Limits: `NumberFromString` is still not ported as a whole, and
`TryConsumeReducibleFunctionValue` / `TryConsumeTypedValue` are not dumped.

## 262. CUnitValue::FromString

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`TryConsumeTypedValue<CUnitValue>` (`0x1802D6554`) and
`TryConsumeReducibleFunctionValue` (`0x1808327F4`):
`work/edgehtml.consume2.pseudocode.txt`. `FromString` comes from the saved
`work/edgehtml.unitvalue.pseudocode.txt`.

Recovered and ported (`FromString`, `0x180369E50`):
* treatment+40 bit 3 sets the value's float flag;
* treatment+42 bit 0 skips leading whitespace (bounded by the length);
* text starting with a digit, '+', '-', '.', '*' or '+' goes to
  `NumberFromString`;
* otherwise the enum descriptor must parse it (`exact` from treatment+40
  bit 2), storing a unit-15 value, or E_INVALIDARG is returned.

Ported: `FromStringResult` and `from_string` in
`css_parser.h`/`css_parser.cpp`, reusing `enum_from_string` and
`set_unit_value`.

Tests: a descriptor ident (`blue` -> unit 15, 9), a numeric start, the float
flag set before the numeric path, a trimmed ` red` matching and the
untrimmed one failing, and a missing descriptor.

Limits: `TryConsumeTypedValue` itself needs the token buffer collection, and
`TryConsumeReducibleFunctionValue` needs the calc holder and
`Css3Calc::EvaluateToUnitValue`; `NumberFromString` is still not ported as a
whole (the numeric path is reported as Number).

## 263. EvaluateToUnitValue; CollectOneComponentIntoBuffer mapped

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CollectOneComponentIntoBuffer` (`0x180369470`) and
`Css3Calc::EvaluateToUnitValue` (`0x18080B894`):
`work/edgehtml.collect.pseudocode.txt`.

Recovered:
* `EvaluateToUnitValue` is only `EvaluateExpression(this, ctx, result) == 0`.
* `CollectOneComponentIntoBuffer` collects one CSS component into a
  `CBuffer`: numbers and percentages append the token text, hash and kind 57
  tokens get a `#` prefix, url tokens are wrapped in `url(...)`, and a
  function token is followed to its matching `)` with space separation and
  nesting counters; an unbalanced or unappended token clears the buffer and
  fails. It needs the `ICssTokenStream`/`CBuffer`/`CssToken` model.

Ported: `evaluate_to_unit_value` in `css_parser.h`/`css_parser.cpp`, reusing
`evaluate_expression`.

Tests: `[a, b, +]` and a single element succeeding, and two leftover
elements or an empty array failing.

Limits: `CollectOneComponentIntoBuffer` is not ported - the token stream
interface it walks (`AppendTokenToBuffer`, `StringSpan`, the peek/consume
vtable) is not modeled by the port.

## 264. AppendTokenToBuffer

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`AppendTokenToBuffer` (`0x18036D2F0`):
`work/edgehtml.appendtok.pseudocode.txt`.

Recovered (token kind -> appended text):
* ident (1): the decoded string; number (2): the numeric text;
* 4/5/6/7/12: the raw source text; 17: `(`; 18: `)`;
* string (23): `"` text `"`; hash (24) and 57: `#` text;
* 30: `[`; 31: `]`; percentage (37): numeric text + `%`;
* dimension (38): numeric text + unit; url (39): `url(` text `)`;
* function (42): text + `(`; anything else appends nothing.

Ported: `append_token_to_buffer` in `css_parser.h`/`css_parser.cpp`, using
the repo's `CssToken` (whose type ids match the DLL's) and the tokenizer
input for the raw spans.

Tests: ident, number, a raw `-` span, a quoted string, a hash id, `50%`,
`2cm`, `url(a.png)`, `rgb(`, `[`, and a delimiter appending nothing.

Limits: the DLL's buffered-string path (`EnsureStringBuffered`) is not
modeled - the repo's token already holds the decoded string.

## 265. NumberFromString's tail composed

No new IDA session: the saved `NumberFromString` dump
(`work/edgehtml.unitvalue.pseudocode.txt`, `0x18036C520`) is now read end to
end, and the merged fractional-tail variables resolve against the pieces
already established in §202-203 and §251-252.

Recovered tail (LABEL_57 to the store):
* the mantissa is rounded by `css_round_truncated` with the sign taken from
  `has_sign` and the first digit character (no sign or '+' increments, '-'
  decrements);
* a zero value with unit '*' (11) becomes 100;
* the remaining exponent is applied with `adjust_mantissa` (divide for a
  negative exponent, saturating multiply otherwise);
* `should_store_number` decides storage; otherwise the pending error
  (E_INVALIDARG) is returned;
* the value is stored with `set_unit_value` (unit byte plus int or
  scaled float), and success returns 0.

Ported: `number_from_string_tail` in `css_parser.h`/`css_parser.cpp`,
composing `css_round_truncated`, `adjust_mantissa`, `should_store_number`
and `set_unit_value`.

Tests: no rounding (5), class-5 always rounding (6), class 1 with 7 digits
(1234568) versus 6 (unchanged), the '-' decrement (4), a zero '*' value
(100), a positive exponent (500) and a negative one (5), and the gate veto
returning the error without touching the value.

Limits: the front half of NumberFromString (unit adjustment, the legacy
path and the digit scan) still interleaves merged variables with the parse
context; its recovered pieces are ported individually (§194-195, §251-252,
§260-262).

## 266. FormatBuffer and FormatCStrAppend

No new IDA session: `FormatBuffer` (`0x180357730`) and `FormatCStrAppend`
(`0x18005E29C`) come from the saved `work/edgehtml.fmtbuf.pseudocode.txt` and
`work/edgehtml.fmt.pseudocode.txt`. The TypeNames record fields were read
directly from `edgehtml.dll` at `0x1812B1B50` (`.rdata`, file offset
`0x280AD50`), and `FormatShiftedNumber` (`work/edgehtml.format.pseudocode.txt`)
reads its decimal count at `desc+10` - the high word of record+8.

Recovered:
* The value is rounded first: for a float value `float_scale * f` is
  truncated and incremented when its fraction is at least 0.5; otherwise the
  integer value is used.
* By unit: 0 gives an empty text; 11 copies `*` then the decimal; 13 is the
  plain decimal; 14 writes `+` for a non-negative value then the decimal; 15
  is the enum name (`StringPtrFromEnum`); 23 is the calc string from
  `CCssCalcHolder::CalcFromIndex`; every other type formats through its
  TypeNames record.
* The default path decides whether to append the unit name: never for types
  12/13; otherwise, unless `a5` is set, the treatment byte at +40 is negative
  or the legacy value (treatment+32 through
  `SetLegacyShiftedAndMaskedValue`) matches the type (or is 0 with type 9).
  A float value goes through `FormatFloatNumber`, an integer through
  `FormatShiftedNumber` with the `<0d>` text.
* `FormatCStrAppend` is only `FormatBuffer` into a 128-code-unit buffer and
  `CStr::Append`.

Ported: `FormatBufferResult`, `format_buffer` and `format_cstr_append` in
`css_parser.h`/`css_parser.cpp`. `CssUnitInfo` gained the real `decimals`
field and `CssParseTreatment` the dword at +32 (`legacy_value`).

Tests: unit 0 empty; `150` as `*` -> `*150`; `-42` -> `-42`; unit 14 `+7`
and `-5`; the enum name and its missing-value failure; unit 23 reported
unsupported; px `150` -> `1.5` (legacy 0 matches px) and `1.5px` when kept;
a legacy type 9 also suppressing the name; treatment+40 bit 7 skipping that
check; a float `1.5` -> `1.5` / `1.5px`; and `FormatCStrAppend` appending
`2.5px` twice while leaving the text unchanged on failure.

Limits: unit 23 needs the `CCssCalcHolder`, which is not modeled; the
`<0d>` text is produced directly instead of through the `Format` engine.

## 267. ApplyScalarToCalcStackGroup

No new IDA session: `ApplyScalarToCalcStackGroup` (`0x18041F804`) comes from
the saved `work/edgehtml.simplify2.pseudocode.txt`.

Recovered: for every element of the group whose kind (+0) is 0, take its float
value (`GetFloatValueInternal` when stored as a float, NaN otherwise), apply
the scalar with the opcode (4 multiply, 5 divide, 6 fmod, anything else
abandons), and store it back with `SetFloatValueHelper`. Elements of other
kinds (operators) are skipped.

Ported: `apply_scalar_to_calc_stack_group` in `css_parser.h`/
`css_parser.cpp`, reusing `get_float_value_internal` and
`set_float_value_helper`.

Tests: a three-element group (`2.0f`, an operator `100.0f`, `4.0f`) multiplied
by 3, divided by 4 and taken modulo 2, with the operator element untouched
throughout, and an unknown opcode leaving the values unchanged.

Limits: none for this helper; its callers (`SimplifyBinaryOp` and
`MergeCalcStackGroups`) remain unported - `MergeCalcStackGroups` also needs
`CompareCalcStackElements`, which is not dumped.

## 268. CompareCalcStackElements, GetUnitValueTypeIndex, MergeCalcStackGroups

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CompareCalcStackElements` (`0x18041FC60`):
`work/edgehtml.compare.pseudocode.txt`. `GetUnitValueTypeIndex`
(`0x18041FCA8`), its neighbour, was not in that dump; it was recovered from
the DLL's assembly with `objdump` (zero IDA), decoding the switch and the
remote thunks at `0x180677CE6`-`0x180677D27`. `MergeCalcStackGroups`
(`0x18041FA3C`) comes from the saved `work/edgehtml.simplify2.pseudocode.txt`.

Recovered:
* `GetUnitValueTypeIndex` maps the unit type to a class index: 1->9, 2->8,
  3->6, 4->2, 5->7, 6->3, 7->4, 8->10, 9->10, 10->16, 12->0, 13->0, 16->12,
  17->15, 18->14, 19->13, 20->1, 21->11; every other type abandons.
* `CompareCalcStackElements`: an operand (kind 0) is less than a
  non-operand; two operands compare by their type index; a non-operand is
  never less.
* `MergeCalcStackGroups`: sort the group; fold adjacent operands of the
  same unit type by summing their float values (a zero unit contributes
  NaN); write the merged operands to the front; pad with kind-2 zero
  elements until the count is `2*n-1`; set every element's group length to
  its index.

Ported: `get_unit_value_type_index` (returning -1 for the abandonment path),
`compare_calc_stack_elements` and `merge_calc_stack_groups` in
`css_parser.h`/`css_parser.cpp`.

Tests: the type indices for px, em, %, cm and an unlisted deg; the operand
ordering (em before px, an operand before an operator, an operator never
first); and a merge of three operands (em 3.0f, px 1.0f, px 2.0f) yielding the
em operand, the folded px 3.0f, one kind-2 pad, and group lengths 0,1,2.

Limits: the sort is `std::sort`, whose permutation of equal elements may
differ from the DLL's MSVC `_Sort`.

## 269. SimplifyBinaryOp, AreCloseF and SimplifyPostfixExpression

No new IDA session: `SimplifyBinaryOp` (`0x18041F8A0`) comes from the saved
`work/edgehtml.simplify2.pseudocode.txt`, but its pseudocode has merged
variables, so the control flow was decoded from the DLL's assembly with
`objdump` (zero IDA), together with `AreCloseF` (`0x1803B3010`) and its
constants (1e-4f at `0x18154AA30`, 0.01f at `0x18154AA94`).
`SimplifyPostfixExpression` (`0x18041FF18`) is from
`work/edgehtml.simplify.pseudocode.txt`.

Recovered:
* `AreCloseF(a, b)`: true when both magnitudes are below 1e-4, otherwise
  `max(|a|,|b|) * 0.01f > |a-b|`.
* `SimplifyBinaryOp` (opcode is the operator element's kind): add merges the
  groups when both sides have the same number-ness; subtract scales the right
  group by -1 then merges; multiply scales the left group by the right sum when
  the right is a number, otherwise (left a number) scales the right group by
  the left sum and copies it over the left; divide/fmod require a non-zero
  number on the right and scale the left group; an unknown opcode abandons.
* `SimplifyPostfixExpression`: no-op once a flag is set, else
  `EvaluatePostfixStack` with `SimplifyBinaryOp` and a zeroed context, setting
  the flag on success.

Ported: `are_close_f`, `simplify_binary_op` and `simplify_postfix_expression`
in `css_parser.h`/`css_parser.cpp`.

Tests: the closeness cases (both tiny, relative matches at 1 and 100, the
non-matches, one tiny and one not); add 2+3 and the mismatched pair; subtract
2-3; multiply with a numeric right and with a numeric left (checking the copy);
divide 6/3 and by zero; fmod 7%3; an unknown opcode; and a full
`2 + 3` postfix simplification to one element, with the second call a no-op.

Limits: when a group cannot be converted to pixels `get_calc_stack_group_float_sum`
reports failure and the port returns 2 (the DLL would continue with its
partial float sum); `std::sort` inside the merge may order equal elements
differently from the DLL's `_Sort`.

## 270. EnsureSimplifiedAndSerialized

No new IDA session: `EnsureSimplifiedAndSerialized` (`0x18005E16C`) comes from
the saved `work/edgehtml.serializer.pseudocode.txt`, and its call arguments
were pinned from the DLL's assembly with `objdump` (zero IDA).

Recovered:
* Once (the serialized flag at +121), it simplifies the element array
  (`SimplifyPostfixExpression`), then builds `calc(` + operands + `)` in the
  CStr at +24, joining operands with ` + `.
* Every operand element (kind 0) is assigned into a float-valued CUnitValue;
  when its unit is 8 it is converted with `ConvertToUnitType(info, 9, 0, 1, 1,
  1)` - target px, the four long arguments 0,1,1,1 - and formatted with
  `FormatCStrAppend` keeping the unit name.
* The treatment is `SParseAndFormatTreatment::LengthNumberPercentageStylesheet`
  at `0x1817025A8`. That address lies in the zero-filled tail of `.data`
  (offset `0x2E5A8`, past the raw size `0x2D400`), so every field
  (legacy value, flags at +40/+41/+42) is zero at runtime.

Ported: `CalcSerializerState` and `ensure_simplified_and_serialized` in
`css_parser.h`/`css_parser.cpp`, composing `simplify_postfix_expression`,
`assignment_helper`, `convert_to_unit_type` and `format_cstr_append`.

Tests: `1.5px + 2.5px` simplifies and serializes to `calc(4px)`, a second call
is a no-op, and a `px, em, add` postfix stack merges to `calc(2em + 1px)`
(the operands sorted by type index and joined by ` + `).

Limits: the unit-8 conversion uses the recovered `ConvertToUnitType` paths;
`CCssCalcHolder` (unit 23) remains unmodeled, so a calc operand of that unit
is reported unsupported by `format_buffer` and simply appends nothing.

## 271. IsEqualHelper

No new IDA session: `CTypedValue::IsEqualHelper` (`0x1804FB4B0`) comes from
the saved `work/edgehtml.typedvalue.pseudocode.txt`.

Recovered: values of different unit types are never equal; when neither is
stored as a float the raw ints are compared; otherwise both are compared by
their internal float (unit 0 yields NaN, so two such float values differ).

Ported: `is_equal_helper` in `css_parser.h`/`css_parser.cpp`.

Tests: equal and differing ints, different units, a float `1.5f` equal to the
int `150` of unit px (and `1.6f` not), two unit-0 float values differing
(NaN), and two equal unit-0 ints matching.

## 272. IsCalcStackGroupValid

No new IDA session: `CssCalcExpressionHelpers::IsCalcStackGroupValid`
(`0x18041F9D8`) comes from the saved
`work/edgehtml.simplify.pseudocode.txt`.

Recovered: with `half = count >> 1`, every element at index 0..half must be an
operand (kind 0) whose group length equals its index, and every element after
that must be an operator (kind 2) with the same index match. The DLL reads
element 0 even for an empty count; the port reports an empty group as valid
without reading.

Ported: `is_calc_stack_group_valid` in `css_parser.h`/`css_parser.cpp`.

Tests: a valid `value, value, operator` group, a one-element prefix, a
non-operator tail, a mismatched group length, a non-operand head, and a
two-operand group.

## 273. ValidatePostfixExpression

No new IDA session: `Css3Calc::ValidatePostfixExpression` (`0x18041F780`)
comes from the saved `work/edgehtml.calc2.pseudocode.txt`.

Recovered: simplify the element array first and return its error; then the
array must pass `IsCalcStackGroupValid` (else E_FAIL); when treatment+41 bit 0
is set the whole group must also be a number (`IsCalcStackGroupANumber`), else
E_FAIL. The treatment+40 bit-0 check is present in the DLL but does not change
the outcome (both branches end at the same place), so it is reproduced
verbatim.

Ported: `validate_postfix_expression` in `css_parser.h`/`css_parser.cpp`,
composing `simplify_postfix_expression`, `is_calc_stack_group_valid` and
`is_calc_stack_group_a_number`.

Tests: a valid `2 + 3` number group passing; a single px operand rejected
with E_FAIL when treatment+41 bit 0 is set (with treatment+40 either 0 or 1),
and accepted when it is clear; and a lone operator returning E_FAIL from the
simplifier.

## 274. IsEmptyOrIsValidNumber and SanitizeEmailValue

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CCssCalcHolder::CalcFromIndex` (`0x180260298`) and
`GetCalcFromIndex` (`0x18025FF8C`):
`work/edgehtml.calcholder.pseudocode.txt`. They are a thread-local
`CDataCacheBase` lookup (with a `std::set<long>` membership check) and abandon
when the index is absent - the calc holder is a cache pool, not a simple
array, so nothing was ported from them this turn.

`IsEmptyOrIsValidNumber` (`0x1800D30B0`) and `SanitizeEmailValue`
(`0x1802DD94C`) come from the saved `work/edgehtml.numemail.pseudocode.txt`;
the latter's merged variables were decoded from the DLL's assembly with
`objdump` (zero IDA), including its two out-of-line thunks.

Recovered:
* `IsEmptyOrIsValidNumber`: empty text clears the normalized string and is
  accepted; otherwise `IsValidNumber` decides (already ported).
* `SanitizeEmailValue`: walks the text, normalizing every CSS whitespace
  character to a space. A run of whitespace is written in full only when a
  non-space was seen before and it does not precede a comma with `strip_comma`;
  leading/trailing runs are dropped. With `strip_comma` a comma resets the
  "seen" state. The text is terminated and its length set; the new length is
  returned.

Ported: `is_empty_or_valid_number` and `sanitize_email_value` in
`dom.h`/`dom.cpp`, the latter using the ported `CssTokenizer::is_space`.

Tests: empty text clearing the normalized string, `1.5` accepted and `abc`
rejected; `"  a  b  "` -> `"a  b"` (the run is kept, the ends dropped),
`"a , b"` kept without `strip_comma` and `"a,b"` with it, leading `\t\n`
dropped, and an all-whitespace text becoming empty.

## 275. IsTemporaryDISPID

No new IDA session: `CMarkup::IsTemporaryDISPID` (`0x18033A0F8`) comes from
the saved `work/edgehtml.tempdispid.pseudocode.txt`.

Recovered: a DISPID is temporary when the wrapped range test
`(unsigned)(dispid + 2147412099) <= 0x36` holds and bit
`(dispid - 125) & 63` is set in the mask `0x600000049C0007` - or when it is one
of the fixed values -2147411920, -2147412003, -2147411873, -2147411872 or
-2147411853. All of these lie in the internal `0x8001xxxx` DISPID space
(e.g. -2147412099 is `0x8001177D`).

Ported: `is_temporary_dispid` in `dom.h`/`dom.cpp`, next to
`is_internal_dispid`.

Tests: the five fixed values, two values of the masked range
(`0x8001177D`/`0x8001177E`), and the non-temporary 0, 1, 125 and 0x1234,
checking that a temporary DISPID is also an internal one.

## 276. Css3Calc::GetString

No new IDA session: both `GetString` overloads (`0x18080B8F0` virtual,
`0x18080B8B4` buffer) come from the saved
`work/edgehtml.calcstr.pseudocode.txt`.

Recovered:
* The virtual `GetString` calls `EnsureSimplifiedAndSerialized(this, nullptr)`
  and returns `this[3]` - the serialized text at +24.
* The buffer overload calls the virtual one and then
  `StringCchCopyW(buffer, 0x80, text)` (a fixed 128-code-unit capacity).

Ported: `get_calc_string` and `get_calc_string_to_buffer` in
`css_parser.h`/`css_parser.cpp`, reusing `ensure_simplified_and_serialized`
and `string_cch_copy_w`.

Tests: `1.5px + 2.5px` -> `calc(4px)`, the cached second call, the buffer copy,
a unit-8 operand with a null CUnitInfo returning null (and E_FAIL from the
buffer overload), and the same operand succeeding when an info is supplied.

Limits: the DLL passes a null `CUnitInfo` and would dereference it for a
unit-8 operand; the port simplifies first and reports that case (null)
instead of reproducing the crash. The info parameter is the port's explicit
stand-in for that null.

## 277. CollectOneComponentIntoBuffer and the token-stream model

No new IDA session: `CollectOneComponentIntoBuffer` (`0x180369470`) comes
from the saved `work/edgehtml.collect.pseudocode.txt`.

Recovered: the stream interface it uses is four vtable slots - current token,
advance, skip and at-end - and within this function advance and skip both just
move past the current token, so the port models them as one. Then:
* a number/percentage/dimension is appended; a leading '-' is kept and a
  leading '+' dropped, and either must be followed by a numeric token;
* a hash (24) or hash id (57) becomes '#' + its text, a url becomes
  `url(...)`;
* a function collects tokens to its matching ')' (counting nested functions
  and '('), turning skipped whitespace into a single space;
* any other token, an unbalanced function or a failed append clears the
  buffer and fails; the stream is advanced once at the end when not at its end.

Ported: `CssTokenStreamModel` and `collect_one_component_into_buffer` in
`css_parser.h`/`css_parser.cpp`, reusing `append_token_to_buffer`. The raw
token spans index into a `source` argument (the DLL's token buffers its own
string).

Tests: a number; `-5` kept and `+5` dropped; a minus before an ident failing with
the buffer cleared; hash and hash id; a url; `rgb(1, 2)` with a whitespace and a
nested token stream; an unbalanced function failing; and a delimiter failing.

Limits: the stream is a cursor over a token vector, not the DLL's tokenizer-
backed `CssValueTokenStream`; the vtable slot identities are inferred from
their use here.

## 278. TryConsumeColorValue and ParseColorValue

No new IDA session: `TryConsumeColorValue` (`0x18043B5DC`) and
`ParseColorValue` (`0x1800E7044`) come from the saved
`work/edgehtml.trycolor.pseudocode.txt` and
`work/edgehtml.colorparse.pseudocode.txt`.

Recovered:
* `ParseColorValue` initializes a string reader, skips whitespace tokens
  (`while (NextToken() == 41)`), then dispatches.
* `TryConsumeColorValue`: ident (1), hash (24) and hash id (57) go to
  `TryConsumeColorText`; number (2) and dimension (38) only with flags bit 0;
  function (42) goes to `TryConsumeColorFunction`; anything else is rejected.
  A successful text parse consumes the token.

Ported: `ColorValueResult`, `try_consume_color_value` and
`parse_color_value` in `css_parser.h`/`css_parser.cpp`, reusing the ported
`try_consume_color_text` and the token-stream model.

Tests: whitespace skipped and an ident consumed; hash and hash id consumed; a
number rejected without flags bit 0 (and left in place) and reported
unsupported with it; a function reported unsupported; a delimiter rejected.

Limits: `TryConsumeColorFunction` (`0x18036A3F0`) is not ported - it needs
`TryConsumeUnitValueOrReducibleFunction` and several treatments - so the
function path is reported. The `has_string_data` argument is the port's
stand-in for the DLL's token flag (non-empty decoded text), and the numeric
token text (number plus '%' or the unit) is not mapped, so those kinds are
reported rather than mis-parsed.

## 279. TryConsumeTypedValue<CUnitValue>

No new IDA session: the template instantiation (`0x1802D6554`) comes from the
saved `work/edgehtml.consume2.pseudocode.txt`.

Recovered: when the buffer is empty it collects one component
(`CollectOneComponentIntoBuffer`); it then copies the treatment, setting bit 7
of treatment+41 when the flags bit 0 is set, takes the buffer text (empty when
null) and its length, and returns whether `FromString` succeeds. The enum
descriptor is the treatment's first qword.

Ported: `try_consume_typed_unit_value` in `css_parser.h`/`css_parser.cpp`,
reusing `collect_one_component_into_buffer` and `from_string`.
`CssParseTreatment` gained its `enum_desc` field (+0), read by `FromString`.

Tests: a pre-filled `red` buffer parsed as the enum value 7 without touching an
empty stream; an empty buffer collecting `blue` from the stream (value 9); a
numeric token rejected (its Number result is not a success); and a delimiter
rejected because it cannot be collected.

Limits: `FromString`'s numeric path needs the full `NumberFromString`, so a
number is rejected rather than parsed; the treatment struct models only the
fields the port uses.

## 280. TryConsumeUnitValueOrReducibleFunction

No new IDA session: `0x18036A8B0` comes from the saved
`work/edgehtml.consumeuv.pseudocode.txt`.

Recovered: for a number (2) or percentage (37) token it sets the value's
float flag from treatment+40 bit 3, trims leading `IsCharSpaceW` when
treatment+42 bit 0 is set (bounded by the length), tries `NumberFromString`
for text starting with a digit, sign or '*', and otherwise the enum
descriptor (storing unit 15); a function token (42) goes to
`TryConsumeReducibleFunctionValue`; any other token goes to
`TryConsumeTypedValue<CUnitValue>`.

Ported: `UnitValueConsumeResult` and
`try_consume_unit_value_or_reducible_function` in `css_parser.h`/
`css_parser.cpp`, reusing `enum_from_string`, `set_unit_value` and
`try_consume_typed_unit_value`.

Tests: an ident parsed through the typed path (enum value 7); a percentage
whose text is an enum name matched by the descriptor; a numeric text reported
unsupported with the float flag set from treatment+40 bit 3; a function
reported; a delimiter rejected.

Limits: the numeric path needs the full `NumberFromString` (its front half is
still unported) and `TryConsumeReducibleFunctionValue` is not modeled, so both
are reported rather than guessed. The token text for a number is taken from
`number_text` (the DLL reads the token's decoded string).

## 281. VTableDescToString

No new IDA session: `VTableDescToString` (`0x18034A580`) comes from the saved
`work/edgehtml.propdesclookup.pseudocode.txt`.

Recovered: shift the flags dword at +12 by 26; bit 2 (flags bit 28) indirects
the qword array once; bit 1 (bit 27) prefers the third entry then the second;
bit 0 (bit 26) prefers the second then the third; with neither, null.

Ported: `VTableDescView` and `vtable_desc_to_string` in `dom.h`/`dom.cpp`.

Tests: no flag -> null; bit 27 -> third, falling back to second; bit 26 ->
second, falling back to third; bit 28 indirecting to another array (null
without bit 27, and the third entry with it).

## 282. NumberFromString's buffer preparation

No new IDA session: `NumberFromString` (`0x18036C520`) from the saved
`work/edgehtml.unitvalue.pseudocode.txt`, cross-checked with `objdump`
windows of the DLL (zero IDA).

Progress on the front half:
* The validation branch structure was decoded from the assembly: the
  treatment+40 bit 6 / unit-mask / unit-matched rejection, the treatment+41
  bit 0 checks, the enum fallback for a digit-less non-'*' value, and the
  treatment+42 bit 4 / treatment+41 bits 2-3 gate before the value path.
* The mantissa assembly is the already-ported `css_parse_integer` (leading
  spaces, optional sign, `css_accumulate_digit` saturation, an alpha after the
  digits rejected, INT_MIN/INT_MAX saturation).
* The remaining middle (unit adjustment interacting with the legacy/quirks
  branches) is not yet ported.

Ported: `NumberBufferPreparation` and `prepare_number_buffer` in
`css_parser.h`/`css_parser.cpp` - the saved-pseudocode stage that adjusts the
unit's decimal count by a positive remaining exponent that fits, computes the
truncation index and its digit count (`get_truncated_digits`), terminates and
zero-pads the buffer, and reports the first significant digit.

Tests: px with 3 digits zero-padded to the decimal index; a positive exponent
extending the decimals (remaining 1) and a negative one not applied
(remaining 3); truncated digits counted from the index (`125967` -> `1259`,
one truncated digit); and leading-zero skipping (`0005` -> `5`, `000` -> `0`).

Limits: the helper is a stage of `NumberFromString` and is not yet wired into
`from_string`'s numeric path, which still reports Number.

## 283. CssToken::StringSpan

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`StringSpan` (`0x180438060`): `work/edgehtml.stringspan.pseudocode.txt`.

Recovered: when the token's +64 bit 0 is set it ensures the string is
buffered and returns the buffer's text and length (the object at +56, its
pointer at +0 and length at +24); otherwise it returns the raw source span at
+40/+48.

Ported: `string_span` in `css_tokenizer.h`/`css_tokenizer.cpp`. The port's
token always holds its decoded string, so a non-empty one stands for the
buffered case; otherwise the raw span is bounded by the source length.
`CollectOneComponentIntoBuffer`'s hash and url cases now use it instead of the
token string directly.

Tests: a token with a decoded string returning it; a token with only a raw
span (1,3) in "xyz12" returning "yz1"; and an out-of-range span returning an
empty view.

Limits: the +64 bit is modelled by "has decoded text" rather than by the
port's `flags` bit 0, whose meaning (escaped content) differs from the DLL's
buffered-string flag.

## 284. NumberFromString's value assembly

No new IDA session: `NumberFromString` (`0x18036C520`) from the saved
`work/edgehtml.unitvalue.pseudocode.txt`, with the port's own faithful
`parse_value_and_type` read to pin the buffer semantics.

Buffer semantics (from `parse_value_and_type`): `digit_count` counts the sign
and integer digits but not fraction digits, `buffer_len` every copied code
unit (sign, digits, and a '.' only when `allow_dot`, which
`NumberFromString` sets only for a float-stored value).

Recovered value assembly (LABEL_26):
* a float-stored value returns `SetFloatFromString` (already ported);
* otherwise the buffer is prepared (`prepare_number_buffer`), the significant
  digits parsed into a saturated int (`css_parse_integer` - the mantissa
  assembly), and the tail (`number_from_string_tail`) rounds, applies the
  exponent and stores the value;
* an empty digit run is only valid for unit '*', where the value becomes 100.

Ported: `number_from_string_value` in `css_parser.h`/`css_parser.cpp`,
composing `set_float_from_string`, `prepare_number_buffer`,
`css_parse_integer` and `number_from_string_tail`.

Tests (through the real `parse_value_and_type`): `12px` -> 1200, `50%` ->
5000, `-5px` -> -500, `0px` -> 0, the float `12px` -> 12.0f, and `1.5em` ->
150 (an int scan stops at the '.').

Limits: the gate and legacy unit adjustment that precede LABEL_26 are not yet
ported, so this is a stage of `NumberFromString`; `from_string`'s numeric path
still reports Number.

## 285. NumberFromString's gate and legacy unit adjustment; from_string wired

No new IDA session: `NumberFromString` (`0x18036C520`) from the saved
`work/edgehtml.unitvalue.pseudocode.txt`, with the gate, legacy and
dispatch branches decoded from `objdump` windows of the DLL (zero IDA),
including the out-of-line thunks at `0x18063CA00`-`0x18063CBC8`.

Recovered:
* The unit mask is `((~t41 & 8) | 0x60) >> 3` (12 or 13).
* After `ParseValueAndType`: reject when t41 bit 6 is set with the mask unit
  and a matched unit; the t41 bit 0 checks (an `ok` value, and digits
  differing from the buffer length for non-float values with t42 bit 3); a
  digit-less non-'*' value falls back to the enum descriptor or fails.
* The gate takes the value path when `!((t42 & 0x10) == 0 && (t41 & 0xC) == 0)`
  and the unit is the mask (or `ok` is set).
* Otherwise the legacy block: unit 13 with a sign and t41 bit 6 clear becomes
  14, then 14/13 is settled by t40 bit 4; a unit-range list (1, 2-8, 9, 12,
  16-20, 21) with t40 non-negative sends to the shared legacy path, while the
  dispatcher (10, 11, 13) checks t41 bits 1/5 or t40 bit 4; anything else goes
  straight to the value path. The legacy value at +32 (then +24) is unpacked
  with `SetLegacyShiftedAndMaskedValue`, defaulting to px (9).

Ported: `number_from_string` in `css_parser.h`/`css_parser.cpp` (with
`CssParseTreatment::field24` for +24), and `from_string`'s numeric branch now
calls it instead of reporting Number.

Tests: a zero treatment falling back to px (`12px` -> 1200); legacy values
keeping em (1200) and % (5000); the enum fallback (`red` -> unit 15, 7); t41
bit 2 turning a dispatched `50%` into E_INVALIDARG; t40 = 0x80 keeping px; the
float path (`12px` -> 12.0f); and `try_consume_typed_unit_value` accepting a
number (`12` -> px 1200).

Limits: `FromStringResult::Number` is no longer returned. The legacy block is
a transliteration of the decoded branches; the quirks/legacy interactions are
pinned by the tests above, not by running the original engine.

## 286. VTABLEDESC::SlowGetPropDesc

No new IDA session: `SlowGetPropDesc` (`0x18034A740`) comes from the saved
`work/edgehtml.propdesclookup.pseudocode.txt`, using the `VTableDescView`
added in §281.

Recovered: with `v2 = flags >> 26`, when bit 28 is clear the first entry is
returned only for owner 0 with bit 27 or owner 1 with bit 26; with bit 28 set
the first entry points to an array and owner 0 returns its first entry, owner
1 its second; every other owner is null.

Ported: `slow_get_prop_desc` in `dom.h`/`dom.cpp`.

Tests: no flag -> null; bit 27 -> owner 0 gets the entry, owner 1 null; bit 26
-> the reverse; bit 28 with an inner array -> owner 0 the first, owner 1 the
second, owner 2 null.

## 287. FastGetPropDesc and VTableDescToOMVersionedDesc

No new IDA session: both come from the saved
`work/edgehtml.omversion.pseudocode.txt`.

Recovered:
* `FastGetPropDesc`: the first entry, unless flags bit 28 is set, in which
  case that entry points to an array whose first (owner 0) or second (owner 1)
  entry is returned.
* `VTableDescToOMVersionedDesc`: when the version field
  `(flags >> 20) & 0x3F` is non-zero, walk the +16 chain to the entry whose
  version equals `version` (0 treated as 1), keeping the last one not above
  it; otherwise return the descriptor unchanged.

Ported: `fast_get_prop_desc` and `vtable_desc_to_om_versioned_desc` in
`dom.h`/`dom.cpp`; `VTableDescView` gained its +16 `next` field.

Tests: `FastGetPropDesc` without and with the indirect flag (owner 0/1); a
version chain 1 -> 3 -> 5 looked up with 3, 4, 0, 2 and 6, a descriptor with
version 0 returned unchanged, and a null descriptor.

## 288. CPtrBagVTable/Aggregate iterators

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CPtrBagVTable::CIterator::Next` (`0x1804DF958`) and `Start` (`0x1804DFA84`):
`work/edgehtml.bagiter.pseudocode.txt`. `CPtrBagVTableAggregate::CIterator::Item`
(`0x1801FDE7C`) and `Next` (`0x1804DF8FC`) come from the saved
`work/edgehtml.classdesc.pseudocode.txt`.

Recovered:
* `Start` stores the bag (when given) and the owner, then the owner's initial
  index from bag+14 (owner 0) or +16 (owner 1).
* Inner `Next` advances the entry index from the current entry's packed
  counts at +8: owner 0 takes `>> 12`, owner 1 the low 12 bits, masked to 12.
* Aggregate `Item` returns the inner bag's entry descriptor when the
  aggregate slot is non-null.
* Aggregate `Next` advances the inner iterator and, while its index is the
  4095 end sentinel, moves to the next non-null bag and starts over it.

Ported: `PtrBagEntryView`, `PtrBagVTableModel`, `PtrBagIterator`,
`PtrBagAggregateIterator`, `ptr_bag_iterator_start`,
`ptr_bag_iterator_next`, `ptr_bag_aggregate_iterator_item` and
`ptr_bag_aggregate_iterator_next` in `dom.h`/`dom.cpp`.

Tests: the owner-0/owner-1 index reads, the owner-1 start, `Item` with and
without an aggregate slot, and `Next` crossing the 4095 sentinel to the next
bag.

Limits: the container model is reconstructed from these functions (the entry
view splits the descriptor pointer from the counts dword the DLL stores at
descriptor+8); a null entry is guarded where the DLL would dereference it.

## 289. AssocFromString and the name-equality helpers

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CAssocArrayVTable::AssocFromString` (`0x18034E218`) and `AssocFromStringCi`
(`0x18034A790`): `work/edgehtml.assoc.pseudocode.txt`. Their name comparison
helpers `_wcsnzequal` (`0x18034A6E0`) and `_7csnziequal` (`0x18034B2A0`) were
decoded from the DLL's assembly with `objdump` (zero IDA).

Recovered:
* `_wcsnzequal(text, count, candidate)`: the candidate is exactly `count` code
  units long and equals the first `count` of text (text may be longer).
  `_7csnziequal` also accepts a differing pair that differs by 0x20 when one
  is an ASCII letter.
* `AssocFromString`: probe `hash % bucket_count` (bucket count at +10, the
  entries at +0), with step `(hash & mask) + 1` (mask at +12), until an empty
  bucket; an entry matches when its hash (+24) equals and its
  `VTableDescToString` name equals the text. The Ci variant compares
  case-insensitively (its 1499 special case is the same divisor).

Ported: `names_equal_exact`, `names_equal_ci`, `AssocArrayVTableModel` and
`assoc_from_string` in `dom.h`/`dom.cpp`; `VTableDescView` gained its +24
`hash`.

Tests: exact and case-folded name equality (length mismatches and a non-letter
pair rejected); a 4-bucket table where hash 5 probes index 1 then 0, matching
the target by name, returning null past an empty bucket, matching
case-insensitively, and rejecting a case-mismatched exact lookup.

Limits: `GetCs` (the caller) still needs a CPtrBagVTableAggregate model for its
bag walk; a zero bucket count is guarded where the DLL would divide by zero.

## 290. CPtrBagVTableAggregate::GetCs

No new IDA session: `GetCs` (`0x18034E170`) comes from the saved
`work/edgehtml.propdesclookup.pseudocode.txt`; its merged variable was
settled from the DLL's assembly with `objdump` (zero IDA).

Recovered: walk the null-terminated array of tables; for each, look the text
up case-sensitively (`AssocFromString`), and when the associated descriptor has
a property descriptor for the owner (`SlowGetPropDesc`) map it to the OM
version (`VTableDescToOMVersionedDesc`). The mapped descriptor replaces the
previous one each iteration; the first non-null one is returned with its array
index. On the null path the versioned call runs with a null descriptor (which
returns null) and the walk continues.

Ported: `get_cs` in `dom.h`/`dom.cpp`, reusing `AssocArrayVTableModel`,
`assoc_from_string`, `slow_get_prop_desc` and `vtable_desc_to_om_versioned_desc`.

Tests: a two-table aggregate where only the second table holds `foo` (found at
index 1), the same lookup for owner 1 finding nothing (its owner bit is
clear), and a case-mismatched `FOO` finding nothing.

## 291. FindPropDescForName's aggregate search

No new IDA session: `FindPropDescForName` (`0x18034A320`) comes from the
saved `work/edgehtml.propdesclookup.pseudocode.txt`.

Recovered (the no-hash path): compute `HashStringCi(name, len, 0)`; then for
each table in the null-terminated aggregate, probe it case-insensitively
(`_7csnziequal` on the `VTableDescToString` name and the entry hash), require
an owner-1 property descriptor (`SlowGetPropDesc`), map it with
`VTableDescToOMVersionedDesc(entry, 1)`, and return the first mapped
descriptor.

Ported: `find_prop_desc_in_aggregate_ci` in `dom.h`/`dom.cpp`, reusing
`hash_string_ci`, `assoc_from_string`, `slow_get_prop_desc` and
`vtable_desc_to_om_versioned_desc`.

Tests: a two-bucket table holding `foo` found by `foo` and by `FOO`
(case-insensitive), `bar` not found, and the same entry without the owner-1
flag not found.

Limits: the CBase-dependent parts of `FindPropDescForName` (the class
descriptor at vtable+672 and the final property check at +464) are not
modeled.

## 292. AddPseudoFromPartMap's table lookup

No new IDA session: `AddPseudoFromPartMap` (`0x18034E950`) comes from the
saved `work/edgehtml.pseudomap.pseudocode.txt`.

Recovered: walk the {name, handler} pairs (up to 0x3F); for each, compare the
span against the name code unit by code unit, stopping at the name's
terminator. A differing pair is accepted only when it differs by 0x20 and the
*name's* code unit is an ASCII letter (the span's is not checked). A match
requires the span to be exhausted and the name terminated.

Ported: `find_pseudo_map_index` in `css_parser.h`/`css_parser.cpp`.

Tests: exact and case-folded matches, an absent name, a prefix and a longer
name failing, the asymmetric fold ('@' vs '`' rejected, 'a' vs 'A' accepted).

Limits: the handler invocation and the XPath fallback of the full function
need the CSS selector object model, which is not part of this helper.

## 293. CssFunctionValue::Create's name check

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`TryConsumeCssFunctionValue` (`0x180832634`) and
`CssFunctionValue::Create(stream)` (`0x180843484`):
`work/edgehtml.cssfn.pseudocode.txt`.

Recovered: `Create` reads the current token and accepts it only when it is a
function token named `calc` or `-webkit-calc` (case-insensitively); it then
delegates to `Css3Calc::Create` (not modeled) or returns E_INVALIDARG.
`TryConsumeCssFunctionValue` collects one component into an empty buffer and
calls the string `CssFunctionValue::Create` (not modeled).

Ported: `CalcFunctionKind` and `calc_function_kind` in `css_parser.h`/
`css_parser.cpp`.

Tests: `calc`, `CALC`, `-webkit-calc`, a non-calc function, an ident with the
text `calc`, and an empty stream.

Limits: the calc expression parser behind `Css3Calc::Create` and the string
`CssFunctionValue::Create` remain unported.

## 294. ParseAndCreateExpression's token dispatch

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CssCalcExpressionHelpers::ParseAndCreateExpression` (`0x1804200FC`):
`work/edgehtml.parseexpr.pseudocode.txt` (kept in source-material).

Recovered: the parser is an infix-to-postfix loop over the token stream with
an operator stack and a value buffer. Per token: '*' pushes op 4; ident `mod`
pushes op 6; number/percentage/dimension go to `HandleValue`; '-' appends a
'-' and calls `HandlePossibleUnaryOp(3)`; '+' calls it with 2; '/' pushes 5;
'(' and `calc(` increase the depth and push op 1; ')' decreases it and calls
`HandleRParen` (the loop ends at depth 0); whitespace is ignored; anything
else is E_INVALIDARG. At the end the remaining operators are popped when the
closing token was ')'.

Ported: `CalcTokenAction` and `calc_token_action` in `css_parser.h`/
`css_parser.cpp`.

Tests: the value tokens, the four operators, `mod` vs another ident, the
parentheses, whitespace, `calc(` vs another function, and a comma.

Limits: the handlers (`HandleValue`, `HandlePossibleUnaryOp`, `HandleOp`,
`HandleRParen`, `PopRemainingOps`) are not dumped, so the loop is not yet
ported; `Css3Calc::Create`/`ParseFunction` (0x18080B6EC/0x18041F724, saved)
delegate to it.

## 295. HandleOp, HandleRParen and PopRemainingOps

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped the five
`ParseAndCreateExpression` handlers: `work/edgehtml.calchandlers.pseudocode.txt`.

Recovered:
* `HandleOp(op)`: while the top of the operator stack binds at least as
  tightly as `op` (and `op` is not the opening 1) move it to the output as a
  kind-only element; then push `op`.
* `HandleRParen()`: move operators to the output until the opening 1, then
  remove it.
* `PopRemainingOps()`: move the whole operator stack to the output.

Ported: `handle_op`, `handle_rparen` and `pop_remaining_ops` in
`css_parser.h`/`css_parser.cpp` (the operator stack is a `std::vector<int>`,
the output a `std::vector<CalcStackElement>`).

Tests: pushing 1, 4 and 5 without pops, then 3 popping 5 and 4 (not 1); a
closing ')' emitting the remaining 3 and removing the 1; and
`PopRemainingOps` draining `{1, 4}` as 4 then 1.

Limits: `HandleValue` still needs `HandleNumber` and `HandleUnit`,
`HandlePossibleUnaryOp` calls `HandleValue`, so the parser loop is not yet
wired. `HandleRParen` deletes index -1 in the DLL when no '(' exists; the port
guards it.

## 296. HandleNumber, HandleUnit, HandleValue, HandlePossibleUnaryOp and the parser loop

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`HandleNumber` (`0x1802DCC90`) and `HandleUnit` (`0x180420400`):
`work/edgehtml.handlenum.pseudocode.txt`.

Recovered and ported:
* `HandleNumber`: appends a float element (unit 12) holding the value.
* `HandleUnit`: `FromString` the text; unit 22 (fr) is E_INVALIDARG; else the
  value is assigned into a float element.
* `HandleValue`: a number appends its numeric value; a percentage appends its
  text plus '%' and a dimension its text plus the unit span, both then going to
  `HandleUnit`; any other token is E_INVALIDARG.
* `HandlePossibleUnaryOp`: advances the stream; whitespace makes it a binary
  operator (`handle_op`), otherwise the current token is a value.
* `ParseAndCreateExpression`: the infix-to-postfix loop, starting inside one
  group, composing `calc_token_action`, `handle_op`, `handle_rparen`,
  `pop_remaining_ops` and the handlers; it succeeds only when it ends on the
  closing ')'.

Ported: `handle_number`, `handle_unit`, `handle_value`,
`handle_possible_unary_op` and `parse_and_create_expression` in
`css_parser.h`/`css_parser.cpp`.

Tests: a number element; `50%` with a legacy value keeping '%' (unit 10,
float 50); `fr` rejected; `2 + 3` producing the postfix `[2, 3, add]`; a nested
paren group; a nested `calc(` group; `12px` (unit 9, float 12); a missing
closing paren and an unexpected comma both failing.

Limits: the handlers are the recovered pieces above; the CImplAry grows are
modelled with `std::vector`. `Css3Calc::Create`/`ParseFunction` are saved but
not yet wired.

## 297. Css3Calc::Create and ParseFunction

No new IDA session: both come from the saved
`work/edgehtml.calc2.pseudocode.txt`.

Recovered:
* `ParseFunction`: skip the function token, parse the expression into the
  element array (`ParseAndCreateExpression`), then validate it
  (`ValidatePostfixExpression`).
* `Create`: allocate a Css3Calc (the constructor takes the webkit flag and
  treatment+16 as its clamp), parse, and keep it only on success - the DLL
  deletes it otherwise.

Ported: `parse_calc_function` and `create_calc` in `css_parser.h`/
`css_parser.cpp`; `CalcSerializerState` gained the `clamp` (+16) and
`is_webkit` fields, and `CssParseTreatment` its `field16` (+16).

Tests: `calc(2)` -> one float 2 element, simplified; `calc(2 + 3)` folding to
5 with the webkit flag stored; a dangling operator failing validation
(E_FAIL) and leaving the output untouched; and treatment+41 bit 0 making the
number parse reject an `ok` value (E_INVALIDARG).

Limits: the Css3Calc constructor body is not recovered - only the two fields
it is observed to set are modelled; the allocation is a value.

## 298. VerifySelector

No new IDA session: `CssSelectorParser::VerifySelector` (`0x18051C1E0`)
comes from the saved `work/edgehtml.pseudomap.pseudocode.txt`.

Recovered: when the selector's +37 bit 7 is set, each group (the +24 chain)
walks its part chain (+16) up to 64 parts; for parts with +36 bit 4 it records
that an XPath part was seen and, once, whether the part is "clean" (+32 high
word 0x10000, +36 sign bit clear, +37 bit 0 clear, +39 low 6 bits zero, +8 and
+0 null, +40 == -1). A clean group gets +38 bit 0 set on every part. More than
64 parts in a group is E_FAIL.

Ported: `StyleSelectorPart` and `verify_selector` in `css_parser.h`/
`css_parser.cpp`.

Tests: a selector without the bit inspected and unchanged; a clean XPath part
marking its group; a dirty part (field40 0) not marking it; and a 65-part
group returning E_FAIL.

Limits: the part struct models only the fields this function reads.

## 299. FormatBuffer's unit 23 through a calc holder

No new IDA session: the unit-23 branch of `FormatBuffer` (`0x180357730`) from
the saved `work/edgehtml.fmtbuf.pseudocode.txt`, with the holder accessor
`CCssCalcHolder::CalcFromIndex` (`0x180260298`, already dumped) read as a
cache lookup.

Recovered: unit 23 takes `CalcFromIndex(GetValueHelper(this))` and copies the
calc's serialized text (the CStr at +24) into the buffer with StringCchCopyW.
The holder is modeled as an array of `CalcSerializerState`, and an absent
holder or an out-of-range index is reported (the DLL abandons when the lookup
returns null).

Ported: `format_buffer` and `format_cstr_append` gained optional
`calc_holder`/`calc_holder_count` parameters (defaulted, so existing callers
are unchanged) and the unit-23 branch now copies the holder text.

Tests: index 1 of a two-entry holder -> `calc(2px)`; an out-of-range index and
no holder both reported unsupported; `format_cstr_append` forwarding the
holder and appending the text.

Limits: the holder's TLS-backed cache and `std::set` membership are not
reproduced - only the observable text lookup.

## 300. The CBuffer model

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped all twelve
`CBuffer` methods - `Append` (three overloads), `Set`, `GrowBuffer`, `Clear`,
`Free`, `SetInitialSize`, `TrimTrailingWhitespace`, `_7ToLower`, `TransferFrom`
and `AllocBSTR`: `work/edgehtml.cbuffer.pseudocode.txt`. The free
`_7ToLower` (`0x18011EDA4`) was decoded from the assembly with `objdump`
(zero IDA): it only maps ASCII A-Z to a-z.

Recovered: the buffer is data (+0), end (+8), capacity (+16) and length (+24);
growth is `capacity += max(capacity / 2, minimum) + 1` (with overflow checks);
`Append` grows only when `length + size` is not below the capacity; `Set`
grows when the size is at least the capacity; `Append(char)` grows when
`length + 1` is at least the capacity; `Clear` keeps the block; `Free` zeroes
the fields; `SetInitialSize` replaces the block when larger (leaking the old
one and keeping the length); `TrimTrailingWhitespace` drops trailing
`IsCharSpaceW`; `TransferFrom` frees then moves and zeroes the other;
`AllocBSTR` copies the text, or is null when empty.

Ported: `CBufferModel` in `css_parser.h`/`css_parser.cpp`, with the capacity
and length state kept so the growth behaviour is observable.

Tests: growth to 3, then 5, `Set` growth to 11, a fitting `Set` not growing,
trailing-whitespace trimming, ASCII lowercasing and its bounds check,
`AllocBSTR` before and after `Clear`, `TransferFrom`, and `SetInitialSize` +
`Free`.

Limits: the heap block is a `u16string` of capacity code units; allocation
failures and the uninitialized bytes after `SetInitialSize` are not modelled.

## 301. TryConsumeUnitValueOrReducibleFunction's numeric path

No new IDA session: the source is the saved
`work/edgehtml.consumeuv.pseudocode.txt`, completed with the now-ported
`NumberFromString`.

Recovered: for a number or percentage token whose text starts with a digit,
sign or '*', the DLL calls `NumberFromString` and, on success, consumes the
token; on failure it returns false (unlike the enum fallback, it does not try
the descriptor).

Ported: `try_consume_unit_value_or_reducible_function` now calls
`number_from_string` for that path instead of reporting it, and
`UnitValueConsumeResult` lost its `NumberUnsupported` member.

Tests: the float flag from treatment+40 bit 3 (`12` -> float 12.0), and an int
`12` scaling to px 1200 through the legacy default.

Limits: the reducible-function path still needs `TryConsumeReducibleFunctionValue`.
`TryConsumeColorFunction` itself is not ported: it builds treatments from
statics at `0x181702678`-`0x1817026E8`, which sit in the zero-filled tail of
`.data`, so their runtime values are not recoverable from the file.

## 302. CssFunctionValue::Create (text) through the tokenizer

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`CssFunctionValue::Create(text, len, treatment, out)` (`0x18041F508`) and the
PROPERTYDESC overload (`0x180843588`):
`work/edgehtml.cssfnstr.pseudocode.txt`.

Recovered: the text overload clears the output, calls
`Css3Calc::Create(text, len, treatment, &calc)` and stores the calc on
success. The PROPERTYDESC overload only proceeds when the descriptor's method
is `HandleTypedValueProperty` and its +40 dword has bit 14, then initializes a
treatment from it and calls the text overload.

`Css3Calc::Create(text)` (`0x18041F540`, decoded from the assembly with
`objdump`) is a bespoke text scanner that reads the function name and unit
names character by character. Rather than transliterate it half-way, the port
reaches the same parser through the CSS tokenizer and the stream-based
`create_calc`: `create_calc_from_text` is an equivalent-behaviour
reconstruction, explicitly not a transliteration.

Ported: `create_calc_from_text` in `css_parser.h`/`css_parser.cpp`.

Tests: `calc(2)` -> one float 2 element; `calc(2 + 3)` -> 5; `red` -> E_INVALIDARG with the output untouched; `calc(2` parsing (the tokenizer closes the unclosed function at end of input); `calc(2 +)` -> E_INVALIDARG.

Limits: the source text is tokenized, so the reconstruction inherits the tokenizer's behaviour (such as closing unclosed functions); the PROPERTYDESC overload needs the descriptor model.

## 303. Css3Calc::Create(text) name check

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`Css3Calc::Create(text, len, treatment, out)` (`0x18041F540`):
`work/edgehtml.calcfromtext.pseudocode.txt`.

Recovered: it clears the output; normalizes a length of -1 to `wcslen` (with
an INT_MAX check that abandons); matches the text's prefix against L"calc("
(5 code units) or L"-webkit-calc(" (13); and when either matches, allocates a
calc (webkit flag, treatment+16), calls the text-based `ParseFunction`
(`0x180420664`) and keeps the calc only on success. The pair comparison folds
the literal's code unit when it is A-Z, otherwise the text's.

`ParseFunction(text)` was also read (saved): it initializes a string reader,
skips whitespace tokens, calls the stream `ParseFunction` (ported), then skips
whitespace again and requires the stream's +36 dword to be 2 - a stream field
the port does not model.

Ported: `CalcTextKind` and `calc_text_kind` in `css_parser.h`/
`css_parser.cpp` (the exact prefix matching, first literal folded).

Tests: `calc(2)` and `CALC(2)`, `-webkit-calc(2)` and `-WEBKIT-CALC(2)`, a
too-short `calc`, `rgb(1)` and the empty text.

Limits: the text-based `ParseFunction` and the stream's +36 field are not
modeled; `create_calc_from_text` remains the tokenizer-based reconstruction.

## 304. TryConsumeCommaSeparator

No new IDA session: `TryConsumeCommaSeparator` (`0x180369070`) was decoded
from the DLL's assembly with `objdump` (zero IDA), including its whitespace
thunk at `0x18063BF3E`.

Recovered: if the current token is whitespace (41) skip it once; then if the
current token is a comma (7) consume it and return true, otherwise false.

Ported: `try_consume_comma_separator` in `css_parser.h`/`css_parser.cpp`.

Tests: a direct comma, a whitespace then comma, no comma, whitespace then a
number, and an empty stream.

## 305. CssValueTokenStream::NextToken's +36 state

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped the stream
class's constructor, `Init`, `NextToken`, `BufferValueTokens` and
`CssValueStringReader::Initialize`: `work/edgehtml.valuestream.pseudocode.txt`.

Recovered: the dword at stream+36 is NextToken's iteration state. State 0
returns the first token without advancing (or enters state 2 when there is at
most one); state 1 advances and enters state 2 at the last token; state 2 keeps
returning the last token; a negative state abandons. `Init` zeroes the pointer
at +32, the byte at +40, the byte at +64, and sets +68/+72 from the tokenizer
before buffering the value tokens (which end with an EndOfFile token).

Ported: `CssTokenStreamModel::next_token` and `next_token_state` in
`css_parser.h`; `create_calc_from_text` now uses them for its two whitespace
skips and its final state check (state 2 required), matching the text
`ParseFunction` (`0x180420664`).

Tests: `calc(2)` and `calc(2 + 3)` still parse; `calc(2) red` is rejected with
the output untouched; `calc(2)  ` parses.

Limits: the model's `advance` remains the raw cursor move used by the earlier
ports; the state machine is used where the DLL relies on it.

## 306. TryConsumeCssFunctionValue and TryConsumeReducibleFunctionValue

No new IDA session: both come from the saved
`work/edgehtml.consume2.pseudocode.txt`.

Recovered:
* `TryConsumeCssFunctionValue`: collect one component into an empty buffer,
  then create the function value from its text (`CssFunctionValue::Create`).
* `TryConsumeReducibleFunctionValue`: for a function token, consume it,
  require `ValidatePostfixExpression` to succeed with exactly one element, and
  evaluate it to a unit value with a zeroed context; otherwise false. A
  non-function token abandons in the DLL and returns false in the port.

Ported: `try_consume_css_function_value` and
`try_consume_reducible_function_value` in `css_parser.h`/`css_parser.cpp`,
composing `collect_one_component_into_buffer`, `create_calc_from_text`,
`validate_postfix_expression` and `evaluate_to_unit_value`.
`try_consume_unit_value_or_reducible_function`'s function branch now calls it,
and `UnitValueConsumeResult` lost its `ReducibleUnsupported` member.

Tests: `calc(2)` reducing to the single value (unit 12, int 20000 through
assignment_helper into an int-typed destination); a non-calc function
rejected; `calc(2+)` rejected after collecting `calc(2+)`; a non-function
token rejected; and an unbalanced function rejected by the UV path.

Limits: the text entry point is still the tokenizer-based reconstruction.

## 307. VFormatWorker

No new IDA session: `VFormatWorker` (`0x180357BE0`) comes from the saved
`work/edgehtml.vformat.pseudocode.txt`.

Recovered: it walks the format text; '<' followed by one or two digits selects
a qword argument and a handler keyed by the next character ('C' pound3,
'c' color, 'd' decimal, 'g' guid, 'i' resource, 'p' plural, 's' string,
'x' hex), requiring a closing '>'; any other character is copied, and '<'
before a non-digit copies the following character. The decimal and plural
handlers receive the cursor and may consume more. Finally
`(flags & 0xF) + 1` zero code units are written.

Ported: `vformat_worker` in `css_parser.h`/`css_parser.cpp`, composing the
already-ported `format_decimal`, `format_hex`, `format_string`, `format_color`,
`format_pound3`, `format_plural` and the output helpers.

Tests: `<0s>`, `a<1x>b` (the hex zero-padded to eight digits), `<0d>`, `<x`
(the non-digit case), an unknown specifier and a missing '>' both E_FAIL, the
guid and resource specifiers reported E_NOTIMPL, and a two-digit `<12s>`
index.

Limits: `%g` (FormatGuid) is reported because the argument's shape (a pointer
or an inline GUID) is not pinned, and `%i` (FormatRsrc) because the MUI
resources are absent; the argument array is taken directly (the DLL's ten-qword
varargs copy is the caller's).

## 308. The %g path and the Format entry

No new IDA session: `FormatGuid` comes from the saved
`work/edgehtml.format4.pseudocode.txt`, `Format` (`0x180357B80`) from
`work/edgehtml.format.pseudocode.txt`, and `OutputStream::Clear`
(`0x1807F19EC`) was decoded from the assembly with `objdump` (zero IDA).

Recovered:
* `FormatGuid` takes the qword argument as a `const GUID *` and writes
  `StringFromGUID2(*a3)`, so `vformat_worker`'s `%g` case is now enabled with
  `format_guid`.
* `Format` sets a non-growable stream over the caller's buffer (remaining =
  capacity), terminates the last slot, runs `VFormatWorker`, and on error
  calls `OutputStream::Clear`, which for a non-growable stream only writes a
  terminator at the write position.

Ported: the `%g` case of `vformat_worker` and `format_text` in
`css_parser.h`/`css_parser.cpp`.

Tests: the `%g` routing (compared with a direct `format_guid`), `<0s>` into a
32-slot buffer, and an overlong plain text failing with the partial `abc`
kept.

Limits: `%i` (FormatRsrc) still needs MUI resources; the buffer copy is bounded by the capacity where the DLL can write one past it.

## 309. TryConsumeColorFunction

No new IDA session: `TryConsumeColorFunction` (`0x18036A3F0`) comes from the
saved `work/edgehtml.colortext.pseudocode.txt`.

Recovered: for an rgb/rgba/hsl/hsla function it skips the name token, consumes
three channels, and for rgba/hsla a comma-separated alpha, then requires the
closing ')'. Channels are packed as `r | g << 8 | b << 16 | type << 24`
(0x00BBGGRR with the COLORTYPE byte), the alpha is
`GetFloatValueInternal` clamped to [0, 1] (NaN stays NaN), hsl channels go
through `UnitValueToHslPercent` and `GetRGBFromHSL`, and a hue is normalized to
[0, 360).

Ported: `try_consume_color_function` in `css_parser.h`/`css_parser.cpp`,
composing `try_consume_unit_value_or_reducible_function`,
`try_consume_comma_separator`, `get_unscaled_unit_value`,
`unit_value_to_hsl_percent`, `get_rgb_from_hsl` and `unit_value_to_rgb`.

Tests: `hsl(0, 100%, 50%)` -> pure red, `hsl(120, ...)` -> green, and
`hsla(..., 0.5)` -> alpha 0.5; a non-color function and a missing ')' are
rejected.

The SParseAndFormatTreatment statics at `0x181702668`/`98`/`C8` were decoded
from their startup initializers as {+8 = INT_MAX, +16 = INT_MIN, +24/+32 = 0,
+40/+41/+42 = 3/0x0E/0}, {..., 3/0x0D/0} and {..., 0/0x06/0}.

Limits: under the ported `NumberFromString` those treatments' +41 bit 0
rejects a successful parse (`ok == 1`), which a working browser could not do;
the reconciliation is unresolved, so the function is exercised with a zero
treatment and the decoded values are kept for that follow-up.

## 310. CStr::SetLengthNoAlloc

No new IDA session: `SetLengthNoAlloc` (`0x18040CC28`) was decoded from the
DLL's assembly with `objdump` (zero IDA).

Recovered: when the text pointer is non-null it writes `2 * length` into the
header before the text and a terminator at `text[length]`, without
reallocating.

Ported: `CStrModel::SetLengthNoAlloc` in `css_parser.h`/`css_parser.cpp`.

Tests: `abcdef` truncated to `abc` (length 3), then to the empty text.

Limits: the model's `u16string` grows when the length exceeds its size, where
the DLL would write past its allocation; `sanitize_email_value`'s `resize`
models the same call.

Also noted for the treatment follow-up: the call site that sets `is_float`
before loading the static at `0x181702698` is the rgba/hsla alpha path, so
that static is `NumberStylesheet`; the hsl sat/light treatment is the one at
`0x1817026C8`. The `treatment+41 bit 0` versus `ok == 1` conflict in
`NumberFromString` remains open.

## 311. CssValueStringReader::Initialize

No new IDA session: `Initialize` (`0x18042E68C`) comes from the saved
`work/edgehtml.valuestream.pseudocode.txt`.

Recovered: it computes the text length, initializes the tokenizer
(`CssTokenizer::Init`, at reader+80) over the text, initializes the value
token stream over it, and returns whether the tokenizer's current token type
(reader+128, the tokenizer's token at +48) is 22 (EndOfFile). Since buffering
ends with an EndOfFile token, this is true for any text.

Ported: `CssTokenStreamModel::assign`/`last_type` and
`initialize_string_reader` in `css_parser.h`/`css_parser.cpp`.

Tests: `calc(2)` initializes (first token Function), and the empty text also
ends at EndOfFile.

Limits: on the treatment/`ok` conflict, this turn's re-checks only confirmed
that the static loaded before the alpha setup is `NumberStylesheet`; the
`treatment+41 bit 0` versus `ok == 1` conflict in `NumberFromString` remains
open.

## 312. The rest of the CStr methods

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`_7ToLower`, `TakeOwnership`, `TrimTrailingWhitespace`, `Set(const CStr&)`,
`SetBSTR`, `ReAlloc`, `Append(text, length)`, `_Free` and `Set(text)`:
`work/edgehtml.cstr2.pseudocode.txt`.

Recovered and ported into `CStrModel` (`css_parser.h`/`css_parser.cpp`):
* `Free`: release the text.
* `Set(const CStrModel&)`: copy (no-op for the same text and length).
* `SetBSTR`: take the BSTR's content.
* `Append(text, length)`: append exactly `length` units (nothing for zero).
* `ReAlloc`: reserve room; the text is unchanged.
* `TakeOwnership`: free this text, take the other's, leave the other empty.
* `TrimTrailingWhitespace`: drop trailing `IsCharSpaceW`.
* `ToLower`: ASCII A-Z to a-z within [start, start+count) when in range.

Tests: append, a zero-length append, trimming, lowercasing with its bounds
check, `SetBSTR`, `ReAlloc` leaving the text, the copy `Set`, `TakeOwnership`
emptying the other, and `Free`.

Limits: the model's storage is a `u16string`, so the header/length tricks and
the allocation are represented by its size and capacity.

The `NumberFromString` treatment+41 bit 0 versus `ok == 1` conflict was
re-checked this turn: the ctx store at `0x18036CE0C` writes `ecx`, set to 1 on
success, so the conflict is real in the software and cannot be settled by
static reading alone; it stays documented and unresolved.

## 313. FormatRsrc and the %i path

No new IDA session: `FormatRsrc` (`0x1807F1D10`) comes from the saved
`work/edgehtml.format4.pseudocode.txt`.

Recovered: load the argument's string with `LoadStringW`
(`load_string_from_block`), then write it code unit by code unit, stopping at
the first write error. The argument is `{HINSTANCE, id}`; the HINSTANCE is
replaced by the RT_STRING block the port's helper already takes.

Ported: `FormatRsrcArgument` and `format_rsrc` in
`css_parser.h`/`css_parser.cpp`; `vformat_worker`'s `%i` case now calls it
instead of returning E_NOTIMPL.

Tests: a two-string block selecting id 1 -> `yes` and id 0 -> `hi`.

Limits: the real MUI string block is not available on the machine, so the
block is a caller-supplied model.

## 314. prepare_number_buffer refactored onto GetStringRepresentation

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) listed the
`SParseAndFormatTreatment` symbols from the database:
* `0x1800018D0` initializes NumberPercentageStylesheet (the 0x181702668
  treatment),
* `0x180001940` NumberStylesheet (0x181702698),
* `0x1800019B0` PercentageStylesheet (0x1817026C8).

This confirms the §309 mapping. The NumberStylesheet byte at +41 is 0x0D, and
the ctx store at `0x18036CE0C` writes 1 on success, so the treatment+41 bit 0
versus `ok == 1` conflict is real in the software and remains unresolved - it
cannot be settled by static reading alone.

`GetStringRepresentation` (`0x18030411C`) was found already ported
(`get_string_representation`, citing the saved dump), so `prepare_number_buffer`
was refactored to call it with the unit's decimal count instead of duplicating
its logic. Its existing tests still pass, and new tests cover the shared
routine directly: px zero-padding, truncated digits (`125967` -> `1259`), the
exponent write-back, and an all-zero buffer (the zero-skip stops on the last
'0', so it is still non-empty).

## 315. CssToken::CopyFrom and EnsureStringBuffered

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`EnsureStringBuffered` (`0x1802C4914`) and `CopyFrom` (`0x180370500`):
`work/edgehtml.tokenmethods.pseudocode.txt`.

Recovered:
* `EnsureStringBuffered`: with flag bit 0 set and bit 3 clear, when the string
  length (+48) is positive the text at +40 is appended to a buffer (allocated
  or reused at +56, sized length+1), the length is cleared, and bit 3 is set.
* `CopyFrom`: copies the type, the spans and length, deep-copies the source
  buffer when it has content, and sets flag bits 0, 1, 2 and 3 from the source
  while keeping the rest.

Ported: `CssToken::ensure_string_buffered` and `CssToken::copy_from` in
`css_tokenizer.h`/`css_tokenizer.cpp`. The port's token already holds its
decoded string, so `EnsureStringBuffered` only updates the flag.

Tests: `CopyFrom` merging 0x0B into a target's 0x10 (0x1B) with the fields
copied, and `EnsureStringBuffered` leaving a clear bit 0 alone, setting bit 3
once, and not twice.

Limits: the shared CBuffer at token+56 is not modeled; the port's value
semantics stand for the deep copy.

## 316. The calc holder model and the unit-23 path

No new IDA session: `CalcFromIndex` (`0x180260298`) and `GetCalcFromIndex`
(`0x18025FF8C`) come from the saved
`work/edgehtml.calcholder.pseudocode.txt`.

Recovered: the holder is an element cache plus a `std::set<long>` of live
indices at +8. `CalcFromIndex(index)` returns the cached calc or abandons when
it is absent; `GetCalcFromIndex(index)` first asserts the index is live (a
`std::set` lookup) and then consults the cache.

Ported: `CssCalcHolderModel`, `calc_from_index` and `get_calc_from_index` in
`css_parser.h`/`css_parser.cpp`. `format_buffer`/`format_cstr_append` now take
the holder model, and unit 23 copies the text from `calc_from_index` (the
call the DLL makes) rather than from a bare array.

Tests: the unit-23 copy from a cached element, an out-of-range index and a
cached null element both reported, the no-holder case still unsupported,
`format_cstr_append` forwarding the holder, and `GetCalcFromIndex` requiring a
live index while `CalcFromIndex` still reads the cache.

Limits: the cache's TLS storage is modelled by a vector; the set is only used
by `GetCalcFromIndex` (which `FormatBuffer` does not call).

## 317. CStr::Set(text)

No new IDA session: `Set(text)` (`0x18038B3B0`) comes from the saved
`work/edgehtml.cstr2.pseudocode.txt`.

Recovered: length is the source's `wcslen` (0 when null); it is a no-op when
the source is the current text with the same length; otherwise the block is
allocated, the text copied (an empty string for null), and terminated.

Ported: `CStrModel::Set(const char16_t*)` in `css_parser.h`/`css_parser.cpp`,
completing the CStr API.

Tests: `hello` set and measured, then a null source making it empty.

## 318. HexToWord and IsPercentEncodedOctet (the URI validator's first helpers)

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`HexToWord` (`0x1801511FC`) and `IsPercentEncodedOctet` (`0x180151238`):
`work/edgehtml.uricheck.pseudocode.txt`.

Recovered:
* `HexToWord`: '0'-'9' -> 0-9, 'A'-'F' -> 10-15, 'a'-'f' -> 10-15, else
  0xFFFF.
* `IsPercentEncodedOctet`: with at least three code units left, '%' followed
  by two hex digits.

Ported: `hex_to_word` and `is_percent_encoded_octet` in `uri.h`/`uri.cpp`.

Tests: every hex class and a non-hex code unit; `%41` and `%41x` accepted,
`%4`, `%4G` and `abc` rejected.

Limits: this is the first step of `CUri::ValidateComponents` (`0x18000F7E0`,
298 lines, saved with `CUri::Init`); its `UriComponents` layout and
`IsWCHARAllowed` are still to be recovered.

## 319. Css3Calc::ParseFunction(text)

No new IDA session: `ParseFunction(text)` (`0x180420664`) comes from the
saved `work/edgehtml.calc2.pseudocode.txt`, now portable because the stream's
+36 state is modelled (§305).

Recovered: initialize the string reader (E_INVALIDARG when it fails), skip
whitespace tokens, parse the function, then skip whitespace and require
`NextToken`'s state to be 2 (the reader at its last token).

Ported: `parse_calc_function_text` in `css_parser.h`/`css_parser.cpp`;
`create_calc_from_text` is now `calc_text_kind` plus a calc (clamp and webkit
flag) parsed by it, so the text entry point composes recovered pieces rather
than re-implementing the scan.

Tests: `calc(2)` and `calc(2 + 3)` (folding to 5), a trailing `red` rejected,
and leading whitespace skipped.

Limits: `Css3Calc::Create(text)`'s own scanner is still not transliterated (the
name check and the reader-based parse are its recovered parts).

For the URI validator: `IsWCHARAllowed` and `CUri::InitEx` are not symbols
(they are inlined), so the `UriComponents` layout has to be read out of the
whole `CUri::Init` body - the first two helpers (§318) remain the ported part.

## 320. ValidateComponents' first stage and the UriComponents view

No new IDA session: `ValidateComponents` (`0x18000F7E0`) and `CUri::Init`
(`0x180011390`) come from the saved `work/iertutil.curiinit.pseudocode.txt`.

Recovered: `UriComponents`' fields used by the validator are the
scheme-info dword at +56, the flags at +64, and the component text at +112
with its length at +120. (The layout is filled by `GetUriInfo` and an indirect
call inside `CUri::Init`, so only these observed offsets are modelled.)
The first stage derives four booleans: `check = !(kind in {2,4})`;
`reject = check`; `flags & 2` clears `check`; `flags & 1` clears the "other"
and plain checks; `flags & 4` clears `reject`; the text is walked when
`check || other`.

Ported: `UriComponentView`, `UriValidationFlags` and
`uri_validation_flags` in `uri.h`/`uri.cpp`.

Tests: the default all-true case; scheme kind 2 clearing the percent check and
the reject flag while still entering the loop; flags 2 clearing only the
percent check (the reject flag stays, as in the DLL); flags 1 clearing the
plain check; flags 4 tolerating a malformed '%'.

Limits: the text walk itself (percent decoding plus `IsWCHARAllowed`, which is
inlined) is not yet ported.

## 321. ValidateComponents' component walk

No new IDA session: `ValidateComponents` (`0x18000F7E0`) from the saved
`work/iertutil.curiinit.pseudocode.txt`.

Recovered: for each component after the scheme, walking its text with the
scheme kind (3-bit rule at +56) and the derived flags: a '%' escape must be
two hex digits, its decoded value must be non-zero and the kind must be 1, 2
or 4; a malformed escape errors only when the reject flag is set. Plain
characters: kinds 1/2 reject a NUL, kind 4 also rejects '"', '<', '>' (when at
most 0x3E) and controls below 0x20. The decoded value is only tested for
zero, so it is reproduced as "both hex digits are zero".

Ported: `validate_uri_component_text` in `uri.h`/`uri.cpp`.

Tests: a plain text of kind 0; `%41` of kind 1; `%00` rejected; `%41` of kind
0 rejected; a malformed `%zz` rejected or tolerated by the flag; a NUL code
unit rejected for kind 1 but allowed for kind 0; and the kind-4 rules for '"',
a space, a control and '?'.

Limits: the scheme component's own walk uses `IsWCHARAllowed`, which is
inlined and still undecoded.

## 322. ValidateComponents' scheme rules

No new IDA session: `ValidateComponents` (`0x18000F7E0`) from the saved
`work/iertutil.curiinit.pseudocode.txt`.

Recovered: for scheme kind 1 a code unit is allowed when it is '+', '-', '.',
an ASCII alphanumeric, or >= 0x80; kinds 2 and 4 reject NUL, kind 4 also '"',
'<', '>', and controls below 0x20; other kinds have no plain rule.

Ported: `validate_uri_scheme_char` in `uri.h`/`uri.cpp`.

Tests: letters, a digit, the three punctuation marks and a high code unit
accepted for kind 1, '%'/space/',' rejected; NUL for kind 2; the kind-4 rules;
and a NUL accepted for kind 0.

Limits: the scheme walk's percent branch decodes the octet and calls
`IsWCHARAllowed` (inlined, still undecoded), so it is not ported.

## 323. IsTextAndNotHiddenInternal, IsDateTimeControl and IsReadOnlyEligible

No new IDA session: `IsDateTimeControl` and `IsTextAndNotHiddenInternal` come
from `work/edgehtml.rwexact.pseudocode.txt`, `IsReadOnlyEligible` from
`work/edgehtml.eligible.pseudocode.txt`.

Recovered:
* `IsTextAndNotHiddenInternal(type)`: type <= 0x14 and its bit set in
  0x1F1040.
* `IsDateTimeControl(flags)`: `flags & 0x1F0` in [0x150, 0x190].
* `IsReadOnlyEligible(flags)`: a text (not hidden) type from
  `(flags >> 4) & 0x1F`, or a date/time control.

Ported: the three functions in `dom.h`/`dom.cpp` over the raw type bits (the
DLL's `htmlInput` enum is not separately modelled).

Tests: text types 12, 6 and 20 accepted and 1 and 21 rejected; the date/time
bit range including a value with other bits; and eligibility from a text type,
a date/time control, and neither.

## 324. CssFunctionValue::Create(text)

No new IDA session: `Create(text, len, treatment, out)` (`0x18041F508`) comes
from the saved `work/edgehtml.cssfnstr.pseudocode.txt`.

Recovered: clear the output, create the calc from the text
(`Css3Calc::Create(text)`), and store it only on success.

Ported: `create_css_function_value` in `css_parser.h`/`css_parser.cpp`;
`try_consume_css_function_value` now calls it (as the DLL does) instead of
`create_calc_from_text` directly.

Tests: `calc(2)` producing the single 2 element, and a failed `red` clearing a
pre-set output.

Note: `Css3Calc::Create(text)` (`0x18041F540`) is now covered structurally by
`create_calc_from_text` - `calc_text_kind` (its two prefix matches) followed by
`parse_calc_function_text` (the reader-based `ParseFunction`).

## 325. The NumberFromString treatment/ok conflict resolved

No new IDA session. Re-reading the saved `ParseValueAndType` pseudocode
showed that the field at ctx+12 is set to 1 only on the unit-matching path
(LABEL_32) and to 0 when the value runs to the end of the text (LABEL_50, via
LABEL_127). It is therefore not "parse succeeded" but "the parse entered the
unit/trailing phase".

Consequences:
* `treatment+41 bit 0` means "reject a value that carries a unit", which is
  exactly what a NumberStylesheet treatment wants - there is no conflict.
* The earlier note that the color function was exercised with a zero
  treatment is superseded: `try_consume_color_function` now uses the decoded
  statics - NumberPercentageStylesheet {+40 3, +41 0x0E},
  NumberStylesheet {+40 3, +41 0x0D} and PercentageStylesheet {+41 0x06},
  each with +16 = INT_MIN.

Also corrected: the text given to `NumberFromString` from a percentage or
dimension token must include the unit ('%' or the dimension's unit), since the
DLL reads the token's full decoded string. This fixed `hsl(0, 100%, 50%)`,
which now packs to `0x120000FF` (red 255, green 0, blue 0, type 18).

Tests: the hsl/hsla cases pass with the real treatments, and a percentage
token with the non-numeric text `red` no longer matches an enum descriptor
(the full text is `red%`).

## 326. TryConsumeColorValue completed

No new IDA session: `TryConsumeColorValue` (`0x18043B5DC`) from the saved
`work/edgehtml.trycolor.pseudocode.txt`.

Now that `TryConsumeColorFunction` and the full token text are available, the
remaining dispatch cases were completed: a number or dimension token (with
flags bit 0) passes its full text - the numeric text plus the dimension's
unit - to `TryConsumeColorText` and consumes it on success; a function token
goes to `try_consume_color_function` and is consumed when it succeeds.
`ColorValueResult` lost its `Unsupported` member.

Tests: a number rejected without flags bit 0 and left in place; `rgb(0,0,0)`
consumed and packed as `0x10000000` (black, type 16); a non-calc function and
a delimiter both rejected.

## 327. IsQuirksBodyElement and IsQuirksZeroTopBottomChildMargins

No new IDA session: `IsQuirksBodyElement` (`0x180450150`) and
`IsQuirksZeroTopBottomChildMargins` (`0x1804536F0`) come from the saved
`work/edgehtml.quirkslayout.pseudocode.txt`. A names query in the saved
database (one bounded session) found no symbol for `IsWCHARAllowed` or
`UriPropertyToBasicUriProperty`, so the URI scheme percent walk stays
undecoded.

Recovered:
* `IsQuirksBodyElement`: the dword at +120 has high word 0x12 and the markup
  is in quirks mode.
* `IsQuirksZeroTopBottomChildMargins`: the effective node (itself, or the +48
  pointer when the +84 flags are not 0x4000001) with +84 bit 2 has a quirks
  markup through +40, and the tag id (the high word of +120) is 18, 112 or 115
  (with tag < 19 or >= 112).

Ported: `ElementNodeView`, `is_quirks_body_element` and
`is_quirks_zero_top_bottom_child_margins` in `dom.h`/`dom.cpp`.

Tests: the body helper for the 0x12 tag with and without quirks, and another
tag; the margins helper for tags 18/112/115 accepted, 113 and 19 rejected, a
non-quirks markup, and the +48 redirection.

Limits: the view models only the fields read; a null +40 is guarded where the
DLL would dereference it.

## 328. GetFontHeightInTwips (CCharFormat)

No new IDA session: `0x180158CF0` comes from the saved
`work/edgehtml.fontheight.pseudocode.txt`.

Recovered: units 8..19 return 1; em (6) goes through `GetHeightInTwips` (the
CCharFormat flags word at +2 and the height at +8, already ported); ex (7) and
ch (20) initialize an `SFontSizeContext` and return
`GetExHeightInTwips`/`GetChWidthInTwips`; any other unit returns 1, and ex/ch
without a markup pointer return 0.

Ported: `FontSizeContextValues` and `get_font_height_in_twips` in
`css_parser.h`/`css_parser.cpp`. `SFontSizeContext::Init` itself needs
`CMarkup` and the font cache, so the context is a caller-supplied value.

Tests: units 9 and 19 -> 1; em at 240 with the HTML-size flags -> 200 and
without them -> 240; ex and ch with a context -> 32 and 8, without -> 0; units
21 and 14 -> 1.

Limits: `Init` is not ported (its fields are the documented context), and the
`CMarkup` presence is the `context != nullptr` test.

## 329. The ElementNode prologue and GetRootFontHeightInTwips' early defaults

No new IDA session: `GetRootFontHeightInTwips` (`0x180158A60`) from the saved
`work/edgehtml.rootfont.pseudocode.txt`, plus the same prologue in
`IsQuirksZeroTopBottomChildMargins`.

Recovered: when the +84 flags are not 0x4000001 and the +48 pointer is
non-null, the node at **+40** is used (the +48 pointer is only tested for
null); GetRootFontHeightInTwips then returns 240 when that node lacks +84 bit
2 or has no markup at +40.

Ported: `effective_element_node` and `root_font_height_early` in
`dom.h`/`dom.cpp`; the margins helper now uses the shared prologue.

This corrected an earlier error: `is_quirks_zero_top_bottom_child_margins`
had followed the +48 pointer, while the DLL uses +40 after testing +48.

Tests: the prologue returning the node for the special flags or a null +48,
and the +40 node otherwise; the 240 defaults for a node without +84 bit 2 and
for one without markup, and nullopt when both are present; the margins
helper's redirection case updated.

Limits: the tree walk after these checks (`GetNextPreorderNode`,
`GetNextSibling`, the font cache) is not modeled.

## 330. TreeReader::GetNextPreorderNode

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`Tree::TreeReader::GetNextPreorderNode` (`0x1803C0ED0`) and
`Dom::TreeReader::GetNextSibling` (`0x18045B810`):
`work/edgehtml.treereader.pseudocode.txt`.

Recovered (`GetNextPreorderNode`): a null node returns the root; the first
child (+144) is returned when the node's +84 bit 0 is set and it has one;
otherwise the next sibling (+64), climbing parents (+48, null when the flags
are 0x4000001) until one has a sibling, returning null at the root or the end.

Ported: `get_next_preorder_node` in `dom.h`/`dom.cpp`; `ElementNodeView`
gained its +64 sibling and +144 child fields.

Tests: a small tree - null returning the root, the root's first child, that
child's first child, climbing to the sibling, and the end.

Limits: `GetNextSibling` is saved but not yet ported; the walk's node fields
are guarded where the DLL would dereference null.

## 331. Dom::TreeReader::GetNextSibling

No new IDA session: `GetNextSibling` (`0x18045B810`) comes from the saved
`work/edgehtml.treereader.pseudocode.txt`.

Recovered: take the +64 sibling; if absent, climb +48 parents (stopping at the
0x4000001 root flags) until one has a sibling or +84 bit 1 is set (then null);
from that sibling, in preorder, skip into children (+144 when +84 bit 0) while
descending past nodes whose +84 bit 1 is clear, bounded by the scope node (the
sibling's ancestor chain), returning the first node that is null or flagged.

Ported: `element_node_parent` (the inlined `Tree::ANode::Parent`) and
`get_next_sibling` in `dom.h`/`dom.cpp`.

Tests: the plain next sibling; a flagged sibling returned directly; a leaf
climbing to its parent's sibling; a root-marked parent ending the walk; and the
parent helper for the root flags, an ordinary node and null.

Limits: the DLL's null dereferences on the scope/ancestor pointers are
guarded.

## 332. GetRootFontHeightInTwips' element walk

No new IDA session: `GetRootFontHeightInTwips` (`0x180158A60`) from the saved
`work/edgehtml.rootfont.pseudocode.txt`; the element table flags were read
from `edgehtml.dll` at `0x181167680` (56-byte records, bit 0 of the first
dword) with `objdump`-style file reads (zero IDA).

Recovered: from the root node's first child (+144), advance in preorder while
+84 bit 1 is clear; then by siblings while +84 bit 0 is clear; then, while the
tag (the high word of +120) is marked special in the element table, move to the
next sibling with +84 bit 0. The root is the result when a loop runs out.

Ported: `element_table_flag` and `find_root_font_element` in `dom.h`/
`dom.cpp`. The marked tags read from the DLL are 0, 29, 35, 91, 237 and
239-246; the walk asserts the flag for 35, 91 and 237.

Tests: the flag for 35, 91 and 237 and not 18; a tree ending at a non-special
sibling; all siblings special returning the root; and no first child
returning the root.

Limits: the format-resolution half after the walk (char/paragraph format
caches, `AreAllFormatsValid`) is not modeled.

## 333. CssValueTokenStream::BufferValueTokens

No new IDA session: `BufferValueTokens` (`0x18036DF20`) comes from the saved
`work/edgehtml.valuestream.pseudocode.txt`.

Recovered: free the old tokens and reset the size; read the block depth
(tokenizer+132); advance the tokenizer; then copy tokens until EndOfFile, a
';' at the same depth, '!', or the initial token type at one less depth;
a `var` function sets the stream's +40 byte; finally a zeroed EndOfFile token
is appended.

Ported: `CssTokenStreamModel::buffer_value_tokens`, `saw_var_function` and a
`tokens()` accessor in `css_parser.h`/`css_parser.cpp`, reusing the ported
tokenizer, `CssToken::copy_from` and the stream state.

Tests: a ';' and a '!' ending the buffer (excluded), a plain ident run plus the
EOF, a `var(--x)` setting the flag and `rgb(1)` not, and a parenthesised input.

Limits: the block depth is modelled by the tokenizer's token-stack size; the
vector growth is `std::vector`.

## 334. Tree::ElementNode::AreAllFormatsValid

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`AreAllFormatsValid` (`0x180459BE0`): `work/edgehtml.formatsvalid.pseudocode.txt`.

Recovered: the dword at +120 has 0x2000, 0x1000 and 0x4000 set and the words at
+126, +124 and +130 are all non-zero.

Ported: `are_all_formats_valid` in `dom.h`/`dom.cpp`; `ElementNodeView` gained
its +124/+126/+130 word fields.

Tests: all bits and words set -> true; a zero word; a missing flag bit; and a
zero +130.

## 335. GetCharFormatDirect's index and cache lookup

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped
`GetCharFormatDirect` (`0x180377670`): `work/edgehtml.charformat.pseudocode.txt`.

Recovered: the format index is the word at +126 when +120 bit 0x2000 is set
(it is zero otherwise, and the DLL then computes the formats with
`ComputeFormatsHelper` and `GetICF`); the cache holds a count at +64 and block
pointers at +56, each block 128 entries of 24 bytes whose first qword is the
CCharFormat pointer, read as `blocks[index / 128] + 24 * (index % 128)`.

Ported: `CharFormatCacheView`, `char_format_index` and `char_format_at` in
`dom.h`/`dom.cpp`.

Tests: the index for an unset node, a set flag with a zero word, and a set
word; the cache lookup across two blocks (index 5 and 130) and out of range
(200, -1).

Limits: `ComputeFormatsHelper`/`GetICF` and the TLS cache are not modeled; the
index is returned as nullopt when it must be computed.

## 336. CDocument::get_compatMode

No new IDA session: `get_compatMode` (`0x180573FA0`) comes from the saved
`work/edgehtml.quirks.pseudocode.txt`; the `s_enumdeschtmlCompatMode` table at
`0x18120C368` was read from `edgehtml.dll` (zero IDA): count 2, entries naming
`BackCompat` and `CSS1Compat`.

Recovered from the assembly: a null output returns E_POINTER; the enum index is
`markup[+1088] == 0` (the quirks byte), so quirks mode yields `BackCompat` and
standards mode `CSS1Compat`.

Ported: `get_compat_mode(const Node& document, u16string* out)` in
`dom.h`/`dom.cpp`, reading the document's `quirks_mode`.

Tests: a standards document -> `CSS1Compat`, a quirks one -> `BackCompat`, and
a null output -> E_POINTER.

## 337. IsWCHARAllowed and the scheme walk

One bounded IDA session was spent on `0x180009AD8` in `edgehtml.i64` but that
database does not hold iertutil at this address (separate `iertutil.i64` and
`urlmon.i64` databases exist in `source-material/ida/work`), so the function
was decoded from `Dll-dependencies/iertutil.dll` with `objdump` (zero IDA).

Recovered: `IsWCHARAllowed(property, c, kind, true)` for the scheme name
(property 12) is, by kind, the scheme character rule (1), `c != 0` (2 and 4,
where quotes and controls are accepted because the 4th argument is true), or
false (any other kind). The scheme walk decodes a '%' escape as
`16 * HexToWord(p[1]) + HexToWord(p[2])` and accepts it through that rule; a
malformed escape errors only when the reject flag is set.

Ported: `is_wchar_allowed_scheme` and `validate_uri_scheme_text` in
`uri.h`/`uri.cpp`, reusing `is_percent_encoded_octet`, `hex_to_word` and
`validate_uri_scheme_char`.

Tests: `abc` and `%41` accepted for kind 1, `%00`, `%20` and `%zz` rejected
(the last accepted with the reject flag clear); kinds 2 and 4 accepting
`%41` and rejecting `%00`; and kind 0 accepting plain text but no escape.

Limits: the earlier `IsWCHARAllowed` reference for other properties and
kinds is out of scope.

## 338. UriPropertyToBasicUriProperty

No new IDA session: `UriPropertyToBasicUriProperty` (`0x18000C054` in
`iertutil.dll`) was decoded with `objdump` from
`source-material/Dll-dependencies/iertutil.dll` (zero IDA).

Recovered: a subtraction chain mapping 5->6, 6->3, 7->2, 8->4, 10->5, 12->0,
14->1, and every other property to 0.

Ported: `uri_property_to_basic_uri_property` in `uri.h`/`uri.cpp`.

Tests: the seven mapped properties and two unmapped ones (9 and 0).

Limits: none for this function.

## 339. ValidateComponents' scheme pass

No new IDA session: `ValidateComponents` (`0x18000F7E0`) from the saved
`work/iertutil.curiinit.pseudocode.txt`.

Recovered: a null scheme text is skipped; the flags are derived
(`uri_validation_flags`); a single '*' is accepted without walking; otherwise
the scheme walk validates the text (`validate_uri_scheme_text`). A rejection
is E_INVALIDARG.

Ported: `validate_uri_scheme_component` in `uri.h`/`uri.cpp`, composing the
three ported pieces.

Tests: `http` accepted, a `%` in the middle rejected, the single '*' accepted,
a null text skipped, and a lone `%` walked and rejected.

Limits: the host and later component passes are not modeled.

## 340. CUnitValue predicates and small accessors

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped twelve
small functions to `work/edgehtml.unitpred.pseudocode.txt`: `IsViewUnit`
(0x1801586F8), `IsValueZero` (0x18037ABB0, already ported), `IsPercent`
(0x1804218B0), `IsNullOrZero` (0x180257A74), `IsNullOrEnum` (0x1803DBC50),
`IsFontRelativeUnit` (0x18080424C), `IsRelativeUnit` (0x1801585D8),
`GetUnitValue` (0x1807922EC), `GetPercent` (0x1807A7F98),
`GetPercentFloat` (0x1807A7FC0), `SetPointsFromTwips` (0x180804408) and
`IsPercentOrCalcWithPercent` (0x180226C3C).

Recovered:
- `IsViewUnit`: unit 16..19.
- `IsPercent`: unit 10 and a non-zero value.
- `IsNullOrZero`: unit 0, or a zero value.
- `IsNullOrEnum`: unit 0 or 15.
- `IsFontRelativeUnit`: unit 6, 7, 20 or 21.
- `IsRelativeUnit`: percent, view unit, or font-relative unit (the
  Hex-Rays uninitialized compares were checked against the assembly at
  0x1801585D8: `dl = 0`, percent -> 1, `IsViewUnit() != 0` -> 1, then the
  unit checks).
- `GetUnitValue`: a thunk to `GetValueHelper`.
- `GetPercent`: `GetValueHelper / 100`; `GetPercentFloat`: the same over
  `100.0`.
- `SetPointsFromTwips`: `SetValue(MulDiv(twips, 1000, 20), 1)`.
- `IsPercentOrCalcWithPercent`: unit 10 non-zero, or unit 23 whose calc stats
  (+0 byte) are set; the DLL abandons when the calc index is not cached, the
  port returns false.

Ported in `css_parser.h`/`css_parser.cpp`: `is_view_unit`, `is_percent`,
`is_null_or_zero`, `is_null_or_enum`, `is_font_relative_unit`,
`is_relative_unit`, `get_unit_value`, `get_percent`, `get_percent_float`,
`set_points_from_twips`, `is_percent_or_calc_with_percent`.

Tests: each predicate at its boundaries (16/19 vs 15/20, int and float zero,
unit 10 zero/non-zero, unit 0/15, units 6/7/20/21 vs 8/19), the truncating
percent accessors (250 -> 2 / 2.5, -250 -> -2), `SetPointsFromTwips`
(20 -> 1000, 10 -> 500, 15 -> 750 half-up), and the calc-percent path with a
holder element carrying a percent operand and a non-cached index.

## 341. CUnitValue scaling, copy and range checks

One bounded IDA session (`nice -n 15`, saved `edgehtml.i64`) dumped seven
functions to `work/edgehtml.unitaccess.pseudocode.txt`: `ScaleTo`
(0x180163D50), `ScalePixelValueBy` (0x18020E4C0), `CopyFrom` (0x1805187C0),
`EnumCompare` (0x1805316D0), `EnsureLongWithinRange` (0x18054487C),
`EnsureFloatWithinRange` (0x18055272C) and `GetFloatValue` (0x1805B2A4C).

Each was checked against its assembly in `edgehtml.dll` (zero IDA) because
Hex-Rays left uninitialized temporaries:
- `GetFloatValue`: `GetFloatValueInternal` for a typed value; a null unit
  returns the float with bits 1048574.
- `EnumCompare`: unit 15 and `GetValueHelper() == 0`; the `J` argument is
  never read.
- `CopyFrom`: stores `is_float` then copies the eight value bytes; the
  compare is against the value just stored, so the conversion branch is
  unreachable. The unit type is not copied.
- `ScaleTo`: unit 0 does nothing; float storage becomes unit 9; int storage
  becomes `MulDiv(value, 100, (unsigned short)TypeNames[u].scale)` as unit 9,
  or zero when the scale word is 0. The target unit argument is never read.
  The `MulDiv` call is `WINHTTP.dll!MulDiv` (resolved from the DLL's import
  table at 0x18147F428); Hex-Rays mislabels it `PowerClearRequest`.
- `ScalePixelValueBy`: only unit 8; a zero (or |float| < 0.0001, the constant
  at 0x18154AA30 = 1e-4) or 0x3FFFFFFF raw value is left alone; otherwise the
  value is multiplied by the factor (float storage via
  `GetFloatValueInternal`, int storage via cvttss2si).
- `EnsureLongWithinRange` / `EnsureFloatWithinRange`: the bounds are
  `treatment+16 >> 4` (INT_MIN = unbounded) and the low dword of the qword at
  `treatment+8 >> 4` (0x7FFFFFFF = unbounded); the float variant compares
  `GetFloatValueInternal * TypeNames[u].float_scale` (a null unit starts from
  the bits-1048574 float). A violation is E_INVALIDARG.

Ported in `css_parser.h`/`css_parser.cpp`: `get_float_value`, `enum_compare`,
`copy_from`, `scale_to`, `scale_pixel_value_by`, `ensure_long_within_range`,
`ensure_float_within_range`; `CssParseTreatment` gained the documented
64-bit `field8` (+8) with 0x7FFFFFFF as the unbounded default.

Tests: the denormal from a null unit; enum compare with a zero/non-zero value
and an ignored argument; copy keeping the destination unit; scaling "zzz"
(int scale 1) 3 -> 300 px, px 50 -> 50, and float storage just changing the
unit; pixel scaling of int/float/zero/0x3FFFFFFF/other-unit values and the
0.0001 threshold; and both range checks inside, below and above the bounds
plus the fully unbounded case.

## 342. CUnitValue::FormatCBufferAppend

Zero IDA this time: the saved `edgehtml.i64` now fails to load (`internal
error 1228` from `idat`, reproduced with a single target while
`iertutil.i64` still opens), so `FormatCBufferAppend` (`0x18080412C`) was
decoded from `edgehtml.dll` with `objdump`.

Recovered from the assembly: a 128-code-unit stack buffer, then
`FormatBuffer(this, buf, 0x80, treatment, true)` (keep_unit is hard-coded),
an abandonment on a negative result, and `CBuffer::Append(buf)`
(0x18041B59C).

Ported: `format_cbuffer_append` in `css_parser.h`/`css_parser.cpp`,
composing the existing `format_buffer` and `CBufferModel::Append`.

Tests: `250 px` -> `2.5px`, a second call appends (`2.5px2.5px`), and a calc
value without a holder returns `UnsupportedCalc` leaving the buffer
unchanged.

Not ported: `FormatBSTR` (0x1808040BC) needs the delay-loaded BSTR allocator
and `Abandonment::CheckAllocationUntyped` (0x18053E600).

## 343. CUnitValue::ScaleForTextScaling

Zero IDA (the saved `edgehtml.i64` is still unopenable): `ScaleForTextScaling`
(`0x180B7921C`) was decoded from `edgehtml.dll` with `objdump`.

Recovered: unit 0 returns; units 1..5, 8 and 9 take
`MulDiv(GetValueHelper(this), factor, 100)` (the `WINHTTP.dll!MulDiv` import)
and store it with `SetValue(this, v, unit)`; every other unit is untouched.

Ported: `scale_for_text_scaling` in `css_parser.h`/`css_parser.cpp`, reusing
`get_value_helper`, `mul_div` and `set_unit_value`.

Tests: unit 0 unchanged; px 50 x 200 -> 100; "zzz" 3 x 50 -> 2 (half-up
rounding); percent and em unchanged; a float px value 0.5 (helper 50) x 200 ->
1.0.

## 344. CUnitValue::SetFloatValueKeepUnits

Zero IDA (the saved `edgehtml.i64` still fails with `internal error 1228`):
`SetFloatValueKeepUnits` (`0x1808042C0`) was decoded from `edgehtml.dll` with
`objdump`.

Recovered: the initial value is 0 for target units 13..15 (the scale lookup is
skipped) and otherwise `(int)((float)(unsigned short)TypeNames[unit].scale *
a3)` (cvttss2si truncation). The target unit is then resolved:
- equal to the current unit: stored as-is;
- 0 or not a scaler unit: E_INVALIDARG;
- current unit 0: stored with the target;
- current unit a scaler: `ConvertTo(v, target, current, info, a6, 1, 1,
  false)`, stored with the current unit;
- otherwise `ConvertToWorker(v, target, 9, a6, info, 1, 1, false)` when the
  target is not px, then a percent current unit (10) re-scales with
  `MulDiv(v, 10000, 100 * (a5 or 1))` and keeps unit 10.
Finally `SetValue(this, v, unit)` and 0.

Ported: `set_float_value_keep_units` in `css_parser.h`/`css_parser.cpp`,
reusing `css_unit_by_type`, `truncate_float_to_int32`, `is_scaler_unit`,
`convert_to`, `convert_to_worker_value`, `mul_div` and `set_unit_value`.

Tests: the equal-unit scale (1.5 px -> 150); units 13..15 skipping the lookup;
the zero/non-scaler target rejections; a current unit 0 storing the target;
the percent path with a5 = 0 and 2 (10000 and 5000); and two scaler units
going through `ConvertTo` and keeping the current unit.

## 345. _7csnipre

Zero IDA: `_7csnipre` (`0x180368F90`) was decoded from `edgehtml.dll` with
`objdump` (the saved `edgehtml.i64` still fails with `internal error 1228`).

Recovered: a length of -1 is expanded to the null-terminated length of that
string; then false when n2 > n1; otherwise the first n2 code units are
compared with ASCII A-Z folded to a-z on both sides, returning true when they
all match.

Ported: `cs_ni_prefix_equal` in `css_parser.h`/`css_parser.cpp`.

Tests: exact match with different case, a longer s1 (prefix), a longer s2
(rejected), the -1 sentinels on either side, empty strings, punctuation, and a
non-letter mismatch (`'` vs `` ` ``).

Corrected in §346: the comparison runs over n1 code units of s1 (s1 must be
the prefix of s2, so n1 > n2 is the rejected case), not the other way round;
the implementation and tests were swapped accordingly.

Limits: the DLL's >2^31 length assertion is not modeled; null pointers are
not handled.

Context: this is a callee of `LookupTypeName` (0x1804A96D4), which together
with the `TypeDesc` search table at 0x1816DA190 is needed before
`CUnitValue::FromValueAndUnit` (0x1804A9658) can be ported.

## 346. LookupTypeName and FromValueAndUnit

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Data read from the DLL:
- The search-order table at `0x1816DA190` has 18 TypeDesc records in this
  order: px, %, pt, pc, in, cm, mm, em, ex, *, float, vh, vw, vmin, vmax, ch,
  rem, fr (unit ids 9, 10, 1..7, 11, 12, 16..22). A TypeDesc has the name at
  +0, the unit id at +8 and the name length at +0x14 (every record's +0x14
  byte equals its name length).
- The static treatment at `0x1817025A8` has +0x29 = 0x4B and +0x2A = 0x02;
  LookupTypeName reads only +0x29 bit 2 and +0x2A bits 0-1.

Recovered:
- `LookupTypeName(text, len, table, count, treatment, allow_prefix, out)`:
  scans the table; an entry matches when its name is a case-insensitive
  prefix of the text (`_7csnipre`, so name length <= text length). A longer
  text is accepted when `allow_prefix` is false, or when the next code unit is
  a space and treatment+0x2A bit 0 is set; otherwise the scan continues. On a
  match `*out` gets the unit id. With no match the result is E_INVALIDARG when
  +0x29 bit 2 or +0x2A bit 1 is set, else 0.
- `FromValueAndUnit(this, float, text, len)`: calls LookupTypeName with the
  table, count 18, the static treatment and allow_prefix true; on success
  stores the unit type and the float value with `SetFloatValueHelper`.

Also corrected from the call site analysis: on Win64 the register slot
follows the argument position, so for `(this, float, text, len)` the float
takes xmm1, text r8 and length r9 (rdx is skipped). This explains the "r9 as
length" in the wrapper.

Ported: `TypeDesc`, `lookup_type_name`, `from_value_and_unit` in
`css_parser.h`/`css_parser.cpp`, with the search table as
`kTypeNameSearchOrder` and a local `is_type_name_space` (IsCharSpaceW from the
WINHTTP import at 0x18147F950: ASCII whitespace plus NBSP).

Tests: exact and case-insensitive lookups, the space-prefix rule with the
flag clear and set, the unconditional prefix when allow_prefix is false, both
E_INVALIDARG flags, and FromValueAndUnit storing px 12 -> 1200 and fr 1.5 ->
15000 while a bogus unit leaves the value untouched.

## 347. CUnitValue::PixelValueHelper (non-calc paths)

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved
`edgehtml.i64` still fails with `internal error 1228`).

Recovered from `0x180804270`: unit 23 returns
`GetCalcPixelValue(this, element, info, a4, 0, 0, 0)`; unit 0 returns 0;
every other unit returns `GetPixelValueCore(this, info, a4, a5, false)`.
The `a6` argument is never read, and the element is only used by the calc
branch.

Ported: `pixel_value_helper` with a `PixelValueHelperResult`
(`Ok` / `UnsupportedCalc`) in `css_parser.h`/`css_parser.cpp`, reusing
`get_pixel_value_core`.

Tests: unit 0 -> 0; px 50 -> 50 and "zzz" 42 -> 42 with the px-shortcut
CUnitInfo; unit 23 -> `UnsupportedCalc` leaving the output untouched.

Limits: the calc branch needs `GetCalcPixelValue` (`0x18025FFD0`), which is a
chain through `0x180260040` (uses the ported `CalcFromIndex`, then
`0x180260104`) into `Css3Calc::EvaluateExpression` (ported as
`evaluate_expression`) plus a clamp on the calc's +16 field; the context
construction and its cold paths are not yet decoded.

## 348. CUnitValue::GetCalcPixelValue

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered across the three functions `GetCalcPixelValue` (0x18025FFD0),
`0x180260040` and `0x180260104`:
- a non-calc unit returns 0; otherwise the calc is `CalcFromIndex(
  GetValueHelper(this))` (the holder lookup is the port's model, so the port
  takes the calc directly);
- a 0x30-byte context is zeroed, its +24 float is `(float)a4` and its +32
  field is the CUnitInfo pointer;
- when an element node is present, `GetStats` runs and
  `GetCalcCtxFromNode(element, a6, a7, &ctx, &stats)` fills the lengths;
- a one-value calc (`+0x2C == 1`, the port's one-element array) does
  `GetPixelsFromUnitValue(&ctx, &elements[0].value)` and stores the truncated
  float as unit 8, otherwise `EvaluateExpression` runs;
- finally `ClampToRange(calc+0x10, &result)` (inlined: the float branch is
  ClampFloatToRange, the int branch raises to `limit >> 4`) and the result
  goes through `GetValueHelper`.

Ported: `get_calc_pixel_value` with `CalcPixelValueResult` (`Ok`,
`UnsupportedContext`, `InvalidExpression`) in `css_parser.h`/
`css_parser.cpp`, reusing `get_pixels_from_unit_value`,
`evaluate_expression`, `set_unit_value`, `clamp_to_range` and
`get_value_helper`.

Tests: a non-calc unit -> 0; an empty calc -> `InvalidExpression`; a
one-element px calc without a CUnitInfo -> `UnsupportedContext`; px 100 with
the px-shortcut info -> 100; the +16 limit raising 100 to 200; and a
two-operand `+` expression -> 40000.

Limits: `GetCalcCtxFromNode` (`0x1801555E8`, the element/font/format context)
is not ported, so an element node is reported as `UnsupportedContext`; the
fancy/char format arguments are therefore unused.

## 349. CStr::EqualsMemcmp and CStr::CopyToWString

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered:
- `EqualsMemcmp` (`0x180085664`): false unless `Length()` equals the given
  length, then `memcmp(text, other, 2 * length) == 0`.
- `CopyToWString` (`0x180808B04`): constructs the hidden return
  `std::wstring` from the text when it is non-null, otherwise an empty
  wstring (SSO capacity 7, length 0, first unit 0). The wstring constructor
  at `0x1803899B0` is `basic_string<wchar_t>::basic_string(const wchar_t*)`.

Ported: the `CStrModel` methods `EqualsMemcmp` and `CopyToWString` (the latter
as a `std::u16string`, since the port models UTF-16 strings as u16string).

Tests: equal and differing text, length mismatches both ways, the copy, and
an empty CStr comparing equal to a null pointer over zero length and copying
to an empty string.

Not ported (documented):
- `CStr::ComputeCrc` (`0x18023E7C4`) folds each code unit through
  `WINHTTP.dll!CharUpperW` (the import at 0x18147FB08) into a 16-bit
  `crc = (crc << 7) ^ (crc >> 9) ^ upper(c)`; CharUpperW's non-ASCII behavior
  is system NLS and not recoverable from this DLL.
- `CBufferedStr::QuickAppend` (`0x18011C4E0`): the `CBufferedStr` class is not
  modeled.

## 350. ENUMDESC::StringPtrAndLengthFromEnum and Css3Calc::HasViewportUnit

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered:
- `StringPtrAndLengthFromEnum` (`0x180225CCC`): scans the 24-byte records
  (value dword at +16 of each) and for the first value match stores the name
  (+0) and the length (+8); E_INVALIDARG for an empty descriptor or no match,
  leaving the outputs untouched.
- `HasViewportUnit` (`0x18080B93C`): `GetStats`, then true when the vw (+6)
  or vh (+5) flag is set (only those bytes are zeroed before the call).

Ported: `string_ptr_and_length_from_enum` and `has_viewport_unit` in
`css_parser.h`/`css_parser.cpp`, with an `EnumEntry::length` field (kept last
so existing entry lists remain valid) and reusing `get_calc_stats`.

Tests: name/length lookup, the no-match and empty cases (outputs untouched),
and the viewport check for empty, vh, vw, px and mixed element lists.

## 351. Css3Calc::GetStringCStrAppend

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x18080B910`: the virtual call at vtable+0x18 (dispatched
through the CFG guard `__guard_dispatch_icall_fptr`) is
`Css3Calc::GetString` (`0x18080B8F0`), whose text is appended with
`CStr::Append` (`0x18041D440`) as a tail call.

Ported: `get_string_cstr_append` in `css_parser.h`/`css_parser.cpp`,
composing `get_calc_string` and `CStrModel::Append`.

Tests: `calc(2.5px)` from a single px operand, a second call appending, and a
unit-8 operand without a CUnitInfo leaving the CStr empty (the port's GetString
returns null where the DLL would dereference null).

Not ported (documented):
- `Css3Calc::AreEqual` (`0x180217DF8`): pointer equality, otherwise both
  non-null and `Css3Calc::Compare` (`0x1802A1610`) non-zero - Compare is not
  ported.
- `Css3Calc::CalculateHash` (`0x18054387C`): a 16-bit fold over
  `16 * (+0x2C)` raw bytes of the element array plus the 4 bytes at +0x10,
  with the seed's low byte added to +0x2C and the high byte folded first. The
  DLL hashes the element struct's raw bytes, including padding that its
  constructors do not initialize, so the value is not reproducible from the
  port's logical fields.

## 352. CFancyFormat::HasTransformList

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x1803DB970`: the transform list pointer at CFancyFormat
+0x870; false when it is null, otherwise true when the list's +0x10 dword is
non-zero.

Ported: a minimal `FancyFormatView` (+0x870 pointer) and `TransformListView`
(+0x10 count) - only the observed fields - and `has_transform_list` in
`css_parser.h`/`css_parser.cpp`.

Tests: no list, an empty list, and a list with two elements.

Limits: the rest of CFancyFormat is not modeled; the sibling predicates
(HasScale, HasRotate, HasTranslate, HasPerspective, IsScale3D, IsRotate3D) and
their fields remain unported.

## 353. CFancyFormat::IsScale3D

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x18024FD9C`: a zeroed CUnitValue is given the constant 1.0
with unit 12 and float storage (SetFloatValueHelper), then the result is
`!IsEqualHelper(this + 0x3FC, &one)`.

Ported: `FancyFormatView::scale` (+0x3FC) and `is_scale3d` in
`css_parser.h`/`css_parser.cpp`, reusing `set_float_value_helper` and
`is_equal_helper`.

Tests: a 1.0 unit-12 float scale is not 3D, 2.0 is, and 1.0 with another unit
is (different units are never equal).

## 354. CFancyFormat::HasRotate

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x1803DBC00` and its jump tables at `0x1806679F8` (dword
targets) / `0x180667A0C` (30 byte indices), read from the DLL: the float at
+0x3CC and the unit byte at +0x3D0 are converted by unit - 0 and 24 keep the
value, 25 and 29 (deg) multiply by 180 and divide by pi, 26 (grad) multiplies
by 200, 27 (turn) divides by 2pi - and the result is compared with zero.
Units 1..23, 28 and above 29 reach an abandonment.

Constants read from the DLL: 180.0 (0x18154AA2C), pi (0x18154AA28), 200.0
(0x181592920), 2pi (0x18154B108).

Ported: `FancyFormatView::rotate_angle` (+0x3CC), `rotate_unit` (+0x3D0) and
`has_rotate` in `css_parser.h`/`css_parser.cpp`.

Tests: unit 0 zero/non-zero, rad, deg (including zero), grad 0.5, turn 2pi
and zero, plus the abandoning units 9 and 30 (reported as false).

## 355. CFancyFormat::HasScale

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x1803DBB20`: a 1.0 float unit-12 CUnitValue is built, then
the function returns true unless the x-scale unit (+0x3F0) is 12, the x value
(+0x3EC, read as a float when +0x3F1 is 1, otherwise as an int divided by
10000.0) equals 1.0, and both the y (+0x3F4) and z (+0x3FC) scales equal that
same value. The 10000.0 constant is at `0x18154C4FC`.

Ported: `FancyFormatView::scale_x` (+0x3EC), `scale_y` (+0x3F4) and
`has_scale` in `css_parser.h`/`css_parser.cpp`, reusing
`get_float_value_internal` and `is_equal_helper`.

Tests: a non-12 unit, a complete identity (false), a changed float x, an
integer x of 10000, and a changed y.

## 356. CFancyFormat::HasTranslate

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x18037AD30` (with the int paths at `0x180641118`/`0x18064112A`):
each translate component (+0x3B4/+0x3BC/+0x3C4, unit +0x3B8/+0x3C0/+0x3C8,
is_float +0x3B9/+0x3C1/+0x3C9) is non-zero when float storage has
`|value| >= 0.0001` (comiss `jbe`, so NaN counts) or int storage is not 0; if
all are zero the result is true when any component's unit is 23 (calc).
The 0.0001 constant is at `0x18154AA30` and the double abs mask at
`0x18154AA40`.

Ported: `FancyFormatView::translate_x/y/z` and `has_translate` in
`css_parser.h`/`css_parser.cpp`.

Tests: all zero, a float below the threshold, a float above it, NaN, an int
component, a calc unit with a zero value, and a non-calc unit.

## 357. CFancyFormat::IsRotate3D

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x18024FDE4`: a zeroed CUnitValue is given 0.0 with unit 12
and float storage (SetFloatValueHelper), then the result is true unless both
`IsEqualHelper(this + 0x3D4, &zero)` and `IsEqualHelper(this + 0x3DC,
&zero)` hold.

Ported: `FancyFormatView::rotate_x` (+0x3D4), `rotate_y` (+0x3DC) and
`is_rotate3d` in `css_parser.h`/`css_parser.cpp`, reusing
`set_float_value_helper` and `is_equal_helper`.

Tests: unit-0 values (never equal to the unit-12 zero), both zero, a non-zero
x, back to zero, a non-zero y, and a different y unit.

## 358. CFancyFormat::HasPerspective

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x180527C60` with its cold path at `0x18077CF74`: the unit byte
at +0x338 is 0 or 15 -> false; otherwise `IsValueZero(this + 0x334)` -> false;
otherwise true.

Ported: `FancyFormatView::perspective` (+0x334) and `has_perspective` in
`css_parser.h`/`css_parser.cpp`, reusing `is_value_zero`.

Tests: unit 0, unit 15, a zero int value, a non-zero int, a float below the
0.0001 threshold and one above it.

## 359. CFancyFormat::Has3DIndividualTransform

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x18024FD44`: true when the z translate unit (+0x3C8) is 23,
or the z translate (+0x3C4) is not zero (`IsValueZero`), or `IsRotate3D`, or
`IsScale3D`; false otherwise.

Ported: `has_3d_individual_transform` in `css_parser.h`/`css_parser.cpp`,
composing the already ported `is_value_zero`, `is_rotate3d` and `is_scale3d`.

Tests: the default format, the all-identity format (false), a calc z unit, a
non-zero z translate, a non-zero rotate x (float storage), and a changed z
scale.

Note: `IsScale3D` reads only the z scale (+0x3FC), which the tests respect.

## 360. CFancyFormat::HasDisplayTransform2D

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x180030A60`, its cold paths at `0x180658698`/`0x1806586D8`
and its rotate jump tables at `0x1806586F4`/`0x180658708` (the same unit
mapping as HasRotate's tables): a non-empty transform list (+0x870, count
+0x10) goes straight to the common check; otherwise a non-zero translate, a
non-zero converted rotate angle, or a scale other than 1.0 unit 12 also go
there, and an all-identity format returns false. The common check returns
false when the transform list's +0x18 byte is set, when
`Has3DIndividualTransform` holds, or when +0x330 is set and the +0x32C value
is zero; otherwise true.

Ported: `TransformListView::field18` (+0x18), `FancyFormatView::field_32c`
(+0x32C) / `field_330` (+0x330), the shared `convert_rotate_to_degrees`
(also used by `has_rotate`) and `has_display_transform2d` in
`css_parser.h`/`css_parser.cpp`.

Tests: the identity format (false), a translate, a rotate angle, a changed
scale, a non-empty list (true) with +0x18 set (false), and the +0x330/+0x32C
suppression.

## 361. CFancyFormat::IsPreserve3D and IsFigure

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered:
- `IsPreserve3D` (`0x18053B1F4`): `this[0x16C] >> 7` (a one-byte field).
- `IsFigure` (`0x180524860`): `b = this[0x173]`; false when `(b >> 5) == 1` or
  `b < 0x20`; true otherwise.

Ported: `FancyFormatView::field_16c` (+0x16C), `field_173` (+0x173),
`is_preserve3d` and `is_figure` in `css_parser.h`/`css_parser.cpp`.

Tests: bit 7 clear/set (0x7F, 0x80, 0xFF) and the figure byte at 0, 0x1F,
0x20, 0x3F, 0x40 and 0x80.

## 362. CFancyFormat::IsMsLegacyGridContainer

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x1804897A0`: `(this[0x419] & 0x1F)` must be `0x0E`, then the
unsigned byte `(this[0x4F] - 0x18)` must be at most 1.

Ported: `FancyFormatView::field_419` (+0x419), `field_4f` (+0x4F) and
`is_ms_legacy_grid_container` in `css_parser.h`/`css_parser.cpp`.

Tests: display 0, +0x4F at 0x17/0x18/0x19/0x1A, and the low-5-bit mask
(0x2E matches, 0x0F does not).

## 363. CCharFormat::GetWritingMode

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x180433EF8` with the cold path at `0x180689208`: when
`(this[2] & 0x0C) == 4` the base is `(((~this[0x54]) >> 6) & 1) | 2`, otherwise
`(this[0x54] & 0x40) ? 1 : 0`; bit 0x200 of the +0 word then adds 4.

Ported: a minimal `CharFormatView` (flags word +0, byte +2, byte +0x54) and
`get_writing_mode` in `css_parser.h`/`css_parser.cpp`.

Tests: the default 0, +0x54 = 0x40 -> 1, +0x200 -> 5, the cold path with
+0x54 = 0x40 -> 6 and 0 -> 7 (then without +0x200 -> 3), and +2 = 0x08 back
on the fast path -> 0.

Limits: the rest of CCharFormat is not modeled.

## 364. CCharFormat::IsEditable

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x1802AF978`: `(this[0x9F] & 3) != 0`.

Ported: `CharFormatView::field_9f` (+0x9F) and `is_editable` in
`css_parser.h`/`css_parser.cpp`.

Tests: 0 (false), 1, 2, 3 (true) and 0xFC (false - only the low two bits
matter).

Not ported: `GetLanguageId` (`0x1807A9608`) and `GetLineHeight` (`0x1807A9648`)
go through the atom table and its sorting context.

## 365. CFancyFormat::HasVisitedColor

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x180523BB0`: true when `block_a[0x9D] & 4`, or
`(signed char)block_b[3] < 0`, or `(signed char)block_b[0x167] < 0`, or
`block_b[0x16B] & 0xF0`, or `block_c[0xB2] & 0x60`, or
`(signed char)block_c[0xB2] < 0`; false otherwise. The three blocks are
reached at +0x2A8, +0x2B8 and +0x2C0 and the DLL dereferences them without a
null check.

Ported: `FormatInfoView` (the three block pointers) and `has_visited_color` in
`css_parser.h`/`css_parser.cpp`.

Tests: the all-zero blocks, each triggering bit/byte in turn, the 0x0F
non-trigger nibble, and the sign-bit cases.

## 366. CFancyFormat::IsWebkitCompatibleFieldset

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x18031AA08`: false unless the tag argument is 0x27
(fieldset), then `(this[0x419] & 0x1F) == 1`.

Ported: `is_webkit_compatible_fieldset` in `css_parser.h`/`css_parser.cpp`,
reusing the already modeled `field_419`.

Tests: field 0 (false), field 1 with tag 0x27 (true), tag 0x26 (false), field
0x21 (true - the low five bits), field 0x0E (false).

Not ported this iteration: `ShouldApplyColorValue` (0x1807A8B68) is a thunk
into `0x180525330`, and `ShouldBackupBackgroundsAndColors` (0x18052D4C0)
depends on a global feature flag and a cold path.

## 367. CFancyFormat::GetBorderSpacingPair

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from the worker `0x180299AE0` (the exported `0x180299AA0` only
forwards to it with count 2): `out[0] = AssignmentHelper(&this[0x30C])`;
`out[1] = AssignmentHelper(this[0x318] ? &this[0x314] : &this[0x30C])`.

Ported: `FancyFormatView::border_spacing` (+0x30C), `border_spacing_v`
(+0x314), `field_318` (+0x318) and `get_border_spacing_pair` in
`css_parser.h`/`css_parser.cpp`, reusing `assignment_helper`.

Tests: the horizontal value copied to both slots when +0x318 is clear, and the
vertical value in the second slot when it is set.

Also surveyed this iteration: `CAngleValue::GetConvertedValue` (0x180377F10)
turned out to be the same unit conversion already factored as
`convert_rotate_to_degrees`, so it was not duplicated.

## 368. IsWCHARAllowed, all properties

Zero IDA: decoded from `source-material/Dll-dependencies/iertutil.dll` with
`objdump` (the saved `edgehtml.i64` still fails with `internal error 1228`).

Recovered from `0x180009AD8` with the property paths at `0x18003CF1C`
(property 6) and `0x18003CEE0` (property 12) and the kind paths at
`0x18003CE9E`:
- kind 1: property 6 -> `c && c != '/' && c != '?' && c != '\\'`; property 12 ->
  the scheme character rule; otherwise `c != 0`;
- kind 2: `c != 0`;
- kind 4: false for NUL, `allow_special` for '"', '<', '>' and for controls
  below 0x20, true otherwise;
- any other kind: false.

Ported: `is_wchar_allowed(property, c, kind, allow_special)` in
`uri.h`/`uri.cpp`. `is_wchar_allowed_scheme` now delegates to it (property 12,
`allow_special` true) - with that flag kind 4 is exactly `c != 0`, so the
scheme walk's earlier behavior is unchanged.

Tests: property 6's four rejections, property 12 (letters, '+', '%'), the
generic property, kind 2, kind 4 with and without `allow_special` (quotes and
0x1F), and kinds 0, 3 and 5 rejecting everything.

## 369. CFancyFormat::SetWhitespace

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x180274184`: `orb $0x40, 0x57(%rcx); ret` - it sets bit 0x40
of the +0x57 byte, and the int argument is never read.

Ported: `FancyFormatView::field_57` (+0x57) and `set_whitespace` in
`css_parser.h`/`css_parser.cpp`.

Tests: the bit set from 0, unchanged by a second call with another argument,
and 0x80 -> 0xC0.

Context: `Css3Calc::GetIntoUnitValue` was surveyed but its `CacheCalc` step is
a red-black-tree insertion into the TLS calc cache (with rotations and rebalancing
calls), beyond a single decodable function; `CAngleValue::GetConvertedValue`
was confirmed to abandon for units 1..23 and 28, so it was not duplicated
either.

## 370. CSvgFormat::HasMarker

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x18004B57C`: true when any of the dwords at +0x30, +0x34 or
+0x38 differs from -1; false only when all three are -1.

Ported: a minimal `SvgFormatView` (the three ints) and `has_marker` in
`css_parser.h`/`css_parser.cpp`.

Tests: all -1 (false), a zero in the middle slot, a value in the third, and a
value in the first.

Limits: the rest of CSvgFormat is not modeled.

## 371. CWorldTransform::GetInverseScaleX / GetInverseScaleY

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x18015D6F8` and `0x18015D718`: when bit 30 of the +8 dword is
clear both return 1.0; otherwise the inverse of the +4 float (X) or the +0
float (Y).

Ported: a minimal `WorldTransformView` (+0 float, +4 float, +8 dword) and
`get_inverse_scale_x` / `get_inverse_scale_y` in
`css_parser.h`/`css_parser.cpp`.

Tests: the flag clear (both 1.0), the flag set (0.5 and 0.25), and another bit
set (still 1.0).

## 372. CFancyFormat::HasDisplayTransform3D

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x180030BC0`: the body is the same as
`HasDisplayTransform2D`'s (a non-empty transform list, a translate, a
converted rotate angle from `CAngleValue::GetConvertedValue`, or a scale other
than 1.0 unit 12 all fall through to the common tail; an identity format
returns false). The common tail differs: it returns true when the transform
list's +0x18 byte is set or `Has3DIndividualTransform` holds, and otherwise
only when +0x330 is set and the +0x32C value is non-zero.

Ported: `has_display_transform3d` in `css_parser.h`/`css_parser.cpp`,
composing `has_translate`, `convert_rotate_to_degrees`, `is_equal_helper`,
`has_3d_individual_transform` and `is_value_zero`.

Tests: identity (false), a 2D translate (false - the tail rejects it), a
rotate angle (false), a transform list without and with +0x18 (false/true), a
z translate (true), and +0x330 with a zero and a non-zero +0x32C (false/true).

## 373. CFancyFormat::HasTransform

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x180375A80`: true for a non-empty transform list (+0x870,
count +0x10), a `HasTranslate`, a non-zero `CAngleValue::GetConvertedValue` of
the rotate angle (+0x3CC/+0x3D0), or a scale (+0x3EC/+0x3F4/+0x3FC) other than
1.0 unit 12; false only when all of those are the identity.

Ported: `has_transform` in `css_parser.h`/`css_parser.cpp`, composing
`has_translate`, the shared `convert_rotate_to_degrees` (the recovered
`GetConvertedValue` mapping) and `is_equal_helper`.

Tests: identity (false), a non-empty list, a translate, a rotate angle, a
changed x scale, and the abandoning rotate unit 9 (reported false).

## 374. CFancyFormat::GetOpacity

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x1801C79B0`: a null output returns E_POINTER; otherwise the
float at +0x414 is written to the output as a VT_R4 VARIANT.

Ported: `FancyFormatView::opacity` (+0x414) and `get_opacity` (the VARIANT is
modeled as a float out) in `css_parser.h`/`css_parser.cpp`.

Tests: the value is read, and a null output gives E_POINTER.

Limits: the override-format path through `0x1801C7A1C` (when the accessor is
given an explicit format) is not ported. `HasMaskImage` (0x18004C328) was also
surveyed: its cold path needs the same atom-cache and `ImgCtxCookie` helpers as
`HasBackgroundImage`, so it stays blocked.

## 375. Tree::ANode::Parent

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x1803A4C30` (reached through the `TreeReader::GetParent`
thunk at `0x180585378`): null when `(+84 flags & 0x4000001) == 0x4000001`,
otherwise the pointer at +48.

Ported: `parent(const ElementNodeView&)` in `dom.h`/`dom.cpp`, reusing the
already modeled `flags84` (+84) and `field48` (+48).

Tests: a normal node returns its +48 pointer, the masked-away flag 0x4000000
still does, and 0x4000001 / 0x4000003 give null.

## 376. Css3Calc::Compare and AreEqual

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered:
- `Compare` (`0x1802A1610`): false when the +0x0C byte, the +0x10 dword (the
  port's clamp) or the +0x2C operand count differ, otherwise
  `memcmp(element arrays, 16 * count) == 0` - returns 1 for equal.
- `AreEqual` (`0x180217DF8`): pointer equality, otherwise both non-null and
  `Compare != 0`.

Ported: `CalcSerializerState::field_0c` (+0x0C), `compare_calcs` and
`are_equal_calcs` in `css_parser.h`/`css_parser.cpp`. The element array is
compared field by field (kind, group length, value bits, unit, is_float)
because the port's element layout differs from the DLL's 16-byte struct; the
DLL's memcmp also covers struct padding, which the port does not model.

Tests: equal calcs, a changed clamp, +0x0C, an extra element, a changed int
value, a changed group length, equal and differing float bits, and AreEqual
with the same object, a null, both null, and an equal copy.

This supersedes the "AreEqual not ported" note in §351.

## 377. GetInternalStorageDispidForTransformPropertyDesc

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x180152D00` and its cold path `0x1806E0472`: a descriptor
address is compared against three singletons - `s_propdescCSVGMixinProperties
transform` (0x181181DA0) -> 0x80011537, `s_propdescCSVGGradientElement
gradientTransform` (0x18125E320) -> 0x41D, `s_propdescCSVGPatternElement
patternTransform` (0x181266620) -> 0x41F - returning -1 otherwise. The
descriptor names come from the saved `edgehtml.names.txt`.

Ported: `get_internal_storage_dispid_for_transform_property_desc` in
`dom.h`/`dom.cpp`, matching by descriptor name (they are singletons) with
`names_equal_ci`.

Tests: the three names, an upper-case variant, and an unrelated property
(-1).

## 378. CFancyFormat::GetVisibility

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x1802ABC00` (cold path `0x18074A09C`): a null output returns
E_POINTER; otherwise the low three bits of the +3 byte are written as a VT_I4
VARIANT. With an explicit format the accessor defers to
`GetPropertyValue` (`0x1801C7A1C`).

Ported: `FancyFormatView::field_3` (+3) and `get_visibility` (the VARIANT
modeled as an int out) in `css_parser.h`/`css_parser.cpp`.

Tests: 0x0B -> 3, 0xF8 -> 0, and a null output -> E_POINTER.

Limits: the override-format path is not ported.

## 379. CUnitValue::FormatBSTR

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`); the delay-import directory was parsed
from the DLL to identify the callee.

Recovered from `0x1808040BC`: FormatBuffer into a 128-code-unit buffer with
the caller's keep_unit, an abandonment on a negative result, then
`SysAllocString(text)` (OLEAUT32 ordinal 2, the delay import slot at
0x18184D138) checked by `Abandonment::CheckAllocationUntyped` (0x18053E600).

Ported: `format_bstr` in `css_parser.h`/`css_parser.cpp`, reusing
`format_buffer`. The BSTR allocation is modeled as the returned u16string and
its out-of-memory abandonment is not modeled.

Tests: px 250 -> "2.5px", unit 0 -> an empty text, and the calc unit without a
holder -> false with the output untouched.

## 380. CTransitionDescriptor::GetPrecisionType

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x1801551F8`: the descriptor's +0 pointer leads to a holder
whose +8 pointer is the property record; a null record gives 0, otherwise
bit 5 of its +0x2C dword.

Ported: `TransitionPropertyView` (+0x2C), `TransitionValueHolderView` (+8),
`TransitionDescriptorView` (+0) and `get_precision_type` in
`css_parser.h`/`css_parser.cpp`.

Tests: no holder, no property, bit 5 set, bit 5 clear (0xDF), and -1.

## 381. CFancyFormat::SetOpacity

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x180259E30`: the input float is clamped with the SSE
`maxss`/`minss` semantics (`a = (0 > v) ? 0 : v`, `f = (1 < a) ? 1 : a`, so
NaN propagates), stored at +0x854, and bit 6 of +0x169 is cleared only when
the result is exactly 1.0.

Ported: `FancyFormatView::field_854` (+0x854), `field_169` (+0x169) and
`set_opacity` in `css_parser.h`/`css_parser.cpp`.

Tests: 0.5 (bit set), 1.0 (cleared), 2.0 clamped with the other +0x169 bits
kept, -1.0 clamped to 0, and NaN stored with the bit set.

Note: the setter writes +0x854 while the getter (§374) reads +0x414 - the two
accessors reach different objects, so both offsets are kept as observed.

## 382. CFancyFormat::GetRotate worker

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x18029A1D0` (the exported `0x18029A190` forwards to it with
count 1): any count other than 1 abandons; otherwise four 8-byte values are
copied out - +0x3CC (the rotate angle, its unit at +0x3D0 and is_float at
+0x3D1), +0x3D4, +0x3DC and +0x3E4.

Ported: `FancyFormatView::rotate_z` (+0x3E4), `field_3d1` (+0x3D1) and
`get_rotate` in `css_parser.h`/`css_parser.cpp`; the first output carries both
the raw dword bits and the float view.

Tests: the four copied values, the is_float flag from +0x3D1, and count 2
reporting false while leaving the output untouched.

## 383. CFancyFormat::GetScale worker

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x18029B650` (the exported `0x18029B610` forwards with count
3): any count other than 3 abandons; otherwise +0x3EC, +0x3F4 and +0x3FC are
copied into out[0..2]. No new fields were needed - all three are already
modeled (`scale_x`, `scale_y`, `scale`).

Ported: `get_scale` in `css_parser.h`/`css_parser.cpp`.

Tests: the three copied values with count 3, and count 1 reporting false with
the output untouched.

## 384. CFancyFormat::GetTransformOrigin worker

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x18029B750` (the exported `0x18029B710` forwards with count
3): any count other than 3 abandons; otherwise +0x31C, +0x324 and +0x32C are
copied into out[0..2].

Ported: `FancyFormatView::field_31c` (+0x31C), `field_324` (+0x324) and
`get_transform_origin` in `css_parser.h`/`css_parser.cpp` (the third value
reuses the already modeled `field_32c`).

Tests: the three copied values with count 3, and count 2 reporting false with
the output untouched.

## 385. CFancyFormat::GetPerspectiveOrigin worker

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x18029CD60` (the exported `0x18029CD20` forwards with count
2): any count other than 2 abandons; otherwise +0x33C and +0x344 are copied
into out[0..1].

Ported: `FancyFormatView::field_33c` (+0x33C), `field_344` (+0x344) and
`get_perspective_origin` in `css_parser.h`/`css_parser.cpp`.

Tests: the two copied values with count 2, and count 3 reporting false with
the output untouched.

## 386. CFancyFormat::GetObjectPosition worker

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x18029CCF0` (the exported `0x18029CCB0` forwards with count
2): any count other than 2 abandons; otherwise +0x404 and +0x40C are copied
into out[0..1].

Ported: `FancyFormatView::field_404` (+0x404), `field_40c` (+0x40C) and
`get_object_position` in `css_parser.h`/`css_parser.cpp`.

Tests: the two copied values with count 2, and count 1 reporting false with
the output untouched.

## 387. CCharFormat::GetFontWeight

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x1802AF570`: the fast path writes the float at `(+8)+0x18` as
a VT_R4 VARIANT (E_POINTER for a null output). The +8 pointer indirection is
flattened into the view, as in §374.

Ported: `CharFormatView::field_18` (+0x18) and `get_font_weight` in
`css_parser.h`/`css_parser.cpp`.

Tests: the value is copied, and a null output gives E_POINTER.

Limits: the VARIANT marshaling and the explicit-format path are not modeled.

State of the zero-IDA vein: the remaining unported edgehtml.dll functions are
almost all either empty virtual stubs, VARIANT/COM plumbing, or depend on
unported subsystems (markup/tree/format context, atom caches, the calc cache
tree, scripting). A restored `edgehtml.i64` is now the main unblock for
substantial further porting.

## 388. CFancyFormat::GetPageBreakInsideAvoid

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x180534AE4`: `this[0x173] & 1` - bit 0 of the already modeled
`field_173` (also read by IsFigure, §361).

Ported: `get_page_break_inside_avoid` in `css_parser.h`/`css_parser.cpp`.

Tests: 0 (false), 1, 0xFE (false - only bit 0 matters) and 0xFF.

## 389. CFancyFormat::GetNormalizedFlexDirection

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x18042C0F0`: without bit 2 of +0x52E, the low two bits of
+0x16B; otherwise, when the bits 2-3 of +0x174 are 0 or 4, bit 2 of +0x173,
else `((+0x173 & 4) | 8) >> 2` (2 or 3).

Ported: `FancyFormatView::field_16b` (+0x16B), `field_174` (+0x174),
`field_52e` (+0x52E) and `get_normalized_flex_direction` in
`css_parser.h`/`css_parser.cpp` (reusing the modeled `field_173`).

Tests: the low-bit path, the origin branch, and both third-branch results
(3 and 2) plus a 0 from the second branch.

## 390. CRect::SafeAddOffsets

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x180066350` on a Win32-style CRect {left, top, right, bottom}:
`left += o.left; top += o.top; right -= o.right; bottom -= o.bottom;` and, when
the result is empty or inverted (`left >= right || top >= bottom`), `right` and
`bottom` become 0.

Ported: `IntRect` (the integer rectangle) and `safe_add_offsets` in
`layout.h`/`layout.cpp` - the port's existing `Rect` is a float {x, y, w, h}
model, a different type.

Tests: a kept rectangle, `left == right` zeroing both, and `top == bottom`
zeroing both.

## 391. CWebGLRenderingContextBase::IsUniformInCurrentProgram

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x1800E45F0`: without a current program (+0x1A0) the result is
0x80046027; a location whose +0x58 differs from the program's +0x30, or whose
+0x5C differs from the program's +0x58, gives 0x8004602B; otherwise 0.

Ported: `WebGLProgramView` (+0x30/+0x58), `WebGLUniformLocationView`
(+0x58/+0x5C), `WebGLRenderingContextView` (+0x1A0) and
`is_uniform_in_current_program` in `dom.h`/`dom.cpp`.

Tests: no program, the all-zero match, each mismatch, and a matching pair of
non-zero fields.

## 392. CHtmTag::AttrFromNameHelper

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x180365AB0`: null when the tag has no attributes (+8 count)
or the name is null; otherwise the first 0x38-byte record at +0x40 whose name
pointer (+0) is non-null, whose length (+8) equals the name's and whose text
matches the name case-insensitively (`_7csnipre`); null when none matches.

Ported: `HtmTagAttributeEntry`, `HtmTagView` (count + entries) and
`attr_from_name_helper` in `html_tokenizer.h`/`html_tokenizer.cpp`, reusing
`cs_ni_prefix_equal` (the vector stands in for the 0x38-byte stride).

Tests: no attributes, a null name, case-insensitive matches for two entries, a
length mismatch, an unknown name and a null entry name.

## 393. CHtmTag::ValFromName

Zero IDA: decoded from `edgehtml.dll` with `objdump` (the saved `edgehtml.i64`
still fails with `internal error 1228`).

Recovered from `0x180C22054`: `AttrFromNameHelper` is consulted; a match copies
the entry's +0x10 pointer to the output and returns true, otherwise the output
is nulled and it returns false.

Ported: `HtmTagAttributeEntry::value` (+0x10) and `val_from_name` in
`html_tokenizer.h`/`html_tokenizer.cpp`, reusing `attr_from_name_helper`.

Tests: a case-insensitive match returning the value, and an unknown name
clearing the output.

## 394. CBufferedStr::QuickAppend

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols): `source-material/ida/work/edgehtml.minimal5.pseudocode.txt` at
`0x18011C4E0`. The original `edgehtml.i64` is still unreadable.

Recovered behaviour: a null block is first initialized; `a3 > 0xFFFFFFFF` or
`length > ~a3` abandons with an arithmetic overflow; when
`length + a3 >= capacity` the block grows by 1024 (or by `a3 + 1` when
`a3 > 0x400`) and the old text is copied; then up to `a3` units are copied from
the source, stopping at a NUL or when the block fills (the terminator then
overwrites the last copied unit); finally the whole `a3` is added to the
length, even when fewer units were copied.

Ported as `BufferedStrModel` (+0 block, +8 capacity, +0xC length) and
`quick_append` in `css_parser.h`/`css_parser.cpp`. Documented deviations: the
model grows instead of writing one unit past the block or leaving the length
above the capacity, and an overflow returns instead of abandoning.

Tests: the first append (capacity 1024), a non-growing append, a NUL that
stops the copy while the length still grows, and a large append that grows by
`a3 + 1`.

## 395. CHtmTag::AtomizeFromStandardsTagStrings

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols): `source-material/ida/work/edgehtml.minimal5.pseudocode.txt` at
`0x180C21F6C`. The original `edgehtml.i64` is still unreadable.

Recovered behaviour: the flag 0x100 must be set and 0x800 clear (otherwise the
DLL abandons); the tag name (+8, when non-null and non-empty) is atomized in the
tag table (CDoc+5520); the namespace (+0x18) is atomized in the namespace table
(+5560); the local name (+0x10) is atomized in the namespace table too, or
reuses the namespace atom when both pointers are equal. Missing names leave -1.
The atoms are stored at +0x10 (local), +0x14 (namespace) and +0x18 (tag), the
flags gain 0x900 and it returns 0x900.

Ported: `HtmTagAtomizeView`, `AtomizeStatus`,
`kAtomizeFromStandardsTagStringsResult` and
`atomize_from_standards_tag_strings` in `html_tokenizer.h`/`html_tokenizer.cpp`.
The atom tables are two `std::function` callbacks (they are unported);
the port reports the flag failures as an enum instead of abandoning, and keeps
the atoms in separate members instead of overwriting the name pointers.

Tests: both flag checks (including that 0x100 is checked first), a null and an
empty tag name, a full atomization with three lookups, the shared-pointer reuse
(one namespace lookup), and a null namespace that still atomizes the local name.

## 396. CRect::IsClear / FastIntersects / Contains and CBufferedStr::Set / Free

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch2.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour:
- `CRect::IsClear` (0x180065458): true only when left, right, top and bottom
  are all zero.
- `CRect::FastIntersects` (0x18006B0C0): `left < other.right`,
  `top < other.bottom`, `right > other.left`, `bottom > other.top` (touching
  edges do not intersect).
- `CRect::Contains` (0x180127D3C): `left <= x < right` and
  `top <= y < bottom`.
- `CBufferedStr::Free` (0x180120A64): a non-null block is freed and the pointer
  nulled; capacity and length are untouched.
- `CBufferedStr::Set` (0x18012099C): frees first, sets the length to the
  source's (0 for null), the capacity to 1024 (length + 1 when the length is at
  least 0x400), allocates and copies the source with `StringCchCopyW` (an empty
  text for a null source).

Ported: `IntPoint`, `is_clear`, `fast_intersects` and `contains` in
`layout.h`/`layout.cpp`; `buffered_str_free` and `buffered_str_set` in
`css_parser.h`/`css_parser.cpp`. The buffer model represents the null pointer as
an empty `data`, so `quick_append` now performs the DLL's initial
`if (!block) Set(this, null)` step.

Tests: every edge of IsClear; overlap, touching edges and each failing
comparison of FastIntersects; the exclusive right/bottom bounds of Contains; Set
with text, null, a 1024-unit and a 1023-unit source (capacity 1025 vs 1024);
Free nulling the block while keeping capacity and length, and being a no-op on
an already null block.

## 397. CRect::ExtendTo / IsRectStraight / Size / ClipTo and CHtmTag::Matches

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch3.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable. `_7ToLower` (the global at 0x18011EDA4) was
decoded zero-IDA with `objdump`: ASCII A-Z become a-z in [start, end).

Recovered behaviour:
- `CRect::ExtendTo` (0x18012D43C): left/top shrink to the point, right/bottom
  grow to it.
- `CRect::IsRectStraight` (0x18019FD10): `left <= right && top <= bottom`.
- `CRect::Size` (0x180209554): `bottom - top` when the argument is non-zero,
  else `right - left`, as unsigned.
- `CRect::ClipTo` (0x18023514C): an SSE test requires both rects to be
  strictly non-empty and to overlap in all four comparisons; only then the
  rect is clamped to the other (left/top raised, right/bottom lowered) and 1
  is returned, otherwise it is unchanged and 0 is returned.
- `CHtmTag::Matches` (0x18018EEF4): the +4 dwords and the attribute counts
  must be equal; then each attribute of `this` must find a distinct, unused
  attribute of the other tag with the same name length, the same
  NUL-terminated name, the same value length and - when that length is
  non-zero - the same value text.

Ported: `extend_to`, `is_rect_straight`, `rect_size`, `clip_to` (plus
`IntPoint`) in `layout.h`/`layout.cpp`; `HtmTagAttributeEntry::value_length`
(+0x18), `HtmTagView::field_4` (+4) and `matches` in
`html_tokenizer.h`/`html_tokenizer.cpp`. A null name or value is compared as an
empty string (the DLL would dereference it).

Tests: ExtendTo inside/outside in every direction; IsRectStraight with equal,
valid and inverted edges; Size for width, height and unsigned wrap-around;
ClipTo clamping, no overlap and empty rects on either side; Matches for empty
tags, the +4 mismatch, count mismatch, attribute order, value length, value
text, name length, name text, the zero-value-length rule and a duplicated
attribute that cannot reuse the same match.

## 398. CRect::IntersectRectFast and CRect::FastContains

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch4.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable. (The session's last target failed on the
IDA 9.5 `ida_bytes.create_insn` rename; `minimal_decompile.py` now treats that
step as an optional fallback.)

Recovered behaviour:
- `CRect::IntersectRectFast` (0x180126C50): left/top raised to the other's,
  right/bottom lowered to it; true when the result is non-empty
  (top < bottom and left < right), otherwise the whole rect is zeroed and
  false returned.
- `CRect::FastContains` (0x180223D10): `other.left >= left`, `other.top >= top`,
  `other.right <= right` and `other.bottom <= bottom`.

Ported: `intersect_rect_fast` and `fast_contains` in `layout.h`/`layout.cpp`.

Also confirmed already ported (no change): `CUnitValue::ScaleTo`,
`CUnitValue::IsNullOrZero`, `CUnitValue::ScalePixelValueBy`,
`CFancyFormat::HasMaskImage/HasSVGFilterElement/UseSVGFilterAtoms` still need
the atom deatomization tables.

Tests: IntersectRectFast clamping, a disjoint pair (whole rect zeroed on both
axes), touching edges and a contained rect; FastContains equal edges, a
strictly inner rect, the zero rect and each failing edge. New tests for the
existing ScaleTo/IsNullOrZero round out the coverage (zero unit, float unit
change, scale 100 and 1, an out-of-range unit, unit 0 / zero / non-zero).

## 399. CFancyFormat::NormalizedDominantBaseline and IsBorderColorVisited

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch5.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour:
- `CFancyFormat::NormalizedDominantBaseline` (0x18006D344): true when the
  +0x52A byte has bit 1 and the low 5 bits of the +0x418 byte are non-zero.
- `CFancyFormat::IsBorderColorVisited` (0x1801DB248): bit `index` of the high
  nibble of the +0x16B byte - `((1 << index) & (byte >> 4)) == 1 << index`.

Ported: `FancyFormatView::field_52a` (+0x52A), `field_418` (+0x418),
`normalized_dominant_baseline` and `is_border_color_visited` in
`css_parser.h`/`css_parser.cpp`.

Also in this batch: `CUnitValue::GetFloatValueInDocPixels` (0x180157878) turned
out to be already ported (bool result), so no duplicate was kept; new tests
cover it (unit 0, %, float, px - whose internal value is 7/100 - and the
unsupported calc unit). `CCharFormat::CopyNoAddRef` is a whole-record copy plus
a flag bit, and `ReleaseAtoms`/`GetLineHeightProperties`/
`GetNormalizedFlexMainSize`/the twips getters need unported font-cache,
markup and atom subsystems.

Tests: NormalizedDominantBaseline for each bit of both fields, and
IsBorderColorVisited for set, clear and low-nibble-only bits.

## 400. CRect Area/IsRectEmpty/IsNear/SetMaxSize/CanContain, CStr Compare/StringSpan, CUnitValue legacy helpers

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch6.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour:
- `CRect::Area` (0x1803B0514): width * height, or 0 when either is not
  positive (32-bit unsigned product).
- `CRect::IsRectEmpty` (0x1803B5ED0): `left >= right || top >= bottom`.
- `CRect::IsNear` (0x1803AF400): each edge's absolute difference is within the
  tolerance (x edges by the first, y edges by the second).
- `CRect::SetMaxSize` (0x180870930): clamps the width to cx and the height to
  cy, keeping left/top.
- `CRect::CanContain` (0x180AD21B0): the other's width and height are at most
  this rect's.
- `CStr::Compare` (0x180333F1C): `_tcsicmp(other, text) == 0`.
- `CStr::StringSpan` (0x18041B61C): the text pointer and the length read from
  the header word before it (`header >> 1`).
- `CUnitValue::SetLegacyShiftedAndMaskedValue` (0x18053BAEC): unit = low
  nibble, value = `packed >> 4`; float storage divides by the unit's float
  scale (0 when the scale is 0), int storage keeps the shift; returns the unit.
- `CUnitValue::IsLegalToHaveNoUnitTypeSpecifier` (0x1804900BC): a unit-less
  value is legal unless the treatment's +41 flags (bit 2, no other bits, the
  sign bit clear) together with a context without digits or sign demand one
  (then +40 bit 0 decides); the +42 flag 4 rejects a non-zero argument when
  the context has no digits.

Ported: `rect_area`, `is_rect_empty`, `is_near`, `set_max_size`,
`can_contain` in `layout.h`/`layout.cpp`; `CStrModel::Compare`,
`CStrModel::StringSpan`, `set_legacy_shifted_and_masked_value`,
`is_legal_to_have_no_unit_type_specifier` in `css_parser.h`/`css_parser.cpp`.
`Compare` folds ASCII only (the DLL uses the CRT's locale-aware
`_tcsicmp`).

Tests: Area with zero, inverted and wrapping sizes; IsRectEmpty per axis;
IsNear within and across each tolerance; SetMaxSize clamping width and height
separately; CanContain equal, smaller and too-wide/too-tall; Compare equal
case-insensitively and each mismatch; StringSpan for text and empty; the legacy
setter for int, float, nibble masking and the zero scale; the unit-less
legality conditions.

## 401. CRect::StraightenRect, CFancyFormat logical width/overflow, CTypedValue serialized/variant init, CUnitValue::GetPixelValue

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch7.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour:
- `CRect::StraightenRect` (0x18052A140): swaps left/right when left > right and
  top/bottom when top > bottom.
- `CFancyFormat::GetLogicalWidth` (0x180A45E64): the +0x1D4 (width) or +0x1DC
  (height) field is selected by `a2 != 0 ? (a3 != 0 || (+2 & 8)) :
  ((+2 & 8) && a3 == 0)`.
- `CFancyFormat::GetLogicalOverflowX` (0x180B83704): the same selector picks
  the low three bits of +0x165, otherwise bits 3..5.
- `CTypedValue::InitFromCppSerializedData` (0x18023C948): stores the unit and
  the value (kind 0 int, kind 1 float), and the float flag is the kind except
  for units 24..29, where it is cleared; returns the kind.
- `CTypedValue::SetFromVariant` (0x18039E0D0): a VT_LLONG (20) variant's eight
  value bytes are copied (the unit and float flag come from bytes 4..5);
  anything else zeroes them.
- `CUnitValue::GetPixelValue` (0x180429940): unit 0 is 0, every other unit is
  GetPixelValueCore.

Ported: `straighten_rect` in `layout.h`/`layout.cpp`; `FancyFormatView::field_2`
(+2), `field_165` (+0x165), `logical_width_offset`, `get_logical_overflow_x`,
`get_pixel_value`, `init_from_cpp_serialized_data`, `VariantView` and
`set_from_variant` in `css_parser.h`/`css_parser.cpp`. `is_float` is a bool, so
non-zero kinds collapse to true (the DLL stores the whole byte).

Tests: StraightenRect for ordered, inverted and half-inverted rects; the
logical selector for every argument/byte combination; GetPixelValue for unit 0
and a plain unit; the serialized init for int, float, a 24..29 unit and a 30
unit; SetFromVariant for VT_LLONG (value, unit and flag from the bytes) and
VT_I4 (zeroed).

## 402. CFancyFormat logical height/clip/overflow-Y

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch8.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour (all share the selector
`a2 != 0 ? (a3 != 0 || (+2 & 8)) : ((+2 & 8) && a3 == 0)`):
- `CFancyFormat::GetLogicalHeight` (0x180A45E24): the complement of
  GetLogicalWidth - +0x1D4 when the selector holds, +0x1DC otherwise.
- `CFancyFormat::GetLogicalOverflowY` (0x180B8373C): bits 3..5 of +0x165 when
  the selector holds, the low three bits otherwise (the inverse of X).
- `CFancyFormat::GetLogicalClip` (0x180A45DDC): the clip index
  `(base + selector) & 3`; the field is at +0x264 plus 8 * index.

Ported: `logical_height_offset`, `get_logical_overflow_y`,
`logical_clip_index` and a shared `logical_field_selector` in
`css_parser.h`/`css_parser.cpp` (GetLogicalWidth and GetLogicalOverflowX were
refactored onto it, with unchanged behaviour).

Also in this batch: the `CFancyFormat::HasBackgroundImage` and
`CCharFormat` transition getters need the atom deatomization tables and the
animation cache (unported), and `SwapPropertiesToReflectLogicalDirections`
touches dozens of unmodeled fields, so they were not ported.

Tests: the height complement, the inverse overflow nibble and the modulo-4
clip index for selected and unselected arguments.

## 403. CRect range helpers and CFancyFormat::NormalizeCalcWidthAndHeightForTableParts

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch9.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour:
- `CRect::RestrictRange` (0x18004EF68): every edge clamped to [-0x40000000,
  0x3FFFFFFF].
- `CRect::InflateRectRestrictRange` (0x180CCB7AC): left -= dx, top -= dy,
  right += dx, bottom += dy, each 64-bit sum clamped to the same range.
- `CRect::OffsetRectRestrictRange` (0x180CCBEEC): left/right += dx, top/bottom
  += dy, clamped the same way.
- `CFancyFormat::NormalizeCalcWidthAndHeightForTableParts` (0x180298E1C):
  when the +0x419 low 5 bits are 2..4, 6 or 7, or the +0x418 low 5 bits are 9
  or 17, every calc unit (23) at +0x534, +0x53C, +0x554, +0x544, +0x55C and
  +0x54C is reset to unit 0 value 0.

Ported: `restrict_range`, `inflate_rect_restrict_range`,
`offset_rect_restrict_range` in `layout.h`/`layout.cpp`;
`FancyFormatView::field_534/53c/544/54c/554/55c` and
`normalize_calc_width_and_height_for_table_parts` in
`css_parser.h`/`css_parser.cpp`.

Also in this batch: `CRect::IntersectRect` and `CRect::Union` are pure SSE
shuffles whose exact lane semantics were not established, and
`NormalizeColumnGap/RowGap/ColumnCount` and `NormalizeButtonMinHeight` need the
normalization context and line-height machinery (unported).

Tests: RestrictRange in range and on all four extremes; inflate/offset with
small and overflowing deltas (clamping each edge); the table-parts reset for
both display conditions, an untouched format and a non-calc unit.

## 404. CUnitValue::FormatCBufferedStrAppend

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch10.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour from `0x1802F8BE0`: FormatBuffer into a 128-code-unit
buffer with keep_unit set and the static `SParseAndFormatTreatment::Unset`,
then QuickAppend of the text length. The assembly (checked zero-IDA) shows the
treatment argument is never forwarded - r9 is the static's address and the
stack byte is keep_unit - so the parameter is dead. `Unset` lies in the
uninitialized data tail of the image, so a default-constructed treatment
stands in for it. The DLL abandons on a negative FormatBuffer result.

Ported: `format_cbuffered_str_append` in `css_parser.h`/`css_parser.cpp`
(reusing `format_buffer` and `quick_append`).

Also in this batch: `CFancyFormat::ComputeCrc` (EHash_SSE2, CharUpperW,
CTransformList), `GetRootFancyFormatSizes` (markup/context),
`CalcScrollDelta` and `CalculateSubtractionRectangles` (the unestablished SSE
IntersectRect) and the `Normalize*`/`Compute*` format workers need unported
subsystems, so they were not ported.

Tests: a px value formatted and appended twice, and a calc unit leaving the
buffer unchanged.

## 405. CRect::IntersectRect and CRect::Union

The DLL versions are SSE shuffles (pseudocode from the minimal database,
batch9). Their exact lane semantics were established zero-IDA by replaying the
identical intrinsic sequence in a scratch program on sample rects: the results
are the classic rectangle operations.

Recovered behaviour:
- `CRect::IntersectRect` (0x1803B5560): left = max, top = max, right = min,
  bottom = min; true when right > left and bottom > top, otherwise the whole
  rect is zeroed and false returned.
- `CRect::Union` (0x180A5D89C): left = min, top = min, right = max, bottom =
  max (the bounding box).

Ported: `intersect_rect` and `union_rect` in `layout.h`/`layout.cpp`.

Tests: a partial overlap, touching edges (zeroed), a contained rect (unchanged
intersection), a disjoint pair, and unions with an overlapping rect, a
negative-origin rect and a contained rect.

## 406. CRect::CalculateSubtractionRectangles

Pseudocode from the minimal database (batch10), ported zero-IDA now that the
IntersectRect semantics are established (§405): the intersection is
left/top = max, right/bottom = min, and it is non-empty when right > left and
bottom > top.

Recovered behaviour from `0x180516060`: with a non-empty intersection, up to
four strips of `rect` are written - the top strip when the intersection's top
is below the rect's, the left strip when its left is right of the rect's, the
right strip when the rect's right is beyond it, and the bottom strip
likewise; the count is returned. With no intersection the whole rect is
written once; when the intersection covers the rect nothing is written.

Ported: `calculate_subtraction_rectangles` in `layout.h`/`layout.cpp`
(reusing `intersect_rect`).

Tests: a strictly-inside intersection (four strips, each edge checked), no
intersection (the whole rect), full coverage (none), and the two partial
corner overlaps (right + bottom, top + left).

## 407. CFancyFormat::ComputeShouldUseContentEdgeForContentClipping

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch11.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour from `0x180527660`: the +0x52C flag 0x80 is cleared first;
then it is set and 0x80 returned when the display (+0x419 low 5 bits) is 11 -
except for tag 61, which only sets it when the display is 11 and the element's
+0x16C low bits are not 0x50, and tags 101 and 113, which never set it; tag 216
always sets it. The DLL's char result is the signed 0x80, so the port models
the flag byte as unsigned.

Ported: `FancyFormatView::field_52c` (+0x52C), `ElementNodeView::field_364`
(+364) and `compute_should_use_content_edge_for_content_clipping` in
`css_parser.h`/`css_parser.cpp` (with `dom.h` for the element field).

Also in this batch: `CalcScrollDelta` (long, needs the scroll pin model),
`HasBackgroundImage`/`HasBackgroundPropagationBlockingValues` (atom
deatomization), `CompareForBackgroundOrVisibilityChange` (CColorValue
operator== unported), the transition value handlers and the
`Set*DefaultCheckFlags` (PROPERTYDESC), so they were not ported.

Tests: display 11 vs 5 for an ordinary tag, tag 61 with +364 0 and 0x50,
tags 101/113, and tag 216 with display 3.

## 408. CColorValue::RenderEquals and CFancyFormat::CompareForBackgroundOrVisibilityChange

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch12.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable. (Two other targets in that session were
mistyped addresses and produced nothing.)

Recovered behaviour:
- `CColorValue::RenderEquals` (0x180043D58): equal pure color refs and equal
  alpha (an exact float comparison).
- `CFancyFormat::CompareForBackgroundOrVisibilityChange` (0x1802B5F08): when
  the +0x668 colors are not RenderEquals, any of the seven +0x670..+0x67E
  words differ, or the +3 bytes differ in their low 3 bits, the descriptor
  flags gain 0x13. The char return is the last compared value; the DLL mixes a
  stale upper byte into the final xor, so the port returns only the xor.

Ported: `CColorValue::render_equals` in `color_value.h`/`color_value.cpp`;
`FancyFormatView::background_color` (+0x668), `field_670/672/676/678/67a/67c/67e`
and `compare_for_background_or_visibility_change` in
`css_parser.h`/`css_parser.cpp`.

Tests: RenderEquals for equal colors, a differing alpha and a differing color;
the comparison for equal formats, differing colors, a differing word (the flag
only - the return is not meaningful) and +3 bytes differing only in the low
three bits (flag set, xor returned) or only above them (no flag).

## 409. ImgCtxCookie::IsEmpty and EHash_SSE2

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session (the retry of the two mistyped targets); the
batch is saved as `source-material/ida/work/edgehtml.minimal.batch13.pseudocode.txt`.
The original `edgehtml.i64` is still unreadable.

Recovered behaviour:
- `ImgCtxCookie::IsEmpty` (0x18042A8E0): with a non-zero low byte it returns
  `low != 1`; with a zero low byte it returns `dword < 0x100`. The name is
  counterintuitive: 2 and 0xFF are "empty", 1 and 0x100 are not.
- `EHash_SSE2` (0x1804FA980): for 32+ bytes two 128-bit accumulators (seeded
  from .rdata 0x1814F9540/0x1814F9550) are updated per 32-byte block with
  64-bit lane adds, shifts, XORs and byte interleaves, the final window
  overlapping when the length is not a multiple of 32, then an avalanche; for
  shorter input a scalar loop `h = ((1025 * (h + byte)) >> 6) ^ (1025 * (h + byte))`
  starting at 0x9E3779B9 and a final `32769 * ((9h) ^ ((9h) >> 11))`.

Ported: `ImgCtxCookieView` and `is_empty` in `dom.h`/`dom.cpp`;
`ehash_sse2` in `css_parser.h`/`css_parser.cpp`, with the 128-bit lane
operations emulated (no platform intrinsics) and the seeds as constants read
from .rdata.

Verification: a scratch program replayed the identical SSE2 intrinsics and
compared them with the emulation for every length 0..200 on random data -
zero mismatches. The unit tests use values produced by that verified
implementation (0 -> 0xECD739E9, 31 -> 0x842B3EC9, 32 -> 0x821AF825,
40 -> 0x4DFB3C7C, 96 -> 0x88F41DD5, and sequence bytes 32/33/100 ->
0x884DD2B8/0x87514A36/0x4E976211), plus every IsEmpty branch.

## 410. CFancyFormat::HasBackgroundImage and HasBackgroundPropagationBlockingValues

Pseudocode from the saved minimal-database batches (8 and 5) - no IDA session
this turn. The atom deatomization is still unported, so the deatomized
background-image list is modeled and passed in.

Recovered behaviour:
- `CFancyFormat::HasBackgroundImage` (0x1804BF880): false when the +0x186 atom
  is -1 (no list) or the list has no entry; otherwise true when any cookie
  entry is not `ImgCtxCookie::IsEmpty` (which, as ported in §409, is true for a
  non-zero low byte other than 1, and for a zero low byte below 0x100).
- `CFancyFormat::HasBackgroundPropagationBlockingValues` (0x1804BF850): true
  when there is a background image, or the +7 byte is neither -1 nor 8.

Ported: `FancyFormatView::field_7` (+7), `field_186` (+0x186, an atom, -1 for
none), `BackgroundImageListView` (the cookies from +8), `has_background_image`
and `has_background_propagation_blocking_values` in
`css_parser.h`/`css_parser.cpp`.

Tests: no atom (the list is unused), a null and an empty list, cookies {0},
{0, 2} (both empty) and {0, 1} (non-empty); the blocking-values predicate for
+7 = 0, 8 and -1, and with an image.

## 411. CRect::CalcScrollDelta

Pseudocode from the saved minimal-database batch (10), ported without an IDA
session now that IntersectRect (§405) and CanContain (§400) are ported.

Recovered behaviour from `0x1802AD468`: only the low 3 bits of each SCROLLPIN
and its 0x20/0x100 flags are read. With a 0x100 pin the intersection with the
range is taken and a delta is zeroed when the intersection is at least 1000
units on that axis (both axes zeroed returns false at once). Pins 3/4 then
compare the range with the rect (inflated by 2000 for the 0x20 flags), with an
early-out that zeroes both deltas when the range lies inside the rect, and per
axis compute the delta from the pin: 5 averages the overlap, 2 uses the
range's edge, 3 can force 2000, 4 raises a delta to a third of the extent, and
the result is clamped by how far the range extends past the rect. Returns true
when either delta is non-zero.

Ported: `calc_scroll_delta(const IntRect&, const IntRect&, IntPoint*, int,
int)` in `layout.h`/`layout.cpp`. The SCROLLPIN enum's member names are not
recovered, so the pins are plain ints.

Tests: a range to the right and below, identical rects, a range inside the
rect (early-out), the 0x100 pins with both extents 1000+ (false), pin 5, and
pin 4 raising a small positive delta to 30 and a small negative one to -30.

## 412. CFancyFormat::ComputeCrc, CTransformList::ComputeCrc and CStr::ComputeCrc

`CFancyFormat::ComputeCrc` from saved batch10 (no session needed); the two
callees from one bounded session, saved as
`source-material/ida/work/edgehtml.minimal.batch14.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour:
- `CFancyFormat::ComputeCrc` (0x180439840): EHash_SSE2 of the first 0x6A0
  bytes XOR the digest of the 0x128 bytes at +0x748, then XOR the folded
  +0x6A0 string (all units), the transform-list CRC, and the folded
  CharUpperW-uppercased +0x738/+0x740 strings; masked to 0x3FFFFFFF.
- `CTransformList::ComputeCrc` (0x180157D28): the XOR of EHash_SSE2 over every
  entry's bytes.
- `CStr::ComputeCrc` (0x18023E7C4): the 16-bit fold
  `(v << 7) ^ (v >> 9) ^ CharUpperW(c)` over every unit (the +0x740 variant is
  the same fold with the terms reordered).

Ported: `compute_crc` in `css_parser.h`/`css_parser.cpp` (the object bytes,
resolved strings, transform CRC and uppercase function are inputs because the
full object layout, the transform-list CRC source and the Win32 CharUpperW are
not modeled); `TransformListEntryView`, `TransformListView::entries` and
`transform_list_compute_crc`; `CStrModel::ComputeCrc`.

Tests: the composition with no optional parts, each part alone and all
together (against the EHash_SSE2 values), the mask bound, the transform CRC for
no entries and two, and the CStr fold for "aB" (0x20C2) and an empty string.

## 413. CCharFormat::NormalizeEditability

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch15.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour from `0x18052CAC0`: for tag 61 (an input) the element's
+464 dword and for tag 113 (a textarea) its +340 dword receive the low two bits
of the format's +0x9F byte. Those bits then become 1 (keeping the upper six)
and the element's +172 dword gains 0x20000 when the control is editable - a
text-like, non-hidden input (the already ported IsTextAndNotHiddenInternal) or
a textarea whose +284 flag 0x20 is clear - with the format's +0 flag 0x20
clear; otherwise the bits are cleared and 0x20000 removed. Other tags are
returned unchanged. The return value is the new +0x9F byte (or the tag).

Ported: `ElementNodeView::field_172/284/340/464/368` in `dom.h` and
`normalize_editability` in `css_parser.h`/`css_parser.cpp` (CharFormatView's
existing `flags_0` and `field_9f`).

Also in this batch: the remaining Normalize*/Get* targets need the
formats-normalization context, font cache, atom tables or animated cache, so
they were not ported.

Tests: an editable input (returns 9, the element gets the old low bits and the
flag), a non-editable one (+368 bit 2; returns 8, flag removed), the format's
own 0x20 flag, a textarea with +284 clear and set, and another tag returned
unchanged.

## 414. CFancyFormat::HasMaskImage

Pseudocode from the saved minimal-database batch (4), ported without a new
decompilation now that `ImgCtxCookie::IsEmpty` (§409) and the background-image
list model (§410) exist.

Recovered behaviour from `0x18004C328`: the same scan as HasBackgroundImage
over the +0x192 atom's list - false for no atom (-1) or no entry, otherwise
true when any cookie is not IsEmpty.

Ported: `FancyFormatView::field_192` (+0x192, an atom, -1 for none) and
`has_mask_image` in `css_parser.h`/`css_parser.cpp`.

This turn's session targeted the HTML tokenizer's state handlers, which all
turned out to be already ported under their snake_case names in
`html_tokenizer.cpp` (e.g. `after_doctype_name_state`,
`self_closing_start_tag_state`, `accumulate_char`), so it produced no new port;
the batch is saved for reference.

Tests: no atom, a null and an empty list, cookies {0, 2} (both empty) and
{0, 1} (non-empty).

## 415. CColorValue HasAlpha/IsVisible/IsOpaque/GetIntoRGB/GetIntoABGR/GetHSL

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch17.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour:
- `HasAlpha` (0x180068E50): true only for the type byte 1, 17 and 19.
- `IsVisible` (0x180429E50): false for Invalid (255), for types 8/14/20 (`_bittest`
  mask 0x104100) and for the alpha-bearing types (1, 17, 19) whose alpha is
  below 0.003; everything else is visible.
- `IsOpaque` (0x18042868C): not CurrentColor, visible, alpha exactly 1.
- `GetIntoRGB` (0x18005FFC4): 0 for Transparent, otherwise
  `(p & 0xFF00) | ((u8)p << 16) | BYTE2(p)` (0x00RRGGBB from the pure ref).
- `GetIntoABGR` (0x1807F5060): 0 for Transparent, otherwise the pure ref plus
  `(int)(clamp(alpha) * 255) << 24`.
- `GetHSL` (0x1807F4FFC): the pure ref's channels (zeros for Transparent)
  through `GetHSLFromRGB`.

Ported: `has_alpha`, `is_visible`, `is_opaque`, `get_into_rgb`, `get_into_abgr`
and `get_hsl` in `color_value.h`/`color_value.cpp` (`get_color_channels` was
already ported). `GetIntoPARGB` was not ported: its byte mapping is lost in the
untyped pseudocode (premultiplied channels from uninitialized locals), so it
stays for a later pass rather than being guessed.

Tests: every HasAlpha type, the IsVisible exclusions and alpha threshold, the
IsOpaque conditions, GetIntoRGB/ABGR against the pure ref (and 0 for
Transparent) and GetHSL against GetHSLFromRGB.

## 416. CColorValue::GetIntoPARGB

Zero IDA: the deferred byte mapping was resolved from `edgehtml.dll` with
`objdump` at `0x1807F50B4` (no IDA session this turn).

Recovered from the assembly: the pure ref is `0x00BBGGRR`; the clamped alpha
works down from the top byte - `A = (int)(a * 255)`, then `R * a`, `G * a` and
`B * a` in the next bytes - so the result is premultiplied ARGB. There is no
Transparent special case (unlike GetIntoRGB/GetIntoABGR).

Ported: `CColorValue::get_into_pargb` in `color_value.h`/`color_value.cpp`.

Tests: alpha 1 gives the plain ARGB value from the pure ref, alpha 0.5 halves
each channel (truncated) with A = 127, alpha 2 equals alpha 1 and alpha -1
gives 0.

## 417. Atom table survey and CAtomTable::GetNameFromAtom

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session on CAtomTable; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch18.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered layout (array form): the block at +0 holds one entry pointer per
index, the count is at +12 and the last hash at +32. An entry has the id at
+0, the hash at +4, the name length at +8 and the UTF-16 name at +12. At 20
entries the table converts to a CHashAtomTable (+24; count at +44, entry array
at +32), whose entries keep the same layout. The hash is
`4 * HashStringCiDetectW(name, length, 0)`.

Ported: `AtomEntryView`, `AtomTableModel`, `get_name_from_atom` in the new
`atom_table.h`/`atom_table.cpp`.

Still unported in this subsystem: `CHashAtomTable` (hashing, comparison,
conversion), `HashStringCiDetectW`, `GetAtomFromName`, and the add/free paths -
they are the next targets for this module.

Tests: an empty table and an out-of-range atom both return 0x80020003 with the
output untouched; two in-range atoms return their names.

## 418. HashStringCiDetectW and the array-form CAtomTable add path

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch19.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour:
- `HashStringCiDetectW` (0x180420FD8): while every unit is ASCII,
  `seed = (c & ~0x20) + ror(seed, 7)`; the first unit at or above 0x80 restarts
  with `HashStringCiW` on the whole text and the original seed (modeled by the
  ported `hash_string_ci`, whose formula is the same fold); a zero result
  becomes 1.
- `CAtomTable::AddNameToAtomTableSlow/Fast` (0x180336E88/0x180337878), array
  form: `hash = 4 * HashStringCiDetectW(name, length, 0)` is stored at +32; an
  entry with that hash and the same case-sensitive name gives its index,
  otherwise a new entry (id = count, the stored hash, the name) is appended and
  its id returned. At 20 entries the DLL converts to the hash form
  (`ConvertToHash`).

Ported: `hash_string_ci_detect` in `dom.h`/`dom.cpp`; `AtomTableModel::names`
(owning storage), `AtomAddStatus` and `add_name_to_atom_table` in
`atom_table.h`/`atom_table.cpp`.

Still unported in this subsystem: `CHashAtomTable` (its `CompareIt`,
`GetAtomFromName`, `FindEntrySlow`, `Insert` were dumped in this batch),
`ConvertToHash`, and `CAtomTable::GetAtomFromName` (0x660 bytes - only the first
0x400 were analyzed).

Tests: the empty text (1), ASCII equality with HashStringCi, case folding of
the hash, a seed, a non-ASCII restart; and the add path - id 0 first, the same
name reusing index 0, a case variant becoming a new entry (the comparison is
case-sensitive), the stored name visible through GetNameFromAtom, and the hash
conversion at 20 entries.

## 419. CHashAtomTable::CompareIt

Pseudocode from the saved minimal-database batch (19) - no IDA session this
turn.

Recovered behaviour from `0x180369FF0`: the entry's atom name (at +12) is
compared with the key: when the key's low bit is set and the entry holds
exactly one atom the comparison is exact (character by character, both
NUL-terminated), otherwise `_tcsicmp(name, key & ~1) == 0`.

Ported: `compare_it` in `atom_table.h`/`atom_table.cpp` (the CRT compare is
modeled with ASCII folding only).

Also in this batch: the full `CAtomTable::GetAtomFromName` and
`CHashAtomTable::GetAtomFromName` (a hash lookup over the entry array with an
open-addressed table at +56, an entry list at +8 whose count is at +12 and the
atom's hash at +4; not-found sets 0x80020003 and the cached hash at +32),
`FindEntrySlow` and `Insert`. They are the next targets for this module - the
hash form needs a structured port of the table and the SAtom entry lists.

Tests: the exact comparison (equal, case-differing and a prefix), the exact
flag ignored with more than one entry, and the case-insensitive path (equal,
different, prefix).

## 420. Hash table Insert and FindEntrySlow

Pseudocode from the saved minimal-database batch (19) - no IDA session this
turn. The atom table's hash form is an open-addressed array: 16-byte entries
{key at +0 (0 or 1 = empty, low bit = collision marker), value at +8}, used
count at +8, collision count at +12, growth threshold at +16, capacity at +24
and probe mask at +28.

Recovered behaviour:
- `Insert` (0x180337CA0): growth is checked first (when collisions + used
  reaches the threshold); the key probes from `key % capacity` with step
  `(mask & (key >> 2)) + 1`, marking each occupied slot it passes, and lands in
  the first free slot. A slot that already carried the low bit gives it up
  (the collision count drops) and the key gains it.
- `FindEntrySlow` (0x180337260): a zero key finds nothing; the first entry is
  matched by key equality and CompareIt (with the entry's first atom name, the
  name key and the list count), and a marked entry continues the probe until a
  match or an unmarked slot.

Ported: `AtomListEntryView`, `HashTableEntryModel`, `HashAtomTableModel`,
`HashInsertStatus`, `hash_insert` and `find_entry_slow` in
`atom_table.h`/`atom_table.cpp`. `Grow`/`Rehash` are unported (reported as
NeedsGrow).

Tests: an empty table, a first insert, a colliding insert (the step-4 probe to
slot 0 with the marked slot), the threshold, a lookup through the probe, a
wrong name, a zero key and an empty slot.

## 421. CAtomTable::GetAtomFromName (array form)

Pseudocode from the saved minimal-database batch (19) - no IDA session this
turn.

Recovered behaviour from `0x18036B450` (the `this->hash_table == 0` branch):
the search starts at 0, or at `*position + 1` (clamped at 0) when the
case-sensitive flag is false. With six or more entries the cached hash (+32)
is recomputed first and entries are skipped by it; each candidate is compared
with the query for at most the entry's name length (`wcsncmp`/`_tcsnicmp`, so
a shorter entry name can match a longer query prefix when the hashes collide).
Below six entries the name length must match first, and a found entry caches
its hash. A match stores its index in `*position` and returns 0; otherwise
0x80020003 is returned (caching the query hash when below six entries and the
a6 flag is set).

Ported: `get_atom_from_name` in `atom_table.h`/`atom_table.cpp` (the hash-form
`GetAtomFromName` is still unported).

Tests: exact and case-insensitive matches below six entries, no wraparound
from a later position, the case-sensitive miss, the length requirement, the
hash cached on a miss with a6, the six-entry fast path (hash cached, exact
comparison despite a case-folding hash), a case-insensitive hit and a miss
that leaves the position untouched.

## 422. The hash table's Rehash and Grow

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch20.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour:
- `Rehash` (the shared CHtPvPvBaseT template, dumped from the CFormatCache
  instantiation at 0x1801DE1C0): collisions are reset and the capacity becomes
  the argument. Every live entry is marked (key bits 2.., the low bit kept) and
  empty slots are zeroed, then each marked entry moves to its new probe
  position - swapping with other marked entries (each keeps the other's low
  bit) and setting the low bit on passed slots.
- `Grow` (0x180519E8C): picks the next prime from a table for the new capacity,
  reallocates the entry array, sets the threshold to 8/10 of the capacity, the
  mask to the next power of two minus one, zeroes the new slots and calls
  Rehash.

Ported: `hash_rehash` in `atom_table.h`/`atom_table.cpp`. `Grow` is not ported
yet: its prime table is data in the DLL (the first prime is 37) that has not
been extracted.

Tests: a rehash from 8 to 16 slots with a marked key and a plain one, checking
the cleared markers, the new positions, the zeroed empty slots and the reset
collision count.

## 423. The hash table's Grow

Zero IDA: the prime table was extracted from `edgehtml.dll` with a plain byte
scan (no IDA session this turn) - 39 ascending primes starting at 37, followed
by a zero word, with identical copies per template instantiation. The Grow
pseudocode came from saved batch20.

Recovered behaviour from `0x180519E8C`: the first prime above the capacity is
chosen, +20 becomes 40% of the previous prime (0 for 37), the entry array is
resized to the prime, the threshold is 8/10 of it and the mask is the highest
power of two below it minus one, the new slots are zeroed (entry 0 too when the
old capacity was 1) and Rehash runs. A prime of 0xFFFFFFF or more is where the
DLL raises a fail-fast exception.

Ported: `HashAtomTableModel::extra` (+20) and `hash_grow` in
`atom_table.h`/`atom_table.cpp` (the prime table as internal data with the
extraction documented).

Tests: growing 8 -> 37 (threshold 29, mask 31, extra 0, the entry kept), then
37 -> 59 (threshold 47, extra 14), and a one-slot table whose entry 0 is reset.

## 424. CHashAtomTable layout survey and CAtomTable::ConvertToHash

One bounded session on CHashAtomTable (the constructor, Free and
AddNameBySAtom); the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch21.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered layout: +0 a byte flag, +8 the cached SAtom, +24 the cached hash-table
entry, +32 a CImplPtrAry of SAtom pointers (count at +44), +56 the hash table
(56 bytes: entries pointer at +56 with an inline one-entry array at +88,
capacity at +80, mask at +84), +104 a back pointer. An SAtom has the id at +0,
the hash at +4, the name length at +8 and the name at +12; a list is a
CImplPtrAry (data +0, capacity +8, count +12).

Recovered behaviour from `0x18053EA88` (ConvertToHash): the hash table is
created, every array entry is added with AddNameBySAtom - each must have a
non-zero hash (the DLL asserts) - and the array is finally deleted.

Ported: `convert_to_hash` in `atom_table.h`/`atom_table.cpp`. AddNameBySAtom is
a callback because one SAtom field it writes is not established - porting it
would mean guessing.

Tests: two entries added in order with the array cleared afterwards, and a
zero-hash entry stopping before its add while the array stays.

## 425. CCharFormat::ShouldSwapSelectionColors

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch22.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour from `0x1807A9994`: with the device-family byte 0, a
defined color and no high-contrast mode, the pure color ref's squared RGB
distance to `GetSysColor(14)` (window text) is compared with the distance to
`GetSysColor(13)` (highlight text) and true is returned when it is nearer to 14;
otherwise false. The mixed signed/unsigned squares in the DLL are modeled as
plain int differences (RGB differences cannot wrap).

Ported: `should_swap_selection_colors` in `css_parser.h`/`css_parser.cpp` (the
environment globals and GetSysColor are parameters).

Also in this batch: `GetComputedDisplay` and `CalculateFlowDirection` need the
markup/parent-tree and generated-node machinery, and `IdentifyBfc` needs
unmodeled fields and virtual calls, so they were not ported. A background scan
of the symbol list found 697 further small unported candidates in the
selector/style/layout/markup classes for the next batches.

Tests: a black color nearer to window text and nearer to highlight text, the
device-family and high-contrast disables, and an undefined color.

## 426. CMarkup::GetSandboxFlags

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch23.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour from `0x1804947A8`: the +1012 dword's flag 0x100 gates it.
The output starts as that bool and, when set, becomes
`((v >> 7) & 0x68) | (1 | 4 * ((byte +1004 & 1) == 0)) |
(((v & 0x200) | ((v & 0x800 | ((v >> 3) & 0x20000)) >> 5)) >> 5)`, which is also
returned. The DLL's return value is undefined when the flag is clear (the port
returns 0).

Ported: `get_sandbox_flags` in `dom.h`/`dom.cpp`.

Also in this batch: the CFlatMarkupPointer wrappers are one-line dispatchers,
`CMarkup::IsWebPlatform` / `CStyle::GetArrayLength` / `CStyleSheet::GetMarkup`
are small getters over unmodeled markup objects, and `CStyle::IsGenericParse`
is a virtual call - none has portable logic on its own.

Tests: the ungated case, the gate with even and odd +1004 bytes, the 0x200 bit
and bit 20 (reaching 0x20000 after the shift).

## 427. Atom table ownership (Free/FreeArray) and the AddNameBySAtom field

One bounded session on CSS tokenizer/parser callees turned out to be entirely
already-ported code (NextChar, PeekNextChar, HandleHyphen, PushTokenStack,
VerifyPopTokenStack and FallBackFromURIToFunction all exist in
`css_tokenizer.h`/`css_tokenizer.cpp`), so no new port came from it; the batch
is saved as
`source-material/ida/work/edgehtml.minimal.batch24.pseudocode.txt`.

The turn's real addition came from the saved atom-table batches:

- `AddNameBySAtom` (0x18053EB18): the assembly settles the one unclear line -
  after appending the atom to the table's array, the atom's +4 dword is set to
  the +0 dword of the first atom in its list (or its own +0 when the list is
  empty) and the atom is appended to the list; a newly created list is inserted
  into the hash table with the atom's +4 value as key.
- `CAtomTable::Free`/`FreeArray` (0x1801529A4/0x180152A04): the hash table (when
  present) is freed and released, otherwise every atom entry is freed, and the
  array is deleted.
- `CHashAtomTable::Free` (0x18023C370): the atom lists referenced by the hash
  entries are freed, then the atoms, and the hash table and array are cleared.

Ported: `atom_table_free` and `hash_atom_table_free` in
`atom_table.h`/`atom_table.cpp` (the model equivalents of the frees).

Tests: a populated atom table and hash table freed to their empty state.

## 428. CColorValue::SetFromOleColor and CssComponentValue setters

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch25.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable. The candidate filter now matches the ported
code case-insensitively and through snake_case, so already-ported functions
are skipped before a session.

Recovered behaviour:
- `CColorValue::SetFromOleColor` (0x1807F5170): a non-negative OLE color
  becomes its low 24 bits with type 0; a negative one (a system color index)
  keeps byte 1, sets byte 0 to the index, byte 2 to 0xFF and the type to 13.
  Alpha is untouched. Returns the type byte.
- `CssComponentValue::SetFontStyleValue` (0x18031B4A4) and `SetAngleValue`
  (0x180810404): the type must be 0 (the DLL abandons otherwise); it becomes 5
  or 3, the word at +8 becomes 20 and the payload at +16 is the source's first
  eight bytes.

Ported: `CColorValue::set_from_ole_color` in `color_value.h`/`color_value.cpp`;
`CssComponentValueModel`, `set_font_style_value` and `set_angle_value` in
`css_parser.h`/`css_parser.cpp` (the setters return false instead of
abandoning).

Also in this batch: `GetFontStyleValue` needs the unported `CssFontStyle`, and
the CMarkup/CDocument getters are pointer chains or virtual calls over
unmodeled objects.

Tests: OLE colors (positive clearing the type, negative producing the system
index with the kept byte 1 and unchanged alpha) and both component setters
(success and the wrong-type refusal).

## 429. CHtmTag::AtomizeFromStrings, CssComponentValue::SetColorValue and four CFancyFormat setters

`AtomizeFromStrings` came from an earlier zero-IDA objdump; the rest from one
bounded session, saved as
`source-material/ida/work/edgehtml.minimal.batch26.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour:
- `CHtmTag::AtomizeFromStrings` (0x180C1C0BC): clears flag 0x800, sets flag
  0x100, stores the local name at +0x10, the namespace at +0x18 and the third
  string at +0x20, then tail-calls AtomizeFromStandardsTagStrings.
- `CssComponentValue::SetColorValue` (0x1804248C8): the type must be 0; it
  becomes 4 with the word +8 = 20 and the payload from the source.
- `CFancyFormat::SetBorderSpacing` (0x180552154): AssignmentHelper into +0x30C
  and +0x314.
- `SetObjectPosition` (0x1807AA0E0), `SetPerspectiveOrigin` (0x1807AA124) and
  `SetScale` (0x1807AA168): the count must be 2 (3 for the scale) or the DLL
  abandons; the values are copied into +0x404/+0x40C, +0x33C/+0x344 and
  +0x3EC/+0x3F4/+0x3FC.

Ported: `atomize_from_strings` and `HtmTagAtomizeView::field_20` (+0x20) in
`html_tokenizer.h`/`html_tokenizer.cpp`; `set_color_value`,
`set_border_spacing`, `set_object_position`, `set_perspective_origin` and
`set_scale` in `css_parser.h`/`css_parser.cpp` (the count failures return
false instead of abandoning).

Also in this batch: `CTransformList::AddEntry` needs the entry model and
`Is3DTransform`, and the tokenizer handlers are internal state-machine pieces
already covered by the ported tokenizer.

Tests: the atomize path (0x800 cleared, 0x100 set, the three fields stored,
three atom lookups with the shared-pointer reuse), the color setter, the border
spacing assignment, and the three count-checked setters both succeeding and
refusing the wrong count.

## 430. CssFontStyle

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch27.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour (the value is eight bytes: the style enum at +0 and the
angle at +4):
- the VARIANT constructor (0x18025F820) accepts only VT_LLONG (20) and copies
  its eight bytes;
- the `(_styleFontStyle, float)` constructor (0x180524A40) stores both and
  asserts unless the style is 2, or is 1 or 3 with a zero angle;
- `ItalicAsVariant` (0x18056D380) and `NormalAsVariant` (0x1805706D8) pack
  style 1 / 3 with a zero angle as VT_LLONG;
- `WriteToCBuffer` (0x18080BA14) appends the enum name and, for style 2 with
  an angle other than 20, `" %gdeg"`.

Ported: `CssFontStyleModel`, `font_style_from_variant`, `init_font_style`,
`italic_as_variant`, `normal_as_variant` and `write_font_style_to_cbuffer` in
`css_parser.h`/`css_parser.cpp` (invalid combinations return false instead of
abandoning; the enum name is passed in since the descriptor table is unported,
and the angle is formatted with the C `%g`).

Also in this batch: the `Css3Calc::HasViewportUnit` overloads were already
ported.

Tests: the variant type check and byte copy, every valid/invalid style-angle
combination, the packed italic/normal values, and the buffer text (name only,
name plus angle, and the omitted angle 20).

## 431. CStyleSelector chain predicates, PrecedingParentRequirement and two CStyleSheet getters

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch28.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour (CStyleSelector: the flags bytes at +36/+37/+39 and the
chain continuation at +16):
- `ContainsActive` (0x1803A3200), `ContainsKeyboardActive` (0x1803A3230) and
  `ContainsFocus` (0x1803A55D0): true when this node's byte (+36 with 0x40 or
  0x20, +37 with 0x40) has the bit or a following node does.
- `PrecedingParentRequirement` (0x1802611A0): walks while the high 2 bits of
  +39 are non-zero, returning the node reached from one whose value was 1;
  null when the chain ends or a value is 0.
- `CStyleSheet::get_disabled` (0x1808358D0): E_POINTER for a null output,
  otherwise VARIANT_TRUE (-1) when +128 bit 0 is set, else 0.
- `CStyleSheet::get_ie9_type` (0x180835AF0): the BSTR "text/css".

Ported: `StyleSelectorView`, `contains_active`, `contains_keyboard_active`,
`contains_focus`, `preceding_parent_requirement`, `get_disabled` and
`get_ie9_type` in `css_parser.h`/`css_parser.cpp` (the BSTR allocation is not
modeled).

Also in this batch: `CRuleStyle::IsInMarkup` needs `Tree::ANode::IsInMarkup`,
and `CRulesAppliedCollection::get_element` is a virtual call.

Tests: each Contains predicate through the chain (including a later node),
PrecedingParentRequirement for the stop-after-1, the 0 and the null-next
cases, and the two getters (VARIANT_TRUE, the null E_POINTER and the type
string).

## 432. CStyleSelector hover/sibling/link-only predicates and CStyleSheet::CheckImportStatus

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch29.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour:
- `ContainsHover` (0x18053F940): +36 bit 0x10 on this node or a following one.
- `ContainsSibling` (0x18054A200): the +39 high 2 bits strictly above 0x40
  (i.e. 2 or 3) on this node or a following one.
- `ContainsLinkOnlyActive` (0x1805641B0) / `ContainsLinkOnlyHover`
  (0x1805672C4): walks while +39 is below 0x40 and either the +36 flag
  (0x40/0x10) is clear or the +32 high word is 0x2; true when the chain ends
  inside the walk, false when a node fails it.
- `CStyleSheet::CheckImportStatus` (0x18048C488): walks the +72 chain while
  +40 is not 1 and the low word of +148 (sign-extended) equals its high word;
  a null next yields ready state 4 (the DLL calls SetReadyState), a self
  reference stops.

Ported: `StyleSelectorView::field_32` (+32), `contains_hover`,
`contains_sibling`, `contains_link_only_active`, `contains_link_only_hover`,
`StyleSheetImportView` and `check_import_status` in
`css_parser.h`/`css_parser.cpp`.

Also in this batch: `ReverseSelectorList` mutates the chain through +24 and
AddRefs (not modeled on a const view), and the sheet getters/add-ref functions
are pointer chains, virtual calls or refcounts.

Tests: hover/sibling on a later node (and the 0x40 boundary), every branch of
the link-only walk, and CheckImportStatus for the null next (4), a stopping
chain, a self reference and mismatched +148 words.

## 433. CONTENT_POSITION::Compare outer logic and CMarkupPointer::IsPositioned

One bounded session on CMarkupPointer (batch30, saved as
`source-material/ida/work/edgehtml.minimal.batch30.pseudocode.txt`) plus
zero-IDA objdump of the callees.

Recovered structure: `CONTENT_POSITION` is the int at +0, a flag byte at +4 and
a `STextPosition` at +8 (a tree node at +0 and an offset at +8). The comparison
chain is CONTENT_POSITION::Compare (0x18048E1BC) -> CPCompatibleCompare
(0x18048AFB4, normalizes both positions) -> STextPosition::Compare
(0x18048D3A4; the offset -1 flag, then TreeReader::Compare of the nodes) ->
TreeReader::Compare (0x18048D3F0), which walks real tree nodes (+0x54 flags,
+0x30/+0x28 links). The tree core is the frontier and is not ported.

Ported:
- `compare_content_position` in `dom.h`/`dom.cpp`: the position comparison
  (passed in), then a differing flag byte (-1 when the first is set, else 1),
  then the +0 difference.
- `is_positioned_api` (0x180B989E0): E_INVALIDARG for a null output, else the
  inner result and 0.

Also in this batch: the six CMarkupPointer IsLeftOf/RightOf/EqualTo wrappers
are exactly `CONTENT_POSITION::Compare(...) <= 0 / >= 0 / < 0 / > 0 / == 0`,
and LeftInternal/RightInternal forward to ThereInternal - all blocked on the
tree core (or a pointer model), recorded for when TreeReader::Compare is
ported.

Tests: the position result winning, the flag ordering both ways and the int
difference; the positioned wrapper for true, false and a null output.

## 434. Tree ANode::IsInMarkup/Markup and ElementNode::Element

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch31.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour:
- `Tree::ANode::IsInMarkup` (0x18045E170): a node whose +84 flags are not the
  markup pattern (0x4000001) and that has a +48 link is redirected to its +40
  node first; true when the +84 flags have bit 2.
- `Tree::ANode::Markup` (0x18045E200): after the same redirect, the +40 pointer
  when bit 2 is set, otherwise null.
- `Tree::ElementNode::Element` (0x18045E1A0): flag 2 returns the node itself;
  otherwise the +0xD8 flags 0x4078 select the +0x148 node (the generated-node
  fail-fast check is not modeled).

Ported: `ElementNodeView::field_216` (+0xD8), `field_328` (+0x148),
`is_in_markup`, `markup` and `element` in `dom.h`/`dom.cpp`.

Also in this batch: `TreeReader::Compare` (both overloads) is the frontier - it
needs `SubordinateDepth`, `SubordinateAncestor`, `AreInSameTree`,
`CompareInSameTree`, `ANode::RootNode` and `SubordinateMaster`, and
`STextPosition::SnapBeforeCharacterOrElementEdge` (the CPCompatibleCompare
normalizer) needs `IsBeforeTextNodeEdge` and `MoveToNextPosition`. That family
is the next coherent tree-core project.

Tests: the markup pattern with and without bit 2, the redirect through +40 with
and without a +48 link (and the null markup), and Element for flag 2, the zero
+0xD8 and a selected +0x148 node.

## 435. Tree ANode::RootNode and SubordinateMaster

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch32.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable.

Recovered behaviour:
- `Tree::ANode::RootNode` (0x180355820): a node with the markup flag pattern
  (0x4000001) or without a +48 link is its own root, otherwise its +40 node.
- `Tree::ANode::SubordinateMaster` (0x1803D6C60): the +48 node when the +84
  flags have bit 0x4000000, otherwise null.

Ported: `root_node` and `subordinate_master` in `dom.h`/`dom.cpp`.

Not ported from this batch: `TreeReader::SubordinateDepth` and
`SubordinateAncestor` loop over RootNode/SubordinateMaster but their counter is
lost in the untyped pseudocode (an uninitialized variable), so it needs an
assembly pass; `AreInSameTree` and `CompareInSameTree` need `ANode::Parent`
and the +80 sibling ordering index.

Tests: the markup pattern, the missing +48 link, the +40 redirect and the SubordinateMaster bit gate.

## 436. TreeReader SubordinateDepth/SubordinateAncestor and AreInSameTree

The two walkers' lost counters were verified with a zero-IDA objdump pass of
`0x18027ACB4`/`0x180289114`; `ANode::Parent` came from one bounded session
(batch33, saved as
`source-material/ida/work/edgehtml.minimal.batch33.pseudocode.txt`), and
AreInSameTree was decoded exactly from its assembly.

Recovered behaviour:
- `ANode::Parent` (0x1803A4C30): null for a markup-pattern node, otherwise the
  +48 link (it was already ported).
- `SubordinateDepth` (0x18027ACB4): `depth = 0; do { ++depth; node =
  SubordinateMaster(RootNode(node)); } while (node); return depth;` - 1 plus
  one per master step.
- `SubordinateAncestor` (0x180289114): walks
  `SubordinateMaster(RootNode(node))` `count` times (nothing for count <= 0).
- `AreInSameTree` (0x18048D36C): a node with a parent is represented by its
  +40 link, otherwise by itself; the two representations are compared.

Ported: `subordinate_depth`, `subordinate_ancestor` and `are_in_same_tree` in
`dom.h`/`dom.cpp`.

Still ahead for the tree core: `CompareInSameTree` (the +80 sibling ordering
index and the parent walk), and the STextPosition normalizer family.

Tests: depth 2 through a master chain and 1 without one, ancestor walks of 0,
1 and past the end, and same-tree comparisons through the +40 representation
and for two parentless roots.

## 437. TreeReader::CompareInSameTree

Pseudocode from the saved minimal-database batch (32); the index loop's start
value was verified zero-IDA with objdump (0x7FFFFFFF, step 256, compared as
unsigned dwords). No IDA session this turn.

Recovered behaviour from `0x18048D590`: equal nodes give 0. Otherwise the nodes
are leveled by their +48 parent chains (counting until a markup-pattern node)
and walked together: when a common ancestor is reached it returns 3 if the
first node was the ancestor, 4 if the second was, and otherwise the two siblings
are compared by their +80 order index - which is assigned over the parent's
children (from +0x90's first child through +0x40 next) starting at 0x7FFFFFFF
with a step of 256 whenever either index is zero. The sibling result is 1 when
the first index is smaller and 2 otherwise (`2 - (a < b)` with an unsigned
comparison).

Ported: `ElementNodeView::field_80` (+80) and `compare_in_same_tree` in
`dom.h`/`dom.cpp`. A signed-int overflow in the index arithmetic (the DLL adds
as dwords) was found through a failing test and fixed to unsigned.

Tests: the same node (0), two children with zero indices (the assignment from
0x7FFFFFFF and +256, results 1 and 2) and directly compared non-zero indices.

## 438. STextPosition::IsBeforeCharacter and IsBeforeTextNodeEdge

Hex-Rays pseudocode from the minimal database (`edgehtml_minimal.i64`, no
symbols), one bounded session; the batch is saved as
`source-material/ida/work/edgehtml.minimal.batch34.pseudocode.txt`. The original
`edgehtml.i64` is still unreadable. IsBeforeCharacter was decoded zero-IDA
with objdump.

Recovered behaviour (STextPosition: the node at +0, the offset at +8, the end
at +12):
- `IsBeforeCharacter` (0x18048C2D0): `0 <= offset < end`.
- `IsBeforeTextNodeEdge` (0x18048C2A8): false when before a character, false
  when the node's +84 flags have bit 0, true otherwise.

Ported: `TextPositionView`, `is_before_character` and `is_before_text_node_edge`
in `dom.h`/`dom.cpp`.

Not ported from this batch: `MoveToNextPosition` (0x1803A1D60, the normalizer
used by CPCompatibleCompare) walks the tree through `MoveToNode`,
`GetLookasidePtr`, `GetParentCrossDocument` and element/tag fields - the next
family to port; its no-argument overload (0x18079820C) just calls it with
false.

Tests: offsets -1, 0, end-1 and end for IsBeforeCharacter, and the node-edge
predicate at the edge with the node flag set and clear and before a character.

## 439. STextPosition::MoveToNode and MoveToNextPosition

Zero IDA sessions this turn: `MoveToNextPosition` (`0x1803A1D60`) and its
no-argument wrapper (`0x18079820C`) were already saved in
`source-material/ida/work/edgehtml.minimal.batch34.pseudocode.txt`, and the
in-flight `MoveToNode` (`0x1803A1E80`) edit was completed and fixed.

Recovered behaviour:
- `MoveToNode` (`0x1803A1E80`): walks `+48` parents while `ApplyFilter`
  returns true when `flags84` lacks bit `0x2`; sets `node`, `end` (`0` if
  `flags84 & 1`, else `+156` when `(flags84 & 0x2000002) == 0x2000000`, else
  `*field_104`), and `offset` (`-1` for adjacencies 1 and 2, else `end`);
  adjacencies 8 and 2 then call `MoveToNextPosition(this, false)`.
- `MoveToNextPosition` (`0x1803A1D60`): increments `offset` when
  `0 <= offset < end`; when `offset == -1`, enters first child (`+144`, or
  lookaside slot 6 when `cross_document` and `flags84 & 0x1000000`) with
  adjacency 1 for elements or sets `offset = 0` for text; when `offset == end`,
  moves to `+64` next sibling (adjacency 1) or parent (`+48` or
  `GetParentCrossDocument`, adjacency 4); handles markup root tag `0x5D0000`
  (`offset = 1`) and otherwise clears to null. `0x18079820C` forwards with
  `cross_document = false`.

Ported: `move_to_node` and both `move_to_next_position` overloads in
`dom.h`/`dom.cpp`. Fixed the draft test expectation for the parent walk
(`filtered.size() == 1`, since `root` has a null parent).

Tests: flag-2 skip, adjacencies 1/2/4, `+156` vs `*+104`, bit-0 zeroing,
parent walk count, character increment, text/element `-1` entry, lookaside-6
branch, sibling/parent advance, `0x5D0000` sentinel, and null clear.

## 440. STextPosition edge/character predicates, MoveToTextNode, GetNodeBefore

Hex-Rays pseudocode for six small STextPosition/TextNode helpers from one
bounded session on the minimal database (`edgehtml_minimal.i64`, no symbols),
saved as `source-material/ida/work/edgehtml.minimal.batch36.pseudocode.txt`.
The tiny callees were cross-checked zero-IDA with objdump.

Recovered behaviour (STextPosition: node +0, offset +8, end +12):
- `TextLength` (0x18038E690): `+156` when `(flags84 & 0x2000002) == 0x2000000`,
  else `*field_104` (the DLL dereferences +104 unconditionally; the port
  returns 0 for a null pointer).
- `IsBeforeElementEdge` (0x18048BC98): `offset <= 0 && (flags84 & 1)`.
- `IsBeforeElementEnd` (0x18039EBC0): `offset <= 0 && (flags84 & 1) &&
  offset == end`.
- `IsBeforeElementBegin` (0x18011CB74): `offset == -1 && IsBeforeElementEdge`.
- `IsAfterCharacter` (0x18011EE8C): `offset > 0 && offset <= end &&
  !(flags84 & 1)`.
- `MoveToTextNode` (0x18008681C): calls `GetNonGeneratedElementOrAncestor(a2)`
  with the result discarded (verified in objdump), then sets node = a2,
  offset = a3 and end = TextLength(a2).
- `GetNodeBefore` (0x180086864): copies the position, calls
  `MoveToPreviousPosition(copy, false)`, and returns `GetNodeAfter(copy)` when
  the copy still has a node, otherwise null.
- `IsAfterCharacterWithContinuation` (0x18011EE4C): false unless
  IsAfterCharacter; then moves a copy to the previous position and returns
  IsBeforeCharacterWithContinuation on the copy.
- `IsBeforeRootElementEnd` (0x180121890): when IsBeforeElementEnd, returns
  `(GetNodeAfter(this)->tag_dword120 & 0xFFFF0000) == 0x5D0000` (cold block at
  0x1806CC35A, decoded with objdump).

Ported: `text_length`, `is_before_element_edge`, `is_before_element_end`,
`is_before_element_begin`, `is_after_character`, `move_to_text_node`,
`get_node_before`, `is_after_character_with_continuation` and
`is_before_root_element_end` in `dom.h`/`dom.cpp`. The unported callees
(MoveToPreviousPosition, GetNodeAfter, GetNonGeneratedElementOrAncestor,
IsBeforeCharacterWithContinuation) are passed as callbacks.

Tests: the +104/+156 TextLength split, edge/end/begin offset boundaries,
after-character incl. offset > end and flag bit 0, MoveToTextNode fields and
callback, GetNodeBefore null vs node result, the continuation gate/previous
walk, and the root-element-end gate with the 0x005D high word.

## 441. STextPosition::GetNodeAfter, MoveToPreviousPosition and IsBeforeCharacterWithContinuation

Hex-Rays pseudocode for four symbols from one bounded session on the minimal
database (`edgehtml_minimal.i64`, no symbols), saved as
`source-material/ida/work/edgehtml.minimal.batch37.pseudocode.txt`. The
cross-document/cold blocks and the Null constant were verified zero-IDA with
objdump and a PE byte check.

Recovered behaviour:
- `GetNodeAfter` (0x18048BFB0): returns the node unless
  `(offset >= 0 && offset < end) || offset > end`; equivalently the node is
  returned when `offset < 0` or `offset == end`.
- `MoveToPreviousPosition(bool cross_document)` (0x18039DF50; the no-argument
  wrapper 0x180B9D350 forwards false): decrements offset when
  `0 <= offset < end`; at `offset == end` a text node (`flags84 & 1` clear)
  gets `end - 1`, an element takes the `+56` link of its `+144` first child
  (or lookaside slot 6 when cross-document and `flags84 & 0x1000000`) with
  adjacency 4, or offset `-1` when absent; at `offset == -1` it moves to the
  previous sibling (TreeReader::GetPreviousSibling, adjacency 4) or parent
  (ANode::Parent or GetParentCrossDocument when cross-document, adjacency 1),
  and with neither sibling nor parent stores `Tree::STextPosition::Null`; any
  other offset becomes 0. The DLL's Null static at `0x181717298` lies in the
  zero-filled tail of `.data` (RVA 0x43298, raw size 0x2D400) with no stores
  in `.text`, so Null is all zero: node null, offset 0, end 0.
- `IsBeforeCharacterWithContinuation` (0x18011D030): false unless
  IsBeforeCharacter. Returns true when GetUnicodeCharacterAfter reports a
  count > 1. Otherwise copies the position, calls MoveToNextPosition(copy,
  false), and if the copy is still before a character checks its next
  character: CR LF (13/10) returns true; a combining mark (`ch <= 0xFFFF` and
  `s_fCombiningMark[CharClassFromChar(ch)]`, cold block 0x1806C9E33), a
  variation selector, or a codepoint in 0x20D0..0x20FF or 0x200C..0x200D then
  returns `!IsWhiteSpace(GetCharacterAfter(this))`.

Ported: `get_node_after`, both `move_to_previous_position` overloads and
`is_before_character_with_continuation` in `dom.h`/`dom.cpp`, plus the
observed `ElementNodeView::field56` (+56). Unported callees
(GetPreviousSibling, GetLookasidePtr slot 6, GetParentCrossDocument,
MoveToNode, GetUnicodeCharacterAfter, GetCharacterAfter and the Unicode
char-class/combining/variation/whitespace classifiers) are callbacks.

Tests: GetNodeAfter across -1/0/end-1/end/end+1; backward movement through
the in-range decrement, text end-1, element +144/+56 child link, lookaside 6,
previous sibling, parent, cross-document parent, all-zero Null, unexpected
offset reset and the no-argument wrapper; continuation through the
before-character gate, CR LF, count > 1, stopped copy, combining mark,
variation selector, both codepoint ranges (with boundaries), and a non-BMP
codepoint skipping the combining check.
