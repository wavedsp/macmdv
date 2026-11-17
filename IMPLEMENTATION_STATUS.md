# MacMDV Implementation Status

Last updated: November 2026 (version 1.0.0)

## Summary

The full port is written. The portable core is built and tested; the Cocoa
application has been written against the macOS 12 AppKit API but **has not
yet been compiled or run on a Mac**. Everything in the second list below
needs a first Mac build to confirm.

## Verified (Linux, WSL Ubuntu, GCC 13, `-Wall -Wextra -Wpedantic -Werror`)

- CMake configure on a non-Apple host builds MD4C (fetched at WinMDV's
  pinned commit; SHA-256 checked), `macmdv_core` and the three test
  programs; `ctest` passes 3/3.
- The same core and tests build and pass with plain `g++ -std=c++17` and no
  CMake.
- `DocumentTests` - every case of WinMDV's `test/document_test.cpp`, ported,
  plus: UTF-8/UTF-16 conversion edge cases (overlong, surrogates, truncated
  and unpaired sequences, BOMs, > U+10FFFF), Windows-1252 fallback, the 64 MB
  cap, Cocoa-oriented RTF (`\cb` backgrounds, unsigned `\u`), table text
  prediction and `LocatePositions` drift search; YAML front matter, emoji
  shortcodes (not inside code), highlighted code colours, and picture
  placeholders (U+FFFC) with their located positions.
- `SettingsTests` - INI parsing and escaping, round trip, creation of the
  default file when missing or empty, unknown keys preserved, session keys.
- `TabModelTests` - the 20-tab limit and refused list (never dropped),
  de-duplication, close/select/neighbour, reload and retry rules, link
  classification (picture extensions), picture files (local, regular,
  1 byte to 32 MB), outline nesting and the 2000 cap, tab and toolbar
  geometry (eight buttons with Print), two-row strip, minimum window width,
  sidebar clamping, window frame keys.
- RTF output of real documents (`marktext/test-doc/BCDC_logging_keys.md`
  with a table, msap's `IMPLEMENTATION_STATUS.md`, msap's `docs/PORTING.md`
  with a table) parses cleanly with `unrtf`; its text has the same word
  count as the renderer's predicted text.
- `src/MacmdvApp.mm` was syntax checked with clang 18 against the GNUstep
  headers (ARC, blocks). Every remaining diagnostic is a GNUstep gap (APIs
  newer than GNUstep implements: `NSTableCellView`, `NSTextFinder` actions,
  `NSWorkspaceOpenConfiguration`, `UTType`, layout anchors, modern
  `NSEventModifierFlag*` names, ...), not a syntax or type error in MacMDV.
  This is a weak check; the real one is a Mac build.
- The app icon: `assets/macmdv.svg` is byte-identical to WinMDV's
  `winmdv.svg`; `assets/macmdv.png` is its 1024 x 1024 rendering.

## Implemented, needs Mac verification

| Area | Notes / what to check |
| --- | --- |
| Build of `MacMDV.app`, icns via `sips`/`iconutil` | first `./build.sh` |
| Rendering through `initWithRTF:` | headings, code blocks with background, quotes, lists, task boxes, rules, both themes, zoom |
| Tables (`\trowd` → `NSTextTable`) | column widths fill the reader; re-render after resizing |
| Heading/link offsets | `--smoke-test` checks every heading position against the parsed text |
| Link clicks | `#anchor`, relative `.md` (+ `#fragment`), http(s)/mailto in browser, picture in Preview |
| Inline pictures | drawn as `NSTextAttachment`s at pixels × text size, shrunk to the width / indent / table column, re-sized on text size and window resize; click opens the picture |
| Code highlighting, front matter, emoji | colours in both themes; emoji need the Apple Color Emoji font (always present) |
| Print / save as PDF | ⌘P, toolbar, File menu; Ayu Light at 100 %, footer "name — page N"; `--smoke-test` prints to a PDF file (`print=pass`) |
| Contents sidebar | click to jump, follows scrolling, folds remembered, resize by drag and keys |
| Tabs | two rows, ellipsis, tooltip with full path, middle-click close, ⌘1-9, ⌃Tab |
| 21st file | Open panel, drop, Finder "Open With", `open -a MacMDV *.md` with > 20 files: alert, nothing dropped |
| Auto reload | edit the file in another editor; reading position kept; deleted then restored file retried |
| Theme switch | toolbar, ⌘T, View menu radio items; saved |
| Settings | `~/Library/Application Support/MacMDV/settings.ini` created on first run; window frame, zoomed state, tabs, scroll, sidebar, text size restored |
| Text size slider | status line: drag (applies after 150 ms or on release), small/large "A", percentage resets to 100, wheel over it, ⌘ + wheel, ⌘+/⌘−/⌘0, tooltip; contents font, row height and indent follow; top line kept; `--smoke-test` checks it (`text_size=pass`) |
| Minimum size | toolbar never clipped; 10 tabs/row show ≥ 5 characters; window widens when tabs are added |
| Find bar | ⌘F/⌘G/⇧⌘G, F3/⇧F3, toolbar Find |
| About panel | F1, toolbar, menu; Return and Escape close it |
| Edit Externally | opens in the default editor, never back into MacMDV |
| Key monitor | F-keys reach the local monitor (with "Use F1, F2 as standard function keys" off they need Fn) |

## Known risks to look at first

- Cocoa's RTF reader and the table text: if the smoke test reports
  "Incorrect heading navigation position" on a document with tables, the
  predicted text of a table row differs from what AppKit builds; adjust
  `RenderMarkdown`'s table text (the drift search usually absorbs it).
- `initWithRTF:` speed on very large documents (WinMDV streams RichEdit in
  chunks). Measure `startup_ms` from the smoke report on a large file.
- `NSViewToolTipOwner` must be a formal protocol in the SDK in use (it is in
  current SDKs); if not, drop it from the `@interface` line.
- Pictures rely on Cocoa's RTF reader keeping `\u65532?` as U+FFFC, and on
  `textView:clickedOnCell:inRect:atIndex:` reaching the delegate for
  attachment clicks. If no picture shows, check the character at the
  picture's position; other positions are unaffected either way.
- `activateIgnoringOtherApps:` is deprecated in macOS 14 (a warning only;
  still works).

## Not ported

- WinMDV's `--profile` single-instance separation (see PORTING.md).
