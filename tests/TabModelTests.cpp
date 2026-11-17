/************************************************************************
 *
 *  MacMDV - Tab Model Unit Test
 *
 *  FILE:      tests/TabModelTests.cpp
 *
 *  PURPOSE:   The 20 tab limit and the refused-file report, tab closing
 *             and cycling, file reloading with WinMDV's stamp rules, link
 *             classification, the contents outline and the tab strip and
 *             minimum width arithmetic.
 *
 *             Run by CTest as tabmodel_tests.
 *
 *  Update:    2026.11 Created for MacMDV, port of WinMDV
 *
 ************************************************************************/

#include "core/TabModel.h"
#include "TestSupport.h"

#include <chrono>
#include <fstream>
#include <iostream>

using namespace macmdv::core;
using macmdv::test::Check;

namespace fs = std::filesystem;

namespace {

void Write(const fs::path& path, const std::string& text) {
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  output << text;
}

/*****************************************************************************
 * TestLimit
 *
 * The 21st file is refused and reported, never silently dropped, and a
 * file already open is selected rather than refused.
 *
 *****************************************************************************/
void TestLimit() {
  const macmdv::test::ScratchDir scratch("macmdv-tabs");
  TabModel model;
  for (int i = 0; i < 25; ++i) Write(scratch.Path() / ("f" + std::to_string(i) + ".md"), "# F\n");
  for (int i = 0; i < 20; ++i) {
    Check(model.Add(scratch.Path() / ("f" + std::to_string(i) + ".md")) == AddOutcome::Added, "Added below the limit");
  }
  Check(model.tabs.size() == kMaxTabs && model.active == 19, "Twenty tabs, the last active");
  Check(model.Rows() == 2, "Two rows past ten");
  Check(model.Add(scratch.Path() / "f20.md") == AddOutcome::Refused, "21st refused");
  Check(model.Add(scratch.Path() / "f20.md") == AddOutcome::Refused && model.refused.size() == 1, "Refused once only");
  for (int i = 21; i < 25; ++i) model.Add(scratch.Path() / ("f" + std::to_string(i) + ".md"));
  Check(model.Add(scratch.Path() / "." / "f3.md") == AddOutcome::Selected && model.active == 3, "Open file reselected");
  Check(model.Add(scratch.Path() / "nothing.md") == AddOutcome::NotFound, "Missing file");
  Check(model.Add(scratch.Path()) == AddOutcome::NotFound, "Folder is not a file");
  const auto refused = model.TakeRefused();
  Check(refused.size() == 5 && model.refused.empty(), "Refused batch taken");
  const auto message = RefusedMessage(refused);
  Check(message.rfind("MacMDV can keep up to 20 files open. Close a tab, then open again:\n\nf20.md\n", 0) == 0,
    "Warning text");
  Check(RefusedStatus(5) == "5 file(s) not opened: tab limit reached", "Status text");
  std::vector<fs::path> many(13, fs::path("/x/a.md"));
  Check(RefusedMessage(many).find("... and 3 more\n") != std::string::npos, "Long lists summarised");

  fs::create_hard_link(scratch.Path() / "f0.md", scratch.Path() / "link.md");
  Check(model.Add(scratch.Path() / "link.md") == AddOutcome::Selected && model.active == 0, "Same file by another name");
}

void TestCloseAndCycle() {
  const macmdv::test::ScratchDir scratch("macmdv-close");
  TabModel model;
  Check(model.Neighbour(1) == -1 && !model.Current(), "Empty model");
  for (int i = 0; i < 4; ++i) {
    Write(scratch.Path() / ("c" + std::to_string(i) + ".md"), "x");
    model.Add(scratch.Path() / ("c" + std::to_string(i) + ".md"));
  }
  model.Select(2);
  const auto activePath = model.Current()->path;
  model.Close(0);
  Check(model.active == 1 && model.Current()->path == activePath, "Closing to the left keeps the active file");
  model.Close(1);
  Check(model.active == 1 && model.tabs.size() == 2, "Closing the active tab selects its neighbour");
  model.Close(1);
  Check(model.active == 0, "Closing the last tab moves left");
  model.Close(7);
  Check(model.tabs.size() == 1, "Out of range close ignored");
  model.Close(0);
  Check(model.active == -1 && model.tabs.empty(), "All closed");
  for (int i = 0; i < 3; ++i) model.Add(scratch.Path() / ("c" + std::to_string(i) + ".md"));
  model.Select(0);
  Check(model.Neighbour(1) == 1 && model.Neighbour(-1) == 2, "Cycling wraps");
  model.Select(99);
  Check(model.active == 2, "Selection clamped");
}

/*****************************************************************************
 * TestRefresh
 *
 * Reading, re-rendering and the last good copy, as WinMDV's LoadCurrent.
 *
 *****************************************************************************/
void TestRefresh() {
  const macmdv::test::ScratchDir scratch("macmdv-refresh");
  const auto file = scratch.Path() / "doc.md";
  Write(file, "# One\n\ntext\n");
  Tab tab;
  tab.path = file;
  RenderOptions options;
  Refresh(tab, false, options);
  Check(tab.loaded && tab.document.headings.size() == 1 && tab.encoding == Encoding::Utf8, "First load");
  Check(!HasChanged(tab), "Unchanged after load");
  const auto rendered = tab.document.rtf;
  options.widthTwips = 9000;
  Refresh(tab, false, options);
  Check(tab.document.rtf == rendered, "Width change without tables keeps the render");
  options.theme = Theme::AyuLight;
  Refresh(tab, false, options);
  Check(tab.document.rtf.find("\\red250\\green250\\blue250") != std::string::npos, "Theme change re-renders");

  Write(file, "# One\n\n## Two\n\n| a |\n|---|\n| b |\n");
  // Some file systems keep whole seconds; make sure the stamp moves.
  fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(2));
  Check(HasChanged(tab), "Change on disk noticed");
  Refresh(tab, false, options);
  Check(tab.document.headings.size() == 2 && tab.document.hasTables, "Changed file read again");
  options.widthTwips = 15000;
  Refresh(tab, false, options);
  Check(tab.document.rtf.find("\\cellx14900") != std::string::npos, "Width change with a table re-renders");

