/************************************************************************
 *
 *  MacMDV - Test Support
 *
 *  FILE:      tests/TestSupport.h
 *
 *  PURPOSE:   The small pieces the three test programs share: a throwing
 *             Check, a scratch folder beside the test binary, and RtfText,
 *             a reader that turns MacMDV's RTF into the plain text Cocoa's
 *             RTF reader is expected to hold.
 *
 *             WinMDV's test feeds its RTF to a real RichEdit control. There
 *             is no Cocoa off the Mac, so RtfText stands in: it is strict
 *             (unbalanced groups, unknown escapes and stray bytes fail the
 *             test), which proves the RTF is well formed, and it applies
 *             Cocoa's text model (a paragraph or table cell ends in '\n',
 *             \line is U+2028, a row adds nothing), which checks the
 *             renderer's predicted positions. The Mac smoke test then checks
 *             the same positions against the real NSTextView.
 *
 *  Update:    2026.11 Created for MacMDV, port of WinMDV
 *
 ************************************************************************/

#pragma once

#include <cctype>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unistd.h>

namespace macmdv::test {

inline void Check(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

/*****************************************************************************
 * ScratchDir
 *
 * A folder in the working directory (the build tree under CTest), removed
 * again on destruction, so the tests never write outside the build.
 *
 *****************************************************************************/
class ScratchDir {
public:
  explicit ScratchDir(const std::string& name)
    : path_(std::filesystem::current_path() / (name + "-" + std::to_string(::getpid()))) {
    std::filesystem::remove_all(path_);
    std::filesystem::create_directories(path_);
  }
  ~ScratchDir() {
    std::error_code ignored;
    std::filesystem::remove_all(path_, ignored);
  }
  ScratchDir(const ScratchDir&) = delete;
  ScratchDir& operator=(const ScratchDir&) = delete;
  const std::filesystem::path& Path() const { return path_; }

private:
  std::filesystem::path path_;
};

/*****************************************************************************
 * RtfText
 *
 * Only the subset MacMDV writes is accepted; anything else throws, so a
 * renderer change that emits something new is noticed here first.
 *
 *****************************************************************************/
inline std::u16string RtfText(const std::string& rtf) {
  std::u16string text;
  int depth = 0;
  int skipDepth = 0;            // inside a font or colour table when non-zero
  size_t skipNext = 0;          // fallback characters after \u, per \uc1
  bool started = false;
  for (size_t i = 0; i < rtf.size(); ++i) {
    const char ch = rtf[i];
    if (ch == '{') {
      ++depth;
      started = true;
      continue;
    }
    if (ch == '}') {
      Check(depth > 0, "RTF closes a group it never opened");
      if (skipDepth == depth) skipDepth = 0;
      --depth;
      Check(depth > 0 || i + 1 == rtf.size(), "RTF has text after the final group");
      continue;
    }
    Check(started, "RTF does not start with a group");
    if (ch == '\r' || ch == '\n') continue;       // line breaks in RTF source are not text
    if (ch == '\\') {
      Check(i + 1 < rtf.size(), "RTF ends in a backslash");
      const char next = rtf[i + 1];
      if (next == '\\' || next == '{' || next == '}') {
        if (!skipDepth) {
          if (skipNext) --skipNext;
          else text += static_cast<char16_t>(next);
        }
        ++i;
        continue;
      }
      Check(std::isalpha(static_cast<unsigned char>(next)) != 0, "RTF uses a control symbol MacMDV never writes");
      size_t end = i + 1;
      while (end < rtf.size() && std::isalpha(static_cast<unsigned char>(rtf[end]))) ++end;
      const std::string word = rtf.substr(i + 1, end - i - 1);
      size_t numberEnd = end;
      if (numberEnd < rtf.size() && rtf[numberEnd] == '-') ++numberEnd;
      while (numberEnd < rtf.size() && std::isdigit(static_cast<unsigned char>(rtf[numberEnd]))) ++numberEnd;
      const std::string number = rtf.substr(end, numberEnd - end);
      i = numberEnd - 1;
      if (i + 1 < rtf.size() && rtf[i + 1] == ' ') ++i;   // the delimiting space belongs to the word
      if (word == "fonttbl" || word == "colortbl") {
        skipDepth = depth;
        continue;
      }
      if (skipDepth) continue;
      if (word == "par" || word == "cell") text += u'\n';
      else if (word == "line") text += char16_t(0x2028);
      else if (word == "tab") text += u'\t';
      else if (word == "u") {
        Check(!number.empty() && number[0] != '-', "\\u must be unsigned for Cocoa");
        const unsigned long value = std::stoul(number);
        Check(value <= 0xffff, "\\u value out of range");
        text += static_cast<char16_t>(value);
        skipNext = 1;
      }
      continue;
    }
    if (skipDepth) continue;
    Check(static_cast<unsigned char>(ch) >= 32 && static_cast<unsigned char>(ch) < 127, "RTF contains a raw non-ASCII byte");
    if (skipNext) {
      --skipNext;
      continue;
    }
    text += static_cast<char16_t>(ch);
  }
  Check(depth == 0, "RTF groups are not balanced");
  return text;
}

} // namespace macmdv::test
