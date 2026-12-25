cmake_minimum_required(VERSION 3.25)
project(Marketta VERSION 1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
foreach(config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${config} "${CMAKE_BINARY_DIR}/bin")
endforeach()
option(MARKETTA_SANITIZE "Use AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(APPLE)
    list(APPEND CMAKE_PREFIX_PATH "/opt/homebrew/opt/qtbase" "/usr/local/opt/qtbase")
endif()
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets PrintSupport Test)
# Remote images and PlantUML need this module. The editor works without it.
find_package(Qt6 6.5 QUIET OPTIONAL_COMPONENTS Network)
qt_standard_project_setup()

function(configure_editor name)
    set_target_properties(${name} PROPERTIES MACOSX_BUNDLE OFF)
    target_compile_definitions(${name} PRIVATE _GLIBCXX_ASSERTIONS
        _LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE)
    if(MSVC)
        target_compile_options(${name} PRIVATE /W4 /WX /permissive-)
    else()
        target_compile_options(${name} PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Werror)
        if(MARKETTA_SANITIZE)
            target_compile_options(${name} PRIVATE -fsanitize=address,undefined
                -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
            target_link_options(${name} PRIVATE -fsanitize=address,undefined)
        endif()
    endif()
endfunction()

# Third-party code builds with its own warnings, hidden from the project's.
add_library(md4c STATIC third_party/md4c/md4c.c third_party/md4c/entity.c)
set_target_properties(md4c PROPERTIES C_STANDARD 99 AUTOMOC OFF)

qt_add_library(writing STATIC src/model.cpp src/translation.cpp src/preferences.cpp src/markup.cpp src/emoji.cpp src/art.cpp src/editor.cpp src/tables.cpp src/syntax.cpp src/highlighter.cpp src/recovery.cpp src/session.cpp src/images.cpp src/inline.cpp src/paragraph.cpp src/structure.cpp src/htmlview.cpp src/folding.cpp src/formula.cpp src/texsymbols.cpp src/chemistry.cpp src/code.cpp src/spelling.cpp src/picker.cpp src/commands.cpp src/fileactions.cpp
    src/blockmenu.cpp src/blocks.cpp src/pairs.cpp src/popups.cpp src/editing.cpp src/tools.cpp
    src/foldertree.cpp
    src/textsearch.cpp src/foldersearch.cpp src/searchpane.cpp src/window.cpp src/chrome.cpp src/chrome.h src/menus.cpp src/files.cpp src/mermaid.cpp src/diagrams.cpp src/typography.cpp src/preferencewindow.cpp src/themes.cpp src/appearance.cpp src/exporting.cpp src/exportthemes.cpp src/exportdialog.cpp src/printstyle.cpp src/documents.cpp src/encodings.cpp src/globs.cpp src/launch.cpp src/openwith.cpp src/outline.cpp src/pandoc.cpp src/tabs.cpp
    src/diagramsource.cpp src/imageline.cpp src/mediatools.cpp src/network.cpp src/uploader.cpp src/viewer.cpp)
if(APPLE)
    enable_language(OBJCXX)
    set_target_properties(writing PROPERTIES OBJCXX_STANDARD 20 OBJCXX_STANDARD_REQUIRED ON
                          OBJCXX_EXTENSIONS OFF)
    target_sources(writing PRIVATE src/mermaid_mac.mm src/spelling_mac.mm src/reveal_mac.mm src/chrome_mac.mm src/lookup_mac.mm src/openwith_mac.mm)
    set_source_files_properties(src/mermaid_mac.mm src/spelling_mac.mm src/reveal_mac.mm src/chrome_mac.mm src/lookup_mac.mm src/openwith_mac.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
    target_link_libraries(writing PRIVATE "-framework JavaScriptCore" "-framework AppKit"
                          "-framework UniformTypeIdentifiers")
    qt_add_resources(writing diagrams PREFIX "/" FILES third_party/mermaid/dist/mermaid.min.js
                     third_party/mermaid/LICENSE third_party/mermaid/THIRD_PARTY_NOTICES
                     third_party/vega/vega.min.js third_party/vega/vega-lite.min.js
                     third_party/vega/LICENSE third_party/vega/LICENSE-vega-lite
                     third_party/vega/THIRD_PARTY_NOTICES)
else()
    target_sources(writing PRIVATE src/reveal.cpp)
endif()
target_include_directories(writing PUBLIC src)
target_link_libraries(writing PUBLIC Qt6::Widgets Qt6::PrintSupport PRIVATE md4c)
if(TARGET Qt6::Network)
    target_link_libraries(writing PRIVATE Qt6::Network)
    target_compile_definitions(writing PRIVATE MARKETTA_NETWORK)
endif()
qt_add_resources(writing data PREFIX "/" FILES third_party/gemoji/emoji.txt
                 third_party/katex-fonts/KaTeX_AMS-Regular.ttf
                 third_party/katex-fonts/KaTeX_Caligraphic-Regular.ttf
                 third_party/katex-fonts/KaTeX_Fraktur-Regular.ttf
                 third_party/katex-fonts/KaTeX_Main-Bold.ttf
                 third_party/katex-fonts/KaTeX_Main-Regular.ttf
                 third_party/katex-fonts/KaTeX_Math-Italic.ttf
                 third_party/katex-fonts/KaTeX_SansSerif-Regular.ttf
                 third_party/katex-fonts/KaTeX_Size1-Regular.ttf
                 third_party/katex-fonts/KaTeX_Size2-Regular.ttf
                 third_party/katex-fonts/KaTeX_Size3-Regular.ttf
                 third_party/katex-fonts/KaTeX_Size4-Regular.ttf
                 third_party/katex-fonts/KaTeX_Typewriter-Regular.ttf)
file(GLOB translations CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" src/translations/*.txt)
qt_add_resources(writing translations PREFIX "/translations" BASE src/translations FILES ${translations})
qt_add_resources(writing chrome PREFIX "/chrome" BASE src/chrome FILES
                 src/chrome/up.png src/chrome/up@2x.png src/chrome/down.png src/chrome/down@2x.png
                 src/chrome/left.png src/chrome/left@2x.png src/chrome/right.png src/chrome/right@2x.png
                 src/chrome/clear.png src/chrome/clear@2x.png
                 src/chrome/check-light.png src/chrome/check-light@2x.png
                 src/chrome/check-dark.png src/chrome/check-dark@2x.png)
configure_editor(writing)
qt_add_executable(marketta src/main.cpp)
if(APPLE)
    # tools/icon.py draws the icon.
    target_sources(marketta PRIVATE src/icon/marketta.icns)
    set_source_files_properties(src/icon/marketta.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
else()
    qt_add_resources(marketta icon PREFIX "/icon" BASE src/icon FILES
                     src/icon/marketta-32.png src/icon/marketta-64.png src/icon/marketta-256.png)
endif()
if(WIN32)
    enable_language(RC)
    target_sources(marketta PRIVATE src/icon/marketta.rc)
    # Without this a console opens beside the window.
    set_target_properties(marketta PROPERTIES WIN32_EXECUTABLE ON)
endif()
target_link_libraries(marketta PRIVATE writing)
configure_editor(marketta)
if(APPLE)
    # Finder offers only app bundles under "Open With".
    set_target_properties(marketta PROPERTIES MACOSX_BUNDLE ON OUTPUT_NAME Marketta
                          MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/src/Info.plist.in"
                          LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/Info.plist.in")
    # The command keeps its short path. Through a link, macOS would not see the bundle.
    file(GENERATE OUTPUT "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/marketta"
         CONTENT "#!/bin/sh\nexec \"$(dirname \"$0\")/Marketta.app/Contents/MacOS/Marketta\" \"$@\"\n"
         FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE
                          WORLD_READ WORLD_EXECUTE)
endif()
enable_testing()
set(test_platform offscreen)
if(WIN32)
    # There, Qt has no fonts without a screen.
    set(test_platform windows)
endif()
foreach(suite writing_tests export_tests safety_tests image_tests syntax_tests math_tests code_tests spelling_tests command_tests folder_tests search_tests preferences_tests theme_tests exporting_tests files_tests ui_tests editing_tests blocks_tests media_tests translation_tests)
    qt_add_executable(${suite} tests/${suite}.cpp)
    target_link_libraries(${suite} PRIVATE writing Qt6::Test)
    configure_editor(${suite})
    # On Windows, only a console program shows what failed.
    set_target_properties(${suite} PROPERTIES WIN32_EXECUTABLE OFF)
    add_test(NAME ${suite} COMMAND ${suite})
    # Numbers in names sort by value only in a real language.
    set_tests_properties(${suite} PROPERTIES ENVIRONMENT
                         "QT_QPA_PLATFORM=${test_platform};LANG=en_US.UTF-8")
    if(WIN32)
        # They share the clipboard and the active window.
        set_tests_properties(${suite} PROPERTIES RESOURCE_LOCK desktop)
    endif()
endforeach()
# Python checks the lists of texts. It is not needed to build the editor.
find_package(Python3 QUIET COMPONENTS Interpreter)
target_compile_definitions(translation_tests PRIVATE MARKETTA_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}"
                           MARKETTA_PYTHON="${Python3_EXECUTABLE}")
if(TARGET Qt6::Network)
    target_link_libraries(media_tests PRIVATE Qt6::Network)
    target_compile_definitions(media_tests PRIVATE MARKETTA_NETWORK)
endif()

# Keg-only Qt installations can advertise a different global plugin directory.
if(APPLE AND TARGET Qt6::QCocoaIntegrationPlugin)
    foreach(place "" "Marketta.app/Contents/Resources/")
        file(GENERATE OUTPUT "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/${place}qt.conf"
             CONTENT "[Paths]\nPlugins=$<TARGET_FILE_DIR:Qt6::QCocoaIntegrationPlugin>/..\n")
    endforeach()
endif()

# "cmake --install" makes a folder that runs without an installed Qt.
include(GNUInstallDirs)
install(TARGETS marketta BUNDLE DESTINATION . RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(APPLE)
    # The one from the build has the path of Qt on this computer.
    install(CODE "file(REMOVE \"\${CMAKE_INSTALL_PREFIX}/Marketta.app/Contents/Resources/qt.conf\")")
    set(licenses Marketta.app/Contents/Resources/licenses)
else()
    set(licenses licenses)
endif()
install(FILES LICENSE CREDITS.md DESTINATION ${licenses})
install(DIRECTORY third_party DESTINATION ${licenses}
        FILES_MATCHING PATTERN "LICENSE*" PATTERN "THIRD_PARTY_NOTICES" PATTERN "*GPL-3.0.txt")
if(UNIX AND NOT APPLE)
    install(FILES src/marketta.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES src/icon/marketta-256.png RENAME marketta.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps)
endif()
qt_generate_deploy_app_script(TARGET marketta OUTPUT_SCRIPT deploy NO_TRANSLATIONS
                              NO_UNSUPPORTED_PLATFORM_ERROR)
install(SCRIPT ${deploy})
if(APPLE)
    # The deploy tool changes the program, and Apple silicon runs only what is signed.
    install(CODE "execute_process(COMMAND codesign --force --deep --sign -
                  \"\${CMAKE_INSTALL_PREFIX}/Marketta.app\" COMMAND_ERROR_IS_FATAL ANY)")
endif()
