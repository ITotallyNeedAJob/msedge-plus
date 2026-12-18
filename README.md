# MSEdge+ (edgehtml-shell-recon)

Open-source, buildable C++17 reconstruction of recovered native subsystems of the
Microsoft Edge legacy ("Spartan"/EdgeHTML) shell, reconstructed function-by-function
from Hex-Rays pseudocode of `MicrosoftEdge.exe` **44.18362.387.0** (Windows 10 1909,
AppX package `Microsoft.MicrosoftEdge_8wekyb3d8bbwe`), with the open-source
**ChakraCore** JavaScript engine embedded as the JS runtime.

This is **not** a mock, a wrapper, or a JavaScript reimplementation. Every behaviour in
the library is derived from a decompiled native function in the shipped binary; the
mapping from original address to reconstructed code is in
[docs/EVIDENCE.md](docs/EVIDENCE.md).

## What is reconstructed

| Subsystem | Original source path (from PDB strings) | Main functions (addresses in `MicrosoftEdge.exe`) |
|---|---|---|
| Activation / command-line argument parser | `shellcommon\inetcore\spartan\sharedcontrols\activationargsparser.cpp` | `ActivationArgsParser::ParseArguments` `0x14002d3c0`, `GetActivationArguments` `0x14002d0b4`, `GetCommandLineArguments` `0x14030df4c`, `ValidateInPrivate` `0x14030dffc`, all 16 header handlers and both parser tables (`0x140e3a1d0`, `0x140e6da70`) |
| Protocol activation parser | same file | `ParseProtocolArgs` `0x14000a258`, `ParseLaunchFlags` `0x14000a778`, `IsLibraryRedirectionUrl` `0x14000ab78`, `GetValidNavigationTarget` `0x14000acd8`, `ParsePartnerCampaignInfoFromUriIfAny` `0x14030fa80`, `ParseBookRelatedProtocolArgs` `0x14030ec64`, `ParseOtherPathProtocolArgs` `0x14030f5c4` |
| URL classification & service-tab endpoints | `shellcommon\inetcore\spartan\lib\urlutils\urlutils.cpp` | `UrlUtils::GetUrlKind` `0x1408eea64`, all `IsAbout*`/`IsStartFresh` helpers `0x1408ef0a0..0x1408ef480`, `ValidateUrlAsServiceTabEndpoint` `0x1408ef554`, `GetIsInAllowedDomainList` `0x1408ee8bc`, `InitializeNewTabPageServiceTabSettingsHelper` `0x1408eecc4` |
| Kiosk / InPrivate / HVSI policy | `shellcommon\inetcore\spartan\lib\spartanutil\kioskmodeutil.cpp`, `spartanutil.cpp` | `Kiosk::GetKioskMode` `0x1400104a4`, `InitializeKioskModePolicy` `0x1400e28e0`, `RunningInPrivateKiosk` `0x1400dea18`, `RunningKioskAboveLockscreen` `0x1408ee0cc`, `InPrivateBrowsingAllowed` `0x1408ee350`, `FamilySafetyAllowsInPrivate` `0x1408ee28c`, `BuildActivityReportKeyPath` `0x1408ee0e4`, `TrimString` `0x1408eddac`, `IsQueryEmpty` `0x1408ee3cc`, HVSI checks `0x1408ee04c`/`0x1408ee074` |
| Reader theme resources | `shellcommon\inetcore\spartan\sharedcontrols\readerthemeutils.cpp` | `ReaderThemeUtils::ThemeToResourceString` `0x1402bfa54` (all 22 themes) |
| JavaScript runtime | ChakraCore 1.11.24 (open-source `chakra-core/ChakraCore`) | `lib/js_runtime.cpp` wraps the JsRT C API (`JsCreateRuntime`, `JsCreateContext`, `JsRun`, exception metadata) and exposes `print()` / `console.log()` to scripts |
| Colour value parser / formatter (`CColorValue`) | `colorval.obj` in `edgehtml.dll` | `FromHtmlString` `0x18043d9a0`, `HexColor` `0x18043dae0`, `NameColor` `0x180440548`, `FormatBuffer` `0x1801cac00`, `GetHSLFromRGB` `0x1801cc260`, `CompositeSourceOver` `0x1802f7aa4`, `GetColorValueFromString` `0x1807f51a0`; 148 CSS + 29 system colour entries |
| HTML5 tokenizer (`CHtml5Tokenizer`) | `html5tokenizer.obj` in `edgehtml.dll` | `ParseBuffer` `0x1804f9fb0`, 69-entry state table `0x1816eaf70`, 2,125 named character references `0x18131cc70`, 32-entry Latin-1 replacement table `0x18154c5b0`, all state/EOF handlers |
| CSS tokenizer (`CssTokenizer` / `CssToken`) | `cssparser.obj` in `edgehtml.dll` | `NextToken` `0x18036f550`, `HandleIdent` `0x18036f490`, `HandleDigit` `0x18036f200`, `HandleString` `0x18050db60`, `HandleURI` `0x18036ff10`, `HandleAt` `0x18043ffa0`, `HandleEscape` `0x180275a08`, `PushTokenStack`/`VerifyPopTokenStack`, token type values and helpers |

