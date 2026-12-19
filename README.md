# MSEdge+ (edgehtml-shell-recon)

Open-source, buildable C++17 reconstruction of recovered native subsystems of the
Microsoft Edge legacy ("Spartan"/EdgeHTML) shell, reconstructed function-by-function
from Hex-Rays pseudocode of `MicrosoftEdge.exe` **44.18362.387.0** (Windows 10 1909,
AppX package `Microsoft.MicrosoftEdge_8wekyb3d8bbwe`), with the open-source
**ChakraCore** JavaScript engine embedded as the JS runtime.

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
| CSS selector / declaration / stylesheet parser | `cssparser.obj` in `edgehtml.dll` (portable reconstruction) | `css_parser.h`/`css_parser.cpp`: selector lists, combinators, attribute selectors, pseudo-classes (EdgeHTML 1809 set: `:not` with one simple selector, `:nth-*`, `:lang` range lists, structural, link and form-state), pseudo-elements, specificity, `!important`, declaration blocks, `@media`/`@supports`, selector matching on the DOM |
| HTML5 tree constructor + DOM | `html5treeconstructor.obj` in `edgehtml.dll` (portable reconstruction) | `html_parser.h`/`dom.h`: insertion modes, stack of open elements, active formatting elements + adoption agency, foster parenting, implicit html/head/body, parser-driven tokenizer state switching (RCDATA/RAWTEXT/ScriptData/PLAINTEXT), DOM tree/query/serialization |
| Style cascade (`StyleEngine`) | EdgeHTML CSS cascade (portable reconstruction) | `style.h`/`style.cpp`: UA stylesheet, author stylesheets, inline styles, specificity, `!important`, inheritance, custom properties and `var()` substitution, shorthand expansion (margin/padding/border/background/font/flex/list-style), computed lengths/colors, media/supports filtering |
| Layout engine | EdgeHTML layout pipeline (portable reconstruction) | `layout.h`/`layout.cpp`: box tree, block formatting, inline formatting with line breaking, inline-block/replaced elements, tables, flex containers, CSS Grid containers (fixed/`fr`/`auto`/percentage tracks, `repeat()`, `gap`, auto-placement, explicit line placement with spans, named lines and template areas), floats, relative/absolute/fixed positioning |
| Software rasterizer + PNG | portable framebuffer replacing XAML/Direct2D presentation | `render.h`/`render.cpp`: ARGB framebuffer, background colours and tiled/positioned/scaled CSS background images, borders (solid/dashed/dotted/double), FreeType glyph masks with a built-in 5x7 fallback (`font.h`), list markers, replaced-element placeholders, clipping, PNG/PPM writers |
| Static page pipeline | document loader / parser integration (portable reconstruction) | `page.h`/`page.cpp`: HTML parse -> collect `<style>`, local `<link rel=stylesheet>` with recursive `@import`, and CSS `url()` background images -> cascade -> layout -> rasterize to PNG |

## What is intentionally out of scope

