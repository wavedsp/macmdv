/************************************************************************
 *
 *  MacMDV - Tabs, Session and Layout Model
 *
 *  FILE:      core/TabModel.h
 *
 *  PURPOSE:   Everything about MacMDV's tabs that does not need AppKit:
 *             the 20 tab limit and the report of refused files, loading
 *             and reloading a tab's file with WinMDV's stamp rules, the
 *             saved session, link classification, the contents outline,
 *             and the arithmetic of the two-row tab strip, the toolbar and
 *             the minimum window width. Kept here, out of the Cocoa code,
 *             so all of it is exercised by the tests on any platform.
 *
 *             Layout values are in points, which on the Mac play the part
 *             WinMDV's 96 dpi pixels play on Windows; the numbers are the
 *             same.
 *
 *  Update:    2026.11 Created for MacMDV, port of WinMDV
 *
 ************************************************************************/

#pragma once

#include "core/MdDocument.h"
#include "core/Settings.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace macmdv::core {

// ===== Limits =====

// Twenty files fit two readable rows of ten; WinMDV has the same cap.
constexpr size_t kMaxTabs = 20;
constexpr size_t kTabsPerRow = 10;
// A sidebar beyond this many headings is slow to build and no help to read.
constexpr size_t kMaxContents = 2000;
// Older WinMDV sessions could hold 100 tabs; nothing past that is read.
constexpr long kMaxSavedTabs = 100;

// ===== Tabs =====

// A file's modification time and size, compared to notice a change on disk.
struct FileStamp {
  std::filesystem::file_time_type modified{};
  std::uintmax_t size = 0;
  bool operator==(const FileStamp& other) const { return modified == other.modified && size == other.size; }
  bool operator!=(const FileStamp& other) const { return !(*this == other); }
};

// Empty when the file cannot be examined (deleted, renamed, unreadable).
std::optional<FileStamp> StampOf(const std::filesystem::path& path);

struct Tab {
  std::filesystem::path path;
  std::string source;               // UTF-8 Markdown of the last good read
  Document document;
  Encoding encoding = Encoding::Unknown;
  FileStamp stamp;
  bool loaded = false;              // a good copy has been read at least once
  // Reading position, in points from the top of the document.
  double scroll = 0;
  // A reload shorter than the old file clamps the scroll; `scroll` keeps the
  // wanted place while the view stays parked at `clampedAt`, so the place
  // comes back when the full file does.
  bool clamped = false;
  double clampedAt = 0;
  std::set<std::u16string> collapsed;   // folded contents entries, by slug
  // The options the document was rendered with; a change re-renders.
  int renderWidth = 0;
  int renderZoom = 0;
  Theme renderTheme = Theme::AyuDark;
};

enum class AddOutcome { Added, Selected, Refused, NotFound };

class TabModel {
public:
  std::vector<Tab> tabs;
  int active = -1;
  // Files turned away by the tab limit since the last TakeRefused.
  std::vector<std::filesystem::path> refused;

  // Selects the file's tab, adding one if needed. The path is made absolute
  // and canonical, and an existing tab for the same file (another spelling,
  // other letter case on a case-insensitive volume, a hard link) is reused.
  // At kMaxTabs a new file goes to `refused` instead.
  AddOutcome Add(const std::filesystem::path& input);
  void Close(int index);
  void Select(int index);
  // Index of the tab `step` places away, wrapping round; -1 with no tabs.
  int Neighbour(int step) const;
  int Rows() const { return tabs.size() > kTabsPerRow ? 2 : 1; }
  Tab* Current();
  const Tab* Current() const;
  std::vector<std::filesystem::path> TakeRefused();
};

// True when the file's stamp has moved on from the tab's. A file that
// cannot be examined right now counts as unchanged.
bool HasChanged(const Tab& tab);

// WinMDV's LoadCurrent without the window: reads the file when it is new or
// `reload` is set or its stamp moved, otherwise re-renders only if the
// options changed (width only matters to tables). Throws on any failure and
// leaves the tab's last good document untouched. On a first load the stamp
// is taken before reading, so a file that fails is retried only once it
// changes, not on every poll.
void Refresh(Tab& tab, bool reload, const RenderOptions& options);

// ===== Messages =====

std::string RefusedMessage(const std::vector<std::filesystem::path>& refused);
std::string RefusedStatus(size_t count);
std::string DocumentStatus(const Tab& tab);

// ===== Session =====

// Text size of the documents and the contents, in percent.
constexpr int kMinTextScale = 50;
constexpr int kMaxTextScale = 250;
constexpr int kTextScaleStep = 10;

// To the nearest step, within the range.
int SnapScale(long percent);

// The window-wide part of the session.
struct ViewState {
  int sidebarWidth = 280;     // points, 180 to 600
  bool tocVisible = true;
  Theme theme = Theme::AyuDark;
  int textScale = 100;        // percent, kMinTextScale to kMaxTextScale
};

ViewState ReadViewState(const Settings& settings);

// Lists the saved tabs without loading them; each loads when first shown.
// Files that have gone are dropped quietly, the active index follows the
// survivors, and files beyond kMaxTabs land in `model.refused`.
void RestoreTabs(const Settings& settings, TabModel& model);

// Writes Count, Active, the view state and File/Scroll/Collapsed for every
// tab, and erases entries left over from a longer session.
void WriteSession(Settings& settings, const TabModel& model, const ViewState& view);

