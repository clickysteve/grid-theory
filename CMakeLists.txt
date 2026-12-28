cmake_minimum_required(VERSION 3.22)
# -----------------------------------------------------------------------------
# VERSION — the single source of truth. JUCE feeds PROJECT_VERSION into every
# plugin bundle's metadata AND into JucePlugin_VersionString, which the editor
# paints next to the logo. Bump it on every batch of changes so a running
# plugin can be identified at a glance.
#
# Convention while in development: bump MINOR per feature batch, PATCH for a
# fix-only pass. Do NOT go to 1.0.0 until Steve says we are cutting a release.
#
#   0.1.0  chord assist, left rail, MIDI drag-export, song-layer retrigger,
#          creative tools, compiler-warning cleanup
#   0.2.0  LFOs promoted out of Settings into the left rail, live version
#          readout, eraser tool
#   0.3.1  README split into usage guide (README.md) + build instructions
#          (BUILDING.md), local paths scrubbed
# -----------------------------------------------------------------------------
project(GridTheory VERSION 0.34.0 LANGUAGES C CXX)
# NB: C is required alongside CXX because juce_graphics pulls in SheenBidi,
# which is a C library. Without `C` here, CMake never generates a C compile
# rule and the linker chokes on the missing juce_graphics_Sheenbidi.c.o.

# ---------- macOS universal binary (Intel + Apple Silicon) ----------
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
    # 12.0 is the oldest target current Xcode (27.x) will build for.
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "" FORCE)
endif()

# Dev builds copy each plugin into ~/Library/Audio/Plug-Ins after building.
# tools/package-macos.sh turns this off so a release build never overwrites
# (or creates) dev copies that would shadow the installed plugins.
option(GT_COPY_PLUGIN_AFTER_BUILD "Copy plugins to ~/Library/Audio/Plug-Ins after build" ON)

# ---------- JUCE ----------
# JUCE is expected as a sibling-level clone (or symlink) at ./JUCE.
# See README for setup. This repo deliberately doesn't vendor JUCE.
add_subdirectory(JUCE)

