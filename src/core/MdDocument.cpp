/************************************************************************
 *
 *  MacMDV - Markdown Renderer
 *
 *  FILE:      core/MdDocument.cpp
 *
 *  PURPOSE:   Reads a Markdown file and renders it to RTF with MD4C.
 *             Port of WinMDV src/document.cpp with the Win32 text
 *             conversions (MultiByteToWideChar and friends) replaced by
 *             portable code that keeps their throw-on-invalid behaviour.
 *
 *             MD4C is a streaming parser: it calls back on every block and
 *             span as it walks the text, and the Renderer below writes RTF
 *             directly from those callbacks. There is no intermediate HTML
 *             or DOM, which is most of why a large file opens quickly.
 *
 *             Raw HTML is switched off in the parser, so <script> and the
 *             like are shown as text, never interpreted.
 *
 *             The RTF is aimed at Cocoa's reader rather than RichEdit:
 *             character backgrounds are written as \cb as well as
 *             \highlight, \u values are unsigned as Cocoa writes them, and
 *             the predicted plain text follows Cocoa's layout of a table
 *             (one paragraph per cell, nothing extra per row).
 *
 *  Update:    2026.11 Created for MacMDV, port of WinMDV
 *
 ************************************************************************/

#include "core/MdDocument.h"

#include "core/Emoji.h"
#include "core/Highlight.h"
#include <md4c.h>
extern "C" {
#include <entity.h>
}
#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <stdexcept>

