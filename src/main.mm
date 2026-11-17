/************************************************************************
 *
 *  MacMDV - MD File Viewer for macOS, Cocoa port of WinMDV
 *
 *  FILE:      main.mm
 *
 *  PURPOSE:   Entry point. Mirrors WinMDV's wWinMain: build the
 *             application object and hand control to it. Files named on
 *             the command line are passed through; files opened from the
 *             Finder arrive later as open-document events.
 *
 *  Update:    2026.11 Created for MacMDV, port of WinMDV
 *
 ************************************************************************/

#include "MacmdvApp.h"

/*****************************************************************************
 * main
 *
 * Creates the application object and runs it. Everything that touches AppKit
 * lives behind MacmdvApp so this file stays trivially portable.
 *
 *****************************************************************************/
int main(int argc, char** argv)
{
    macmdv::MacmdvApp app;
    return app.run(argc, argv);
}
