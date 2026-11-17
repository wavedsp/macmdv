# Porting WinMDV to macOS

MacMDV follows the pattern of MSap, the macOS port of WinSap: everything
that does not need a window toolkit lives in portable C++ under `src/core`
and is unit tested on any platform; the Cocoa code in `src/MacmdvApp.mm` only
binds it to AppKit.

## What moved where

| WinMDV (Win32) | MacMDV |
| --- | --- |
| `document.cpp` - MD4C to RTF, headings, links | `core/MdDocument.cpp`, same renderer |
| `MultiByteToWideChar` / `WideCharToMultiByte` with `MB_ERR_INVALID_CHARS` | `FromUtf8` / `ToUtf8`, own code, throw on the same invalid input (overlong forms, surrogates, > U+10FFFF, unpaired UTF-16) |
| ANSI code page fallback | `DecodeWindows1252`, a fixed table (see below) |
| `std::wstring` (UTF-16 on Windows) | `std::u16string` - `wchar_t` is 32 bit on macOS and Linux. Offsets are UTF-16 code units, which is what `NSString` and `NSRange` count |
| Settings read/write in `main.cpp` | `core/Settings.cpp`, same INI format and keys, section `[MacMDV]` |
| Tab list, 20-tab limit, refused list, stamps, `LoadCurrent` refresh rules, session keys, link classification, outline nesting, tab/toolbar geometry, minimum width | `core/TabModel.cpp`, all tested |
| RichEdit control | `NSTextView` (read-only, TextKit 1) fed with `-[NSAttributedString initWithRTF:documentAttributes:]` |
| TreeView contents | `NSOutlineView` |
| Splitter window | `MdvDividerView`, an 8 pt bar like WinMDV's (see below) |
| Owner-drawn tab strip and toolbar | `MdvChromeView`, drawn from `core::LayoutTabs` / `core::LayoutToolbar` |
| Tooltip control, `TTN_GETDISPINFO` | `addToolTipRect:owner:userData:` and `view:stringForToolTip:point:userData:` |
| Find edit box, `EM_FINDTEXTEXW` | the system find bar (`usesFindBar`, `performTextFinderAction:`) |
| `WM_TIMER` CheckFiles | 1 s `NSTimer`, same stamp rules (modification time and size) |
| Mutex + `WM_COPYDATA` single instance | Launch Services: macOS keeps one instance; files arrive in `application:openURLs:` |
| `WM_DROPFILES` | `NSPasteboardTypeFileURL` drag destination on the content view and the reader |
| `ShellExecute(open)` for links | `-[NSWorkspace openURL:]` |
| `ShellExecute(edit)` | default app for the file, or the default plain text editor if that is MacMDV, or TextEdit |
| Inline pictures (`pictures.cpp`: WIC decode, `\pict` embedded in the RTF) | `NSTextAttachment` on the renderer's U+FFFC placeholder, `NSImage` cached by path, size and time |
| `PrintDlgW` + `EM_FORMATRANGE` | `NSPrintOperation` on an offscreen `MdvPrintView` (an `NSTextView` with its own page footer); Save as PDF is in the print panel |
| Code highlighting, emoji shortcodes, front matter | `core/Highlight.cpp`, `core/Emoji.cpp`, `core/MdDocument.cpp` - the same code as WinMDV, tested |
| Accelerator table, `WM_KEYDOWN` | menu key equivalents, plus a local key-down monitor for Ctrl+Tab, ⌘1-9, ⌘+ and F1/F3/F5/F6 |
| `GetWindowPlacement` / `rcNormalPosition` | the frame tracked while neither zoomed nor full screen; `Maximized` = zoomed or full screen |
| `%USERPROFILE%\.winmdv\settings.ini` | `~/Library/Application Support/MacMDV/settings.ini` |

## Rendering: why RTF

The RTF writer is the part of WinMDV with the most behaviour in it - block
spacing, code backgrounds, quote bars, task boxes, table layout, zoom
scaling, colour tables per theme. Keeping it means MacMDV renders the same
document the same way, and that the whole renderer stays testable on Linux.
The alternative, a neutral styled model converted to `NSAttributedString`,
would have duplicated all of that in untestable Objective-C++.

Cocoa's RTF reader is not RichEdit, so the writer was adjusted where they
differ:

