cmake_minimum_required(VERSION 3.24)

# The GUI is Objective-C++ and only exists on macOS. The document, settings
# and tab model are plain C++17, so they and the tests build anywhere, which
# keeps the core honest. MD4C is C on every platform.
if(APPLE)
    project(macmdv VERSION 1.0.0 LANGUAGES C CXX OBJCXX)
else()
    project(macmdv VERSION 1.0.0 LANGUAGES C CXX)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_XCODE_SCHEME_DEBUG_DOCUMENT_VERSIONING OFF)

option(MACMDV_WARNINGS_AS_ERRORS "Treat warnings in MacMDV's own C++ code as errors" ON)

if(APPLE)
    set(CMAKE_OBJCXX_STANDARD 17)
    set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
    # Apple silicon and Intel. Drop to one architecture to halve build time.
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64")
    endif()
    if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
        set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0")
    endif()
endif()

# ---------------------------------------------------------------------------
# MD4C - the Markdown parser, pinned to the same commit and hash as WinMDV.
# ---------------------------------------------------------------------------
include(FetchContent)
FetchContent_Declare(md4c
    URL https://codeload.github.com/mity/md4c/tar.gz/7fc1815a5eeba2af7d6120a76202bf59f3b6e6e4
    URL_HASH SHA256=924d9a5443b7fa44a341feb027ae7bfd5db7696278920b17474799dce06ed959
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR unused
)
FetchContent_MakeAvailable(md4c)
add_library(macmdv_parser STATIC
    "${md4c_SOURCE_DIR}/src/md4c.c"
    "${md4c_SOURCE_DIR}/src/entity.c"
)
target_include_directories(macmdv_parser PUBLIC "${md4c_SOURCE_DIR}/src")
set_target_properties(macmdv_parser PROPERTIES POSITION_INDEPENDENT_CODE ON)

set(MACMDV_CXX_WARNINGS
    $<$<CXX_COMPILER_ID:MSVC>:/W4>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall;-Wextra;-Wpedantic>
)
if(MACMDV_WARNINGS_AS_ERRORS)
    list(APPEND MACMDV_CXX_WARNINGS
        $<$<CXX_COMPILER_ID:MSVC>:/WX>
        $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Werror>
    )
endif()

# ---------------------------------------------------------------------------
# macmdv_core - portable renderer, settings file and tab model.
# No toolkit headers here. If this list ever needs a UI header, something has
# leaked into the wrong layer.
# ---------------------------------------------------------------------------
add_library(macmdv_core STATIC
    src/core/Emoji.cpp
    src/core/Highlight.cpp
    src/core/MdDocument.cpp
    src/core/Settings.cpp
    src/core/TabModel.cpp
)
target_include_directories(macmdv_core PUBLIC src)
target_link_libraries(macmdv_core PUBLIC macmdv_parser)
target_compile_options(macmdv_core PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${MACMDV_CXX_WARNINGS}>)
target_compile_definitions(macmdv_core PUBLIC MACMDV_VERSION="${PROJECT_VERSION}")

