/************************************************************************
 *
 *  MacMDV - Main Application Header
 *
 *  FILE:      MacmdvApp.h
 *
 *  PURPOSE:   The application class that owns the window, the tabs, the
 *             contents sidebar and the reader. Counterpart of the App
 *             struct in WinMDV src/main.cpp.
 *
 *             Everything is hidden behind a pimpl so the AppKit headers
 *             stay out of the rest of the program. Only the .mm files see
 *             Objective-C; the document, settings and tab model under
 *             src/core stay plain C++17 and are tested off the Mac.
 *
 *  Update:    2026.11 Created for MacMDV, port of WinMDV
 *
 ************************************************************************/

#pragma once

#include <memory>

namespace macmdv {

class MacmdvApp {
public:
    MacmdvApp();
    ~MacmdvApp();

    MacmdvApp(const MacmdvApp&) = delete;
    MacmdvApp& operator=(const MacmdvApp&) = delete;

    // Returns the process exit code: 0, or 1 when a --smoke-test failed or
    // the command line was wrong.
    int run(int argc, char** argv);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace macmdv