  Write(file, "# \xe4\xb8\xad\xe6\x96");
  fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(4));
  bool failed = false;
  try { Refresh(tab, false, options); } catch (const std::exception&) { failed = true; }
  Check(failed && tab.document.headings.size() == 2, "Partial write keeps the last good copy");

  fs::remove(file);
  failed = false;
  try { Refresh(tab, true, options); } catch (const std::exception&) { failed = true; }
  Check(failed && tab.loaded, "Deleted file reported, document kept");
  Check(!HasChanged(tab), "A missing file is not a change");

  // A file that cannot be read on first load is retried only after it changes.
  Tab locked;
  locked.path = scratch.Path() / "legacy.md";
  Write(locked.path, "caf\xe9");
  Refresh(locked, false, options);
  Check(locked.encoding == Encoding::Legacy, "Legacy file on first load");
  Tab broken;
  broken.path = scratch.Path() / "broken.md";
  broken.encoding = Encoding::Utf8;
  Write(broken.path, "ok \xe4\xb8");
  failed = false;
  try { Refresh(broken, false, options); } catch (const std::exception&) { failed = true; }
  Check(failed && !broken.loaded && !HasChanged(broken), "Failed first load stamped, not retried until it changes");

  // Local pictures beside the document are drawn; missing, empty, remote
  // and non-picture files stay links.
  fs::create_directories(scratch.Path() / "img");
  Write(scratch.Path() / "img" / "a b.png", "png");
  Write(scratch.Path() / "img" / "empty.png", "");
  Write(scratch.Path() / "notes.txt", "text");
  Tab pictured;
  pictured.path = scratch.Path() / "pictures.md";
  Write(pictured.path, "![a](img/a%20b.png) ![m](img/missing.png) ![e](img/empty.png) "
    "![w](https://example.com/w.png) ![t](notes.txt)\n");
  Refresh(pictured, false, RenderOptions{});
  Check(pictured.document.pictures.size() == 1 && pictured.document.pictures[0].target == u"img/a%20b.png",
    "Only the local picture is drawn");
  Check(PictureFile(u"img/a%20b.png", pictured.path) == scratch.Path() / "img" / "a b.png", "Picture file resolved");
}

void TestLinks() {
  const fs::path document = "/Users/me/docs/guide.md";
  auto action = ClassifyLink(u"#Install%20Steps", document);
  Check(action.kind == LinkKind::Anchor && action.anchor == u"Install Steps", "Anchor decoded");
  action = ClassifyLink(u"HTTPS://Example.com/x", document);
  Check(action.kind == LinkKind::Web && action.url == "HTTPS://Example.com/x", "Web link, any case");
  Check(ClassifyLink(u"mailto:me@example.com", document).kind == LinkKind::Web, "Mail link");
  action = ClassifyLink(u"../notes/My%20File.MD#part-2", document);
  Check(action.kind == LinkKind::Markdown && action.path == "/Users/me/notes/My File.MD" && action.fragment == u"#part-2",
    "Relative Markdown with fragment");
  Check(ClassifyLink(u"read.txt", document).kind == LinkKind::Markdown, "Text file opens in a tab");
  action = ClassifyLink(u"img/shot.PNG", document);
  Check(action.kind == LinkKind::Image && action.path == "/Users/me/docs/img/shot.PNG", "Picture");
  Check(ClassifyLink(u"scan.TIFF", document).kind == LinkKind::Image &&
    ClassifyLink(u"old.bmp", document).kind == LinkKind::Image, "Every inline picture format opens as a picture");
  Check(ClassifyLink(u"/abs/other.md", document).path == "/abs/other.md", "Absolute path");
  Check(ClassifyLink(u"times/10:30.md", document).kind == LinkKind::Markdown, "Colon after a slash is a name");
  Check(ClassifyLink(u"file:///etc/passwd.md", document).kind == LinkKind::Ignore, "file: scheme ignored");
  Check(ClassifyLink(u"javascript:alert(1)", document).kind == LinkKind::Ignore, "Scripts ignored");
  Check(ClassifyLink(u"tool.app", document).kind == LinkKind::Ignore, "Applications ignored");
  Check(ClassifyLink(u"run.sh", document).kind == LinkKind::Ignore, "Scripts ignored by extension");
  Check(ClassifyLink(u"", document).kind == LinkKind::Ignore, "Empty link");

  const auto rendered = RenderMarkdown("# A\n## B\n#### C\n## D\n# E\n");
  Check(FindHeading(rendered, u"c") == 2 && FindHeading(rendered, u"zz") == -1, "Find heading by slug");
  const auto parents = OutlineParents(rendered);
  Check(parents == std::vector<long>{-1, 0, 1, 0, -1}, "Outline nesting, skipped level nests one deeper");
  Check(OutlineParents(rendered, 2).size() == 2, "Outline capped");
  Check(HeadingAt(rendered, 0) == 0 && HeadingAt(rendered, rendered.headings[3].position) == 3 &&
    HeadingAt(rendered, rendered.headings[3].position - 1) == 2, "Heading at a position");
}