# ---------------------------------------------------------------------------
# macmdv - the AppKit application bundle.
# ---------------------------------------------------------------------------
if(APPLE)
    # The artwork is WinMDV's own: assets/macmdv.png is assets/macmdv.svg
    # (a byte-identical copy of winmdv.svg) rendered at 1024 x 1024. sips
    # scales it to every size the iconset needs and iconutil packs them.
    set(MACMDV_APP_ICON_SOURCE "${CMAKE_SOURCE_DIR}/assets/macmdv.png")
    set(MACMDV_APP_ICONSET "${CMAKE_CURRENT_BINARY_DIR}/MacMDV.iconset")
    set(MACMDV_APP_ICON "${CMAKE_CURRENT_BINARY_DIR}/MacMDV.icns")
    find_program(MACMDV_SIPS_EXECUTABLE sips REQUIRED)
    find_program(MACMDV_ICONUTIL_EXECUTABLE iconutil REQUIRED)

    add_custom_command(
        OUTPUT "${MACMDV_APP_ICON}"
        COMMAND "${CMAKE_COMMAND}" -E rm -rf "${MACMDV_APP_ICONSET}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${MACMDV_APP_ICONSET}"
        COMMAND "${MACMDV_SIPS_EXECUTABLE}" -z 16 16 "${MACMDV_APP_ICON_SOURCE}" --out "${MACMDV_APP_ICONSET}/icon_16x16.png"
        COMMAND "${MACMDV_SIPS_EXECUTABLE}" -z 32 32 "${MACMDV_APP_ICON_SOURCE}" --out "${MACMDV_APP_ICONSET}/icon_16x16@2x.png"
        COMMAND "${MACMDV_SIPS_EXECUTABLE}" -z 32 32 "${MACMDV_APP_ICON_SOURCE}" --out "${MACMDV_APP_ICONSET}/icon_32x32.png"
        COMMAND "${MACMDV_SIPS_EXECUTABLE}" -z 64 64 "${MACMDV_APP_ICON_SOURCE}" --out "${MACMDV_APP_ICONSET}/icon_32x32@2x.png"
        COMMAND "${MACMDV_SIPS_EXECUTABLE}" -z 128 128 "${MACMDV_APP_ICON_SOURCE}" --out "${MACMDV_APP_ICONSET}/icon_128x128.png"
        COMMAND "${MACMDV_SIPS_EXECUTABLE}" -z 256 256 "${MACMDV_APP_ICON_SOURCE}" --out "${MACMDV_APP_ICONSET}/icon_128x128@2x.png"
        COMMAND "${MACMDV_SIPS_EXECUTABLE}" -z 256 256 "${MACMDV_APP_ICON_SOURCE}" --out "${MACMDV_APP_ICONSET}/icon_256x256.png"
        COMMAND "${MACMDV_SIPS_EXECUTABLE}" -z 512 512 "${MACMDV_APP_ICON_SOURCE}" --out "${MACMDV_APP_ICONSET}/icon_256x256@2x.png"
        COMMAND "${MACMDV_SIPS_EXECUTABLE}" -z 512 512 "${MACMDV_APP_ICON_SOURCE}" --out "${MACMDV_APP_ICONSET}/icon_512x512.png"
        COMMAND "${MACMDV_SIPS_EXECUTABLE}" -z 1024 1024 "${MACMDV_APP_ICON_SOURCE}" --out "${MACMDV_APP_ICONSET}/icon_512x512@2x.png"
        COMMAND "${MACMDV_ICONUTIL_EXECUTABLE}" -c icns "${MACMDV_APP_ICONSET}" -o "${MACMDV_APP_ICON}"
        DEPENDS "${MACMDV_APP_ICON_SOURCE}"
        COMMENT "Generating MacMDV application icon"
        VERBATIM
    )

    add_executable(macmdv MACOSX_BUNDLE
        src/main.mm
        src/MacmdvApp.mm
        src/HelpWindow.mm
        "${MACMDV_APP_ICON}"
        LICENSE
        THIRD_PARTY_NOTICES.md
    )
    target_link_libraries(macmdv PRIVATE macmdv_core)
    target_compile_options(macmdv PRIVATE
        $<$<COMPILE_LANGUAGE:OBJCXX>:-Wall;-Wextra;-fobjc-arc>
    )

    # Everything below ships with macOS; MD4C is the only third party code.
    target_link_libraries(macmdv PRIVATE
        "-framework Cocoa"
        "-framework ApplicationServices"
        "-framework UniformTypeIdentifiers"
    )

    # The COMPILE_LANGUAGE generator expression above is ignored by the Xcode
    # generator, which would then compile the ARC code under manual retain and
    # release. Set the build setting as well so macmdv.xcodeproj matches the
    # command line build.
    set_target_properties(macmdv PROPERTIES
        XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC YES
        XCODE_GENERATE_SCHEME YES
        OUTPUT_NAME "MacMDV"
        MACOSX_BUNDLE_BUNDLE_NAME "MacMDV"
        MACOSX_BUNDLE_GUI_IDENTIFIER "org.tianwang.macmdv"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_COPYRIGHT "Copyright 2026 Tian Wang"
        MACOSX_BUNDLE_ICON_FILE "MacMDV.icns"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/src/Info.plist.in"
    )

    set_source_files_properties("${MACMDV_APP_ICON}" PROPERTIES
        GENERATED TRUE
        MACOSX_PACKAGE_LOCATION "Resources"
    )
    # The licences travel inside the bundle, as WinMDV copies them beside
    # the executable.
    set_source_files_properties(LICENSE THIRD_PARTY_NOTICES.md PROPERTIES
        MACOSX_PACKAGE_LOCATION "Resources"
    )
    # Finder shows the bundle directory's date, which a relink does not
    # change, so stamp the bundle whenever the app is rebuilt.
    add_custom_command(TARGET macmdv POST_BUILD
        COMMAND touch "$<TARGET_BUNDLE_DIR:macmdv>"
        VERBATIM
    )
endif()

# ---------------------------------------------------------------------------
# Tests - portable, so they run on the Mac and on Linux.
# ---------------------------------------------------------------------------
include(CTest)
if(BUILD_TESTING)
    if(APPLE)
        add_executable(macmdv_readertests tests/ReaderTests.mm src/HelpWindow.mm)
        target_compile_options(macmdv_readertests PRIVATE -Wall -Wextra -fobjc-arc)
        target_link_libraries(macmdv_readertests PRIVATE macmdv_core
            "-framework Cocoa" "-framework ApplicationServices" "-framework UniformTypeIdentifiers")
        add_test(NAME macmdv_readertests COMMAND macmdv_readertests)
        set_tests_properties(macmdv_readertests PROPERTIES TIMEOUT 30)
    endif()
    foreach(test_name DocumentTests SettingsTests TabModelTests)
        string(TOLOWER "${test_name}" test_target)
        add_executable(macmdv_${test_target} tests/${test_name}.cpp)
        target_link_libraries(macmdv_${test_target} PRIVATE macmdv_core)
        target_compile_options(macmdv_${test_target} PRIVATE ${MACMDV_CXX_WARNINGS})
        add_test(NAME macmdv_${test_target} COMMAND macmdv_${test_target})
    endforeach()
endif()