## What is intentionally out of scope

* Full EdgeHTML HTML/CSS/DOM layout and rendering is incomplete. The supplied
  `edgehtml.dll` is a Windows system component that is not open source and not in
  the AppX package; it is kept in `../source-material/edgehtml/` and portable
  subsystems (such as `CColorValue` in `lib/color_value.cpp`) are reconstructed
  incrementally. ChakraCore supplies JavaScript execution only; it does not render
  web pages.
* XAML/WinRT UI orchestration (`ActivationHelper::HandleOnProtocolActivatedInternal`
  `0x14000afdc`, `ActivationManager`, view switching) depends on the XAML view manager
  and is documented in `docs/EVIDENCE.md` but not reconstructed as executable code.
* WinRT ABI thunks (`__abi_winrt_*`, C++/CX ref-counting) are replaced by portable
  C++ equivalents (`std::u16string`, `std::vector`, `Uri`, abstract policy sources).

## Build

Requirements: CMake ≥ 3.16, a C++17 compiler (GCC, Clang or MSVC), and a ChakraCore
distribution containing `include/ChakraCore.h` and `lib/libChakraCore.so` (1.11.24).
Point CMake at it with `-DEDGEHTML_CHAKRA_ROOT=/path/to/ChakraCoreFiles` (the AUR
`chakracore-bin` layout). Pass `-DEDGEHTML_WITH_CHAKRA=OFF` to build the stub runtime.

```sh
# The ChakraCore tarball is kept outside this repository in ../source-material/
tar -xzf ../source-material/chakracore/chakracore-1.11.24-linux-x64.tar.gz \
  -C /tmp
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DEDGEHTML_CHAKRA_ROOT=/tmp/ChakraCoreFiles
cmake --build build
ctest --test-dir build --output-on-failure
```

Artifacts: `build/libedgehtml_recon.a`, `build/msedge+`, `build/edgehtml_recon_tests`.
The Arch package (`PKGBUILD`) fetches the ChakraCore 1.11.24 Linux x64 release
(checksummed), builds MSEdge+, and installs `libChakraCore.so` under
`/usr/lib/msedge+/` with the binary's `$ORIGIN` rpath.

## CLI