* The supplied `edgehtml.dll` is a Windows system component that is not open source
  and not in the AppX package; it is kept in `../source-material/edgehtml/`. The
  engine code in this repository is a portable C++17 reconstruction: function-level
  for `CColorValue` and the HTML5/CSS tokenizers, and spec-aligned portable
  implementations for the CSS parser, tree constructor/DOM, style cascade, layout
  and software rasterizer. Image and URL/MIME handling use selected behavior
  from the supplied Windows DLLs; HTTP(S) and several codecs use Linux libraries.
  The GTK window and the limited ChakraCore page bindings are portable additions,
  not reconstructed XAML/WinRT or EdgeHTML DOM bindings. Remote desktop tabs
  render static documents in a restricted process; that is not a complete
  browser security model. Remote scripts are off by default; a per-origin opt-in
  can run limited scripts/modules, a bounded same-origin GET `fetch` subset,
  and form-submission clicks in a separate interpreter. HTML forms support
  bounded same-origin GET/POST navigation encoded as
  `application/x-www-form-urlencoded`, `multipart/form-data` or `text/plain`
  (GET always uses URL encoding), but not file uploads or programmatic
  submission. Browser session cookies are
  bounded and in memory, shared by desktop tabs, and sent on top-level/form
  HTTP(S) requests (including per-hop redirects); scripts see non-HttpOnly
  cookies through `document.cookie`, but there is no disk persistence,
  SameSite model, public-suffix list, or third-party cookie policy, and
  isolated asset/script/fetch broker requests remain credentialless. The resource fetcher has a bounded in-memory GET cache with
  conditional revalidation; full browser cache policy, the complete CORS/CSP
  surface, modern layout features and full bidirectional paragraph layout are
  not yet implemented.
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
The default resource build also requires pkg-config, libcurl ≥ 7.85, libpng,
libjpeg and libwebp (including libwebpdemux). Pass
`-DEDGEHTML_WITH_RESOURCES=OFF` to omit HTTP(S), PNG/JPEG/WebP decoding and
those dependencies; built-in BMP/GIF/ICO-DIB/PNM decoding and PNG output remain.
On Unix, the desktop window builds by default and requires GTK 3. Its remote
pages also require the x86-64 Linux content helper, Bubblewrap at `/usr/bin/bwrap`,
and user namespaces; without them remote navigation fails closed. Pass
`-DEDGEHTML_WITH_DESKTOP=OFF` for a headless build. Installed-font support
requires FreeType, Fontconfig, HarfBuzz and at least one installed outline font
(the Arch package depends on DejaVu). `-DEDGEHTML_WITH_SYSTEM_FONTS=OFF` keeps
only the built-in bitmap font. The opt-in remote interpreter helper requires
QuickJS-NG 0.18 or newer (`quickjs-ng` on Arch); use
`-DEDGEHTML_WITH_REMOTE_INTERPRETER=OFF` to omit it. For a separately installed
QuickJS-NG, set `-DEDGEHTML_QUICKJS_ROOT=/path/to/prefix`.
`-DEDGEHTML_BUNDLE_QUICKJS=ON` copies that runtime into the MSEdge+ installation.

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

# EdgeHTML CSS selector / declaration / stylesheet parser
./build/msedge+ css-parse 'div > p.note:not(.hidden)::before { color: #f00; margin: 0 auto !important; }'
./build/msedge+ css-parse --file style.css

# HTML5 tree constructor + DOM (tree dump or serialized HTML)
./build/msedge+ parse-html --file page.html
./build/msedge+ parse-html '<ul><li>a<li>b</ul>' --html

# Static page renderer: HTML + CSS -> layout -> software rasterizer -> PNG
./build/msedge+ render page.html --out page.png --width 1024 --height 768
./build/msedge+ render page.html --out page.png --full-page --dump-layout
./build/msedge+ render - --out out.png < page.html
./build/msedge+ render https://example.com/ --network --out page.png

