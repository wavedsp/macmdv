/************************************************************************
 *
 *  MacMDV - Settings File
 *
 *  FILE:      core/Settings.cpp
 *
 *  PURPOSE:   INI parsing and atomic saving for settings.ini. Values are
 *             escaped (\\, \n, \r, \t, and \s for a space at either end)
 *             so a path or a list of folded headings can never break the
 *             one-line-per-key format or lose whitespace to trimming.
 *
 *  Update:    2026.11 Created for MacMDV, port of WinMDV
 *
 ************************************************************************/

#include "core/Settings.h"

#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace macmdv::core {

namespace {

std::string Trim(const std::string& text) {
  const auto first = text.find_first_not_of(" \t\r");
  if (first == std::string::npos) return {};
  const auto last = text.find_last_not_of(" \t\r");
  return text.substr(first, last - first + 1);
}

// Tabs are escaped, and spaces at either end, because the reader trims
// both from every value.
std::string Escape(const std::string& value) {
  std::string result;
  for (size_t i = 0; i < value.size(); ++i) {
    const char ch = value[i];
    const bool edge = i == 0 || i + 1 == value.size();
    if (ch == '\\') result += "\\\\";
    else if (ch == '\n') result += "\\n";
    else if (ch == '\r') result += "\\r";
    else if (ch == '\t') result += "\\t";
    else if (ch == ' ' && edge) result += "\\s";
    else result += ch;
  }
  return result;
}

std::string Unescape(const std::string& value) {
  std::string result;
  for (size_t i = 0; i < value.size(); ++i) {
    const bool escape = value[i] == '\\' && i + 1 < value.size();
    if (!escape) {
      result += value[i];
      continue;
    }
    const char next = value[++i];
    if (next == 'n') result += '\n';
    else if (next == 'r') result += '\r';
    else if (next == 't') result += '\t';
    else if (next == 's') result += ' ';
    else result += next;
  }
  return result;
}

} // namespace

/*****************************************************************************
 * Parse
 *
 * Only the [MacMDV] section is read; other sections and lines without '='
 * are ignored rather than rejected, so a hand edit gone slightly wrong
 * loses one key, not the whole profile. Keys before any section header are
 * taken too, for a file written by hand without one.
 *
 *****************************************************************************/
Settings Settings::Parse(const std::string& text) {
  Settings settings;
  std::istringstream input(text.compare(0, 3, "\xef\xbb\xbf") == 0 ? text.substr(3) : text);
  std::string line;
  bool inSection = true;
  while (std::getline(input, line)) {
    const auto trimmed = Trim(line);
    if (trimmed.empty() || trimmed[0] == ';' || trimmed[0] == '#') continue;
    if (trimmed[0] == '[') {
      inSection = trimmed == std::string("[") + kSection + "]";
      continue;
    }
    const auto equals = trimmed.find('=');
    if (!inSection || equals == std::string::npos) continue;
    const auto key = Trim(trimmed.substr(0, equals));
    if (!key.empty()) settings.values_[key] = Unescape(Trim(trimmed.substr(equals + 1)));
  }
  return settings;
}

std::string Settings::Format() const {
  std::string text = std::string("[") + kSection + "]\n";
  for (const auto& [key, value] : values_) text += key + "=" + Escape(value) + "\n";
  return text;
}

Settings Settings::Load(const std::filesystem::path& file) {
  std::ifstream input(file, std::ios::binary);
  if (!input) return {};
  std::ostringstream text;
  text << input.rdbuf();
  return Parse(text.str());
}

/*****************************************************************************
 * Save
 *
 * The rename is atomic on the same volume, which the temporary file beside
 * the target guarantees.
 *
 *****************************************************************************/
void Settings::Save(const std::filesystem::path& file) const {
  std::error_code error;
  if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), error);
  if (error) throw std::runtime_error("Cannot create the settings folder.");
  auto temporary = file;
  temporary += ".tmp";
  {
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    output << Format();
    output.flush();
    if (!output) throw std::runtime_error("Cannot write the settings file.");
  }
  std::filesystem::rename(temporary, file, error);
  if (error) {
    std::filesystem::remove(temporary, error);
    throw std::runtime_error("Cannot replace the settings file.");
  }
}

std::string Settings::Get(const std::string& key, const std::string& fallback) const {
  const auto found = values_.find(key);
  return found == values_.end() ? fallback : found->second;
}

long Settings::GetInt(const std::string& key, long fallback) const {
  const auto found = values_.find(key);
  if (found == values_.end() || found->second.empty()) return fallback;
  const char* begin = found->second.c_str();
  char* end = nullptr;
  errno = 0;
  const long value = std::strtol(begin, &end, 10);
  const bool whole = end != begin && *end == '\0' && errno == 0;
  return whole ? value : fallback;
}

void Settings::Set(const std::string& key, const std::string& value) { values_[key] = value; }
void Settings::SetInt(const std::string& key, long value) { values_[key] = std::to_string(value); }
void Settings::Erase(const std::string& key) { values_.erase(key); }
bool Settings::Has(const std::string& key) const { return values_.count(key) != 0; }

/*****************************************************************************
 * EraseNumbered
 *
 * Matches only the prefix followed by digits, so erasing "File" leaves a
 * key such as "FileDialogFolder" alone.
 *
 *****************************************************************************/
void Settings::EraseNumbered(const std::string& prefix) {
  for (auto it = values_.begin(); it != values_.end();) {
    const auto& key = it->first;
    const bool numbered = key.size() > prefix.size() && key.compare(0, prefix.size(), prefix) == 0 &&
      key.find_first_not_of("0123456789", prefix.size()) == std::string::npos;
    if (numbered) it = values_.erase(it);
    else ++it;
  }
}

/*****************************************************************************
 * DefaultSettings
 *
 * No tabs, contents shown, a 280 point sidebar and the dark theme at
 * normal text size, as a first WinMDV run.
 *
 *****************************************************************************/
Settings DefaultSettings() {
  Settings settings;
  settings.SetInt("Count", 0);
  settings.SetInt("Active", -1);
  settings.SetInt("SidebarWidth", 280);
  settings.SetInt("TocVisible", 1);
  settings.Set("Theme", "dark");
  settings.SetInt("TextScale", 100);
  return settings;
}

bool CreateDefaultSettings(const std::filesystem::path& file) {
  const auto existing = Settings::Load(file);
  if (!existing.Empty()) return false;
  DefaultSettings().Save(file);
  return true;
}

} // namespace macmdv::core
