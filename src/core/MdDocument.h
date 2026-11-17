/************************************************************************
 *
 *  MacMDV - Markdown Document Model
 *
 *  FILE:      core/MdDocument.h
 *
 *  PURPOSE:   Turns a Markdown file into the RTF stream that the
 *             NSTextView reader displays, plus the headings and links the
 *             window needs for the contents sidebar and link clicks.
 *             Port of WinMDV src/document.h.
 *
 *             No toolkit header is included here. The text types are
 *             std::u16string on purpose: NSString is UTF-16, so a heading
 *             or link offset computed here is directly an NSRange index,
 *             as it was a RichEdit character position in WinMDV.
 *             (std::wstring is 32 bit on macOS and Linux, so WinMDV's
 *             wide strings could not be kept.)
 *
 *  Update:    2026.11 Created for MacMDV, port of WinMDV
 *
 ************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace macmdv::core {

// The two MarkText palettes MacMDV offers.
enum class Theme { AyuDark, AyuLight };

// How a file's bytes were decoded, remembered between reloads. Legacy is
// WinMDV's Ansi: bytes that are neither UTF-8 nor UTF-16, read as
// Windows-1252.
enum class Encoding { Unknown, Utf8, Utf16, Legacy };

// Files above this are refused rather than rendered, as in WinMDV.
constexpr std::uintmax_t kMaxFileBytes = 64u * 1024u * 1024u;

// Window chrome colours, 0xRRGGBB. `title` is the H1 orange, used for the
// About title; the document colours themselves live in the RTF colour table.
struct Palette {
  Theme theme;
  const char* name;
  bool dark;
  std::uint32_t background;        // reader page
  std::uint32_t sidebar;           // tab strip, contents, status line
  std::uint32_t surface;           // active tab, buttons, divider
  std::uint32_t foreground;
  std::uint32_t muted;
  std::uint32_t accent;
  std::uint32_t title;
};

const Palette& PaletteFor(Theme theme);

// Positions are UTF-16 code unit offsets into the reader text.
struct Heading {
  std::u16string title;
  std::u16string slug;        // GitHub style anchor, unique within the document
  unsigned level = 1;         // 1 to 6
  long position = 0;          // where the reader actually placed the heading
  long sourcePosition = 0;    // where the reader is expected to place it; the
                              // lookup checks this before searching nearby
};

struct Link {
  std::u16string target;      // href or image src exactly as written, entities decoded
  long start = 0;             // in the reader, -1 when it could not be found
  long end = 0;
  std::u16string label;       // visible text, used to confirm the link's place
  long sourceStart = 0;       // expected start, as Heading::sourcePosition
};

// An image drawn inline. The reader holds one U+FFFC OBJECT REPLACEMENT
// CHARACTER for it, which the window gives an NSTextAttachment.
struct Picture {
  std::u16string target;      // src exactly as written, entities decoded
  long position = 0;          // the U+FFFC in the reader, -1 when it could not be found
  long sourcePosition = 0;    // where the reader is expected to hold it
  unsigned listDepth = 0;     // indent, so a picture can be fitted to the width left
  unsigned quoteDepth = 0;
  unsigned columns = 0;       // the table's column count when in a cell, else 0
};

// Where a run of reader text came from, so a place in the reader can be
// found again in the Markdown file (Edit Externally opens the editor there).
struct SourceMark {
  long position = 0;          // in the predicted reader text, Document::text
  size_t offset = 0;          // byte offset into the Markdown given to RenderMarkdown
};

struct Document {
  std::string rtf;
  // Plain text as Cocoa's RTF reader is expected to hold it: '\n' ends a
  // paragraph and each table cell, U+2028 is a line break inside one.
  std::u16string text;
  std::vector<Heading> headings;
  std::vector<Link> links;
  std::vector<Picture> pictures;
  std::vector<SourceMark> sources;   // in reader order
  // Only tables are laid out to a fixed width; everything else wraps in the
  // text view, so a width change re-renders only when this is set.
  bool hasTables = false;
};

// Says whether an image's src names a picture the window can draw. Images
// it refuses, and every image when it is empty, are shown as links.
using PictureCheck = std::function<bool(const std::u16string& target)>;

struct RenderOptions {
  int widthTwips = 12000;     // reader text width; tables are laid out to fill it
  Theme theme = Theme::AyuDark;
  int zoomPercent = 100;      // scales every font size and spacing, 50 to 250
  // PostScript names, as Cocoa's own RTF writer emits them, so the reader
  // finds the face without a family-name lookup.
  std::string bodyFont = "HelveticaNeue";
  std::string codeFont = "Menlo-Regular";
  PictureCheck pictures;
};

// Both conversions throw on invalid input rather than substituting U+FFFD,
// so a damaged file is reported instead of silently shown wrong. Overlong
// forms, encoded surrogates and values above U+10FFFF are invalid, as for
// Windows' MB_ERR_INVALID_CHARS.
std::u16string FromUtf8(std::string_view text);
std::string ToUtf8(std::u16string_view text);
bool IsValidUtf8(std::string_view bytes);

// Windows-1252, never fails: the five unassigned bytes map to the C1
// controls of the same value, as MultiByteToWideChar does.
std::u16string DecodeWindows1252(std::string_view bytes);

// Returns UTF-8. Accepts UTF-8 with or without a BOM and UTF-16 with a BOM;
// anything else is decoded as Windows-1252.
// `encoding` is in and out: pass what the last good read found (Unknown on
// first load), and it is updated to what this read found. A file known to
// be UTF-8 that now ends mid-character is a write still in progress and
// throws; on first load the same bytes are taken as legacy text, since a
// complete Windows-1252 file can end in what looks like a UTF-8 lead byte.
// Also throws for files over kMaxFileBytes and for short reads.
std::string ReadMarkdown(const std::filesystem::path& path, Encoding& encoding);

std::u16string Slug(std::u16string_view text);

// Decodes %XX escapes in a link target. Returns the text unchanged when the
// decoded bytes are not valid UTF-8, so a stray '%' still finds its file.
std::u16string DecodeUrl(std::u16string_view text);

// YAML front matter: a "---" first line up to the next "---" or "..." line.
// Returns the bytes to skip (0 when there is none) and sets `yaml` to the
// lines between the fences.
std::size_t FrontMatter(std::string_view markdown, std::string_view& yaml);

Document RenderMarkdown(std::string_view markdown, const RenderOptions& options = {});
Document RenderMarkdown(std::string_view markdown, int widthTwips, Theme theme = Theme::AyuDark);

// Moves every heading, link and picture from its predicted position to
// where it is in `nativeText`, the string the platform reader really holds.
// A link or picture that cannot be found gets -1 so it is never used.
void LocatePositions(Document& document, std::u16string_view nativeText);

// The predicted position of `nativePosition`, a place in the text the
// reader really holds, using the difference found for the nearest heading
// at or above it.
long PredictedPosition(const Document& document, long nativePosition);

// The Markdown byte offset of the text shown at predicted reader
// `position`, found from the text run that holds it and kept on that run's
// line. 0 when nothing is known.
size_t SourceOffset(const Document& document, std::string_view markdown, long position);

// A byte offset into UTF-8 Markdown as an editor counts it. Line and column
// are 1 based, the column in UTF-16 units; `offset` is the UTF-16 offset
// from the start of the file with each line end counted as written (CR LF
// is two), as NSTextView holds a plain text file.
struct SourcePlace {
  size_t line = 1;
  size_t column = 1;
  long offset = 0;
};
SourcePlace LocateSource(std::string_view markdown, size_t offset);

} // namespace macmdv::core