# ChakraCore JavaScript evaluation
./build/msedge+ js -e 'print("hello from ChakraCore", 1 + 2); 6 * 7'
./build/msedge+ js --file script.js
```

`render` loads `<img src>` from local files, `data:` URLs, or HTTP(S), and
uses the decoded size for layout. It supports PNG, JPEG, WebP, BMP, GIF, ICO,
and PNM; animated formats produce a static first frame. Broken or unsupported
images retain the placeholder. `--no-images` and `--no-links` disable image
and linked CSS loads, respectively.

An explicit HTTP(S) input fetches the HTML document; `--network` additionally
allows HTTP(S) image and stylesheet requests. Relative references are resolved
against the final URL after redirects. Remote documents cannot load local files,
and HTTP redirects are limited to HTTP(S). Local HTML can read local image and
stylesheet paths, so only render trusted local documents. HTTP subresource loads
are not browser-isolated; use `--network` only with sources you trust. CSS
`@import` is loaded recursively with media filtering and cycle/request-budget
limits. CSS background images (`background-image`/`background` with
`url()`) support `background-repeat`, `background-position` and
`background-size` (`auto`, `cover`, `contain`, lengths and percentages); only
the first layer is modeled, and gradients, `border-image`, `list-style-image`,
`cursor` and other `url()` resources, responsive images, and browser security
policies are not implemented. CSS Grid supports row-major auto-placement
with fixed/`fr`/`auto`/percentage tracks, `repeat()`, `grid-auto-rows` and
`gap`; `grid-column`/`grid-row` (including negative lines, `span`, named lines)
and `grid-template-areas`/`grid-area`, but not line-name occurrence counts
(`foo 2`), the `grid-template`/`grid` shorthands, `minmax()`, subgrid or
masonry, and flex/grid `row-gap`/`column-gap` share one value.
Viewports and full-page output are limited to 4096 pixels
per axis.

## Install and use the desktop app

On Arch Linux, build and install the package with `makepkg -si`, or install a
built package with `sudo pacman -U ./msedge+-VERSION-x86_64.pkg.tar.zst`.
For an install just for your account, build with desktop support and run:

```sh
bash tools/install-user.sh build
```

That installs the app under `$XDG_DATA_HOME/msedge+/app` (normally
`~/.local/share/msedge+/app`), adds an app-menu launcher, and adds a command in
`~/.local/bin` if one does not already exist. Installation does not change the
default browser. Open **MSEdge+** from the app menu, or run `msedge+`.

## Desktop navigation and local scripts

```sh
./build/msedge+ browse
./build/msedge+ browse --network https://example.com/
./build/msedge+ browse --trusted-script examples/local-script.html
```

The GTK window displays the native MSEdge+ framebuffer, not WebKit or Chromium.
It provides up to eight tabs with separate navigation history, vertical
scrolling, Open File, reload, and a stop button. Type a bare domain to open it
with HTTPS, or enter an explicit `http://` URL for an HTTP-only site. Arbitrary
text is not sent to a search engine. The **Web assets** toggle controls remote
images and linked stylesheets. Top-level GET document loads use the bounded
session-only cache, and **Reload** forces conditional revalidation. Subresource
loaders that explicitly disable caching remain uncached. Only the asset
preference and window size are saved; visited URLs, cache entries and script
permissions are not persisted.

| Shortcut | Action |
| --- | --- |
| `Ctrl+L` | Address bar |
| `Ctrl+T` / `Ctrl+W` | New / close tab |
| `Ctrl+Tab` | Next tab |
| `Ctrl+O` | Open a local file (scripts off) |
| `Ctrl+R` / `F5` | Reload |
| `Esc` | Stop loading |
| `Alt+Left` / `Alt+Right` | Back / forward |

Navigating to a different document from history reloads it. Scrolling is limited
to the first 4096 rendered pixels. Each tab loads and renders off the GTK UI
thread. Stop cancels HTTP transfers and skips remaining resource requests; it
cannot interrupt every stage of parsing or image decoding.

Tabs in one window share a bounded, in-memory session cookie jar. HTTP(S)
navigations, form GET/POST submissions and redirect hops apply `Set-Cookie` and
`Cookie` with host-only/domain suffix, path, `Secure`, `Max-Age` and `Expires`
rules. Cookies are capped by count, per-cookie size, total bytes and outgoing
header bytes; malformed names, control/non-ASCII bytes and invalid domains are
rejected. Closing the app discards the session; local file pages do not use
cookies. Scripts read and write non-HttpOnly cookies through `document.cookie`
scoped to the document URL; HttpOnly cookies stay hidden and cannot be created
or overwritten from script. There is no SameSite enforcement, public-suffix
list, or third-party cookie policy. The isolated content broker's asset, script
and `fetch` requests remain credentialless, so they neither send nor store
session cookies.

`--trusted-script` enables **only the specified local HTML file**. Choose a file
whose contents you trust. The ChakraCore host runs classic inline scripts after
parsing and exposes `document`, `getElementById`, `querySelector`, attributes,
`textContent`, click listeners with bubbling and `preventDefault`,
`DOMContentLoaded`, and `setTimeout`/`setInterval` with cancellation. Mutations
reflow and repaint the same DOM. Clicking submit controls submits the form's
current URL-encoded controls with same-origin GET/POST rules; script changes to
`value`, `checked`, `name` and `form` are included. Scripts have execution and
memory limits, but these are not an isolation boundary. Linked scripts, modules,
parser-blocking execution, programmatic form submission (`requestSubmit`/`submit`),
`fetch`/XHR, storage and full DOM event semantics are not supported. Switching
to a different file or to HTTP(S) does not carry over script permission.

