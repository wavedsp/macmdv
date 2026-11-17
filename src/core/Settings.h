/************************************************************************
 *
 *  MacMDV - Settings File
 *
 *  FILE:      core/Settings.h
 *
 *  PURPOSE:   A small INI reader and writer for the [MacMDV] section of
 *             settings.ini, kept in ~/Library/Application Support/MacMDV/.
 *             WinMDV keeps the same keys in %USERPROFILE%\.winmdv\
 *             settings.ini through the Win32 profile API; a plain file is
 *             used here rather than NSUserDefaults so the two viewers stay
 *             alike, the file can be read and edited by hand, and the
 *             whole format is testable off the Mac.
 *
 *  Update:    2026.11 Created for MacMDV, port of WinMDV
 *
 ************************************************************************/

#pragma once

#include <filesystem>
#include <map>
#include <string>

namespace macmdv::core {

// One section of key=value pairs, UTF-8. Keys are case-sensitive and kept
// in sorted order on save, so the file diffs cleanly between sessions.
class Settings {
public:
  static constexpr const char* kSection = "MacMDV";

  // A missing or unreadable file gives empty settings; the viewer then
  // starts with its defaults.
  static Settings Load(const std::filesystem::path& file);

  // Writes a temporary file beside the target and renames it over, so a
  // crash mid-save never leaves a truncated settings file. Creates the
  // folder. Throws on failure.
  void Save(const std::filesystem::path& file) const;

  std::string Get(const std::string& key, const std::string& fallback = {}) const;
  // Fallback is also used when the value is not a whole number.
  long GetInt(const std::string& key, long fallback) const;
  void Set(const std::string& key, const std::string& value);
  void SetInt(const std::string& key, long value);
  void Erase(const std::string& key);
  bool Has(const std::string& key) const;
  bool Empty() const { return values_.empty(); }

  // Removes Prefix0, Prefix1 and so on, so a shorter session does not leave
  // stale tab entries behind.
  void EraseNumbered(const std::string& prefix);

  const std::map<std::string, std::string>& Values() const { return values_; }

  // Parsing and formatting without a file, for the tests.
  static Settings Parse(const std::string& text);
  std::string Format() const;

private:
  std::map<std::string, std::string> values_;
};

// The values a fresh profile starts with, as WinMDV's defaults.
Settings DefaultSettings();

// Writes DefaultSettings() when the file is missing or holds no settings,
// so a first run leaves a file the user can find and edit. Returns true
// when it wrote one.
bool CreateDefaultSettings(const std::filesystem::path& file);

} // namespace macmdv::core
