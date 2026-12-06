# apb_add_plugin(<plugin-dir>)
#
# Legt ein JUCE-Plugin-Target an. Alle Metadaten (Name, Code, Typ, Version,
# Parameter ...) kommen aus <plugin-dir>/plugin.json. Die JSON-Datei wird
# zusaetzlich als String in das Plugin eingebettet, damit PluginBase die
# Parameter und den GenericEditor daraus erzeugen kann.

set(APB_ROOT "${CMAKE_CURRENT_LIST_DIR}/..")
file(GLOB APB_SHARED_SOURCES CONFIGURE_DEPENDS "${APB_ROOT}/shared/*.cpp" "${APB_ROOT}/shared/*.h")

function(_apb_json_or out json key default)
  string(JSON _val ERROR_VARIABLE _err GET "${json}" ${key})
  if(_err)
    set(${out} "${default}" PARENT_SCOPE)
  else()
    set(${out} "${_val}" PARENT_SCOPE)
  endif()
endfunction()

function(apb_add_plugin dir)
  set(_json_path "${dir}/plugin.json")
  file(READ "${_json_path}" _json)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_json_path}")

  get_filename_component(_folder "${dir}" NAME)
  string(JSON _id      GET "${_json}" id)
  string(JSON _name    GET "${_json}" name)
  string(JSON _code    GET "${_json}" code)
  string(JSON _type    GET "${_json}" type)
  _apb_json_or(_version "${_json}" version "1.0.0")

  if(NOT _id STREQUAL _folder)
    message(FATAL_ERROR "plugin.json in ${dir}: id '${_id}' muss dem Ordnernamen '${_folder}' entsprechen")
  endif()
  string(REGEX MATCH "[^ -~]" _non_ascii "${_name}")
  if(_non_ascii)
    message(FATAL_ERROR "${_id}: 'name' darf nur ASCII-Zeichen enthalten (Umlaute als ae/oe/ue/ss schreiben)")
  endif()
  string(LENGTH "${_code}" _code_len)
  if(NOT _code_len EQUAL 4)
    message(FATAL_ERROR "${_id}: 'code' muss genau 4 Zeichen lang sein")
  endif()

  if(_type STREQUAL "instrument")
    set(_is_synth TRUE)
    set(_au_type kAudioUnitType_MusicDevice)
    set(_default_cats Instrument Synth)
  elseif(_type STREQUAL "effect")
    set(_is_synth FALSE)
    set(_au_type kAudioUnitType_Effect)
    set(_default_cats Fx)
  else()
    message(FATAL_ERROR "${_id}: 'type' muss 'effect' oder 'instrument' sein")
  endif()

  # optionale VST3-Kategorien aus plugin.json ("vst3Categories": ["Fx", "Delay"])
  set(_cats "")
  string(JSON _ncats ERROR_VARIABLE _err LENGTH "${_json}" vst3Categories)
  if(NOT _err AND _ncats GREATER 0)
    math(EXPR _last "${_ncats} - 1")
    foreach(_i RANGE ${_last})
      string(JSON _c GET "${_json}" vst3Categories ${_i})
      list(APPEND _cats "${_c}")
    endforeach()
  else()
    set(_cats ${_default_cats})
  endif()

  set(_formats VST3)
  if(APPLE)
    list(APPEND _formats AU)
  endif()
  if(APB_STANDALONE)
    list(APPEND _formats Standalone)
  endif()

  juce_add_plugin(${_id}
    COMPANY_NAME "AudioPlugins"
    COMPANY_WEBSITE "https://github.com/bobanes1/AudioPlugins"
    BUNDLE_ID "com.audioplugins.${_id}"
    PLUGIN_MANUFACTURER_CODE Apls
    PLUGIN_CODE ${_code}
    PRODUCT_NAME "${_name}"
    VERSION ${_version}
    IS_SYNTH ${_is_synth}
    NEEDS_MIDI_INPUT ${_is_synth}
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES ${_cats}
    AU_MAIN_TYPE ${_au_type}
    COPY_PLUGIN_AFTER_BUILD ${APB_COPY_AFTER_BUILD}
    FORMATS ${_formats})

  # plugin.json als C++-String einbetten
  set(_gen "${CMAKE_CURRENT_BINARY_DIR}/apb_generated/${_id}")
  string(LENGTH "${_json}" _json_len)
  set(APB_SPEC_PARTS "")
  set(_pos 0)
  while(_pos LESS _json_len)
    string(SUBSTRING "${_json}" ${_pos} 4000 _part)
    string(APPEND APB_SPEC_PARTS "        R\"APBSPEC(${_part})APBSPEC\",\n")
    math(EXPR _pos "${_pos} + 4000")
  endwhile()
  configure_file("${APB_ROOT}/cmake/PluginSpec.h.in" "${_gen}/PluginSpec.h" @ONLY)

  file(GLOB_RECURSE _srcs CONFIGURE_DEPENDS "${dir}/Source/*.cpp" "${dir}/Source/*.h")
  target_sources(${_id} PRIVATE ${_srcs} ${APB_SHARED_SOURCES})
  target_include_directories(${_id} PRIVATE "${_gen}" "${APB_ROOT}/shared" "${dir}/Source")

  target_compile_definitions(${_id} PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

  target_link_libraries(${_id}
    PRIVATE
      juce::juce_audio_utils
      juce::juce_dsp
    PUBLIC
      juce::juce_recommended_config_flags
      juce::juce_recommended_lto_flags
      juce::juce_recommended_warning_flags)
endfunction()
