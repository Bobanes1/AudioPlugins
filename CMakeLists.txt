cmake_minimum_required(VERSION 3.22)

project(AudioPlugins VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
endif()

# ---------------------------------------------------------------------------
# Optionen
# ---------------------------------------------------------------------------
set(APB_PLUGINS "" CACHE STRING "Nur diese Plugins bauen (Liste von IDs, leer = alle)")
option(APB_COPY_AFTER_BUILD "Plugins nach dem Build in den System-Plugin-Ordner kopieren" OFF)
option(APB_STANDALONE "Zusaetzlich eine Standalone-App pro Plugin bauen" OFF)

# ---------------------------------------------------------------------------
# JUCE holen (lokal ueberschreibbar mit -DFETCHCONTENT_SOURCE_DIR_JUCE=/pfad/zu/JUCE)
# ---------------------------------------------------------------------------
include(FetchContent)
FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG        8.0.17-security
  GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(JUCE)

include(cmake/AudioPlugin.cmake)

# ---------------------------------------------------------------------------
# Alle Plugins unter plugins/<Id>/plugin.json einsammeln
# ---------------------------------------------------------------------------
file(GLOB _plugin_jsons CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/plugins/*/plugin.json")
list(SORT _plugin_jsons)
foreach(_json IN LISTS _plugin_jsons)
  get_filename_component(_dir "${_json}" DIRECTORY)
  get_filename_component(_id "${_dir}" NAME)
  if(APB_PLUGINS STREQUAL "" OR _id IN_LIST APB_PLUGINS)
    apb_add_plugin("${_dir}")
  endif()
endforeach()

# ---------------------------------------------------------------------------
# Optional: Test-Host, der die fertigen VST3s laedt und Audio durchschickt
# ---------------------------------------------------------------------------
option(APB_BUILD_TESTER "PluginTester (headless VST3-Host) bauen" OFF)
if(APB_BUILD_TESTER)
  juce_add_console_app(PluginTester PRODUCT_NAME "PluginTester")
  target_sources(PluginTester PRIVATE tools/PluginTester/Main.cpp)
  target_compile_definitions(PluginTester PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(PluginTester PRIVATE
    juce::juce_audio_processors juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()