- Character backgrounds are written as `\cb` as well as `\highlight` (Cocoa
  reads `\cb`; RichEdit reads `\highlight`). Code blocks use `\cbpat`/`\cb`.
- `\u` values are written unsigned, as Cocoa's own RTF writer does.
- Fonts are named by PostScript name (`HelveticaNeue`, `Menlo-Regular`).
- Tables are written as `\trowd ... \cell ... \row`, which Cocoa turns into
  `NSTextTable` blocks. Its plain text has one paragraph per cell and
  nothing extra per row; the renderer predicts the text that way.
- Hyperlinks are **not** written as `\field` groups. Links are attached
  after parsing (below).

### Positions

The renderer records where it expects each heading and link to land in the
reader's text (UTF-16 offsets) and the text it expects there. After AppKit
parses the RTF, `core::LocatePositions` checks each prediction against the
actual `NSTextStorage` string and, only when it misses, searches a bounded
window around it, carrying any drift forward. That is WinMDV's own lookup
(RichEdit drops one tab per table row), moved into the core and tested. A
link that cannot be found gets no link attribute rather than a wrong one.

### Links

`showDocument:` removes any `NSLinkAttributeName` the RTF reader produced and
sets, for each located link, the attribute value to the link's **index** in
`Document::links`. `textView:clickedOnLink:atIndex:` looks the target up and
passes it to `core::ClassifyLink`, so a click never reaches the system
unchecked. Link appearance comes from `linkTextAttributes` (accent colour,
underline, pointing hand).

## Deliberate differences

- **Legacy encoding.** WinMDV falls back to the Windows ANSI code page,
  which is Windows-1252 on Western systems. MacMDV always uses
  Windows-1252, implemented as a table in portable C++ so it is identical
  and testable everywhere (the five unassigned bytes map to C1 controls, as
  Windows' `MultiByteToWideChar` does).
- **Slug lower-casing.** WinMDV uses `CharLowerBuffW`. MacMDV lower-cases
  ASCII, Latin-1, Latin Extended-A, Greek and Cyrillic itself; other scripts
  have no case. Headings in those scripts get the same slugs as before.
- **Colon rule for links.** WinMDV treats a colon anywhere but after a drive
  letter as a URL scheme. macOS has no drive letters, so only a colon before
  the first `/` makes a scheme; `notes/10:30.md` is a relative file.
- **Missing linked file.** In WinMDV a `.md` link to a missing file reports
  "File not found" but still tries to follow the `#fragment` in the current
  document. MacMDV only follows the fragment when the file actually opened.
- **Find.** The system find bar replaces WinMDV's toolbar find box: same
  case-insensitive search, plus Find Next/Previous, highlighting of all
  matches and the standard ⌘F/⌘G keys. F3 / ⇧F3 still work.
- **Splitter.** An `NSSplitView` would fight the custom tab strip and the
  reader minimum (`core::SidebarLimit`), so the divider is a small view that
  does what WinMDV's does: drag, arrow keys ±10, Home 180, End 600, saved
  when the drag ends.
- **Single instance.** WinMDV keys its instance on the settings path, so a
  `--profile` test copy runs beside the user's. macOS starts one instance per
  bundle; `--profile` copies must be started from the binary directly.
- **Text size.** As in WinMDV, one size (50-250 %, saved as `TextScale`)
  covers the document and the contents. The slider at the right of the
  status line is drawn by `MdvStatusView` from `LayoutScaleControl`, in
  WinMDV's pixel numbers as points; ⌘ replaces Ctrl for the keys and the
  wheel. Other tabs' saved scroll offsets are scaled, as in WinMDV.
- **Edit Externally.** macOS has no "edit" verb; see the table above.

## Window geometry

WinMDV's layout constants are in 96 dpi pixels; MacMDV uses the same numbers
as points (tab row 38, toolbar 40, status 25, contents header 32, reader
padding 28 × 18, divider 8, sidebar 180-600, reader at least 320). The
minimum window width is computed by `core::MinimumClientWidth`: every
toolbar button visible, and with ten tabs in a row each still shows five
characters and an ellipsis (`core::MinimumTabWidth` from the measured width
of `abcde...` in the UI font). When a tab added beyond ten or twenty needs a
wider window, the window is widened, never the names squeezed below that.

The saved `Left`/`Top` are measured from the top-left of the main screen
(the one with the menu bar), as WinMDV measures from the primary monitor. A
saved frame that is on no connected screen is ignored.