### Experimental remote scripts

Remote scripts are **off by default**. To opt in for a single trusted HTTP(S)
origin in the first tab, start the app explicitly:

```sh
msedge+ browse --experimental-remote-js http://127.0.0.1:8000/
```

The permission is not saved or carried to new tabs, other origins, or
cross-origin redirect destinations. A separate Bubblewrap/seccomp worker runs
classic scripts and startup modules with QuickJS-NG, an interpreter that does
not require JIT or executable thunks. It retains the DOM across user clicks, timers, and
resizes. The parent enforces a two-second event deadline, kills an unresponsive
worker, and leaves the last validated frame visible. Reload starts a fresh worker.
The parent still controls navigation and honors `preventDefault()`; the worker
has no direct network or filesystem access. In this mode, same-origin external
classic scripts are fetched by the parent during startup, independently of the
CSS/image **Web assets** toggle. The broker requires a JavaScript MIME type,
does not follow subresource redirects, and does not send URL credentials or
browser session cookies. Inline
and external scripts run in document order after parsing; supported external
`defer` scripts and modules run afterward and before `DOMContentLoaded`. Relative
and same-origin HTTP(S) static module imports use that same startup broker. Promise
jobs run after scripts, clicks and timer callbacks, so settled promises can update
and repaint the page. This is not parser-blocking execution. External `async`
and integrity-tagged scripts are skipped. The shared ES5 bindings expose a
bounded DOM subset: `document.title` (get/set), `createElement`,
`appendChild`/`insertBefore`/`removeChild`, `children`/`firstElementChild`,
`classList`, `querySelectorAll`, `textContent`, attributes, form values,
`addEventListener`/`dispatchEvent`, `element.click()` and `document.cookie`.
Insertion rejects ancestor cycles, and removed or created nodes are retained
in a bounded pool so handles stay valid.

The same script permission exposes a small Promise-based
`fetch(input, init)`. HTTP(S) `GET` is accepted for same-origin URLs and for
cross-origin URLs whose response passes a CORS check (a single
`Access-Control-Allow-Origin` of `*` or the document origin; an `Origin` header
is sent cross-origin). The parent brokers it without URL credentials or session
cookies and without redirect following, with a 2 MiB response cap
inside the shared 8 MiB/32-request broker budget. Responses provide `ok`,
`status`, `url`, `text()`, `json()`, and a Content-Type-only
`headers.get`/`headers.has`; other header methods are not implemented. Redirects, non-GET
methods, XHR, request bodies, streaming, storage, and the full browser CSP/CORS
surface remain unsupported. `fetch` works during startup scripts, click handlers and
timers independently of the CSS/image **Web assets** toggle. Only use
experimental mode for pages you trust. The local trusted-file runtime remains
ChakraCore and still runs only inline scripts.

Clicking a submit button in an opted-in isolated page also submits its form
through native browser navigation. The helper recomputes the encoded
submission after click handlers run, so scripted control changes are included
and `preventDefault()` cancels submission. The parent accepts a fresh bounded
form record only during that click exchange, validates the final same-origin
GET/POST URL, content type and body, and navigates through the same document
loader as the address bar. Opted-in isolated scripts also see `document.cookie`:
reads and writes are exchanged with the parent's origin-scoped jar over the
sandbox channel (HttpOnly cookies excluded), so the helper holds no cookie
state itself. Cross-origin targets, credentials, file uploads,
oversized forms and `dialog` methods are rejected; `fetch` remains GET-only and
does not gain POST support. Static isolated pages use the same validated form
rectangles without scripts.

## Fonts

