cmake_minimum_required(VERSION 3.22)

# Statische MSVC-Runtime: Plugin und Programm brauchen kein extra VC++-Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Versionsnummer kommt aus der Datei VERSION (wird von release.ps1 hochgezählt)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" APP_VERSION LIMIT_COUNT 1)
string(STRIP "${APP_VERSION}" APP_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(Hummingbird VERSION ${APP_VERSION})

# Hummingbird ist ein eigenständiges Windows-Programm (MIDI-Controller für FL Studio & Co.), kein Plugin mehr.
# Der eigene MIDI-Ausgang "Hummingbird" kommt von Windows MIDI Services (Windows 11 25H2+). Die Schnittstelle
# Windows.Devices.Midi2 liegt als NuGet-Paket in third_party/midi2 (holen: third_party/get-midi2.ps1).
# Fehlt es, baut die App ohne eigenen Port (nur vorhandene MIDI-Ausgänge wählbar).
set(HB_MIDI2_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/midi2" CACHE PATH "Entpacktes NuGet-Paket Windows.Devices.Midi2")
set(hb_with_midi2 0)
if(WIN32 AND EXISTS "${HB_MIDI2_DIR}/ref/native/Windows.Devices.Midi2.winmd")
    set(hb_with_midi2 1)
endif()

add_subdirectory(libs/JUCE)
include(design/DesignSystem.cmake)

# DSP-Kern + Notenmodell: im Plugin und im Testprogramm
set(HB_CORE_SOURCES
    Source/Dsp/LiveNoteEngine.cpp
    Source/Dsp/OfflineTranscriber.cpp
    Source/Dsp/ChordEngine.cpp
    Source/Dsp/BeatboxDetector.cpp
    Source/Model/NoteSequence.cpp
    Source/Model/MidiImport.cpp)

# --- Testprogramm für die Tonhöhenerkennung (läuft im Release-CI) ---
juce_add_console_app(PitchTest PRODUCT_NAME "PitchTest")

target_sources(PitchTest
    PRIVATE
        ${HB_CORE_SOURCES}
        Tests/PitchTest.cpp)

target_compile_definitions(PitchTest
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)

if(MSVC)
    target_compile_options(PitchTest PRIVATE /utf-8)
endif()

target_link_libraries(PitchTest
    PRIVATE
        juce::juce_audio_basics
        juce::juce_data_structures
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# --- Programm (JUCE-Standalone mit eigener App-Klasse, Source/App/Main.cpp) ---
juce_add_plugin(Hummingbird
    COMPANY_NAME "Faderhaus"
    PLUGIN_MANUFACTURER_CODE Vchn
    PLUGIN_CODE Hmbd
    FORMATS Standalone
    PRODUCT_NAME "Critter Band"          # Critter Band.exe (intern heißt das Ziel weiter Hummingbird)
    PLUGIN_NAME "Critter Band"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    MICROPHONE_PERMISSION_ENABLED TRUE
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

target_sources(Hummingbird
    PRIVATE
        ${HB_CORE_SOURCES}
        Source/Host/InstrumentHost.cpp
        Source/Ui/Critter.cpp
        Source/Ui/Controls.cpp
        Source/Ui/PianoRoll.cpp
        Source/Ui/LivePages.cpp
        Source/Ui/RecordView.cpp
        Source/Ui/MicPopover.cpp
        Source/Ui/Scenes/FlightScene.cpp
        Source/Ui/Scenes/SwarmScene.cpp
        Source/Ui/Scenes/PondScene.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/Presets/PbPresets.cpp
        Source/I18n/PbI18n.cpp
        Source/Strings.cpp
        Source/App/Main.cpp
        Source/App/MidiSender.cpp
        Source/App/VirtualMidiPort.cpp)

# C++/WinRT-Projektion der MIDI-Schnittstelle beim Konfigurieren erzeugen (cppwinrt.exe aus dem Windows SDK)
if(hb_with_midi2)
    set(hb_cppwinrt_out "${CMAKE_BINARY_DIR}/cppwinrt")
    find_program(HB_CPPWINRT cppwinrt
        HINTS "$ENV{WindowsSdkBinPath}/x64" "C:/Program Files (x86)/Windows Kits/10/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64"
              "C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/x64")
    if(NOT HB_CPPWINRT)
        message(FATAL_ERROR "cppwinrt.exe nicht gefunden (Windows SDK 10.0.17134 oder neuer)")
    endif()
    if(NOT EXISTS "${hb_cppwinrt_out}/winrt/Windows.Devices.Midi2.h")
        execute_process(COMMAND "${HB_CPPWINRT}" -input "${HB_MIDI2_DIR}/ref/native/Windows.Devices.Midi2.winmd" -reference sdk
                                -output "${hb_cppwinrt_out}" RESULT_VARIABLE hb_cppwinrt_result)
        if(NOT hb_cppwinrt_result EQUAL 0)
            message(FATAL_ERROR "cppwinrt fehlgeschlagen")
        endif()
    endif()
endif()

# WinRT-Teil: C++20, eigene Header, ohne JUCE
set_source_files_properties(Source/App/VirtualMidiPort.cpp PROPERTIES
    COMPILE_DEFINITIONS "HB_WITH_MIDI2=${hb_with_midi2}"
    INCLUDE_DIRECTORIES "${CMAKE_BINARY_DIR}/cppwinrt")
if(MSVC)
    set_source_files_properties(Source/App/VirtualMidiPort.cpp PROPERTIES COMPILE_OPTIONS "/std:c++20;/permissive-;/bigobj")
endif()

# Mehrsprachigkeit (Kopie aus dem PB Kit): Englisch Standard, Deutsch wählt der Nutzer in den Einstellungen;
# gemeinsame Einstellung aller Faderhaus-Produkte in %APPDATA%\Faderhaus\settings.json ("pluginLanguage").
target_include_directories(Hummingbird PRIVATE Source/I18n Source/Ui Source/Model)

# Schrift Manrope (SIL OFL 1.1, Lizenz in Resources/fonts/Manrope-OFL.txt), variable Schrift mit wght-Achse
juce_add_binary_data(HummingbirdFonts NAMESPACE HbFonts SOURCES Resources/fonts/Manrope-wght.ttf Resources/icon/critter-band-icon-256.png)
set_target_properties(HummingbirdFonts PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Gemeinsames Designsystem (Schrift, Formen, Icons, Hell/Dunkel) + Kontrast-Test + Editor-Bild
design_system_add(Hummingbird)
design_system_add_test()
design_system_add_editor_snapshot(Hummingbird)

target_compile_definitions(Hummingbird
    PUBLIC
        JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
        HB_WITH_MIDI2=${hb_with_midi2}
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_PLUGINHOST_VST3=1
        JUCE_PLUGINHOST_VST=0
        JUCE_PLUGINHOST_AU=0
        JUCE_PLUGINHOST_LADSPA=0
        JUCE_PLUGINHOST_LV2=0)

if(MSVC)
    target_compile_options(Hummingbird PRIVATE /utf-8)
endif()

target_link_libraries(Hummingbird
    PRIVATE
        juce::juce_audio_utils
        HummingbirdFonts
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Windows.Devices.Midi2.dll neben die exe (C++/WinRT lädt sie von dort, wenn Windows sie nicht selbst hat)
function(hb_copy_midi2_dll target)
    if(hb_with_midi2)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${HB_MIDI2_DIR}/runtimes/win-x64/native/Windows.Devices.Midi2.dll"
                    "${HB_MIDI2_DIR}/runtimes/win-x64/native/Windows.Devices.Midi2.pri"
                    "$<TARGET_FILE_DIR:${target}>")
    endif()
endfunction()
hb_copy_midi2_dll(Hummingbird_Standalone)

# App-Icon "Trio" (Resources/icon): die .ico direkt über eine .rc-Datei, damit die kleinen
# Größen genau so aussehen wie gerendert (kein ICON_BIG/ICON_SMALL, JUCE würde sonst eine eigene icon.ico erzeugen).
# Fenster und Taskleiste bekommen das 256-px-PNG über DocumentWindow::setIcon (Source/App/Main.cpp).
if(WIN32)
    target_sources(Hummingbird_Standalone PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon/critter-band-icon.rc")
endif()

# --- MIDI-Ausgang von außen prüfen: eigener Port anlegen, über WinMM (wie FL Studio) empfangen ---
juce_add_console_app(HummingbirdMidiPortTest PRODUCT_NAME "HummingbirdMidiPortTest")
target_sources(HummingbirdMidiPortTest PRIVATE Tests/MidiPortTest.cpp Source/App/MidiSender.cpp Source/App/VirtualMidiPort.cpp)
target_compile_definitions(HummingbirdMidiPortTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
if(MSVC)
    target_compile_options(HummingbirdMidiPortTest PRIVATE /utf-8)
endif()
target_link_libraries(HummingbirdMidiPortTest
    PRIVATE
        juce::juce_audio_devices
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
hb_copy_midi2_dll(HummingbirdMidiPortTest)

# --- Plugin-Test von außen (wie ein Host): Live, Aufnahme/Analyse, Vorhören, Zustand, optional echtes Instrument ---
add_executable(HummingbirdHostTest Tests/HostTest.cpp)
target_link_libraries(HummingbirdHostTest PRIVATE Hummingbird)
target_compile_definitions(HummingbirdHostTest PRIVATE $<TARGET_PROPERTY:Hummingbird,COMPILE_DEFINITIONS>)
target_include_directories(HummingbirdHostTest PRIVATE $<TARGET_PROPERTY:Hummingbird,INCLUDE_DIRECTORIES>)
target_compile_features(HummingbirdHostTest PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(HummingbirdHostTest PRIVATE /utf-8)
endif()

# --- Prüfung der Mehrsprachigkeit ("keine fehlende Übersetzung", Tests/I18nTest.cpp = Kopie aus dem PB Kit) ---
# Prüft das Wörterbuch (Source/Strings.cpp + Kit-Einträge) und den Quelltext in Source/ auf deutsche Reste.
juce_add_console_app(HummingbirdI18nTest PRODUCT_NAME "HummingbirdI18nTest")
target_sources(HummingbirdI18nTest PRIVATE Source/Strings.cpp Source/I18n/PbI18n.cpp Tests/I18nTest.cpp)
target_include_directories(HummingbirdI18nTest PRIVATE Source/I18n Source)
target_compile_definitions(HummingbirdI18nTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    PB_I18N_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Source"
    PB_I18N_STRINGS_FILES="${CMAKE_CURRENT_SOURCE_DIR}/Source/Strings.cpp|${CMAKE_CURRENT_SOURCE_DIR}/Source/I18n/PbI18n.cpp")
if(MSVC)
    target_compile_options(HummingbirdI18nTest PRIVATE /utf-8)
endif()
target_link_libraries(HummingbirdI18nTest
    PRIVATE
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
