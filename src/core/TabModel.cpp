/************************************************************************
 *
 *  MacMDV - Tabs, Session and Layout Model
 *
 *  FILE:      core/TabModel.cpp
 *
 *  PURPOSE:   The toolkit-free half of WinMDV's window code: tab list and
 *             limit, file stamps and reloading, session keys, link rules,
 *             the contents outline and chrome geometry. See TabModel.h.
 *
 *  Update:    2026.11 Created for MacMDV, port of WinMDV
 *
 ************************************************************************/

#include "core/TabModel.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <stdexcept>
#include <system_error>

namespace macmdv::core {

namespace fs = std::filesystem;

// ===================== Tabs =======================

/*****************************************************************************
 * StampOf
 *
 * Both values come from the file system without opening the file, so the
 * once-a-second poll stays cheap.
 *
 *****************************************************************************/
std::optional<FileStamp> StampOf(const fs::path& path) {
  std::error_code error;
  FileStamp stamp;
  stamp.modified = fs::last_write_time(path, error);
  if (error) return std::nullopt;
  stamp.size = fs::file_size(path, error);
  if (error) return std::nullopt;
  return stamp;
}

namespace {

/*****************************************************************************
 * SameFile
 *
 * The usual Mac volume is case-insensitive, and weakly_canonical does not
 * fold case, so two spellings of one file are caught by comparing the
 * files themselves. WinMDV compares without case for the same reason.
 *
 *****************************************************************************/
bool SameFile(const fs::path& a, const fs::path& b) {
  if (a == b) return true;
  std::error_code error;
  const bool same = fs::equivalent(a, b, error);
  return !error && same;
}

} // namespace

/*****************************************************************************
 * TabModel::Add
 *
 * The caller reports `refused` as one batch, so opening thirty files gives
 * one warning, not ten.
 *
 *****************************************************************************/
AddOutcome TabModel::Add(const fs::path& input) {
  std::error_code error;
  const auto absolute = fs::absolute(input, error);
  if (error) return AddOutcome::NotFound;
  const auto path = fs::weakly_canonical(absolute, error);
  if (error) return AddOutcome::NotFound;
  const bool regular = fs::is_regular_file(path, error);
  if (!regular) return AddOutcome::NotFound;
  const auto found = std::find_if(tabs.begin(), tabs.end(), [&](const Tab& tab) { return SameFile(tab.path, path); });
  if (found != tabs.end()) {
    active = static_cast<int>(found - tabs.begin());
    return AddOutcome::Selected;
  }
  if (tabs.size() >= kMaxTabs) {
    const bool listed = std::find(refused.begin(), refused.end(), path) != refused.end();
    if (!listed) refused.push_back(path);
    return AddOutcome::Refused;
  }
  Tab tab;
  tab.path = path;
  tabs.push_back(std::move(tab));
  active = static_cast<int>(tabs.size()) - 1;
  return AddOutcome::Added;
}

/*****************************************************************************
 * TabModel::Close
 *
 * Closing a tab left of the active one keeps the same file active.
 *
 *****************************************************************************/
void TabModel::Close(int index) {
  if (index < 0 || index >= static_cast<int>(tabs.size())) return;
  tabs.erase(tabs.begin() + index);
  if (index < active) --active;
  active = tabs.empty() ? -1 : std::clamp(active, 0, static_cast<int>(tabs.size()) - 1);
}

void TabModel::Select(int index) {
  if (tabs.empty()) return;
  active = std::clamp(index, 0, static_cast<int>(tabs.size()) - 1);
}

int TabModel::Neighbour(int step) const {
  const int count = static_cast<int>(tabs.size());
  if (!count) return -1;
  const int from = std::max(active, 0);
  return ((from + step) % count + count) % count;
}

Tab* TabModel::Current() {
  return active >= 0 && active < static_cast<int>(tabs.size()) ? &tabs[static_cast<size_t>(active)] : nullptr;
}

const Tab* TabModel::Current() const {
  return active >= 0 && active < static_cast<int>(tabs.size()) ? &tabs[static_cast<size_t>(active)] : nullptr;
}

std::vector<fs::path> TabModel::TakeRefused() {
  auto result = std::move(refused);
  refused.clear();
  return result;
}

bool HasChanged(const Tab& tab) {
  const auto now = StampOf(tab.path);
  return now && *now != tab.stamp;
}

/*****************************************************************************
 * Refresh
 *
 * The file's stamp is checked again after reading: a change during the read
 * means a mix of old and new bytes, so the read is thrown away and the next
 * poll, seeing the new stamp, reads it again.
 *
 *****************************************************************************/
void Refresh(Tab& tab, bool reload, const RenderOptions& requested) {
  // Images that name a local picture are drawn inline; the check needs the
  // document's own folder, which only the tab knows.
  auto options = requested;
  if (!options.pictures) {
    options.pictures = [&tab](const std::u16string& target) { return PictureFile(target, tab.path).has_value(); };
  }
  const bool changed = tab.loaded && !reload && HasChanged(tab);
  if (changed) reload = true;
  if (reload || !tab.loaded) {
    const auto before = StampOf(tab.path);
    if (!before) throw std::runtime_error("Cannot open this file.");
    if (!tab.loaded) tab.stamp = *before;
    auto encoding = tab.encoding;
    auto source = ReadMarkdown(tab.path, encoding);
    const auto after = StampOf(tab.path);
    if (!after || *after != *before) throw std::runtime_error("The file changed while it was being read.");
    auto document = RenderMarkdown(source, options);
    tab.source = std::move(source);
    tab.document = std::move(document);
    tab.encoding = encoding;
    tab.stamp = *before;
    tab.loaded = true;
  } else {
    const bool restyled = tab.renderTheme != options.theme || tab.renderZoom != options.zoomPercent;
    const bool resized = tab.document.hasTables && tab.renderWidth != options.widthTwips;
    if (!restyled && !resized) return;
    tab.document = RenderMarkdown(tab.source, options);
  }
  tab.renderWidth = options.widthTwips;
  tab.renderZoom = options.zoomPercent;
  tab.renderTheme = options.theme;
}

// ===================== Messages =======================

/*****************************************************************************
 * RefusedMessage
 *
 * Names at most ten files, so a large drop still fits on screen.
 *
 *****************************************************************************/
std::string RefusedMessage(const std::vector<fs::path>& refused) {
  std::string message = "MacMDV can keep up to " + std::to_string(kMaxTabs) +
    " files open. Close a tab, then open again:\n\n";
  for (size_t i = 0; i < refused.size() && i < 10; ++i) message += refused[i].filename().string() + "\n";
  if (refused.size() > 10) message += "... and " + std::to_string(refused.size() - 10) + " more\n";
  return message;
}

std::string RefusedStatus(size_t count) {
  return std::to_string(count) + " file(s) not opened: tab limit reached";
}

std::string DocumentStatus(const Tab& tab) {
  const auto count = tab.document.headings.size();
  auto status = tab.path.string() + "  |  " + std::to_string(count) + " headings";
  if (count > kMaxContents) status += " (contents lists the first " + std::to_string(kMaxContents) + ")";
  return status;
}

// ===================== Session =======================

int SnapScale(long percent) {
  const long clamped = std::clamp(percent, static_cast<long>(kMinTextScale), static_cast<long>(kMaxTextScale));
  return static_cast<int>((clamped + kTextScaleStep / 2) / kTextScaleStep * kTextScaleStep);
}

ViewState ReadViewState(const Settings& settings) {
  ViewState view;
  view.sidebarWidth = ClampSidebar(settings.GetInt("SidebarWidth", 280));
  view.tocVisible = settings.GetInt("TocVisible", 1) != 0;
  view.theme = settings.Get("Theme") == "light" ? Theme::AyuLight : Theme::AyuDark;
  view.textScale = SnapScale(settings.GetInt("TextScale", 100));
  return view;
}

/*****************************************************************************
 * RestoreTabs
 *
 * Indices shift as missing files are dropped. If the active file is itself
 * gone, the next surviving tab takes its place.
 *
 *****************************************************************************/
void RestoreTabs(const Settings& settings, TabModel& model) {
  const long count = std::clamp(settings.GetInt("Count", 0), 0L, kMaxSavedTabs);
  const long savedActive = settings.GetInt("Active", 0);
  int restoredActive = 0;
  for (long i = 0; i < count; ++i) {
    const auto suffix = std::to_string(i);
    if (i == savedActive) restoredActive = static_cast<int>(model.tabs.size());
    const fs::path path = settings.Get("File" + suffix);
    std::error_code error;
    const bool exists = !path.empty() && fs::is_regular_file(path, error);
    if (!exists) continue;
    if (model.tabs.size() >= kMaxTabs) {
      model.refused.push_back(path);
      continue;
    }
    Tab tab;
    tab.path = path;
    tab.scroll = static_cast<double>(std::max(0L, settings.GetInt("Scroll" + suffix, 0)));
    tab.collapsed = ParseSlugs(settings.Get("Collapsed" + suffix));
    model.tabs.push_back(std::move(tab));
  }
  if (!model.tabs.empty()) model.active = std::clamp(restoredActive, 0, static_cast<int>(model.tabs.size()) - 1);
}

void WriteSession(Settings& settings, const TabModel& model, const ViewState& view) {
  settings.EraseNumbered("File");
  settings.EraseNumbered("Scroll");
  settings.EraseNumbered("Collapsed");
  settings.SetInt("Count", static_cast<long>(model.tabs.size()));
  settings.SetInt("Active", model.active);
  settings.SetInt("SidebarWidth", view.sidebarWidth);
  settings.SetInt("TocVisible", view.tocVisible ? 1 : 0);
  settings.Set("Theme", view.theme == Theme::AyuLight ? "light" : "dark");
  settings.SetInt("TextScale", SnapScale(view.textScale));
  for (size_t i = 0; i < model.tabs.size(); ++i) {
    const auto suffix = std::to_string(i);
    const auto& tab = model.tabs[i];
    settings.Set("File" + suffix, tab.path.string());
    settings.SetInt("Scroll" + suffix, std::lround(std::max(0.0, tab.scroll)));
    settings.Set("Collapsed" + suffix, JoinSlugs(tab.collapsed));
  }
}

std::optional<WindowFrame> ReadWindowFrame(const Settings& settings) {
  WindowFrame frame;
  frame.left = settings.GetInt("Left", 0);
  frame.top = settings.GetInt("Top", 0);
  frame.width = settings.GetInt("Width", 0);
  frame.height = settings.GetInt("Height", 0);
  const bool complete = settings.Has("Left") && settings.Has("Top");
  if (!complete || frame.width <= 0 || frame.height <= 0) return std::nullopt;
  return frame;
}

void WriteWindowFrame(Settings& settings, const WindowFrame& frame) {
  settings.SetInt("Left", frame.left);
  settings.SetInt("Top", frame.top);
  settings.SetInt("Width", frame.width);
  settings.SetInt("Height", frame.height);
}

std::string JoinSlugs(const std::set<std::u16string>& slugs) {
  std::string value;
  for (const auto& slug : slugs) value += ToUtf8(slug) + "\t";
  return value;
}

/*****************************************************************************
 * ParseSlugs
 *
 * A hand-edited value that is not valid UTF-8 loses that slug only.
 *
 *****************************************************************************/
std::set<std::u16string> ParseSlugs(const std::string& value) {
  std::set<std::u16string> slugs;
  size_t start = 0;
  while (start < value.size()) {
    auto end = value.find('\t', start);
    if (end == std::string::npos) end = value.size();
    const auto slug = std::string_view(value).substr(start, end - start);
    if (!slug.empty() && IsValidUtf8(slug)) slugs.insert(FromUtf8(slug));
    start = end + 1;
  }
  return slugs;
}

// ===================== Links =======================

namespace {

std::u16string AsciiLower(std::u16string_view text) {
  std::u16string result(text);
  for (auto& ch : result) {
    if (ch >= u'A' && ch <= u'Z') ch = static_cast<char16_t>(ch + 32);
  }
  return result;
}

bool HasPrefix(std::u16string_view text, std::u16string_view prefix) {
  return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

} // namespace

/*****************************************************************************
 * ClassifyLink
 *
 * WinMDV treats a colon anywhere but after a drive letter as a URL scheme.
 * The Mac has no drive letters, so a colon before the first '/' is the
 * scheme test, which also lets "notes/10:30.md" through.
 *
 *****************************************************************************/
LinkAction ClassifyLink(std::u16string_view target, const fs::path& documentPath) {
  LinkAction action;
  if (target.empty()) return action;
  if (target[0] == u'#') {
    action.kind = LinkKind::Anchor;
    action.anchor = DecodeUrl(target.substr(1));
    return action;
  }
  const auto lower = AsciiLower(target);
  const bool web = HasPrefix(lower, u"https://") || HasPrefix(lower, u"http://") || HasPrefix(lower, u"mailto:");
  if (web) {
    action.kind = LinkKind::Web;
    action.url = ToUtf8(target);
    return action;
  }
  const auto fragment = target.find(u'#');
  const auto file = DecodeUrl(target.substr(0, fragment));
  const auto colon = file.find(u':');
  const auto slash = file.find(u'/');
  if (file.empty() || (colon != std::u16string::npos && colon < slash)) return action;
  const auto path = (documentPath.parent_path() / fs::path(ToUtf8(file))).lexically_normal();
  const auto extension = AsciiLower(FromUtf8(path.extension().string()));
  if (extension == u".md" || extension == u".markdown" || extension == u".txt") {
    action.kind = LinkKind::Markdown;
    action.path = path;
    if (fragment != std::u16string_view::npos) action.fragment = std::u16string(target.substr(fragment));
  } else if (IsPictureExtension(extension)) {
    action.kind = LinkKind::Image;
    action.path = path;
  }
  return action;
}

/*****************************************************************************
 * IsPictureExtension / PictureFile
 *
 * The formats WinMDV draws inline. ImageIO reads every one of them, so
 * NSImage can show whatever passes here.
 *
 *****************************************************************************/
bool IsPictureExtension(std::u16string_view extension) {
  static const std::u16string_view kExtensions[] = {u".png", u".jpg", u".jpeg", u".jpe", u".jfif", u".gif",
    u".bmp", u".dib", u".webp", u".tif", u".tiff", u".ico"};
  const auto lower = AsciiLower(extension);
  return std::find(std::begin(kExtensions), std::end(kExtensions), lower) != std::end(kExtensions);
}

std::optional<fs::path> PictureFile(std::u16string_view target, const fs::path& documentPath) {
  const auto action = ClassifyLink(target, documentPath);
  if (action.kind != LinkKind::Image) return std::nullopt;
  std::error_code error;
  if (!fs::is_regular_file(action.path, error)) return std::nullopt;
  const auto size = fs::file_size(action.path, error);
  if (error || size == 0 || size > kMaxPictureBytes) return std::nullopt;
  return action.path;
}

long FindHeading(const Document& document, std::u16string_view slug) {
  for (size_t i = 0; i < document.headings.size(); ++i) {
    if (document.headings[i].slug == slug) return static_cast<long>(i);
  }
  return -1;
}

// ===================== Contents outline =======================

std::vector<long> OutlineParents(const Document& document, size_t limit) {
  const auto shown = std::min(document.headings.size(), limit);
  std::vector<long> parents(shown, -1);
  std::vector<size_t> stack;
  for (size_t i = 0; i < shown; ++i) {
    const auto level = document.headings[i].level;
    while (!stack.empty() && document.headings[stack.back()].level >= level) stack.pop_back();
    parents[i] = stack.empty() ? -1 : static_cast<long>(stack.back());
    stack.push_back(i);
  }
  return parents;
}

size_t HeadingAt(const Document& document, long position) {
  size_t current = 0;
  for (size_t i = 0; i < document.headings.size(); ++i) {
    if (document.headings[i].position > position) break;
    current = i;
  }
  return current;
}

// ===================== Layout =======================

/*****************************************************************************
 * LayoutTabs
 *
 * WinMDV's Paint geometry: tabs start 8 in, 2 apart, at most 190 wide, the
 * close box at most 27 wide and never more than a third of the tab.
 *
 *****************************************************************************/
std::vector<TabRects> LayoutTabs(size_t count, double clientWidth) {
  std::vector<TabRects> result;
  const auto perRow = std::min(count, kTabsPerRow);
  if (!perRow) return result;
  const double width = std::max(0.0, std::min(190.0, (clientWidth - 16) / static_cast<double>(perRow) - 2));
  const double close = std::min(27.0, width / 3);
  for (size_t i = 0; i < count; ++i) {
    const double x = 8 + static_cast<double>(i % kTabsPerRow) * (width + 2);
    const double y = static_cast<double>(i / kTabsPerRow) * kTabRowHeight;
    TabRects rects;
    rects.tab = {x, y + 3, width, kTabRowHeight - 3};
    rects.label = {x + 10, y + 3, std::max(0.0, width - close - 10), 34};
    rects.close = {x + width - close, y + 3, close, kTabRowHeight - 3};
    rects.underline = {x, y + 36, width, 2};
    result.push_back(rects);
  }
  return result;
}

double StripHeight(size_t count) {
  return kTabRowHeight * (count > kTabsPerRow ? 2 : 1);
}

const std::vector<ToolButton>& ToolButtons() {
  static const std::vector<ToolButton> buttons = {
    {ToolCommand::Open, "Open", 68}, {ToolCommand::Find, "Find", 68},
    {ToolCommand::Edit, "Edit externally", 123}, {ToolCommand::Reload, "Reload", 68},
    {ToolCommand::Print, "Print", 68},
    {ToolCommand::Contents, "Contents", 94}, {ToolCommand::Theme, "Theme", 94},
    {ToolCommand::Help, "Help", 60}, {ToolCommand::About, "About", 68}};
  return buttons;
}

std::vector<Rect> LayoutToolbar(double top) {
  std::vector<Rect> rects;
  double x = 10;
  for (const auto& button : ToolButtons()) {
    rects.push_back({x, top + 5, button.width, 30});
    x += button.width + 7;
  }
  return rects;
}

double MinimumTabWidth(double ellipsisTextWidth) {
  return ellipsisTextWidth + 10 + 27 + 4;
}

double MinimumClientWidth(size_t tabCount, double minimumTabWidth) {
  double toolbar = 10;
  for (const auto& button : ToolButtons()) toolbar += button.width + 7;
  const auto columns = static_cast<double>(std::min(tabCount, kTabsPerRow));
  const double strip = 16 + columns * (minimumTabWidth + 2);
  return std::max(toolbar + 3, strip);
}

double SidebarLimit(double clientWidth) {
  return std::max(static_cast<double>(kSidebarMinimum), clientWidth - kReaderMinimum);
}

int ClampSidebar(long width) {
  return static_cast<int>(std::clamp(width, static_cast<long>(kSidebarMinimum), static_cast<long>(kSidebarMaximum)));
}

int TextWidthTwips(double readerWidth) {
  return std::max(2400, static_cast<int>(std::max(0.0, readerWidth - 64) * 20));
}

ScaleControlRects LayoutScaleControl(double right, double top, double height) {
  ScaleControlRects rects;
  right -= 12;
  rects.percent = {right - 42, top, 42, height};
  right = rects.percent.x - 6;
  rects.larger = {right - 20, top, 20, height};
  right = rects.larger.x - 8;
  rects.track = {right - 120, top, 120, height};
  right = rects.track.x - 8;
  rects.smaller = {right - 16, top, 16, height};
  rects.area = {rects.smaller.x, top, rects.percent.x + rects.percent.width - rects.smaller.x, height};
  return rects;
}

int ScaleAtX(const Rect& track, double x) {
  const double width = std::max(1.0, track.width);
  const double offset = std::clamp(x - track.x, 0.0, width);
  return SnapScale(std::lround(kMinTextScale + offset * (kMaxTextScale - kMinTextScale) / width));
}

double ScaleX(const Rect& track, int percent) {
  return track.x + track.width * (percent - kMinTextScale) / (kMaxTextScale - kMinTextScale);
}

} // namespace macmdv::core