namespace macmdv::core {

// ===================== Palettes =======================

namespace {

constexpr Palette kAyuDark{Theme::AyuDark, "Ayu Dark", true,
  0x0a0e14, 0x070a0e, 0x131721, 0xb3b1ad, 0x626a73, 0x39bae6, 0xff8f40};
constexpr Palette kAyuLight{Theme::AyuLight, "Ayu Light", false,
  0xfafafa, 0xf5f5f5, 0xe7e8e9, 0x575f66, 0x868c91, 0x399ee6, 0xfa8d3e};

} // namespace

/*****************************************************************************
 * PaletteFor
 *
 * MarkText's Ayu chrome colours, exactly as WinMDV's AyuDark and AyuLight.
 *
 *****************************************************************************/
const Palette& PaletteFor(Theme theme) {
  return theme == Theme::AyuLight ? kAyuLight : kAyuDark;
}

// ===================== Text encoding =======================

namespace {

/*****************************************************************************
 * DecodeUtf8
 *
 * Decodes one code point starting at `index` and advances past it. Returns
 * false for anything Windows' MB_ERR_INVALID_CHARS refuses: stray
 * continuation bytes, overlong forms, encoded surrogates, values above
 * U+10FFFF and sequences cut short by the end of the text.
 *
 *****************************************************************************/
bool DecodeUtf8(std::string_view text, size_t& index, char32_t& codepoint) {
  const auto byte = [&](size_t at) { return static_cast<unsigned char>(text[at]); };
  const unsigned char lead = byte(index);
  if (lead < 0x80) {
    codepoint = lead;
    ++index;
    return true;
  }
  size_t length = 0;
  unsigned char low = 0x80;
  unsigned char high = 0xbf;
  if (lead >= 0xc2 && lead <= 0xdf) length = 2;
  else if (lead >= 0xe0 && lead <= 0xef) {
    length = 3;
    if (lead == 0xe0) low = 0xa0;            // overlong
    if (lead == 0xed) high = 0x9f;           // UTF-16 surrogates
  } else if (lead >= 0xf0 && lead <= 0xf4) {
    length = 4;
    if (lead == 0xf0) low = 0x90;            // overlong
    if (lead == 0xf4) high = 0x8f;           // above U+10FFFF
  } else return false;
  if (index + length > text.size()) return false;
  const unsigned char second = byte(index + 1);
  if (second < low || second > high) return false;
  char32_t value = lead & (0xff >> (length + 1));
  for (size_t i = 1; i < length; ++i) {
    const unsigned char next = byte(index + i);
    if ((next & 0xc0) != 0x80) return false;
    value = (value << 6) | (next & 0x3f);
  }
  codepoint = value;
  index += length;
  return true;
}

void AppendUtf16(std::u16string& output, char32_t codepoint) {
  if (codepoint <= 0xffff) {
    output.push_back(static_cast<char16_t>(codepoint));
    return;
  }
  codepoint -= 0x10000;
  output.push_back(static_cast<char16_t>(0xd800 + (codepoint >> 10)));
  output.push_back(static_cast<char16_t>(0xdc00 + (codepoint & 0x3ff)));
}

bool StartsWith(std::string_view text, std::string_view prefix) {
  return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

std::u16string Ascii(const std::string& text) {
  return std::u16string(text.begin(), text.end());
}

} // namespace

/*****************************************************************************
 * IsValidUtf8
 *
 * Validation without building the UTF-16 copy, which MD4C does not need.
 *
 *****************************************************************************/
bool IsValidUtf8(std::string_view bytes) {
  size_t index = 0;
  char32_t ignored = 0;
  while (index < bytes.size()) {
    const bool valid = DecodeUtf8(bytes, index, ignored);
    if (!valid) return false;
  }
  return true;
}

/*****************************************************************************
 * FromUtf8
 *
 * Strict UTF-8 to UTF-16; see the header for why it throws.
 *
 *****************************************************************************/
std::u16string FromUtf8(std::string_view text) {
  std::u16string result;
  result.reserve(text.size());
  size_t index = 0;
  while (index < text.size()) {
    char32_t codepoint = 0;
    const bool valid = DecodeUtf8(text, index, codepoint);
    if (!valid) throw std::runtime_error("This file is not valid UTF-8.");
    AppendUtf16(result, codepoint);
  }
  return result;
}

/*****************************************************************************
 * ToUtf8
 *
 * Strict UTF-16 to UTF-8. A lone surrogate has no UTF-8 form, so it throws
 * as WC_ERR_INVALID_CHARS does.
 *
 *****************************************************************************/
std::string ToUtf8(std::u16string_view text) {
  std::string result;
  result.reserve(text.size());
  for (size_t i = 0; i < text.size(); ++i) {
    char32_t value = text[i];
    if (value >= 0xd800 && value <= 0xdbff) {
      const bool paired = i + 1 < text.size() && text[i + 1] >= 0xdc00 && text[i + 1] <= 0xdfff;
      if (!paired) throw std::runtime_error("Invalid Unicode text.");
      value = 0x10000 + ((value - 0xd800) << 10) + (text[++i] - 0xdc00);
    } else if (value >= 0xdc00 && value <= 0xdfff) {
      throw std::runtime_error("Invalid Unicode text.");
    }
    if (value < 0x80) result += static_cast<char>(value);
    else if (value < 0x800) {
      result += static_cast<char>(0xc0 | (value >> 6));
      result += static_cast<char>(0x80 | (value & 0x3f));
    } else if (value < 0x10000) {
      result += static_cast<char>(0xe0 | (value >> 12));
      result += static_cast<char>(0x80 | ((value >> 6) & 0x3f));
      result += static_cast<char>(0x80 | (value & 0x3f));
    } else {
      result += static_cast<char>(0xf0 | (value >> 18));
      result += static_cast<char>(0x80 | ((value >> 12) & 0x3f));
      result += static_cast<char>(0x80 | ((value >> 6) & 0x3f));
      result += static_cast<char>(0x80 | (value & 0x3f));
    }
  }
  return result;
}

/*****************************************************************************
 * DecodeWindows1252
 *
 * WinMDV falls back to the Windows ANSI code page, which is 1252 on Western
 * systems and also what it picks when the code page is UTF-8. macOS has no
 * ANSI code page, so 1252 is the fixed fallback here. Only 0x80 to 0x9F
 * differ from Latin-1.
 *
 *****************************************************************************/
std::u16string DecodeWindows1252(std::string_view bytes) {
  static constexpr char16_t kHigh[32] = {
    0x20ac, 0x0081, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
    0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008d, 0x017d, 0x008f,
    0x0090, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
    0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0x009d, 0x017e, 0x0178};
  std::u16string result;
  result.reserve(bytes.size());
  for (const char ch : bytes) {
    const auto value = static_cast<unsigned char>(ch);
    result.push_back(value >= 0x80 && value < 0xa0 ? kHigh[value - 0x80] : static_cast<char16_t>(value));
  }
  return result;
}

// ===================== File reading =======================

namespace {

// Byte count of an unfinished UTF-8 sequence at the end of the text, or 0.
size_t IncompleteTail(std::string_view bytes) {
  for (size_t length = 1; length <= 3 && length <= bytes.size(); ++length) {
    const auto ch = static_cast<unsigned char>(bytes[bytes.size() - length]);
    if ((ch & 0xc0) == 0x80) continue;                  // continuation byte
    const size_t needed = ch >= 0xf0 ? 4 : ch >= 0xe0 ? 3 : ch >= 0xc0 ? 2 : 1;
    return needed > length ? length : 0;
  }
  return 0;
}

} // namespace

/*****************************************************************************
 * ReadMarkdown
 *
 * The encoding rules of WinMDV, byte for byte; only the legacy fallback is
 * fixed to Windows-1252 instead of the system ANSI code page.
 *
 *****************************************************************************/
std::string ReadMarkdown(const std::filesystem::path& path, Encoding& encoding) {
  std::ifstream input(path, std::ios::binary);
  if (!input) throw std::runtime_error("Cannot open this file.");
  input.seekg(0, std::ios::end);
  const auto size = static_cast<std::streamoff>(input.tellg());
  if (size < 0 || static_cast<std::uintmax_t>(size) > kMaxFileBytes)
    throw std::runtime_error("File exceeds the 64 MB reader limit.");
  input.seekg(0);
  std::string bytes(static_cast<size_t>(size), '\0');
  input.read(bytes.data(), size);
  // Fewer bytes than the size we just measured: the file is being rewritten.
  if (input.gcount() != size) throw std::runtime_error("The file changed while it was being read.");
  if (StartsWith(bytes, "\xef\xbb\xbf")) bytes.erase(0, 3);
  // Windows tools such as PowerShell 5 still write UTF-16 by default, and
  // such files travel to the Mac.
  if (StartsWith(bytes, "\xff\xfe") || StartsWith(bytes, "\xfe\xff")) {
    if (bytes.size() % 2) throw std::runtime_error("Truncated UTF-16 file.");
    const bool littleEndian = StartsWith(bytes, "\xff\xfe");
    std::u16string text;
    text.reserve(bytes.size() / 2);
    for (size_t i = 2; i < bytes.size(); i += 2) {
      const auto a = static_cast<unsigned char>(bytes[i]);
      const auto b = static_cast<unsigned char>(bytes[i + 1]);
      text.push_back(static_cast<char16_t>(littleEndian ? a | (b << 8) : (a << 8) | b));
    }
    auto result = ToUtf8(text);
    encoding = Encoding::Utf16;
    return result;
  }
  if (IsValidUtf8(bytes)) {
    encoding = Encoding::Utf8;
    return bytes;
  }
  // A UTF-8 file caught mid-write by another program can only be broken at
  // the very end. Report that so the reader keeps its last good copy,
  // instead of showing the half file decoded as the wrong encoding. Only a
  // file already read as UTF-8 counts: a complete legacy file can end in a
  // byte such as 0xE9 (é) that looks like the start of a UTF-8 character.
  const auto tail = IncompleteTail(bytes);
  const bool partial = tail && IsValidUtf8(std::string_view(bytes).substr(0, bytes.size() - tail));
  if (partial && encoding == Encoding::Utf8) throw std::runtime_error("This file ends inside a UTF-8 character.");
  auto result = ToUtf8(DecodeWindows1252(bytes));
  encoding = Encoding::Legacy;
  return result;
}

// ===================== Links and anchors =======================

/*****************************************************************************
 * DecodeUrl
 *
 * Escapes are decoded as UTF-8 bytes, so %C3%A9 becomes one character.
 *
 *****************************************************************************/
std::u16string DecodeUrl(std::u16string_view text) {
  if (text.find(u'%') == std::u16string_view::npos) return std::u16string(text);
  const auto hex = [](char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
  };
  const auto bytes = ToUtf8(text);
  std::string decoded;
  for (size_t i = 0; i < bytes.size(); ++i) {
    const int high = i + 2 < bytes.size() && bytes[i] == '%' ? hex(bytes[i + 1]) : -1;
    const int low = high >= 0 ? hex(bytes[i + 2]) : -1;
    if (low >= 0) {
      decoded += static_cast<char>(high * 16 + low);
      i += 2;
    } else decoded += bytes[i];
  }
  return IsValidUtf8(decoded) ? FromUtf8(decoded) : std::u16string(text);
}

namespace {

/*****************************************************************************
 * IsPunctuation
 *
 * A fixed stand-in for Windows' iswpunct, which on macOS and Linux depends
 * on the C library locale. Covers ASCII, Latin-1, general punctuation and
 * the CJK and full-width marks a heading is likely to contain.
 *
 *****************************************************************************/
bool IsPunctuation(char16_t ch) {
  if (ch < 0x80) {
    return (ch >= 0x21 && ch <= 0x2f) || (ch >= 0x3a && ch <= 0x40) ||
      (ch >= 0x5b && ch <= 0x60) || (ch >= 0x7b && ch <= 0x7e);
  }
  if (ch >= 0xa1 && ch <= 0xbf) {
    // Feminine and masculine ordinals, micro and superscript digits are
    // letters and digits, not punctuation.
    return ch != 0xaa && ch != 0xb2 && ch != 0xb3 && ch != 0xb5 && ch != 0xb9 && ch != 0xba;
  }
  return ch == 0xd7 || ch == 0xf7 ||
    (ch >= 0x2010 && ch <= 0x2027) || (ch >= 0x2030 && ch <= 0x205e) ||
    (ch >= 0x3001 && ch <= 0x3003) || (ch >= 0x3008 && ch <= 0x3011) ||
    (ch >= 0x3014 && ch <= 0x301f) || (ch >= 0xff01 && ch <= 0xff0f) ||
    (ch >= 0xff1a && ch <= 0xff20) || (ch >= 0xff3b && ch <= 0xff40) ||
    (ch >= 0xff5b && ch <= 0xff65);
}

/*****************************************************************************
 * LowerCase
 *
 * GitHub lower-cases the whole title. Latin, Greek and Cyrillic cover the
 * headings MacMDV is likely to meet; other scripts have no case.
 *
 *****************************************************************************/
char16_t LowerCase(char16_t ch) {
  if (ch >= u'A' && ch <= u'Z') return static_cast<char16_t>(ch + 32);
  if (ch < 0xc0) return ch;
  if (ch <= 0xde && ch != 0xd7) return static_cast<char16_t>(ch + 32);
  if (ch >= 0x100 && ch <= 0x17f) {
    if (ch == 0x130 || ch == 0x131 || ch == 0x138 || ch == 0x149 || ch == 0x17f) return ch;
    if (ch == 0x178) return 0xff;
    const bool oddUpper = (ch >= 0x139 && ch <= 0x148) || (ch >= 0x179 && ch <= 0x17e);
    const bool upper = oddUpper ? (ch % 2 == 1) : (ch % 2 == 0);
    return upper ? static_cast<char16_t>(ch + 1) : ch;
  }
  if (ch >= 0x391 && ch <= 0x3a9 && ch != 0x3a2) return static_cast<char16_t>(ch + 32);
  if (ch >= 0x410 && ch <= 0x42f) return static_cast<char16_t>(ch + 32);
  if (ch >= 0x400 && ch <= 0x40f) return static_cast<char16_t>(ch + 80);
  return ch;
}

} // namespace

/*****************************************************************************
 * Slug
 *
 * Follows the GitHub rule so links written for GitHub, MarkText or VS Code
 * land on the same heading: lower case, spaces to '-', punctuation dropped
 * except '-' and '_'.
 *
 *****************************************************************************/
std::u16string Slug(std::u16string_view text) {
  std::u16string result;
  for (const char16_t ch : text) {
    if (ch == u' ' || ch == u'\t') result += u'-';
    else if (!IsPunctuation(ch) || ch == u'-' || ch == u'_') result += LowerCase(ch);
  }
  return result;
}

namespace {

// ===================== Entities and attributes =======================

// Out of range values and lone surrogates become U+FFFD, as CommonMark asks.
std::u16string Codepoint(unsigned value) {
  if (!value || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) value = 0xfffd;
  std::u16string result;
  AppendUtf16(result, value);
  return result;
}

std::u16string DecodeEntity(std::string_view entity) {
  if (entity.size() > 3 && entity[1] == '#') {
    const bool hex = entity[2] == 'x' || entity[2] == 'X';
    unsigned value = 0;
    for (size_t i = hex ? 3 : 2; i + 1 < entity.size(); ++i) {
      const char ch = entity[i];
      unsigned digit = 99;   // anything >= 16 means not a digit
      if (ch >= '0' && ch <= '9') digit = static_cast<unsigned>(ch - '0');
      if (hex && ch >= 'a' && ch <= 'f') digit = static_cast<unsigned>(ch - 'a' + 10);
      if (hex && ch >= 'A' && ch <= 'F') digit = static_cast<unsigned>(ch - 'A' + 10);
      const unsigned base = hex ? 16 : 10;
      if (digit >= base || value > (0x10ffff - digit) / base) return u"\ufffd";
      value = value * base + digit;
    }
    return Codepoint(value);
  }
  const ENTITY* found = entity_lookup(entity.data(), entity.size());
  if (!found) return FromUtf8(entity);
  return Codepoint(found->codepoints[0]) +
    (found->codepoints[1] ? Codepoint(found->codepoints[1]) : std::u16string());
}

// MD4C hands attributes (href, src) over as runs of plain text and entities.
std::u16string Attribute(const MD_ATTRIBUTE& attribute) {
  std::u16string result;
  if (!attribute.size) return result;
  for (unsigned i = 0; attribute.substr_offsets[i] < attribute.size; ++i) {
    const auto start = attribute.substr_offsets[i];
    const auto end = attribute.substr_offsets[i + 1];
    const std::string_view text(attribute.text + start, end - start);
    result += attribute.substr_types[i] == MD_TEXT_ENTITY ? DecodeEntity(text) : FromUtf8(text);
  }
  return result;
}

// Font names go into the RTF font table verbatim, so the characters that
// would end or escape the entry are dropped.
std::string FontName(const std::string& name) {
  std::string result;
  for (const char ch : name) {
    if (ch != '\\' && ch != '{' && ch != '}' && ch != ';') result += ch;
  }
  return result;
}

// ===================== Renderer =======================

struct List {
  unsigned next;    // number of the next ordered item
  bool ordered;
};

// How an image is shown: as a link labelled with its alt text, as a
// picture, or not at all inside the alt text of a picture.
enum class Image { Link, Picture, Silent };

// Receives the MD4C callbacks and writes RTF and the matching plain text side
// by side. The plain text lets the window map headings and links to reader
// character positions without asking the reader to parse anything back.
class Renderer {
public:
  Document document;
  int width;                    // text width, twips
  int zoom;                     // percent
  const PictureCheck& pictures;
  bool paragraph = false;
  bool cell = false;
  bool code = false;            // inside a code block: text goes to codeText
  bool tableHeader = false;
  bool hideText = false;        // inside an image drawn as a picture: its alt text is not shown
  unsigned columns = 0;
  unsigned quoteDepth = 0;
  std::vector<List> lists;
  std::u16string prefix;        // bullet or number waiting for the item's first paragraph
  std::string pending;          // ordinary text not yet written, so a :shortcode: split
                                // across MD4C text callbacks is still seen whole
  std::u16string codeText;      // the current code block, coloured when it ends
  std::string codeLanguage;
  std::vector<size_t> openLinks;
  std::vector<Image> images;
  std::map<std::u16string, unsigned> slugs;   // every slug handed out, with its repeat count
  // Headings cannot nest and nothing else is added to `headings` while one is
  // open, so the index stays valid until LeaveBlock clears it.
  long heading = -1;
  std::string_view source;      // the whole Markdown, for SourceMark offsets

