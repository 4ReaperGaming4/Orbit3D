cmake_minimum_required(VERSION 3.22)

project(Orbit3D VERSION 0.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
)
FetchContent_MakeAvailable(JUCE)

#-----------------------------------------------------------------------------
# MIT KEMAR HRTF data: download, extract and convert to C++ at configure time.
# HRTF data (c) 1994 MIT Media Laboratory, Gardner & Martin. Free for commercial
# use provided the authors are cited (see NOTICE in the generated source).
#-----------------------------------------------------------------------------
set(KEMAR_ZIP "${CMAKE_BINARY_DIR}/kemar/compact.zip")
set(HRTF_GEN  "${CMAKE_BINARY_DIR}/generated/HRTFData.cpp")

if(NOT EXISTS "${HRTF_GEN}")
    message(STATUS "Orbit3D: downloading MIT KEMAR compact HRTF data ...")
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/kemar")
    file(DOWNLOAD
        "https://sound.media.mit.edu/resources/KEMAR/compact.zip"
        "${KEMAR_ZIP}"
        SHOW_PROGRESS TLS_VERIFY ON STATUS dl_status)
    list(GET dl_status 0 dl_code)
    if(NOT dl_code EQUAL 0)
        message(FATAL_ERROR "Failed to download KEMAR data: ${dl_status}")
    endif()

    file(ARCHIVE_EXTRACT INPUT "${KEMAR_ZIP}" DESTINATION "${CMAKE_BINARY_DIR}/kemar")

    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    execute_process(
        COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_hrtf.py"
                "${CMAKE_BINARY_DIR}/kemar"
                "${HRTF_GEN}"
        RESULT_VARIABLE gen_rc)
    if(NOT gen_rc EQUAL 0)
        message(FATAL_ERROR "HRTF generator failed with code ${gen_rc}")
    endif()
endif()

set_source_files_properties("${HRTF_GEN}" PROPERTIES GENERATED TRUE)

#-----------------------------------------------------------------------------
juce_add_plugin(Orbit3D
    COMPANY_NAME            "OriMind"
    PLUGIN_MANUFACTURER_CODE Orim
    PLUGIN_CODE              Orb3
    FORMATS                  VST3
    PRODUCT_NAME             "Orbit3D"
    IS_SYNTH                 FALSE
    NEEDS_MIDI_INPUT         FALSE
    NEEDS_MIDI_OUTPUT        FALSE
    VST3_CATEGORIES          "Fx" "Spatial"
    COPY_PLUGIN_AFTER_BUILD  FALSE)

target_sources(Orbit3D PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    "${HRTF_GEN}")

target_include_directories(Orbit3D PRIVATE
    Source
    "${CMAKE_BINARY_DIR}/generated")

target_compile_definitions(Orbit3D PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Orbit3D PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_opengl
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)