```sh
# Activation argument parsing (mode 0)
./build/msedge+ parse-args activation "-WebNotification -thID:17 -tabID:42 -source:https://example.com/n"

# Command-line parsing (mode 1)
./build/msedge+ parse-args cmdline "--private --url https://example.com --load-extension C:\\ext"

# Protocol activation parsing
./build/msedge+ parse-protocol "microsoft-edge:?url=https%3A%2F%2Fexample.com&launchContext1=ctx"
./build/msedge+ parse-protocol "https://share.microsoft.com/book/12345"
./build/msedge+ parse-protocol "ms-xbl-3d8b930f://restricted-https/example.com" --device-family 6

# URL kind bitmask and reader-theme resource keys
./build/msedge+ url-kind "about:flags"
./build/msedge+ theme 13
./build/msedge+ service-tab-settings --zh

# EdgeHTML colour parsing/formatting (CColorValue)
./build/msedge+ color rebeccapurple
./build/msedge+ color '#0f0' --lenient

# EdgeHTML CSS tokenizer (CssTokenizer / CssToken)
./build/msedge+ css-tokenize 'body { color: red; margin: 10px 2.5em 50%; }'
./build/msedge+ css-tokenize --file style.css

# EdgeHTML HTML5 tokenizer (CHtml5Tokenizer)
./build/msedge+ tokenize '<div id="a" class=x>Hi &amp; bye</div>'
./build/msedge+ tokenize --file page.html
./build/msedge+ tokenize '</style>x' --state 4

# ChakraCore JavaScript evaluation
./build/msedge+ js -e 'print("hello from ChakraCore", 1 + 2); 6 * 7'
./build/msedge+ js --file script.js
```

## Repository layout

This git repository is the **MSEdge+** application only. Reference inputs and
decompilation exports are kept separately in the sibling `../source-material/`
directory (not part of this repository and not required to build MSEdge+).

```
include/edgehtml/   public headers (including js_runtime.h, color_value.h, html_tokenizer.h and css_tokenizer.h)
lib/                reconstruction sources (including ChakraCore JsRT wrapper)
tests/              assertions derived from decompiled behaviour + ChakraCore
tools/              CLI front-end
data/               desktop entry and icon for MSEdge+
docs/EVIDENCE.md    function/address -> source mapping, confidence and unknowns
PKGBUILD            Arch Linux package recipe for msedge+
```

Reference material (outside the repository):

```
../source-material/Microsoft.MicrosoftEdge_8wekyb3d8bbwe/  original Edge wrapper/AppX package (read-only)
../source-material/edgehtml/edgehtml.dll                   supplied EdgeHTML engine target
../source-material/decompiled/                             preserved IDA/Hex-Rays pseudocode exports
../source-material/chakracore/                             ChakraCore 1.11.24 Linux x64 tarball
```

## Fidelity notes

* String handling uses UTF-16 (`std::u16string`) to match `HSTRING`/`wchar_t` semantics;
  `_wcsicmp`/`_wcsnicmp` comparisons are reproduced by `wcsicmp`/`wcsnicmp`.
* `CommandLineToArgvW` is reproduced with the documented backslash/quote rules.
* `Windows.Foundation.Uri` is replaced by a portable `Uri` implementing the properties
  the shell reads (`SchemeName`, `Path`, `Host`, `Domain`, `Query`, `QueryParsed`,
  `AbsoluteUri`/`AbsoluteCanonicalUri`, `ToString`). `Domain` approximates urlmon
  `IUri::GetDomain`, which is what `GetIsInAllowedDomainList` compares.
* Policy and registry inputs are injected through small interfaces
  (`NotificationActivationRegistry`, `ServiceTabSettingsSource`, `RegistryReader`,
  `ResourceLoader`) so the reconstructed logic can be exercised without Windows.
* Where the pseudocode lost an argument (for example string literals inlined into
  comparison calls), the literals were recovered from the binary's `.rdata`/`.data`
  at the referenced addresses; see `docs/EVIDENCE.md`.
* ChakraCore runs with background work disabled to avoid a shutdown race in the
  1.11.24 prebuilt library on modern glibc; scripts run in one context with host
  `print`/`console.log`/`console.error`/`console.warn` functions.

## License

MIT — see [LICENSE](LICENSE). ChakraCore is MIT-licensed; its license is installed as
`ChakraCore-LICENSE` by the package.