  // Notes that reader text from `position` on comes from `text` in the
  // source. Pointers MD4C makes up itself (line breaks, entities it
  // decoded) are not in the source and are skipped.
  void Mark(long position, const char* text) {
    if (text < source.data() || text >= source.data() + source.size()) return;
    const auto offset = static_cast<size_t>(text - source.data());
    auto& marks = document.sources;
    if (!marks.empty()) {
      position = std::max(position, marks.back().position);
      if (offset <= marks.back().offset) return;
      if (position == marks.back().position) {
        marks.back().offset = offset;
        return;
      }
    }
    marks.push_back({position, offset});
  }

  // UTF-16 length of valid UTF-8 text.
  static long Utf16Length(std::string_view text) {
    long length = 0;
    for (const char ch : text) {
      const auto byte = static_cast<unsigned char>(ch);
      if ((byte & 0xc0) != 0x80) length += byte >= 0xf0 ? 2 : 1;
    }
    return length;
  }
  // Colour table, 1 based as RTF numbers it. The palettes are MarkText's
  // Ayu Dark and Ayu Light themes:
  //    1 body text      2 page        3 strong        4 link, H2
  //    5 code fill      6 code text   7 H1 orange     8 H3 green
  //    9 H4 blue       10 H5         11 H6           12 quote text
  //   13 rules, borders              14 emphasis
  // and for highlighted code:
  //   15 keyword       16 string     17 comment      18 number
  //   19 function      20 type
  explicit Renderer(const RenderOptions& options)
    : width(std::clamp(options.widthTwips, 2400, 30000)),
      zoom(std::clamp(options.zoomPercent, 50, 250)),
      pictures(options.pictures) {
    const char* colors = options.theme == Theme::AyuLight
      ? "{\\colortbl;\\red87\\green95\\blue102;\\red250\\green250\\blue250;"
        "\\red87\\green95\\blue102;\\red57\\green158\\blue230;"
        "\\red240\\green240\\blue240;\\red87\\green95\\blue102;"
        "\\red250\\green141\\blue62;\\red134\\green179\\blue0;"
        "\\red85\\green180\\blue212;\\red163\\green122\\blue204;"
        "\\red240\\green113\\blue113;\\red152\\green157\\blue161;"
        "\\red219\\green219\\blue219;\\red230\\green186\\blue126;"
        "\\red250\\green141\\blue62;\\red118\\green160\\blue0;"
        "\\red135\\green140\\blue145;\\red163\\green122\\blue204;"
        "\\red219\\green140\\blue40;\\red57\\green158\\blue230;}"
      : "{\\colortbl;\\red179\\green177\\blue173;\\red10\\green14\\blue20;"
        "\\red230\\green225\\blue207;\\red57\\green186\\blue230;"
        "\\red19\\green23\\blue33;\\red191\\green189\\blue182;"
        "\\red255\\green143\\blue64;\\red194\\green217\\blue76;"
        "\\red89\\green194\\blue255;\\red242\\green150\\blue104;"
        "\\red240\\green113\\blue120;\\red98\\green106\\blue115;"
        "\\red38\\green49\\blue60;\\red255\\green180\\blue84;"
        "\\red255\\green143\\blue64;\\red170\\green217\\blue76;"
        "\\red125\\green133\\blue143;\\red210\\green166\\blue255;"
        "\\red255\\green180\\blue84;\\red89\\green194\\blue255;}";
    document.rtf = "{\\rtf1\\ansi\\ansicpg1252\\deff0\\uc1"
      "{\\fonttbl{\\f0\\fswiss\\fcharset0 " + FontName(options.bodyFont) +
      ";}{\\f1\\fmodern\\fcharset0 " + FontName(options.codeFont) + ";}}" + colors +
      "\\viewkind4\\deftab" + Z(400) + "\\paperw" + std::to_string(width) +
      "\\margl0\\margr0\\f0\\fs" + Z(24) + "\\cf1 ";
  }

