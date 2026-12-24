# Assemblage DAC 3.1 Platinum emulation - JUCE plugin targets.

include(FetchContent)
if(DEFINED JUCE_DIR)
  add_subdirectory(${JUCE_DIR} ${CMAKE_BINARY_DIR}/JUCE)
else()
  FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 9.0.7
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

set(ASSEMBLAGE_FORMATS VST3 Standalone)
if(APPLE)
  # AAX uses the SDK bundled with JUCE. The result is unsigned: it loads in Pro
  # Tools Developer, but regular Pro Tools also needs a PACE signature.
  list(APPEND ASSEMBLAGE_FORMATS AU AAX)
elseif(UNIX)
  list(APPEND ASSEMBLAGE_FORMATS LV2)
endif()

# A test build has its own name and IDs, so it installs next to the released
# plugin and a host can compare the two.
option(ASSEMBLAGE_TEST_BUILD "Name the plugin as a separate test version" OFF)
if(ASSEMBLAGE_TEST_BUILD)
  set(ASSEMBLAGE_PRODUCT "wavRely Assemblage DAC 3.1 Platinum PMD200 Test")
  set(ASSEMBLAGE_ID "assemblagedac31platinumtest")
  set(ASSEMBLAGE_CODE Ad3T)
else()
  set(ASSEMBLAGE_PRODUCT "wavRely Assemblage DAC 3.1 Platinum")
  set(ASSEMBLAGE_ID "assemblagedac31platinum")
  set(ASSEMBLAGE_CODE Ad31)
endif()

juce_add_plugin(AssemblageDAC31
  PRODUCT_NAME "${ASSEMBLAGE_PRODUCT}"
  COMPANY_NAME "wavRely"
  BUNDLE_ID com.wavrely.${ASSEMBLAGE_ID}
  PLUGIN_MANUFACTURER_CODE Wvry
  PLUGIN_CODE ${ASSEMBLAGE_CODE}
  FORMATS ${ASSEMBLAGE_FORMATS}
  LV2URI "urn:wavrely:${ASSEMBLAGE_ID}"
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Tools
  AU_MAIN_TYPE kAudioUnitType_Effect
  AAX_CATEGORY Harmonic)

# Front-panel images, rendered in Blender (see art/), and the caption font.
juce_add_binary_data(AssemblageArt SOURCES
  ${PROJECT_SOURCE_DIR}/art/panel/faceplate.png
  ${PROJECT_SOURCE_DIR}/art/panel/led_lock.png
  ${PROJECT_SOURCE_DIR}/art/panel/led_hdcd.png
  ${PROJECT_SOURCE_DIR}/art/panel/led_phase.png
  ${PROJECT_SOURCE_DIR}/art/panel/led_mute.png
  ${PROJECT_SOURCE_DIR}/art/fonts/Cabin.ttf)

target_sources(AssemblageDAC31 PRIVATE
  src/plugin/PluginProcessor.cpp
  src/plugin/PluginEditor.cpp)

target_compile_definitions(AssemblageDAC31 PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(AssemblageDAC31
  PRIVATE
    assemblage_dsp
    AssemblageArt
    juce::juce_audio_utils
  PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)

# Saves the editor as PNG files, to check the panel without a host.
# Not part of the default build: cmake --build build --target panel_snapshot
juce_add_console_app(panel_snapshot PRODUCT_NAME "panel_snapshot")
set_target_properties(panel_snapshot PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(panel_snapshot PRIVATE
  tools/panel_snapshot.cpp
  src/plugin/PluginProcessor.cpp
  src/plugin/PluginEditor.cpp)
target_include_directories(panel_snapshot PRIVATE src/plugin)
target_compile_definitions(panel_snapshot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(panel_snapshot PRIVATE
  assemblage_dsp
  AssemblageArt
  juce::juce_audio_utils
  juce::juce_recommended_config_flags)

# A minimal host that plays audio through the finished VST3; run by CI.
juce_add_console_app(host_test PRODUCT_NAME "host_test")
target_sources(host_test PRIVATE tools/host_test.cpp)
target_compile_definitions(host_test PRIVATE
  JUCE_PLUGINHOST_VST3=1
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0)
target_link_libraries(host_test PRIVATE
  juce::juce_audio_processors
  juce::juce_recommended_config_flags)