// Window frame in screen points, top measured down from the top of the
// main screen as WinMDV's Top is.
struct WindowFrame {
  long left = 0;
  long top = 0;
  long width = 0;
  long height = 0;
};

std::optional<WindowFrame> ReadWindowFrame(const Settings& settings);
void WriteWindowFrame(Settings& settings, const WindowFrame& frame);

// Slugs never contain a tab, so a tab separates them in one value.
std::string JoinSlugs(const std::set<std::u16string>& slugs);
std::set<std::u16string> ParseSlugs(const std::string& value);

// ===== Links =====

enum class LinkKind { Anchor, Web, Markdown, Image, Ignore };

struct LinkAction {
  LinkKind kind = LinkKind::Ignore;
  std::u16string anchor;            // Anchor: decoded slug
  std::string url;                  // Web: the target, UTF-8
  std::filesystem::path path;       // Markdown, Image: the file
  std::u16string fragment;          // Markdown: "#slug" to follow once open
};

// A document can come from anywhere, so a link is never handed to the
// system blindly. Web and mail links go to the browser; anything else must
// be a path relative to the document (or absolute): Markdown opens in a
// tab, a picture in the default viewer, and everything else, other URL
// schemes included, is ignored.
LinkAction ClassifyLink(std::u16string_view target, const std::filesystem::path& documentPath);

// Pictures larger than this are shown as links rather than decoded.
constexpr std::uintmax_t kMaxPictureBytes = 32u * 1024u * 1024u;

// ".png", ".JPG" ... with the dot; the formats drawn inline.
bool IsPictureExtension(std::u16string_view extension);

// The file an image's src names when it is a local picture that can be
// drawn inline: a picture extension, a regular file, 1 byte to 32 MB.
std::optional<std::filesystem::path> PictureFile(std::u16string_view target,
  const std::filesystem::path& documentPath);

// Index of the heading with this slug, or -1.
long FindHeading(const Document& document, std::u16string_view slug);

// ===== Contents outline =====

// Parent of each listed heading (-1 for the top level), for the first
// `limit` headings. A skipped level (H1 then H3) simply nests one deeper.
std::vector<long> OutlineParents(const Document& document, size_t limit = kMaxContents);

// The heading the reader is in at text position `position`: the last one
// starting at or before it, 0 when the position is above the first.
size_t HeadingAt(const Document& document, long position);

// ===== Layout =====

constexpr double kTabRowHeight = 38;
constexpr double kToolbarHeight = 40;
constexpr double kStatusHeight = 25;
constexpr double kContentsHeaderHeight = 32;
constexpr double kReaderPaddingX = 28;
constexpr double kReaderPaddingY = 18;
constexpr double kReaderMinimum = 320;
constexpr double kMinimumHeight = 420;
constexpr int kSidebarMinimum = 180;
constexpr int kSidebarMaximum = 600;

struct Rect {
  double x = 0;
  double y = 0;
  double width = 0;
  double height = 0;
  bool Contains(double px, double py) const { return px >= x && px < x + width && py >= y && py < y + height; }
};

// Rectangles of one tab in a top-down coordinate space starting at the
// window's top-left, as WinMDV paints them.
struct TabRects {
  Rect tab;       // the whole tab, also its tooltip area
  Rect label;     // the file name, truncated with an ellipsis to fit
  Rect close;     // the close box at the right
  Rect underline; // the accent line under the active tab
};

// Ten tabs a row, all the same width, shrinking to fit the window, so every
// open file always has a tab on screen.
std::vector<TabRects> LayoutTabs(size_t count, double clientWidth);
double StripHeight(size_t count);

enum class ToolCommand { Open, Find, Edit, Reload, Print, Contents, Theme, Help, About };

struct ToolButton {
  ToolCommand command;
  const char* label;    // Theme shows the palette name instead
  double width;
};

const std::vector<ToolButton>& ToolButtons();
// Button rectangles left to right, `top` being the bottom of the tab strip.
std::vector<Rect> LayoutToolbar(double top);

// The narrowest tab that still shows five characters and an ellipsis, plus
// the label inset and the close box; `ellipsisTextWidth` is the measured
// width of "abcde...".
double MinimumTabWidth(double ellipsisTextWidth);

// The narrowest content area that keeps every toolbar button and, with ten
// tabs to a row, a readable part of each file name.
double MinimumClientWidth(size_t tabCount, double minimumTabWidth);

// Whatever the saved width, the reader keeps at least kReaderMinimum.
double SidebarLimit(double clientWidth);
int ClampSidebar(long width);

// Twips of text width for a reader of `readerWidth` points: less the two
// horizontal insets and room for a scroller, as WinMDV's TextWidthTwips.
int TextWidthTwips(double readerWidth);

// The text size control at the right of the status line, as WinMDV paints
// it: a small "A", the slider track, a large "A" and the percentage, which
// resets to 100 when clicked. `right` is the status line's right edge.
struct ScaleControlRects {
  Rect smaller;
  Rect track;
  Rect larger;
  Rect percent;
  Rect area;    // all four, also the tooltip area
};

ScaleControlRects LayoutScaleControl(double right, double top, double height);

// The text size at `x` along the track, snapped, and back.
int ScaleAtX(const Rect& track, double x);
double ScaleX(const Rect& track, int percent);

} // namespace macmdv::core