  // A size in twips or half points, scaled by the zoom.
  std::string Z(int value) const {
    return std::to_string((value * zoom + 50) / 100);
  }

  long Position() const { return static_cast<long>(document.text.size()); }

  void EndParagraph() {
    if (!paragraph) return;
    document.rtf += "\\par\n";
    document.text += u'\n';
    paragraph = false;
  }

  void StartParagraph(const std::string& style = {}) {
    EndParagraph();
    // \sa space after and \sl line spacing are twips; 340 is about 1.4 lines
    // of 12 pt text.
    document.rtf += "\\pard\\plain\\f0\\fs" + Z(24) + "\\cf1\\sa" + Z(150) + "\\sl" + Z(340) + "\\slmult0";
    const int indent = static_cast<int>(lists.size()) * 320 + static_cast<int>(quoteDepth) * 280;
    if (indent) document.rtf += "\\li" + Z(indent);
    if (quoteDepth) document.rtf += "\\cf12\\brdrl\\brdrs\\brdrw18\\brdrcf13\\brsp100";
    // Hanging indent, so a wrapped list item lines up after its bullet.
    if (!prefix.empty()) document.rtf += "\\fi-" + Z(240) + "\\tx" + Z(indent);
    document.rtf += style + " ";
    paragraph = true;
    if (!prefix.empty()) {
      const auto marker = std::move(prefix);
      prefix.clear();
      Write(marker);
    }
  }