/*****************************************************************************
 * TestLayout
 *
 * WinMDV's geometry: tabs 190 at most, ten to a row, a second row past ten,
 * and a minimum width that keeps the toolbar and five characters per tab.
 *
 *****************************************************************************/
void TestLayout() {
  Check(LayoutTabs(0, 900).empty(), "No tabs");
  auto tabs = LayoutTabs(3, 1200);
  Check(tabs[0].tab.x == 8 && tabs[0].tab.width == 190 && tabs[1].tab.x == 200, "Wide window caps tab width");
  Check(tabs[0].close.width == 27 && tabs[0].close.x == 8 + 190 - 27, "Close box");
  tabs = LayoutTabs(14, 1016);
  Check(tabs.size() == 14 && tabs[0].tab.width == 98, "Ten per row share the width");
  Check(tabs[10].tab.x == 8 && tabs[10].tab.y == kTabRowHeight + 3, "Eleventh tab starts the second row");
  Check(tabs[9].tab.x + tabs[9].tab.width <= 1016 - 8, "Row fits the window");
  Check(StripHeight(10) == 38 && StripHeight(11) == 76, "Strip height");
  Check(tabs[0].tab.Contains(10, 10) && !tabs[0].tab.Contains(10, 1), "Hit test");

  const auto buttons = LayoutToolbar(38);
  Check(buttons.size() == 9 && buttons[0].x == 10 && buttons[0].y == 43 && buttons[2].width == 123, "Toolbar");
  const double toolbar = buttons.back().x + buttons.back().width;
  const double minimumTab = MinimumTabWidth(50);
  Check(minimumTab == 91, "Minimum tab width");
  Check(MinimumClientWidth(0, minimumTab) >= toolbar && MinimumClientWidth(0, minimumTab) == 10 + 711 + 63 + 3,
    "Toolbar sets the minimum with few tabs");
  Check(MinimumClientWidth(20, minimumTab) == 16 + 10 * 93, "Ten tabs set the minimum");
  const auto narrow = LayoutTabs(10, MinimumClientWidth(10, minimumTab));
  Check(narrow[0].label.width >= 50, "Five characters fit at the minimum width");
  Check(SidebarLimit(700) == 380 && SidebarLimit(400) == 180, "Reader keeps 320 points");
  Check(ClampSidebar(10) == 180 && ClampSidebar(9999) == 600 && ClampSidebar(300) == 300, "Sidebar clamp");
  Check(TextWidthTwips(664) == 12000 && TextWidthTwips(10) == 2400, "Text width");

  const auto scale = LayoutScaleControl(1000, 700, 25);
  Check(scale.percent.x == 1000 - 12 - 42 && scale.track.width == 120 &&
    scale.track.x == scale.larger.x - 8 - 120 && scale.smaller.x == scale.track.x - 8 - 16, "Text size control");
  Check(scale.area.x == scale.smaller.x && scale.area.x + scale.area.width == 988, "Text size control area");
  Check(ScaleAtX(scale.track, scale.track.x - 50) == 50 && ScaleAtX(scale.track, scale.track.x + 999) == 250,
    "Track ends clamp");
  Check(ScaleAtX(scale.track, ScaleX(scale.track, 100)) == 100 && ScaleAtX(scale.track, ScaleX(scale.track, 170) + 2) == 170,
    "Track position round trip");
  Check(SnapScale(104) == 100 && SnapScale(105) == 110 && SnapScale(0) == 50, "Text size snapping");
}

} // namespace

int main() {
  try {
    TestLimit();
    TestCloseAndCycle();
    TestRefresh();
    TestLinks();
    TestLayout();
    std::cout << "PASS: tab limit, closing, reloading, links, outline and layout\n";
  } catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << "\n";
    return 1;
  }
  return 0;
}