# ---------- Embedded fonts (UI themes) ----------
# SIL OFL typefaces used by the alternative UI themes (Source/UI/Theme.cpp).
# Licences sit next to the font files in Resources/Fonts.
file(GLOB GT_FONT_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Fonts/*.ttf")
juce_add_binary_data(GridTheoryFonts SOURCES ${GT_FONT_FILES})
set_target_properties(GridTheoryFonts PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ---------- Two plugin targets sharing the same source ----------
#
# We ship Grid Theory in BOTH AU formats so the user can pick the workflow
# that fits the moment:
#
#   "Grid Theory"         (aumi, MIDI FX slot)        — single-track,
#       drives the synth in the same Software Instrument track. Best for
#       just playing sequences and bouncing AUDIO normally.
#
#   "Grid Theory Capture" (aumu, Instrument slot)     — same plugin, but
#       lives in the Instrument slot so its generated MIDI can be captured
#       as an editable region. Also the source target for the VST3/CLAP
#       builds used by every DAW without a MIDI FX slot.
#
# Both share source files. JUCE's per-target defines (JucePlugin_IsSynth)
# select the right buses-properties at compile time inside the processor.

# The aumi MIDI FX variant is macOS/Logic-only — there is no VST3 equivalent
# of Logic's MIDI FX slot, so this target simply doesn't exist elsewhere.
if(APPLE)
    juce_add_plugin(GridTheory
        COMPANY_NAME             "AMFAS"
        IS_SYNTH                 FALSE
        IS_MIDI_EFFECT           TRUE
        NEEDS_MIDI_INPUT         TRUE
        NEEDS_MIDI_OUTPUT        TRUE
        EDITOR_WANTS_KEYBOARD_FOCUS TRUE
        PLUGIN_MANUFACTURER_CODE Amfs
        PLUGIN_CODE              GrdT
        FORMATS                  AU
        PRODUCT_NAME             "Grid Theory"
        DESCRIPTION              "Probabilistic step sequencer of step sequencers - MIDI FX"
        BUNDLE_ID                "com.amfas.gridtheory"
        AU_MAIN_TYPE             "kAudioUnitType_MIDIProcessor"
        COPY_PLUGIN_AFTER_BUILD  ${GT_COPY_PLUGIN_AFTER_BUILD}
    )
endif()

# The Instrument variant — named "Capture" because that's what it's FOR:
# (a) in Logic, it sits in the Instrument slot so its generated MIDI can be
#     captured as an editable region (Logic won't record MIDI FX output);
# (b) it's the vehicle for every non-Logic DAW — VST3/CLAP have no MIDI FX
#     slot, so Ableton/Bitwig/Reaper host it as an instrument on one track
#     and route its MIDI to a synth track (DESIGN.md section 12.6).
# PLUGIN_CODE stays GrdI so existing Logic sessions keep loading it.
set(GT_INST_FORMATS VST3)
if(APPLE)
    list(PREPEND GT_INST_FORMATS AU)
endif()

juce_add_plugin(GridTheoryInst
    COMPANY_NAME             "AMFAS"
    IS_SYNTH                 TRUE
    IS_MIDI_EFFECT           FALSE
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    PLUGIN_MANUFACTURER_CODE Amfs
    PLUGIN_CODE              GrdI
    FORMATS                  ${GT_INST_FORMATS}
    # No parentheses in PRODUCT_NAME — they break the shell-quoting in
    # CMake-generated post-build scripts.
    PRODUCT_NAME             "Grid Theory Capture"
    DESCRIPTION              "Grid Theory as an instrument - capture its MIDI as regions, or host it in DAWs without a MIDI FX slot"
    BUNDLE_ID                "com.amfas.gridtheory.capture"
    AU_MAIN_TYPE             "kAudioUnitType_MusicDevice"
    COPY_PLUGIN_AFTER_BUILD  ${GT_COPY_PLUGIN_AFTER_BUILD}
)

# ---------- Shared source / config helper ----------
# Two plugin targets (aumi + aumu) share the SAME .cpp files, include paths,
# JUCE modules, and warning policy. Wrapping it all in a function keeps
# the CMakeLists short and avoids duplication.
function(grid_theory_configure_target T)
    target_sources(${T}
        PRIVATE
            Source/PluginProcessor.cpp
            Source/PluginEditor.cpp
            Source/Sequencer.cpp
            Source/LFOEngine.cpp
            Source/PatternHelpers.cpp
            Source/Generators.cpp
            Source/NewMaterial.cpp
            Source/Progression.cpp
            Source/ScaleNames.cpp
            Source/SongTools.cpp
            Source/InstrumentProfiles.cpp
            Source/Breakery.cpp
            Source/MidiExport.cpp
            Source/MidiTake.cpp
            Source/MidiImport.cpp
            Source/AsHeard.cpp
            Source/Forecast.cpp
            Source/PluginEditorMidi.cpp
            Source/PluginEditorPlay.cpp
            Source/PluginEditorPerform.cpp
            Source/PluginEditorActs.cpp
            Source/PluginEditorHarmony.cpp
            Source/Controllers/ControllerHub.cpp
            Source/Controllers/LaunchpadSurface.cpp
            Source/Controllers/LinnStrumentGrid.cpp
            Source/UI/ActGridComponent.cpp
            Source/UI/BlockComponent.cpp
            Source/UI/ActsPanelComponent.cpp
            Source/UI/ContextMenus.cpp
            Source/UI/SongComponent.cpp
            Source/UI/SettingsPanel.cpp
            Source/UI/SequenceViews.cpp
            Source/UI/LfoPanel.cpp
            Source/UI/Theme.cpp
    )
    target_include_directories(${T} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)
    target_compile_features    (${T} PRIVATE cxx_std_17)

    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|AppleClang|GNU")
        target_compile_options(${T} PRIVATE -Wno-sign-conversion)
        # Hosts call us on threads with 512 KB of stack, and a Project is ~550 KB.
        # With LTO this shows up as a linker warning.
        target_compile_options(${T} PRIVATE -Wframe-larger-than=65536)
    endif()

    target_compile_definitions(${T}
        PUBLIC
            JUCE_VST3_CAN_REPLACE_VST2=0
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            JUCE_DISPLAY_SPLASH_SCREEN=0
            JUCE_REPORT_APP_USAGE=0
    )

    juce_generate_juce_header(${T})

    target_link_libraries(${T}
        PRIVATE
            GridTheoryFonts
            juce::juce_audio_utils
            juce::juce_gui_extra
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags
    )
endfunction()

if(TARGET GridTheory)
    grid_theory_configure_target (GridTheory)
endif()
grid_theory_configure_target (GridTheoryInst)

# ---------- CLAP format (via clap-juce-extensions) ----------
# Same pattern as Loop Saboteur, but pinned to a commit SHA rather than
# `main` so a wrapper change upstream can't silently break a release build.
# Update the SHA deliberately, then build + test.
include(FetchContent)
FetchContent_Declare(clap-juce-extensions
    GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
    GIT_TAG        16e9d4ca7b1e86c76e04584b2c08e85a764bcda8
)
FetchContent_MakeAvailable(clap-juce-extensions)

clap_juce_extensions_plugin(TARGET GridTheoryInst
    CLAP_ID        "com.amfas.gridtheory.capture"
    CLAP_FEATURES  instrument note-effect sequencer)

# Silence the Xcode-generator warning "User-supplied CFBundleIdentifier ...
# must be the same as PRODUCT_BUNDLE_IDENTIFIER" — the CLAP wrapper writes
# the id into Info.plist but never sets the build setting.
if(APPLE AND TARGET GridTheoryInst_CLAP)
    set_target_properties(GridTheoryInst_CLAP PROPERTIES
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "com.amfas.gridtheory.capture")
endif()

# ---------- macOS Developer ID code signing ----------
# Leave GRIDTHEORY_CODESIGN_IDENTITY empty for unsigned local dev builds.
# Set it at configure time to enable signing, e.g.:
#   cmake -B build \
#         -DGRIDTHEORY_CODESIGN_IDENTITY="Developer ID Application: Your Name (TEAMID)" \
#         -DCMAKE_BUILD_TYPE=Release
# Signing runs as a post-build step. Hardened runtime + secure timestamp
# are enabled — required for notarization.
set(GRIDTHEORY_CODESIGN_IDENTITY "" CACHE STRING
    "Developer ID Application identity for code signing (empty = unsigned)")

if(APPLE AND GRIDTHEORY_CODESIGN_IDENTITY)
    set(GRIDTHEORY_ENTITLEMENTS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/GridTheory.entitlements")
    if(NOT EXISTS "${GRIDTHEORY_ENTITLEMENTS}")
        message(FATAL_ERROR
            "Codesign requested but entitlements file not found: ${GRIDTHEORY_ENTITLEMENTS}")
    endif()

    foreach(signed_target IN ITEMS GridTheory_AU GridTheoryInst_AU)
        if(TARGET ${signed_target})
            add_custom_command(TARGET ${signed_target} POST_BUILD
                COMMAND /usr/bin/codesign
                        --force
                        --options runtime
                        --timestamp
                        --sign "${GRIDTHEORY_CODESIGN_IDENTITY}"
                        --entitlements "${GRIDTHEORY_ENTITLEMENTS}"
                        "$<TARGET_BUNDLE_DIR:${signed_target}>"
                COMMENT "Code signing ${signed_target} with Developer ID"
                VERBATIM)
        endif()
    endforeach()

    message(STATUS "GridTheory: Developer ID signing ENABLED (${GRIDTHEORY_CODESIGN_IDENTITY})")
else()
    message(STATUS "GridTheory: Developer ID signing DISABLED (unsigned local build)")
endif()

# ---------- Unit tests (GridTheoryTests) ------------------------------------
# Tiny standalone binary exercising pure-function helpers in SeqHelpers.h.
# EXCLUDE_FROM_ALL so a test-compile problem never blocks the plugin build —
# clean-build.sh builds it explicitly as a separate step.
add_executable(GridTheoryTests EXCLUDE_FROM_ALL
    Tests/SeqHelpersTests.cpp
)
target_compile_features(GridTheoryTests PRIVATE cxx_std_17)
# No-curl/no-webkit so the bare juce_core module also compiles on Linux CI.
target_compile_definitions(GridTheoryTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(GridTheoryTests PRIVATE juce::juce_core)
target_include_directories(GridTheoryTests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Source
)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|AppleClang|GNU")
    target_compile_options(GridTheoryTests PRIVATE -Wno-sign-conversion)
endif()

# GEN panel generators (melody / beat / thin / fill). juce_core only.
add_executable(GeneratorTests EXCLUDE_FROM_ALL
    Tests/GeneratorTests.cpp
    Source/Generators.cpp
    Source/NewMaterial.cpp
    Source/Progression.cpp
    Source/Breakery.cpp
)
target_compile_features(GeneratorTests PRIVATE cxx_std_17)
target_compile_definitions(GeneratorTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(GeneratorTests PRIVATE juce::juce_core)
target_include_directories(GeneratorTests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Source
)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|AppleClang|GNU")
    target_compile_options(GeneratorTests PRIVATE -Wno-sign-conversion)
endif()

# Hardware controllers (Launchpad surface model + protocol, LinnStrument
# note lights): the pure halves, juce_core only.
add_executable(LaunchpadTests EXCLUDE_FROM_ALL
    Tests/LaunchpadTests.cpp
    Source/Controllers/LaunchpadSurface.cpp
    Source/Generators.cpp
    Source/NewMaterial.cpp
    Source/Progression.cpp
    Source/Breakery.cpp
)
target_compile_features(LaunchpadTests PRIVATE cxx_std_17)
target_compile_definitions(LaunchpadTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(LaunchpadTests PRIVATE juce::juce_core)
target_include_directories(LaunchpadTests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Source
)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|AppleClang|GNU")
    target_compile_options(LaunchpadTests PRIVATE -Wno-sign-conversion)
endif()

# LinnStrument grid surface (User Firmware Mode bytes, decoder, surface):
# pure, juce_core only.
add_executable(LinnStrumentTests EXCLUDE_FROM_ALL
    Tests/LinnStrumentTests.cpp
    Source/Controllers/LinnStrumentGrid.cpp
    Source/Controllers/LaunchpadSurface.cpp
    Source/Generators.cpp
    Source/NewMaterial.cpp
    Source/Progression.cpp
    Source/Breakery.cpp
)
target_compile_features(LinnStrumentTests PRIVATE cxx_std_17)
target_compile_definitions(LinnStrumentTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(LinnStrumentTests PRIVATE juce::juce_core)
target_include_directories(LinnStrumentTests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Source
)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|AppleClang|GNU")
    target_compile_options(LinnStrumentTests PRIVATE -Wno-sign-conversion)
endif()

# LFO engine tests — needs juce_audio_basics (MidiBuffer), so it's a separate
# binary from GridTheoryTests (juce_core only). Also EXCLUDE_FROM_ALL; build
# and run on demand: cmake --build build --target LFOEngineTests
add_executable(LFOEngineTests EXCLUDE_FROM_ALL
    Tests/LFOEngineTests.cpp
    Source/LFOEngine.cpp
)
target_compile_features(LFOEngineTests PRIVATE cxx_std_17)
target_compile_definitions(LFOEngineTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(LFOEngineTests PRIVATE juce::juce_audio_basics)
target_include_directories(LFOEngineTests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Source
)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|AppleClang|GNU")
    target_compile_options(LFOEngineTests PRIVATE -Wno-sign-conversion)
endif()

# Sequencer Song-layer tests — drives the full Sequencer with a fake
# AudioPlayHead, so it links the whole juce_audio_processors stack.
# Build and run on demand: cmake --build build --target SequencerSongTests
add_executable(SequencerSongTests EXCLUDE_FROM_ALL
    Tests/SequencerSongTests.cpp
    Source/Sequencer.cpp
    Source/LFOEngine.cpp
    Source/PatternHelpers.cpp
    Source/MidiExport.cpp
    Source/MidiTake.cpp
    Source/SongTools.cpp
    Source/InstrumentProfiles.cpp
    Source/MidiImport.cpp
    Source/AsHeard.cpp
    Source/Forecast.cpp
    Source/Generators.cpp
    Source/NewMaterial.cpp
    Source/Progression.cpp
    Source/Breakery.cpp
)

# MIDI-export tests — offline .mid rendering (tick math, gate lengths,
# ratchets, swing, drum lanes, block/song flattening). juce_audio_basics only.
# Build and run on demand: cmake --build build --target MidiExportTests
add_executable(MidiExportTests EXCLUDE_FROM_ALL
    Tests/MidiExportTests.cpp
    Source/MidiExport.cpp
)
target_compile_features(MidiExportTests PRIVATE cxx_std_17)
target_compile_definitions(MidiExportTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(MidiExportTests PRIVATE juce::juce_audio_basics)
target_include_directories(MidiExportTests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Source
)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|AppleClang|GNU")
    target_compile_options(MidiExportTests PRIVATE -Wno-sign-conversion)
endif()
target_compile_features(SequencerSongTests PRIVATE cxx_std_17)
target_compile_definitions(SequencerSongTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(SequencerSongTests PRIVATE juce::juce_audio_processors)
target_include_directories(SequencerSongTests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Source
)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|AppleClang|GNU")
    target_compile_options(SequencerSongTests PRIVATE -Wno-sign-conversion)
endif()

# ---------- Auto-deploy to system plugin folders (macOS) ----------
#
# NB: with the Xcode generator, POST_BUILD runs BEFORE Xcode's built-in
# CodeSign phase, so the deployed copy ends up unsigned. macOS (especially
# on modern SDKs) refuses to register an unsigned AU, so we explicitly
# ad-hoc sign the deployed bundle here. When GRIDTHEORY_CODESIGN_IDENTITY
# is set above, that block already signed the build-dir bundle; we still
# ad-hoc-resign the deployed copy if no Developer ID was configured.
# Off with GT_COPY_PLUGIN_AFTER_BUILD (tools/package-macos.sh turns it off).
if(APPLE AND GT_COPY_PLUGIN_AFTER_BUILD)
    set(AU_DEST "$ENV{HOME}/Library/Audio/Plug-Ins/Components")

    # Install + ad-hoc-sign helper so we don't repeat ourselves for both
    # plugin variants. PRODUCT_NAME governs the .component bundle name.
    function(grid_theory_install_au TARGET_NAME COMPONENT_NAME)
        if(TARGET ${TARGET_NAME})
            add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E make_directory "${AU_DEST}"
                COMMAND ${CMAKE_COMMAND} -E rm -rf "${AU_DEST}/${COMPONENT_NAME}"
                COMMAND ${CMAKE_COMMAND} -E copy_directory
                    "$<TARGET_BUNDLE_DIR:${TARGET_NAME}>"
                    "${AU_DEST}/${COMPONENT_NAME}"
                COMMAND /usr/bin/codesign --force --deep --sign -
                    "${AU_DEST}/${COMPONENT_NAME}"
                COMMENT "Installing + ad-hoc signing ${COMPONENT_NAME} at ${AU_DEST}")
        endif()
    endfunction()

    grid_theory_install_au (GridTheory_AU     "Grid Theory.component")
    grid_theory_install_au (GridTheoryInst_AU "Grid Theory Capture.component")
endif()

# ---------- UI snapshot tool (headless editor render to PNG) -----------------
# Renders the real editor offscreen with a demo pattern, per theme, so visual
# changes can be reviewed from actual JUCE output (tools/ui-snapshot). Compiles
# the plugin sources into a plain console app. Not part of `all`:
#   cmake --build build --target UISnapshot
juce_add_console_app(UISnapshot PRODUCT_NAME "UISnapshot")
set_target_properties(UISnapshot PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(UISnapshot PRIVATE tools/ui-snapshot/UISnapshot.cpp tools/ui-snapshot/Cpu.cpp tools/ui-snapshot/Instances.cpp)
grid_theory_configure_target(UISnapshot)
target_compile_definitions(UISnapshot PRIVATE
    JucePlugin_IsSynth=1
    JucePlugin_VersionString="${PROJECT_VERSION}")