  void Write(std::u16string_view text) {
    if (!paragraph && !cell) StartParagraph();
    for (const char16_t ch : text) {
      const bool lineBreak = ch == u'\n' || ch == u'\v' || ch == 0x2028;
      if (heading >= 0) document.headings[static_cast<size_t>(heading)].title += lineBreak ? u' ' : ch;
      if (ch == u'\r') continue;
      // \line is a new line inside the same paragraph; Cocoa holds it as
      // U+2028 LINE SEPARATOR.
      if (lineBreak) {
        document.rtf += "\\line ";
        document.text += char16_t(0x2028);
      } else if (ch == u'\t') {
        document.rtf += "\\tab ";
        document.text += ch;
      } else {
        if (ch == u'\\' || ch == u'{' || ch == u'}') document.rtf += '\\';
        if (ch >= 32 && ch < 127) document.rtf += static_cast<char>(ch);
        // Unsigned, as Cocoa's own RTF writer emits it; "?" is the fallback a
        // non-Unicode reader would show. Surrogate pairs go out as two \u.
        else document.rtf += "\\u" + std::to_string(static_cast<unsigned>(ch)) + "?";
        document.text += ch;
      }
    }
  }

  void Flush() {
    if (pending.empty()) return;
    const auto text = ReplaceEmoji(pending);
    pending.clear();
    Write(FromUtf8(text));
  }

  // The code block paragraph; the fill is \cb because Cocoa has no
  // paragraph shading, and \cbpat stays for readers that do shade.
  void StartCode() {
    StartParagraph("\\f1\\fs" + Z(22) + "\\cf6\\cbpat5\\cb5\\sb" + Z(100) + "\\sa" + Z(160) +
      "\\sl" + Z(300) + "\\li" + Z(180) + "\\ri" + Z(180));
  }

  // Writes a code block's text with a colour group around each highlighted
  // run. The characters, and so the predicted text, are exactly those of
  // the plain block.
  void WriteCode(std::string_view language, std::u16string_view text) {
    // Colour table entry by Token; 0 keeps the block's own colour.
    static constexpr int kColors[] = {0, 15, 16, 17, 18, 19, 20, 16, 11};
    size_t at = 0;
    for (const auto& run : Highlight(language, text)) {
      const auto piece = text.substr(at, run.length);
      at += run.length;
      const int color = kColors[static_cast<size_t>(run.token)];
      if (!color) {
        Write(piece);
        continue;
      }
      document.rtf += "{\\cf" + std::to_string(color) + " ";
      Write(piece);
      document.rtf += "}";
    }
  }

  void CodeBlock(std::string_view language, std::u16string_view text) {
    StartCode();
    WriteCode(language, text);
    EndParagraph();
  }

  // Puts the U+FFFC that stands for a picture where its alt text would be.
  // Written directly rather than through Write, so a picture in a heading
  // does not end up in the contents title.
  void AddPicture(const std::u16string& target) {
    Picture picture;
    picture.target = target;
    picture.position = picture.sourcePosition = Position();
    picture.listDepth = static_cast<unsigned>(lists.size());
    picture.quoteDepth = quoteDepth;
    picture.columns = cell ? columns : 0;
    document.pictures.push_back(std::move(picture));
    document.rtf += "\\u65532?";
    document.text += char16_t(0xfffc);
  }

