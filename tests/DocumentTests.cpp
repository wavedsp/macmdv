/************************************************************************
 *
 *  MacMDV - Renderer Unit Test
 *
 *  FILE:      tests/DocumentTests.cpp
 *
 *  PURPOSE:   Port of WinMDV test/document_test.cpp plus the portable
 *             text conversions that replace the Win32 ones. Each rendered
 *             document is read back through RtfText (see TestSupport.h),
 *             so a test passes only if the RTF is well formed and the text
 *             it yields is the text the renderer predicted.
 *
 *             Run by CTest as document_tests.
 *
 *  Update:    2026.11 Created for MacMDV, port of WinMDV
 *
 ************************************************************************/

#include "core/MdDocument.h"
#include "TestSupport.h"

#include <fstream>
#include <iostream>

using namespace macmdv::core;
using macmdv::test::Check;
using macmdv::test::RtfText;

namespace {

bool StartsWith(const std::string& text, const std::string& prefix) {
  return text.compare(0, prefix.size(), prefix) == 0;
}

bool Throws(void (*operation)()) {
  try {
    operation();
  } catch (const std::exception&) {
    return true;
  }
  return false;
}

// The text read back from the RTF must equal the predicted text exactly;
// every position check below relies on it.
std::u16string NativeText(const Document& document) {
  const auto text = RtfText(document.rtf);
  Check(text == document.text, "Predicted text differs from the RTF's text");
  return text;
}

/*****************************************************************************
 * TestRendering
 *
 * WinMDV's RichEdit checks, against RtfText.
 *
 *****************************************************************************/
void TestRendering() {
  const auto document = RenderMarkdown(
    "# Hello **reader** &amp; `code`\n\n"
    "A [link](https://example.com/a?x=1&amp;y=2) and ~~deleted~~ text.\n\n"
    "| Name | Value |\n| --- | ---: |\n| alpha | **42** |\n\n"
    "## After table\n\n"
    "```cpp\nstd::string value = \"{\\\\}\";\n```\n\n"
    "- [x] Done\n- [ ] Next\n\n"
    "## After table\n\n"
    "### \xe4\xb8\xad\xe6\x96\x87 \xf0\x9f\x98\x80\n");
  const auto native = NativeText(document);
  Check(document.headings.size() == 4, "Heading count");
  Check(document.headings[0].title == u"Hello reader & code", "Inline heading formatting");
  Check(document.headings[1].slug == u"after-table", "Heading slug");
  Check(document.headings[2].slug == u"after-table-1", "Duplicate heading slug");
  Check(document.links.size() == 1, "Link count");
  Check(document.links[0].target == u"https://example.com/a?x=1&y=2", "Link entity decoding");
  Check(document.hasTables, "Table detected");
  Check(native.find(u"alpha") != std::u16string::npos, "Table content");
  Check(native.find(u"After table") != std::u16string::npos, "Content after table");
  Check(native.find(u"std::string value = \"{\\\\}\";") != std::u16string::npos, "Literal code and RTF escaping");
  Check(native.find(u"\u4e2d\u6587 \xd83d\xde00") != std::u16string::npos, "CJK and surrogate pairs");
  Check(native.find(u"\u2611\tDone") != std::u16string::npos && native.find(u"\u2610\tNext") != std::u16string::npos,
    "Task list markers");
  Check(document.rtf.find("\\u55357?\\u56832?") != std::string::npos, "Surrogates written as unsigned \\u");
  Check(document.rtf.find("\\cbpat5\\cb5") != std::string::npos, "Code block fill readable by Cocoa");
  Check(document.rtf.find("\\highlight5\\cb5") != std::string::npos, "Inline code fill readable by Cocoa");
  Check(document.rtf.find("\\trowd") != std::string::npos && document.rtf.find("\\cellx11900") != std::string::npos,
    "Table row spans the text width");

  // Every heading and link must land exactly where the reader puts it, even
  // after tables, inside list items and in nested links.
  const auto placed = RenderMarkdown(
    "Intro\n\n| A | B |\n| --- | --- |\n| 1 | 2 |\n| 3 | [cell](c.md) |\n\n"
    "## After\n\n- ## Listed\n\n[![pic](p.png)](d.md) and [last](e.md)\n");
  const auto placedText = NativeText(placed);
  for (const auto& heading : placed.headings) {
    Check(placedText.compare(static_cast<size_t>(heading.sourcePosition), heading.title.size(), heading.title) == 0,
      "Predicted heading position");
  }
  Check(placed.links.size() == 4, "Nested link count");
  for (const auto& link : placed.links) {
    Check(placedText.compare(static_cast<size_t>(link.sourceStart), link.label.size(), link.label) == 0,
      "Predicted link position");
  }
  Check(placed.links[2].label == u"[Image: pic]" && placed.links[2].target == u"p.png" &&
    placed.links[1].target == u"d.md" && placed.links[1].label == placed.links[2].label, "Image shown as a link");

  const auto anchors = RenderMarkdown("# A\n# A-1\n# A\n# A\n");
  Check(anchors.headings[0].slug == u"a" && anchors.headings[1].slug == u"a-1" &&
    anchors.headings[2].slug == u"a-2" && anchors.headings[3].slug == u"a-3", "Unique slugs after a collision");
  Check(!anchors.hasTables, "No table detected");

  const auto light = RenderMarkdown("# Light\n", 12000, Theme::AyuLight);
  Check(light.rtf.find("\\red250\\green250\\blue250") != std::string::npos, "Ayu Light page colour");
  Check(NativeText(light).find(u"Light") != std::u16string::npos, "Ayu Light renders");
  const auto dark = RenderMarkdown("# Dark\n");
  Check(dark.rtf.find("\\red10\\green14\\blue20") != std::string::npos, "Ayu Dark page colour");

  const auto hostile = RenderMarkdown("# {\\rtf1 injected}\n\n<script>alert(1)</script>\n");
  const auto literal = NativeText(hostile);
  Check(literal.find(u"{\\rtf1 injected}") != std::u16string::npos, "RTF control injection escaped");
  Check(literal.find(u"<script>") != std::u16string::npos, "HTML is displayed, never executed");

  const auto entities = RenderMarkdown("&#x1F600; &copy; &#x110000;\n");
  const auto decoded = NativeText(entities);
  Check(decoded.find(u"\xd83d\xde00") != std::u16string::npos, "Numeric entity");
  Check(decoded.find(u"\u00a9") != std::u16string::npos, "Named entity");
  Check(entities.text.find(u"\ufffd") != std::u16string::npos, "Invalid entity");

  const auto breaks = RenderMarkdown("one  \ntwo\nthree\n");
  Check(NativeText(breaks) == u"one\u2028two three\n", "Hard break is a line separator, soft break a space");

  const auto quote = RenderMarkdown("> quoted\n>\n> 1. first\n");
  Check(quote.rtf.find("\\brdrl") != std::string::npos && NativeText(quote).find(u"1.\tfirst") != std::u16string::npos,
    "Quote bar and ordered list");
}

/*****************************************************************************
 * TestOptions
 *
 * Zoom scales sizes and spacing; font names cannot escape the font table.
 *
 *****************************************************************************/
void TestOptions() {
  RenderOptions options;
  options.zoomPercent = 200;
  options.bodyFont = "Evil;}{\\rtf1";
  const auto zoomed = RenderMarkdown("# Big\n\nbody\n", options);
  Check(zoomed.rtf.find("\\fs88") != std::string::npos, "H1 size doubled");
  Check(zoomed.rtf.find("\\f0\\fs48\\cf1\\sa300\\sl680") != std::string::npos, "Body size and spacing doubled");
  Check(zoomed.rtf.find("Evilrtf1;") != std::string::npos, "Font name sanitised");
  NativeText(zoomed);
  options.zoomPercent = 10;
  Check(RenderMarkdown("x\n", options).rtf.find("\\fs12") != std::string::npos, "Zoom clamped to 50%");
  Check(RenderMarkdown("x\n", 100).rtf.find("\\paperw2400") != std::string::npos, "Narrow width clamped");
  Check(RenderMarkdown("x\n", 99999).rtf.find("\\paperw30000") != std::string::npos, "Wide width clamped");
}

/*****************************************************************************
 * TestLocate
 *
 * A reader that holds a slightly different text than predicted (one extra
 * character per table cell, say) must still find every heading and link.
 *
 *****************************************************************************/
void TestLocate() {
  auto document = RenderMarkdown("# One\n\n| a | b |\n|---|---|\n| c | d |\n\n## Two [go](x.md)\n\n### Gone\n");
  auto shifted = document.text;
  const auto table = shifted.find(u"a\n");
  shifted.insert(table, u"\t\t\t");
  const auto gone = shifted.find(u"Gone");
  shifted.replace(gone, 4, u"G0ne");
  LocatePositions(document, shifted);
  Check(shifted.compare(static_cast<size_t>(document.headings[0].position), 3, u"One") == 0, "First heading kept");
  Check(shifted.compare(static_cast<size_t>(document.headings[1].position), 3, u"Two") == 0, "Drift found");
  Check(document.headings[2].position == document.headings[2].sourcePosition + 3, "Missing title uses the drift");
  Check(shifted.compare(static_cast<size_t>(document.links[0].start), 2, u"go") == 0, "Link found after drift");
  Check(document.links[0].end == document.links[0].start + 2, "Link end");
  LocatePositions(document, u"nothing here");
  Check(document.links[0].start == -1 && document.links[0].end == -1, "Lost link never matches a click");
}

/*****************************************************************************
 * TestConversions
 *
 * The strict UTF-8 rules that MB_ERR_INVALID_CHARS gave WinMDV.
 *
 *****************************************************************************/
void TestConversions() {
  Check(ToUtf8(FromUtf8("Hello \xe4\xb8\xad\xe6\x96\x87")) == "Hello \xe4\xb8\xad\xe6\x96\x87", "UTF-8 round trip");
  Check(FromUtf8("\xf0\x9f\x98\x80") == u"\xd83d\xde00", "Four byte sequence to a surrogate pair");
  Check(ToUtf8(u"\xd83d\xde00") == "\xf0\x9f\x98\x80", "Surrogate pair to four bytes");
  Check(FromUtf8("\xf4\x8f\xbf\xbf") == u"\xdbff\xdfff", "U+10FFFF accepted");
  Check(FromUtf8("\xef\xbf\xbf\xc2\x80\x7f") == u"\uffff\u0080\u007f", "Range edges accepted");
  Check(FromUtf8("").empty() && ToUtf8(u"").empty(), "Empty text");
  Check(Throws([] { FromUtf8("\xc0\xaf"); }), "Overlong two byte form rejected");
  Check(Throws([] { FromUtf8("\xe0\x80\xaf"); }), "Overlong three byte form rejected");
  Check(Throws([] { FromUtf8("\xf0\x80\x80\xaf"); }), "Overlong four byte form rejected");
  Check(Throws([] { FromUtf8("\xed\xa0\x80"); }), "Encoded surrogate rejected");
  Check(Throws([] { FromUtf8("\xf4\x90\x80\x80"); }), "Above U+10FFFF rejected");
  Check(Throws([] { FromUtf8("\x80"); }), "Stray continuation byte rejected");
  Check(Throws([] { FromUtf8("\xe4\xb8"); }), "Truncated sequence rejected");
  Check(Throws([] { FromUtf8("\xe4\x41\x41"); }), "Missing continuation byte rejected");
  Check(Throws([] { FromUtf8("\xff"); }), "Invalid lead byte rejected");
  Check(Throws([] { ToUtf8(u"a\xd800"); }), "Lone high surrogate rejected");
  Check(Throws([] { ToUtf8(u"\xdc00z"); }), "Lone low surrogate rejected");
  Check(IsValidUtf8("plain \xc3\xa9") && !IsValidUtf8("caf\xe9"), "Validation");

  Check(DecodeWindows1252("caf\xe9") == u"caf\u00e9", "Latin-1 range");
  Check(DecodeWindows1252("\x80\x85\x8a\x91\x92\x93\x94\x96\x97\x99\x9f") ==
    u"\u20ac\u2026\u0160\u2018\u2019\u201c\u201d\u2013\u2014\u2122\u0178", "Windows-1252 specials");
  Check(DecodeWindows1252("\x81\x8d\x8f\x90\x9d") == u"\u0081\u008d\u008f\u0090\u009d", "Unassigned bytes kept as C1");
  std::string all;
  for (int i = 0; i < 256; ++i) all += static_cast<char>(i);
  Check(DecodeWindows1252(all).size() == 256, "Every byte decodes to one unit");
}

/*****************************************************************************
 * TestFiles
 *
 * ReadMarkdown's encoding and size rules on real files.
 *
 *****************************************************************************/
void TestFiles() {
  const macmdv::test::ScratchDir scratch("macmdv-document");
  const auto temporary = scratch.Path() / "encoding.md";
  const auto write = [&](const std::string& bytes) {
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  };
  const auto read = [&](Encoding encoding = Encoding::Unknown) { return ReadMarkdown(temporary, encoding); };
  write("\xef\xbb\xbf# UTF-8\n");
  Check(read() == "# UTF-8\n", "UTF-8 BOM");
  write("# UTF-8\n");
  auto encoding = Encoding::Unknown;
  Check(ReadMarkdown(temporary, encoding) == "# UTF-8\n" && encoding == Encoding::Utf8, "UTF-8 without BOM");
  write(std::string("\xff\xfe#\0 \0", 6) + "\x2d\x4e");
  Check(read() == "# \xe4\xb8\xad", "UTF-16 little endian");
  write(std::string("\xfe\xff\0#\0 ", 6) + "\x4e\x2d");
  encoding = Encoding::Unknown;
  Check(ReadMarkdown(temporary, encoding) == "# \xe4\xb8\xad" && encoding == Encoding::Utf16, "UTF-16 big endian");
  write(std::string("\xff\xfe#\0 ", 5));
  bool rejected = false;
  try { read(); } catch (const std::exception&) { rejected = true; }
  Check(rejected, "Odd sized UTF-16 rejected");
  write(std::string("\xff\xfe\x3d\xd8", 4));
  rejected = false;
  try { read(); } catch (const std::exception&) { rejected = true; }
  Check(rejected, "UTF-16 with a lone surrogate rejected");
  write("# caf\xe9\n");
  encoding = Encoding::Unknown;
  const auto legacy = ReadMarkdown(temporary, encoding);
  Check(StartsWith(legacy, "# caf") && encoding == Encoding::Legacy, "Legacy fallback opens the file");
  Check(legacy == "# caf\xc3\xa9\n", "Windows-1252 fallback");
  write("# caf\xe9");
  Check(StartsWith(read(), "# caf"), "Legacy file ending in a UTF-8 lead byte opens on first load");
  write("# \xe4\xb8\xad\xe6\x96");
  rejected = false;
  try { read(Encoding::Utf8); } catch (const std::exception&) { rejected = true; }
  Check(rejected, "UTF-8 file cut off mid-character is a partial write, not legacy text");
  write("");
  Check(read().empty(), "Empty file");
  write("x");
  std::filesystem::resize_file(temporary, kMaxFileBytes + 1);
  rejected = false;
  try { read(); } catch (const std::exception& error) { rejected = std::string(error.what()).find("64 MB") != std::string::npos; }
  Check(rejected, "Files over 64 MB refused");
  rejected = false;
  try { ReadMarkdown(scratch.Path() / "missing.md", encoding); } catch (const std::exception&) { rejected = true; }
  Check(rejected, "Missing file reported");
}

void TestUrlsAndSlugs() {
  Check(DecodeUrl(u"my%20notes%2Ecaf%C3%A9.md") == u"my notes.caf\u00e9.md", "URL escapes");
  Check(DecodeUrl(u"100%.md") == u"100%.md", "Incomplete escape kept");
  Check(DecodeUrl(u"bad%FF.md") == u"bad%FF.md", "Invalid UTF-8 escape kept");
  Check(DecodeUrl(u"plain") == u"plain", "Nothing to decode");
  Check(Slug(u"Hello, World! (v2.0)") == u"hello-world-v20", "ASCII punctuation dropped");
  Check(Slug(u"snake_case - dash") == u"snake_case---dash", "Dash and underscore kept");
  Check(Slug(u"\u00c9t\u00e9 \u00bfqu\u00e9?") == u"\u00e9t\u00e9-qu\u00e9", "Latin-1 lowered, inverted question dropped");
  Check(Slug(u"\u0394\u0436 \u4e2d\u6587\u3002") == u"\u03b4\u0436-\u4e2d\u6587", "Greek, Cyrillic, CJK");
  Check(Slug(u"\u201cQuoted\u201d \u2014 x") == u"quoted--x", "Typographic punctuation dropped");
}

// Does the RTF put `text` in a group coloured with table entry `color`?
bool Coloured(const Document& document, int color, const std::string& text) {
  return document.rtf.find("{\\cf" + std::to_string(color) + " " + text + "}") != std::string::npos;
}

/*****************************************************************************
 * TestFeatures
 *
 * Front matter, emoji shortcodes, code colouring and pictures, each read
 * back through RtfText so the predicted text and positions still hold.
 *
 *****************************************************************************/
void TestFeatures() {
  const auto front = RenderMarkdown("---\r\ntitle: Notes\r\ntags: [a]\r\n...\r\n# Body\r\n");
  Check(front.headings.size() == 1 && front.headings[0].title == u"Body", "Front matter is not a heading");
  Check(NativeText(front).find(u"title: Notes\u2028tags: [a]\u2028") == 0, "Front matter text");
  Check(Coloured(front, 20, "title"), "Front matter keys coloured");
  std::string_view yaml;
  Check(FrontMatter("---\nno end\n", yaml) == 0 && FrontMatter("text\n---\n", yaml) == 0, "Not front matter");

  const auto emoji = RenderMarkdown("Ship :rocket: at 10:30:00 a:b:smile: `:smile:` :nope:\n\n# Go :tada:\n");
  Check(NativeText(emoji).find(u"Ship \xd83d\xde80 at 10:30:00 a:b\xd83d\xde04 :smile: :nope:") == 0,
    "Emoji shortcodes outside code");
  Check(emoji.headings[0].title == u"Go \xd83c\xdf89", "Emoji in a heading");

  const auto code = RenderMarkdown("```cpp\nint x = 42; // note\n\nreturn \"s\";\n```\n\n"
    "```diff\n+added\n-removed\n```\n\n```unknown\nint plain\n```\n");
  Check(NativeText(code).find(u"int x = 42; // note\u2028\u2028return \"s\";") != std::u16string::npos,
    "Code keeps its blank line");
  Check(Coloured(code, 15, "int") && Coloured(code, 18, "42") && Coloured(code, 17, "// note") &&
    Coloured(code, 16, "\"s\""), "Keyword, number, comment and string");
  Check(code.rtf.find("{\\cf11 -removed") != std::string::npos, "Removed diff line");
  Check(code.rtf.find("int plain") != std::string::npos && !Coloured(code, 15, "int plain"),
    "Unknown language stays plain");

  RenderOptions options;
  options.pictures = [](const std::u16string& target) { return target == u"p.png"; };
  auto pictures = RenderMarkdown("Look ![alt *x* ![in](i.png)](p.png) and ![gone](q.png)\n\n"
    "| A |\n| - |\n| ![t](p.png) |\n", options);
  const auto native = NativeText(pictures);
  Check(pictures.pictures.size() == 2, "Picture count");
  const auto& first = pictures.pictures[0];
  Check(first.target == u"p.png" && first.columns == 0, "Picture target");
  Check(native[static_cast<size_t>(first.sourcePosition)] == 0xfffc, "Picture placeholder");
  Check(native.find(u"Look \ufffc and [Image: gone]") == 0, "Alt text hidden, fallback link");
  Check(pictures.links[0].target == u"p.png" && pictures.links[0].label == u"\ufffc", "Picture is a link");
  Check(pictures.pictures[1].columns == 1, "Picture in a table");
  auto moved = native;
  moved.insert(0, u"xx");
  LocatePositions(pictures, moved);
  Check(pictures.pictures[0].position == first.sourcePosition + 2 &&
    pictures.pictures[1].position == pictures.pictures[1].sourcePosition + 2, "Pictures located");
  LocatePositions(pictures, u"none");
  Check(pictures.pictures[0].position == -1, "Lost picture");

  // A place in the reader leads back to its line in the file, front matter
  // and code blocks included, for Edit Externally.
  const std::string mapped = "---\ntitle: x\n---\n# Top\r\n\r\nFirst para\n\n```\ncode line\n```\n\n## \xe4\xb8\xad end\n";
  auto map = RenderMarkdown(mapped);
  const auto placeOf = [&](std::u16string_view text) {
    const auto at = map.text.find(text);
    Check(at != std::u16string::npos, "Mapped text present");
    return LocateSource(mapped, SourceOffset(map, mapped, static_cast<long>(at)));
  };
  Check(placeOf(u"title").line == 2 && placeOf(u"Top").line == 4 && placeOf(u"First").line == 6 &&
    placeOf(u"code line").line == 9 && placeOf(u"\u4e2d end").line == 12, "Reader position to source line");
  Check(placeOf(u"para").column == 7 && placeOf(u"end").column == 6, "Reader position to source column");
  const auto place = LocateSource("a\r\nb\n\xe4\xb8\xad\xf0\x9f\x98\x80x", 12);
  Check(place.line == 3 && place.column == 4 && place.offset == 8, "Source place counts line ends and UTF-16 units");
  // The reader's own text can differ from the prediction; headings carry
  // the difference back.
  auto shifted = map.text;
  shifted.insert(0, u"xxx");
  LocatePositions(map, shifted);
  const long top = static_cast<long>(shifted.find(u"First"));
  Check(PredictedPosition(map, top) == static_cast<long>(map.text.find(u"First")), "Native to predicted position");
}

} // namespace

int main() {
  try {
    TestRendering();
    TestOptions();
    TestLocate();
    TestConversions();
    TestFiles();
    TestUrlsAndSlugs();
    TestFeatures();
    std::cout << "PASS: RTF rendering, Markdown formatting, headings, links, Unicode, encodings, escaping, "
      "front matter, emoji, code colouring and pictures\n";
  } catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << "\n";
    return 1;
  }
  return 0;
}