Local desktop tabs, restricted remote tabs and `render` honor CSS family lists,
pixel sizes, weights and italic faces using installed system fonts (remote tabs
do not see per-user font directories). Fontconfig selects faces and fallback
fonts, HarfBuzz shapes words, and FreeType rasterizes antialiased glyphs. Layout
uses the same advance widths as painting. The identity-transform baseline
snapping rule comes from decompiled EdgeHTML; font selection, shaping and
rasterization are Linux backends, not a port of DirectWrite. Complex paragraph
bidi, color emoji, and loading fonts via `@font-face` are not implemented.

## Experimental restricted content process

On Linux x86-64 with Bubblewrap and user namespaces, `sandbox-render` paints
one local or remote document in a separate restricted process:

```sh
./build/msedge+ sandbox-render examples/local-script.html /tmp/local-demo.png
./build/msedge+ sandbox-render https://example.com/ /tmp/remote-demo.png
```

Local files and stdin support inline styles and embedded images. For HTTP(S),
the parent fetches the document, then brokers image and CSS requests from the
isolated renderer, restricted to the final document origin; script `fetch` may
also read cross-origin responses that pass the CORS check above. The broker
does not follow subresource redirects and remains credentialless (no URL
credentials or session cookies). A document's `Content-Security-Policy` is
enforced by the isolated pipeline with a bounded subset: `default-src`,
`script-src`, `style-src`, `img-src`, `connect-src`, `font-src`, `media-src`,
`object-src` and `frame-src`, with `'none'`, `'self'`, `'unsafe-inline'`, `*`,
scheme and host sources, nonces and `sha256` hashes. Inline `style=""`
attributes are gated too. `sha384`/`sha512` hashes, `'unsafe-hashes'` and
report-only policies are not modeled. Requests and responses have size and time
limits. The helper has no direct network access or writable paths and cannot
open local user files. It reads installed system fonts through read-only mounts
of `/usr`, `/etc/fonts` and the system font cache; seccomp permits only read-only
opens inside that mount namespace and still denies sockets, process creation and
executable mappings. It renders a 1024 × 768 PNG with installed outline fonts,
falling back to the bitmap font when no usable face is available. JavaScript is
disabled and a sandbox failure does not fall back to unsandboxed rendering.

Remote desktop tabs use the same boundary by default. The child returns a
validated frame, HTTP(S) link rectangles, submit-control form records and
fragment positions; the parent owns navigation, current scrolling and
per-entry Back/Forward scroll history. Remote tabs use the same installed
system-font outlines; per-user font directories are not exposed to the sandbox. The
**Web assets** toggle enables brokered remote CSS and images. Local pages and the
plain `render` command still use the host renderer.

The broker is a limited Linux policy, not an implementation of EdgeHTML's full
CORS/CSP, Windows zones, cache, or cookie/SameSite policy. See `docs/EVIDENCE.md`
§§12, 14, 15 and 21 for the
binary observations and Linux implementation choices. On a host with Bubblewrap
and Python, use `-DEDGEHTML_TEST_SANDBOX=ON` for the loopback tests.

## Repository layout

This git repository is the **MSEdge+** application only. Reference inputs and
decompilation exports are kept separately in the sibling `../source-material/`
directory (not part of this repository and not required to build MSEdge+).

```
include/edgehtml/   public headers (shell types, js_runtime.h, color_value.h,
                    html_tokenizer.h, css_tokenizer.h, css_parser.h, dom.h,
                    html_parser.h, style.h, layout.h, font.h, render.h, page.h)
lib/                reconstruction sources (shell parsers, ChakraCore JsRT wrapper,
                    tokenizers, CSS/DOM/HTML parsers, cascade, layout, renderer)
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
* The engine layers above the tokenizers (`css_parser`, `dom`/`html_parser`,
  `style`, `layout`, `render`, `page`) are portable spec-aligned C++17
  implementations of the corresponding EdgeHTML subsystems; they reuse the
  function-level reconstructed colour tables/parser and tokenizers rather than
  calling into the Windows PE binary. The software renderer paints FreeType
  masks or bitmap fallback glyphs and writes PNG with stored deflate blocks.

## License

MIT — see [LICENSE](LICENSE). ChakraCore is MIT-licensed; its license is installed as
`ChakraCore-LICENSE` by the package.