  void EnterBlock(MD_BLOCKTYPE type, void* detail) {
    Flush();
    switch (type) {
      case MD_BLOCK_QUOTE: EndParagraph(); ++quoteDepth; break;
      case MD_BLOCK_UL: lists.push_back({1, false}); break;
      case MD_BLOCK_OL: lists.push_back({static_cast<MD_BLOCK_OL_DETAIL*>(detail)->start, true}); break;
      case MD_BLOCK_LI: {
        EndParagraph();
        const auto* item = static_cast<MD_BLOCK_LI_DETAIL*>(detail);
        if (item->is_task) prefix = item->task_mark == ' ' ? u"\u2610\t" : u"\u2611\t";
        else if (!lists.empty() && lists.back().ordered) prefix = Ascii(std::to_string(lists.back().next++)) + u".\t";
        else prefix = u"\u2022\t";
        break;
      }
      case MD_BLOCK_P: StartParagraph(); break;
      case MD_BLOCK_H: {
        const auto level = static_cast<MD_BLOCK_H_DETAIL*>(detail)->level;
        const int sizes[] = {44, 38, 34, 30, 28, 26};   // half points, H1 to H6
        const int colors[] = {7, 4, 8, 9, 10, 11};      // colour table entries
        StartParagraph("\\sb" + Z(260) + "\\sa" + Z(160) + "\\keepn\\b\\fs" + Z(sizes[level - 1]) +
          "\\cf" + std::to_string(colors[level - 1]));
        document.headings.push_back({{}, {}, level, Position(), Position()});
        heading = static_cast<long>(document.headings.size()) - 1;
        break;
      }
      case MD_BLOCK_CODE:
        StartCode();
        code = true;
        codeText.clear();
        codeLanguage = ToUtf8(Attribute(static_cast<MD_BLOCK_CODE_DETAIL*>(detail)->lang));
        break;
      case MD_BLOCK_HR:
        StartParagraph("\\cf13");
        Write(u"\u2014\u2014\u2014\u2014\u2014\u2014\u2014\u2014\u2014\u2014");
        EndParagraph();
        break;
      case MD_BLOCK_TABLE:
        EndParagraph();
        columns = static_cast<MD_BLOCK_TABLE_DETAIL*>(detail)->col_count;
        document.hasTables = true;
        break;
      case MD_BLOCK_TR:
        // RTF has no automatic column widths, so columns share the text
        // width equally. 100 twips are kept back for the cell gaps.
        document.rtf += "\\trowd\\trgaph100\\trleft0";
        for (unsigned i = 0; i < columns; ++i) {
          document.rtf += "\\clbrdrt\\brdrs\\brdrw10\\brdrcf13"
            "\\clbrdrl\\brdrs\\brdrw10\\brdrcf13"
            "\\clbrdrb\\brdrs\\brdrw10\\brdrcf13"
            "\\clbrdrr\\brdrs\\brdrw10\\brdrcf13\\clcbpat" +
            std::to_string(tableHeader ? 5 : 2) + "\\cellx" +
            std::to_string(static_cast<unsigned>(width - 100) * (i + 1) / columns);
        }
        break;
      case MD_BLOCK_THEAD: tableHeader = true; break;
      case MD_BLOCK_TH:
      case MD_BLOCK_TD: {
        cell = true;
        document.rtf += "{\\pard\\intbl\\f0\\fs" + Z(22) + "\\cf1\\sa" + Z(80) + "\\sb" + Z(80) + "\\sl" + Z(300) + " ";
        if (type == MD_BLOCK_TH) document.rtf += "\\b\\cf3 ";
        const auto align = static_cast<MD_BLOCK_TD_DETAIL*>(detail)->align;
        if (align == MD_ALIGN_CENTER) document.rtf += "\\qc ";
        if (align == MD_ALIGN_RIGHT) document.rtf += "\\qr ";
        break;
      }
      default: break;
    }
  }

  void LeaveBlock(MD_BLOCKTYPE type) {
    Flush();
    switch (type) {
      case MD_BLOCK_H: {
        // Repeated titles get -1, -2 and so on, as GitHub numbers them. A
        // number that collides with a real title ("A", "A-1", "A") moves on
        // to the next free one, so every anchor is unique.
        auto& current = document.headings[static_cast<size_t>(heading)];
        const auto base = Slug(current.title);
        auto slug = base;
        if (slugs.find(slug) != slugs.end()) {
          auto& repeat = slugs[base];
          do slug = base + u"-" + Ascii(std::to_string(++repeat));
          while (slugs.find(slug) != slugs.end());
        }
        slugs.emplace(slug, 0);
        current.slug = slug;
        heading = -1;
        EndParagraph();
        break;
      }
      case MD_BLOCK_P:
      case MD_BLOCK_LI: EndParagraph(); prefix.clear(); break;
      case MD_BLOCK_CODE:
        WriteCode(codeLanguage, codeText);
        codeText.clear();
        code = false;
        EndParagraph();
        break;
      case MD_BLOCK_QUOTE: EndParagraph(); --quoteDepth; break;
      case MD_BLOCK_UL:
      case MD_BLOCK_OL: EndParagraph(); lists.pop_back(); break;
      case MD_BLOCK_THEAD: tableHeader = false; break;
      // Cocoa reads each cell as its own paragraph inside an NSTextTable,
      // so a cell ends in '\n' and the row adds nothing of its own.
      case MD_BLOCK_TH:
      case MD_BLOCK_TD:
        document.rtf += "\\cell}";
        document.text += u'\n';
        cell = false;
        break;
      case MD_BLOCK_TR: document.rtf += "\\row\n"; break;
      case MD_BLOCK_TABLE:
        document.rtf += "\\pard\\par ";
        document.text += u'\n';
        break;
      default: break;
    }
  }

  void EnterSpan(MD_SPANTYPE type, void* detail) {
    Flush();
    if (!paragraph && !cell) StartParagraph();
    document.rtf += "{";
    switch (type) {
      case MD_SPAN_EM: document.rtf += "\\i\\cf14 "; break;
      case MD_SPAN_STRONG: document.rtf += "\\b\\cf3 "; break;
      case MD_SPAN_DEL: document.rtf += "\\strike "; break;
      case MD_SPAN_CODE: document.rtf += "\\f1\\fs" + Z(22) + "\\cf6\\highlight5\\cb5 "; break;
      case MD_SPAN_A: {
        const auto& href = static_cast<MD_SPAN_A_DETAIL*>(detail)->href;
        openLinks.push_back(document.links.size());
        document.links.push_back({Attribute(href), Position(), 0, {}, 0});
        document.rtf += "\\ul\\cf4 ";
        break;
      }
      case MD_SPAN_IMG: {
        // An image inside the alt text of a picture is not shown at all.
        if (hideText) {
          images.push_back(Image::Silent);
          break;
        }
        // A picture the window can draw goes inline; anything else (a
        // remote URL, a missing file) becomes a link labelled with the alt
        // text that opens the picture in the default viewer. Either way the
        // image is a link, so clicking a picture opens it too.
        const auto target = Attribute(static_cast<MD_SPAN_IMG_DETAIL*>(detail)->src);
        openLinks.push_back(document.links.size());
        document.links.push_back({target, Position(), 0, {}, 0});
        if (pictures && pictures(target)) {
          images.push_back(Image::Picture);
          AddPicture(target);
          hideText = true;
          break;
        }
        images.push_back(Image::Link);
        document.rtf += "\\ul\\cf4 ";
        Write(u"[Image: ");
        break;
      }
      default: break;
    }
  }

  void LeaveSpan(MD_SPANTYPE type) {
    Flush();
    bool linked = type == MD_SPAN_A;
    if (type == MD_SPAN_IMG) {
      const auto image = images.back();
      images.pop_back();
      if (image == Image::Picture) hideText = false;
      if (image == Image::Link) Write(u"]");
      linked = image != Image::Silent;
    }
    if (linked) {
      auto& link = document.links[openLinks.back()];
      link.end = Position();
      link.label = document.text.substr(static_cast<size_t>(link.start), static_cast<size_t>(link.end - link.start));
      link.sourceStart = link.start;
      openLinks.pop_back();
    }
    document.rtf += "}";
  }
};

} // namespace

// ===================== Public entry =======================

/*****************************************************************************
 * FrontMatter
 *
 * The "---" block that static site generators and note apps put at the top
 * of a file. Trailing spaces and a CR are allowed on the fence lines.
 *
 *****************************************************************************/
std::size_t FrontMatter(std::string_view markdown, std::string_view& yaml) {
  const auto lineEnd = [&](size_t from) {
    const auto end = markdown.find('\n', from);
    return end == std::string_view::npos ? markdown.size() : end;
  };
  const auto line = [&](size_t from, size_t to) {
    auto text = markdown.substr(from, to - from);
    while (!text.empty() && (text.back() == '\r' || text.back() == ' ' || text.back() == '\t')) text.remove_suffix(1);
    return text;
  };
  const auto first = lineEnd(0);
  if (line(0, first) != "---") return 0;
  for (size_t at = first + 1; at < markdown.size();) {
    const auto end = lineEnd(at);
    const auto text = line(at, end);
    if (text == "---" || text == "...") {
      yaml = markdown.substr(first + 1, at - first - 1);
      return std::min(end + 1, markdown.size());
    }
    at = end + 1;
  }
  return 0;
}

/*****************************************************************************
 * RenderMarkdown
 *
 * GitHub flavour minus raw HTML. Throws when MD4C gives up, which in
 * practice means it ran out of memory.
 *
 *****************************************************************************/
Document RenderMarkdown(std::string_view markdown, const RenderOptions& options) {
  if (markdown.size() > std::numeric_limits<MD_SIZE>::max()) throw std::runtime_error("Markdown is too large.");
  Renderer renderer(options);
  renderer.source = markdown;
  // Front matter is metadata, not part of the text; it is shown as a YAML
  // block, as MarkText does, rather than read as a rule and a heading.
  std::string_view yaml;
  if (const auto body = FrontMatter(markdown, yaml)) {
    if (!yaml.empty()) {
      renderer.Mark(renderer.Position(), yaml.data());
      renderer.CodeBlock("yaml", FromUtf8(yaml));
    }
    markdown.remove_prefix(body);
  }
  MD_PARSER parser{};
  parser.flags = MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS |
    MD_FLAG_PERMISSIVEAUTOLINKS | MD_FLAG_NOHTML;
  parser.enter_block = [](MD_BLOCKTYPE type, void* detail, void* context) {
    static_cast<Renderer*>(context)->EnterBlock(type, detail); return 0;
  };
  parser.leave_block = [](MD_BLOCKTYPE type, void*, void* context) {
    static_cast<Renderer*>(context)->LeaveBlock(type); return 0;
  };
  parser.enter_span = [](MD_SPANTYPE type, void* detail, void* context) {
    static_cast<Renderer*>(context)->EnterSpan(type, detail); return 0;
  };
  parser.leave_span = [](MD_SPANTYPE type, void*, void* context) {
    static_cast<Renderer*>(context)->LeaveSpan(type); return 0;
  };
  parser.text = [](MD_TEXTTYPE type, const MD_CHAR* text, MD_SIZE size, void* context) {
    auto& output = *static_cast<Renderer*>(context);
    if (output.hideText) return 0;
    if (output.code) {
      output.Mark(output.Position() + static_cast<long>(output.codeText.size()), text);
      output.codeText += type == MD_TEXT_NULLCHAR ? u"\ufffd" : FromUtf8({text, size});
      return 0;
    }
    // Ordinary text waits, so emoji shortcodes are replaced across MD4C's
    // splits; code spans, entities and breaks are taken as they are.
    if (type == MD_TEXT_NORMAL) {
      output.Mark(output.Position() + Renderer::Utf16Length(output.pending), text);
      output.pending.append(text, size);
      return 0;
    }
    output.Flush();
    output.Mark(output.Position(), text);
    if (type == MD_TEXT_SOFTBR) output.Write(u" ");
    else if (type == MD_TEXT_BR) output.Write(u"\v");
    else if (type == MD_TEXT_NULLCHAR) output.Write(u"\ufffd");
    else if (type == MD_TEXT_ENTITY) output.Write(DecodeEntity({text, size}));
    else output.Write(FromUtf8({text, size}));
    return 0;
  };
  const int result = md_parse(markdown.data(), static_cast<MD_SIZE>(markdown.size()), &parser, &renderer);
  if (result) throw std::runtime_error("Markdown parsing failed.");
  renderer.Flush();
  renderer.EndParagraph();
  renderer.document.rtf += "}";
  return std::move(renderer.document);
}

Document RenderMarkdown(std::string_view markdown, int widthTwips, Theme theme) {
  RenderOptions options;
  options.widthTwips = widthTwips;
  options.theme = theme;
  return RenderMarkdown(markdown, options);
}

// ===================== Position lookup =======================

/*****************************************************************************
 * LocatePositions
 *
 * WinMDV's StreamDocument lookup, moved out of the window code so it can be
 * tested. The renderer predicts where the reader puts each heading and
 * link; the prediction is checked against the reader's actual text, and
 * only when it misses is a small window around it searched, carrying the
 * difference forward. Each lookup is bounded, so a document with many
 * headings or links maps in linear time.
 *
 *****************************************************************************/
void LocatePositions(Document& document, std::u16string_view text) {
  constexpr long Window = 2048;
  const long size = static_cast<long>(text.size());
  const auto locate = [&](long predicted, long drift, const std::u16string& label) -> long {
    const long expected = std::clamp(predicted + drift, 0L, size);
    if (label.empty() || text.compare(static_cast<size_t>(expected), label.size(), label) == 0) return expected;
    const auto from = static_cast<size_t>(std::max(0L, expected - Window));
    const auto to = static_cast<size_t>(std::min(size, expected + Window + static_cast<long>(label.size())));
    long best = -1;
    for (auto at = text.find(label, from); at != std::u16string_view::npos && at + label.size() <= to;
      at = text.find(label, at + 1)) {
      const long candidate = static_cast<long>(at);
      if (best < 0 || std::abs(candidate - expected) < std::abs(best - expected)) best = candidate;
      if (candidate >= expected) break;
    }
    return best;
  };
  long drift = 0;
  for (auto& heading : document.headings) {
    const long found = locate(heading.sourcePosition, drift, heading.title);
    // Not found (a title with a line break, say): the prediction is still
    // the best place to jump to.
    if (found < 0) heading.position = std::clamp(heading.sourcePosition + drift, 0L, size);
    else {
      heading.position = found;
      drift = found - heading.sourcePosition;
    }
  }
  drift = 0;
  for (auto& link : document.links) {
    const long found = locate(link.sourceStart, drift, link.label);
    if (found < 0) {
      link.start = link.end = -1;
      continue;
    }
    drift = found - link.sourceStart;
    link.start = found;
    link.end = found + static_cast<long>(link.label.size());
  }
  drift = 0;
  const std::u16string object(1, char16_t(0xfffc));
  for (auto& picture : document.pictures) {
    const long found = locate(picture.sourcePosition, drift, object);
    if (found < 0) {
      picture.position = -1;
      continue;
    }
    drift = found - picture.sourcePosition;
    picture.position = found;
  }
}

long PredictedPosition(const Document& document, long nativePosition) {
  const auto& headings = document.headings;
  const auto after = std::upper_bound(headings.begin(), headings.end(), nativePosition,
    [](long value, const Heading& heading) { return value < heading.position; });
  if (after == headings.begin()) return std::max(0L, nativePosition);
  const auto& above = *std::prev(after);
  return std::max(0L, nativePosition - (above.position - above.sourcePosition));
}

// ===================== Source lookup =======================

size_t SourceOffset(const Document& document, std::string_view markdown, long position) {
  const auto& marks = document.sources;
  const auto after = std::upper_bound(marks.begin(), marks.end(), position,
    [](long value, const SourceMark& mark) { return value < mark.position; });
  if (after == marks.begin()) return 0;
  const auto& mark = *std::prev(after);
  // Walks on through the run, one reader character per source character,
  // but never past the end of its line: markup and entities can make the
  // two differ, and the line is what matters most.
  size_t offset = std::min(mark.offset, markdown.size());
  for (long left = position - mark.position; left > 0 && offset < markdown.size(); ) {
    const auto byte = static_cast<unsigned char>(markdown[offset]);
    if (byte == '\r' || byte == '\n') break;
    size_t length = 1;
    while (offset + length < markdown.size() && (static_cast<unsigned char>(markdown[offset + length]) & 0xc0) == 0x80) {
      ++length;
    }
    left -= byte >= 0xf0 ? 2 : 1;
    offset += length;
  }
  return offset;
}

SourcePlace LocateSource(std::string_view markdown, size_t offset) {
  SourcePlace place;
  offset = std::min(offset, markdown.size());
  for (size_t i = 0; i < offset; ++i) {
    const auto byte = static_cast<unsigned char>(markdown[i]);
    if (byte == '\r' || byte == '\n') {
      const bool pair = byte == '\r' && i + 1 < markdown.size() && markdown[i + 1] == '\n';
      if (pair && i + 1 >= offset) break;   // the offset is between CR and LF; stay on this line
      if (pair) ++i;
      place.offset += pair ? 2 : 1;
      ++place.line;
      place.column = 1;
      continue;
    }
    if ((byte & 0xc0) == 0x80) continue;    // UTF-8 continuation byte
    const long units = byte >= 0xf0 ? 2 : 1;  // beyond the BMP: a surrogate pair
    place.offset += units;
    place.column += static_cast<size_t>(units);
  }
  return place;
}

} // namespace macmdv::core
