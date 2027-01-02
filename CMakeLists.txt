cmake_minimum_required(VERSION 3.21)
project(HammondB3Organ VERSION 0.1.0 LANGUAGES CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
    message(FATAL_ERROR "Use an out-of-source build, for example: cmake -S . -B build")
endif()

option(HAMMOND_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(HAMMOND_BUILD_VST3 "Build the optional pinned-SDK native VST3 instrument" OFF)
set(HAMMOND_VST3_SDK_ROOT "" CACHE PATH "Separately acquired, locked VST3 SDK checkout")
option(HAMMOND_BUILD_STANDALONE "Build the optional SDL2 native standalone instrument" OFF)
set(HAMMOND_SDL2_ROOT "" CACHE PATH "Separately acquired, locked SDL2 source checkout")
option(HAMMOND_ENABLE_MIDI "Enable the optional pinned physical MIDI backend" OFF)
set(HAMMOND_RTMIDI_ROOT "" CACHE PATH "Separately acquired, locked RtMidi source checkout")
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
include(CTest)

if(HAMMOND_ENABLE_SANITIZERS)
    if(MSVC OR NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
        message(FATAL_ERROR
            "HAMMOND_ENABLE_SANITIZERS requires GCC or Clang with both ASan and UBSan; "
            "MSVC/clang-cl and other compiler drivers are unsupported.")
    endif()
    include(CheckCXXSourceCompiles)
    function(hammond_check_sanitizers)
        set(CMAKE_REQUIRED_FLAGS "${CMAKE_REQUIRED_FLAGS} -fsanitize=address,undefined -fno-omit-frame-pointer")
        list(APPEND CMAKE_REQUIRED_LINK_OPTIONS "-fsanitize=address,undefined")
        check_cxx_source_compiles("int main() { return 0; }" HAMMOND_SANITIZERS_AVAILABLE)
    endfunction()
    hammond_check_sanitizers()
    if(NOT HAMMOND_SANITIZERS_AVAILABLE)
        message(FATAL_ERROR "The selected compiler cannot compile/link ASan and UBSan together.")
    endif()
endif()

function(hammond_configure_target target)
    target_compile_features(${target} PUBLIC cxx_std_20)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /WX /permissive- /Zc:__cplusplus)
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror)
    else()
        message(WARNING "No strict warning configuration is defined for ${CMAKE_CXX_COMPILER_ID}.")
    endif()
    if(HAMMOND_ENABLE_SANITIZERS)
        # -O1 keeps every check; unoptimized, the full-engine render tests do
        # not finish inside their time limits.
        target_compile_options(${target} PRIVATE
            -fsanitize=address,undefined -fno-omit-frame-pointer -O1)
        # A static core's consumers also need the sanitizer runtime at link time.
        target_link_options(${target} PUBLIC -fsanitize=address,undefined)
    endif()
endfunction()

file(GLOB HAMMOND_CORE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
if(NOT HAMMOND_CORE_SOURCES)
    message(FATAL_ERROR "No core C++ sources were found in src/.")
endif()
list(APPEND HAMMOND_CORE_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/src/research/CausalContactGrid.cpp")
add_library(hammond_core STATIC ${HAMMOND_CORE_SOURCES})
target_include_directories(hammond_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
hammond_configure_target(hammond_core)

# Interface artwork: every file in assets/ui/art becomes one generated source,
# so the plugin needs no files beside it. tools/ui3d renders the artwork.
set(HAMMOND_UI_EMBED "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_ui_art.py")
set(HAMMOND_UI_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/ui")
file(GLOB HAMMOND_UI_ART CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/ui/art/*.jpg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/ui/art/*.alpha")
set(HAMMOND_UI_ART_NAMES "")
set(HAMMOND_UI_ART_SOURCES "")
foreach(art IN LISTS HAMMOND_UI_ART)
    get_filename_component(art_name "${art}" NAME)
    set(art_source "${HAMMOND_UI_GENERATED_DIR}/${art_name}.cpp")
    add_custom_command(
        OUTPUT "${art_source}"
        COMMAND "${Python3_EXECUTABLE}" "${HAMMOND_UI_EMBED}" --file "${art}" --output "${art_source}"
        DEPENDS "${HAMMOND_UI_EMBED}" "${art}"
        COMMENT "Embedding ${art_name}"
        VERBATIM)
    list(APPEND HAMMOND_UI_ART_NAMES "${art_name}")
    list(APPEND HAMMOND_UI_ART_SOURCES "${art_source}")
endforeach()
set(HAMMOND_UI_INDEX "${HAMMOND_UI_GENERATED_DIR}/ArtIndex.cpp")
# Rewritten when the list of files changes: the list is part of the command.
add_custom_command(
    OUTPUT "${HAMMOND_UI_INDEX}"
    COMMAND "${Python3_EXECUTABLE}" "${HAMMOND_UI_EMBED}" --index "${HAMMOND_UI_INDEX}" ${HAMMOND_UI_ART_NAMES}
    DEPENDS "${HAMMOND_UI_EMBED}"
    COMMENT "Indexing interface artwork"
    VERBATIM)

file(GLOB HAMMOND_UI_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/*.cpp")
add_library(hammond_ui STATIC ${HAMMOND_UI_SOURCES} "${HAMMOND_UI_INDEX}" ${HAMMOND_UI_ART_SOURCES})
find_package(Threads REQUIRED) # Pages read their artwork on several threads.
target_link_libraries(hammond_ui PUBLIC hammond_core PRIVATE Threads::Threads)
target_include_directories(hammond_ui
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/apps/standalone")
hammond_configure_target(hammond_ui)

# Documentary routing is compiled separately from the unchanged organ profile.
# Both independent CSV readings and the comparison manifest are build inputs.
set(HAMMOND_PEDAL_COMPILER "${CMAKE_CURRENT_SOURCE_DIR}/tools/compile_pedal_routing.py")
set(HAMMOND_PEDAL_MAP "${CMAKE_CURRENT_SOURCE_DIR}/data/pedal-map.json")
set(HAMMOND_PEDAL_REFERENCE "${CMAKE_CURRENT_SOURCE_DIR}/data/references/factory-table-iii.json")
set(HAMMOND_PEDAL_REVIEW_A "${CMAKE_CURRENT_SOURCE_DIR}/data/references/review-a-pedal.csv")
set(HAMMOND_PEDAL_REVIEW_B "${CMAKE_CURRENT_SOURCE_DIR}/data/references/review-b-pedal.csv")
set(HAMMOND_GENERATED_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(HAMMOND_PEDAL_HEADER "${HAMMOND_GENERATED_INCLUDE_DIR}/hammond/generated/PedalRoutingData.h")
add_custom_command(
    OUTPUT "${HAMMOND_PEDAL_HEADER}"
    COMMAND "${Python3_EXECUTABLE}" "${HAMMOND_PEDAL_COMPILER}"
        --input "${HAMMOND_PEDAL_MAP}" --reference "${HAMMOND_PEDAL_REFERENCE}"
        --review-a "${HAMMOND_PEDAL_REVIEW_A}" --review-b "${HAMMOND_PEDAL_REVIEW_B}"
        --output "${HAMMOND_PEDAL_HEADER}"
    DEPENDS "${HAMMOND_PEDAL_COMPILER}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/validate_pedal_map.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/validate_factory_reference.py"
        "${HAMMOND_PEDAL_MAP}" "${HAMMOND_PEDAL_REFERENCE}"
        "${HAMMOND_PEDAL_REVIEW_A}" "${HAMMOND_PEDAL_REVIEW_B}"
    COMMENT "Checking both factory pedal readings and compiling native routing"
    VERBATIM)
add_custom_target(hammond_pedal_routing DEPENDS "${HAMMOND_PEDAL_HEADER}")
add_dependencies(hammond_core hammond_pedal_routing)
target_include_directories(hammond_core PRIVATE "${HAMMOND_GENERATED_INCLUDE_DIR}")

# The scanner is a separately identified documentary reconstruction. Admission
# of its full signed graph precedes generation of the native nominal constants.
set(HAMMOND_SCANNER_COMPILER "${CMAKE_CURRENT_SOURCE_DIR}/tools/compile_scanner_line.py")
set(HAMMOND_SCANNER_AUTHORING "${CMAKE_CURRENT_SOURCE_DIR}/data/scanner/atlas-late-b3-nominal-v1.json")
set(HAMMOND_SCANNER_HEADER "${HAMMOND_GENERATED_INCLUDE_DIR}/hammond/generated/ScannerLineData.h")
add_custom_command(
    OUTPUT "${HAMMOND_SCANNER_HEADER}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${HAMMOND_GENERATED_INCLUDE_DIR}/hammond/generated"
    COMMAND "${Python3_EXECUTABLE}" "${HAMMOND_SCANNER_COMPILER}"
        --input "${HAMMOND_SCANNER_AUTHORING}"
        --output "${HAMMOND_SCANNER_HEADER}" --format header
    DEPENDS "${HAMMOND_SCANNER_COMPILER}" "${HAMMOND_SCANNER_AUTHORING}"
        "${CMAKE_CURRENT_SOURCE_DIR}/data/scanner-line.schema.json"
    COMMENT "Admitting the nominal scanner graph and compiling native constants"
    VERBATIM)
add_custom_target(hammond_scanner_data DEPENDS "${HAMMOND_SCANNER_HEADER}")
add_dependencies(hammond_core hammond_scanner_data)

set(HAMMOND_AUTHORING_PROFILE "${CMAKE_CURRENT_SOURCE_DIR}/data/profiles/nominal-unmeasured-v1.json")
set(HAMMOND_PROFILE_COMPILER "${CMAKE_CURRENT_SOURCE_DIR}/tools/compile_profile.py")
set(HAMMOND_COMPILED_PROFILE "${CMAKE_CURRENT_BINARY_DIR}/nominal.b3p")
add_custom_command(
    OUTPUT "${HAMMOND_COMPILED_PROFILE}"
    COMMAND "${Python3_EXECUTABLE}" "${HAMMOND_PROFILE_COMPILER}"
        --input "${HAMMOND_AUTHORING_PROFILE}" --output "${HAMMOND_COMPILED_PROFILE}"
    DEPENDS "${HAMMOND_PROFILE_COMPILER}" "${HAMMOND_AUTHORING_PROFILE}"
    COMMENT "Validating and compiling the nominal unmeasured profile"
    VERBATIM)
add_custom_target(hammond_profile ALL DEPENDS "${HAMMOND_COMPILED_PROFILE}")

# Preserve the documentary catalog and compile its separately frozen native
# fixed-registration table through the same strict three-input admission.
include(cmake/CompileChapelCatalog.cmake)
include(cmake/CompileFixedRegistrations.cmake)

file(GLOB HAMMOND_RENDER_SOURCE CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tools/render.cpp")
if(HAMMOND_RENDER_SOURCE)
    add_executable(hammond_render ${HAMMOND_RENDER_SOURCE})
    target_link_libraries(hammond_render PRIVATE hammond_core)
    hammond_configure_target(hammond_render)
    add_dependencies(hammond_render hammond_profile)
endif()

# Offline file admission is shared by the renderer and registration CLI only.
# It does not enter the realtime core or require a native UI/audio SDK.
add_library(hammond_control_file_input STATIC tools/ControlFileInput.cpp)
target_link_libraries(hammond_control_file_input PUBLIC hammond_core)
target_include_directories(hammond_control_file_input PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/tools")
hammond_configure_target(hammond_control_file_input)
if(TARGET hammond_render)
    target_link_libraries(hammond_render PRIVATE hammond_control_file_input)
endif()

add_executable(hammond_source_leakage_probe tools/source_leakage_probe.cpp)
target_link_libraries(hammond_source_leakage_probe PRIVATE hammond_core)
hammond_configure_target(hammond_source_leakage_probe)

add_executable(hammond_benchmark tools/benchmark.cpp)
target_link_libraries(hammond_benchmark PRIVATE hammond_core)
hammond_configure_target(hammond_benchmark)
target_compile_definitions(hammond_benchmark PRIVATE
    HAMMOND_BENCHMARK_PROFILE="${HAMMOND_COMPILED_PROFILE}"
    HAMMOND_BENCHMARK_CONFIGURATION="$<CONFIG>"
    HAMMOND_BENCHMARK_COMPILER_ID="${CMAKE_CXX_COMPILER_ID}"
    HAMMOND_BENCHMARK_COMPILER_VERSION="${CMAKE_CXX_COMPILER_VERSION}"
    HAMMOND_BENCHMARK_TARGET_SYSTEM="${CMAKE_SYSTEM_NAME}"
    HAMMOND_BENCHMARK_TARGET_PROCESSOR="${CMAKE_SYSTEM_PROCESSOR}"
    HAMMOND_BENCHMARK_SANITIZERS=$<BOOL:${HAMMOND_ENABLE_SANITIZERS}>)
add_dependencies(hammond_benchmark hammond_profile)

add_executable(hammond_source_leakage_benchmark tools/source_leakage_benchmark.cpp)
target_link_libraries(hammond_source_leakage_benchmark PRIVATE hammond_core)
hammond_configure_target(hammond_source_leakage_benchmark)
target_compile_definitions(hammond_source_leakage_benchmark PRIVATE
    HAMMOND_BENCHMARK_CONFIGURATION="$<CONFIG>"
    HAMMOND_BENCHMARK_COMPILER_ID="${CMAKE_CXX_COMPILER_ID}"
    HAMMOND_BENCHMARK_COMPILER_VERSION="${CMAKE_CXX_COMPILER_VERSION}"
    HAMMOND_BENCHMARK_TARGET_SYSTEM="${CMAKE_SYSTEM_NAME}"
    HAMMOND_BENCHMARK_TARGET_PROCESSOR="${CMAKE_SYSTEM_PROCESSOR}"
    HAMMOND_BENCHMARK_SANITIZERS=$<BOOL:${HAMMOND_ENABLE_SANITIZERS}>)

add_executable(hammond_model_info tools/model_info.cpp)
target_link_libraries(hammond_model_info PRIVATE hammond_core)
hammond_configure_target(hammond_model_info)

add_executable(hammond_parameter_info tools/parameter_info.cpp)
target_link_libraries(hammond_parameter_info PRIVATE hammond_core)
hammond_configure_target(hammond_parameter_info)

add_executable(hammond_console_trace tools/console_trace.cpp)
target_link_libraries(hammond_console_trace PRIVATE hammond_core)
hammond_configure_target(hammond_console_trace)
add_dependencies(hammond_console_trace hammond_profile)

add_executable(hammond_pedal_trace tools/pedal_trace.cpp)
target_link_libraries(hammond_pedal_trace PRIVATE hammond_core)
hammond_configure_target(hammond_pedal_trace)
add_dependencies(hammond_pedal_trace hammond_profile)

add_executable(hammond_scanner_line_probe tools/scanner_line_probe.cpp)
target_link_libraries(hammond_scanner_line_probe PRIVATE hammond_core)
hammond_configure_target(hammond_scanner_line_probe)

# Independent first-order-hold realization; the original scanner probe remains.
add_executable(hammond_scanner_line_foh_probe tools/scanner_line_foh_probe.cpp)
target_link_libraries(hammond_scanner_line_foh_probe PRIVATE hammond_core)
hammond_configure_target(hammond_scanner_line_foh_probe)

add_executable(hammond_scanner_stage_probe tools/scanner_stage_probe.cpp)
target_link_libraries(hammond_scanner_stage_probe PRIVATE hammond_core)
target_include_directories(hammond_scanner_stage_probe PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
hammond_configure_target(hammond_scanner_stage_probe)

# Independent passive electrical probe; no Engine or acoustic path is added.
add_executable(hammond_crossover_probe tools/crossover_probe.cpp)
target_link_libraries(hammond_crossover_probe PRIVATE hammond_core)
hammond_configure_target(hammond_crossover_probe)

# Explicit integer-grid trajectory research; no Engine or audio route is added.
add_executable(hammond_causal_contact_grid_probe tools/causal_contact_grid_probe.cpp)
target_link_libraries(hammond_causal_contact_grid_probe PRIVATE hammond_core)
hammond_configure_target(hammond_causal_contact_grid_probe)

# Independent normalized mouth-input renderer; no organ profile or live route.
set(HAMMOND_ROTARY_AUTHORING "${CMAKE_CURRENT_SOURCE_DIR}/data/rotary/nominal-research-v1.json")
set(HAMMOND_ROTARY_HEADER "${HAMMOND_GENERATED_INCLUDE_DIR}/RotaryNominalProfile.h")
add_custom_command(
    OUTPUT "${HAMMOND_ROTARY_HEADER}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${HAMMOND_GENERATED_INCLUDE_DIR}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/compile_rotary_profile.py"
        --input "${HAMMOND_ROTARY_AUTHORING}" --output "${HAMMOND_ROTARY_HEADER}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tools/compile_rotary_profile.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/validate_rotary_profile.py" "${HAMMOND_ROTARY_AUTHORING}"
    COMMENT "Admitting the nominal rotary profile and compiling exact constants"
    VERBATIM)
add_executable(hammond_rotary_render tools/rotary_render.cpp "${HAMMOND_ROTARY_HEADER}")
target_link_libraries(hammond_rotary_render PRIVATE hammond_core)
target_include_directories(hammond_rotary_render PRIVATE "${HAMMOND_GENERATED_INCLUDE_DIR}")
hammond_configure_target(hammond_rotary_render)

add_executable(hammond_production_verify tools/production_verify.cpp)
target_link_libraries(hammond_production_verify PRIVATE hammond_core hammond_ui)
hammond_configure_target(hammond_production_verify)
add_dependencies(hammond_production_verify hammond_profile)

# Scripted production renderer behind tools/render_suite.py.
add_executable(hammond_reference_render tools/reference_render.cpp)
target_link_libraries(hammond_reference_render PRIVATE hammond_core)
hammond_configure_target(hammond_reference_render)
add_dependencies(hammond_reference_render hammond_profile)

add_executable(hammond_preset_levels tools/preset_levels.cpp)
target_link_libraries(hammond_preset_levels PRIVATE hammond_core)
hammond_configure_target(hammond_preset_levels)
add_dependencies(hammond_preset_levels hammond_profile)

# All offline tools receive lossless Windows argv through wmain. Keep this
# executable-only startup option away from the core, tests and optional plugin.
if(MINGW)
    foreach(cli_target hammond_render hammond_benchmark hammond_model_info
                       hammond_parameter_info hammond_console_trace hammond_pedal_trace
                       hammond_scanner_line_probe hammond_scanner_line_foh_probe hammond_rotary_render
                       hammond_scanner_stage_probe
                       hammond_source_leakage_probe hammond_source_leakage_benchmark)
        if(TARGET ${cli_target})
            target_link_options(${cli_target} PRIVATE -municode)
        endif()
    endforeach()
endif()

if(HAMMOND_BUILD_VST3)
    if(CMAKE_VERSION VERSION_LESS 3.25)
        message(FATAL_ERROR "The pinned optional VST3 SDK requires CMake 3.25 or newer.")
    endif()
    include(cmake/VerifyVst3Sdk.cmake)
    hammond_verify_vst3_sdk("${HAMMOND_VST3_SDK_ROOT}")
    set_target_properties(hammond_core hammond_ui PROPERTIES POSITION_INDEPENDENT_CODE ON)
    add_subdirectory(plugins/vst3)
endif()

add_subdirectory(apps/standalone)

add_executable(hammond_registration tools/registration.cpp)
target_link_libraries(hammond_registration PRIVATE
    hammond_standalone_support hammond_control_file_input)
hammond_configure_target(hammond_registration)
if(MINGW)
    target_link_options(hammond_registration PRIVATE -municode)
endif()

# Explicit developer authoring tool; installation copies its admitted payloads
# and never executes this program or writes a user's preference directory.
add_executable(hammond_generate_starter_registrations tools/generate_starter_registrations.cpp)
target_link_libraries(hammond_generate_starter_registrations PRIVATE hammond_standalone_support)
target_compile_definitions(hammond_generate_starter_registrations PRIVATE
    HAMMOND_STARTER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
hammond_configure_target(hammond_generate_starter_registrations)
if(MSVC)
    # The compiled source-root literal is decoded as UTF-8 by argument_path.
    target_compile_options(hammond_generate_starter_registrations PRIVATE /utf-8)
endif()
if(MINGW)
    target_link_options(hammond_generate_starter_registrations PRIVATE -municode)
endif()

if(BUILD_TESTING)
    find_package(Threads REQUIRED)
    set(HAMMOND_TEST_TARGETS ${HAMMOND_VST3_TEST_TARGETS} ${HAMMOND_STANDALONE_TEST_TARGETS})
    add_executable(hammond_rotary_motion_probe tests/probes/rotary_motion_probe.cpp)
    target_link_libraries(hammond_rotary_motion_probe PRIVATE hammond_core)
    hammond_configure_target(hammond_rotary_motion_probe)
    list(APPEND HAMMOND_TEST_TARGETS hammond_rotary_motion_probe)
    add_executable(hammond_rotary_propagation_probe tests/probes/rotary_propagation_probe.cpp)
    target_link_libraries(hammond_rotary_propagation_probe PRIVATE hammond_core)
    hammond_configure_target(hammond_rotary_propagation_probe)
    list(APPEND HAMMOND_TEST_TARGETS hammond_rotary_propagation_probe)
    add_executable(hammond_rotary_waveform_probe
        tests/probes/rotary_waveform_probe.cpp
        tests/reference/rotary_waveform_reference.h)
    target_link_libraries(hammond_rotary_waveform_probe PRIVATE hammond_core)
    target_include_directories(hammond_rotary_waveform_probe PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    hammond_configure_target(hammond_rotary_waveform_probe)
    list(APPEND HAMMOND_TEST_TARGETS hammond_rotary_waveform_probe)
    file(GLOB HAMMOND_CPP_TESTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_*.cpp")
    foreach(test_source IN LISTS HAMMOND_CPP_TESTS)
        get_filename_component(test_name "${test_source}" NAME_WE)
        add_executable(${test_name} "${test_source}")
        target_link_libraries(${test_name} PRIVATE hammond_core hammond_ui)
        if(test_name MATCHES "^test_(state_exchange|preset_headroom)$")
            target_link_libraries(${test_name} PRIVATE Threads::Threads)
        endif()
        target_include_directories(${test_name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
        if(test_name MATCHES "^test_rotary_renderer($|_)")
            # Dedicated transaction/lifetime tests may inspect the private
            # storage through the declared test friend. Never expose src/ as
            # a public core include or ship a test accessor implementation.
            target_include_directories(${test_name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
        endif()
        target_compile_definitions(${test_name} PRIVATE
            HAMMOND_TEST_PROFILE="${HAMMOND_COMPILED_PROFILE}"
            HAMMOND_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        hammond_configure_target(${test_name})
        add_dependencies(${test_name} hammond_profile)
        # Several tests keep whole engines on the stack. Give them the 8 MiB that
        # Linux and macOS give by default instead of the 1 MiB on Windows.
        if(MSVC)
            target_link_options(${test_name} PRIVATE /STACK:8388608)
        endif()
        add_test(NAME ${test_name} COMMAND ${test_name})
        if(test_name STREQUAL "test_preset_headroom")
            target_compile_definitions(${test_name} PRIVATE
                HAMMOND_REFERENCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/examples/reference")
            # Renders every preset through the whole engine.
            # RUN_SERIAL: it uses every core, which would starve the threaded
            # tests running beside it.
            set_tests_properties(${test_name} PROPERTIES TIMEOUT 1500 RUN_SERIAL TRUE)
            if(HAMMOND_ENABLE_SANITIZERS)
                set_tests_properties(${test_name} PROPERTIES TIMEOUT 2100)
            endif()
        endif()
        if(HAMMOND_ENABLE_SANITIZERS AND test_name MATCHES "^test_(audio_render|leslie_circuit|leslie_rotors)$")
            # The Leslie circuit solve is many times slower under the sanitizers.
            set_tests_properties(${test_name} PROPERTIES TIMEOUT 1500)
        endif()
        if(test_name MATCHES "^test_causal_contact_grid")
            set_tests_properties(${test_name} PROPERTIES
                TIMEOUT 90 LABELS "contact;causal;research")
        endif()
        list(APPEND HAMMOND_TEST_TARGETS ${test_name})
    endforeach()

    file(GLOB HAMMOND_PYTHON_TESTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_*.py")
    foreach(test_source IN LISTS HAMMOND_PYTHON_TESTS)
        get_filename_component(test_name "${test_source}" NAME_WE)
        add_test(NAME "python_${test_name}" COMMAND "${Python3_EXECUTABLE}" "${test_source}")
        set_tests_properties("python_${test_name}" PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1;HAMMOND_TEST_PROFILE=${HAMMOND_COMPILED_PROFILE};HAMMOND_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}")
        set_property(TEST "python_${test_name}" APPEND PROPERTY ENVIRONMENT
            "HAMMOND_SCANNER_LINE_PROBE_EXECUTABLE=$<TARGET_FILE:hammond_scanner_line_probe>")
        set_property(TEST "python_${test_name}" APPEND PROPERTY ENVIRONMENT
            "HAMMOND_SCANNER_LINE_FOH_PROBE_EXECUTABLE=$<TARGET_FILE:hammond_scanner_line_foh_probe>")
        set_property(TEST "python_${test_name}" APPEND PROPERTY ENVIRONMENT
            "HAMMOND_SCANNER_STAGE_PROBE_EXECUTABLE=$<TARGET_FILE:hammond_scanner_stage_probe>")
        if(test_name MATCHES "^test_(causal_contact_grid|contact_grid_conversion)")
            set_property(TEST "python_${test_name}" APPEND PROPERTY ENVIRONMENT
                "HAMMOND_CAUSAL_CONTACT_GRID_PROBE_EXECUTABLE=$<TARGET_FILE:hammond_causal_contact_grid_probe>")
            set_tests_properties("python_${test_name}" PROPERTIES
                TIMEOUT 90 LABELS "contact;causal;research")
        endif()
    endforeach()
    list(APPEND HAMMOND_TEST_TARGETS hammond_scanner_line_probe hammond_scanner_line_foh_probe
        hammond_scanner_stage_probe
        hammond_crossover_probe hammond_causal_contact_grid_probe)

    if(TEST python_test_scanner_foh_probe)
        set_tests_properties(python_test_scanner_foh_probe PROPERTIES
            TIMEOUT 90 LABELS "scanner;foh;probe")
    endif()

    if(TEST python_test_source_leakage_roundtrip)
        set_property(TEST python_test_source_leakage_roundtrip APPEND PROPERTY ENVIRONMENT
            "HAMMOND_SOURCE_LEAKAGE_PROBE_EXECUTABLE=$<TARGET_FILE:hammond_source_leakage_probe>")
        set_tests_properties(python_test_source_leakage_roundtrip PROPERTIES
            TIMEOUT 90 LABELS "source;leakage;data")
        list(APPEND HAMMOND_TEST_TARGETS hammond_source_leakage_probe hammond_source_leakage_benchmark)
    endif()

    if(TEST python_test_crossover_acceptance)
        set_property(TEST python_test_crossover_acceptance APPEND PROPERTY ENVIRONMENT
            "HAMMOND_CROSSOVER_PROBE_EXECUTABLE=$<TARGET_FILE:hammond_crossover_probe>")
        set_tests_properties(python_test_crossover_acceptance PROPERTIES
            TIMEOUT 90 LABELS "crossover;electrical;independent")
    endif()

    if(TEST python_test_rotary_motion_acceptance)
        set_property(TEST python_test_rotary_motion_acceptance APPEND PROPERTY ENVIRONMENT
            "HAMMOND_ROTARY_MOTION_PROBE_EXECUTABLE=$<TARGET_FILE:hammond_rotary_motion_probe>")
    endif()
    if(TEST python_test_rotary_propagation_acceptance)
        set_property(TEST python_test_rotary_propagation_acceptance APPEND PROPERTY ENVIRONMENT
            "HAMMOND_ROTARY_PROPAGATION_PROBE_EXECUTABLE=$<TARGET_FILE:hammond_rotary_propagation_probe>")
    endif()
    if(TEST python_test_rotary_waveform_acceptance)
        set_property(TEST python_test_rotary_waveform_acceptance APPEND PROPERTY ENVIRONMENT
            "HAMMOND_ROTARY_WAVEFORM_PROBE_EXECUTABLE=$<TARGET_FILE:hammond_rotary_waveform_probe>"
            "HAMMOND_ROTARY_WAVEFORM_REPORT_DIR=${CMAKE_BINARY_DIR}/rotary-waveform/$<CONFIG>/smoke")
        set_tests_properties(python_test_rotary_waveform_acceptance PROPERTIES
            TIMEOUT 120 LABELS "rotary;waveform;smoke")
        add_test(NAME python_test_rotary_waveform_report_admission
            COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_rotary_waveform_acceptance.py" --self-test)
        set_tests_properties(python_test_rotary_waveform_report_admission PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1"
            TIMEOUT 30 LABELS "rotary;waveform;admission")
        add_custom_target(check_rotary_waveform_full
            COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_rotary_waveform_acceptance.py"
                --mode full
                --probe "$<TARGET_FILE:hammond_rotary_waveform_probe>"
                --report-dir "${CMAKE_BINARY_DIR}/rotary-waveform/$<CONFIG>/full"
                --timeout-seconds 1500
            DEPENDS hammond_rotary_waveform_probe
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            USES_TERMINAL VERBATIM)
    endif()

    foreach(build_tool_test python_test_vst3_build_tools python_test_sdl2_dependency)
        if(TEST ${build_tool_test})
            set_property(TEST ${build_tool_test} APPEND PROPERTY ENVIRONMENT
                "HAMMOND_TEST_CMAKE=${CMAKE_COMMAND}")
        endif()
    endforeach()

    if(TARGET hammond_render)
        foreach(test_source IN LISTS HAMMOND_PYTHON_TESTS)
            get_filename_component(test_name "${test_source}" NAME_WE)
            set_property(TEST "python_${test_name}" APPEND PROPERTY ENVIRONMENT
                "HAMMOND_RENDER_EXECUTABLE=$<TARGET_FILE:hammond_render>")
        endforeach()
        list(APPEND HAMMOND_TEST_TARGETS hammond_render)
    endif()

    if(TEST python_test_model_info)
        set_property(TEST python_test_model_info APPEND PROPERTY ENVIRONMENT
            "HAMMOND_MODEL_INFO_EXECUTABLE=$<TARGET_FILE:hammond_model_info>")
        list(APPEND HAMMOND_TEST_TARGETS hammond_model_info)
    endif()

    if(TEST python_test_rotary_render_cli)
        set_property(TEST python_test_rotary_render_cli APPEND PROPERTY ENVIRONMENT
            "HAMMOND_ROTARY_RENDER_EXECUTABLE=$<TARGET_FILE:hammond_rotary_render>")
        set_tests_properties(python_test_rotary_render_cli PROPERTIES
            TIMEOUT 120 LABELS "rotary;waveform;offline")
        list(APPEND HAMMOND_TEST_TARGETS hammond_rotary_render)
    endif()

    if(TEST python_test_parameter_bridge)
        set_property(TEST python_test_parameter_bridge APPEND PROPERTY ENVIRONMENT
            "HAMMOND_PARAMETER_INFO_EXECUTABLE=$<TARGET_FILE:hammond_parameter_info>")
        list(APPEND HAMMOND_TEST_TARGETS hammond_parameter_info)
    endif()

    if(TEST python_test_preset_parameter_oracle)
        set_property(TEST python_test_preset_parameter_oracle APPEND PROPERTY ENVIRONMENT
            "HAMMOND_PARAMETER_INFO_EXECUTABLE=$<TARGET_FILE:hammond_parameter_info>"
            "HAMMOND_PRESET_PARAMETER_BOUNDARIES_EXECUTABLE=$<TARGET_FILE:test_preset_parameter_boundaries>")
        list(APPEND HAMMOND_TEST_TARGETS hammond_parameter_info test_preset_parameter_boundaries)
    endif()

    if(TEST python_test_console_benchmark)
        set_property(TEST python_test_console_benchmark APPEND PROPERTY ENVIRONMENT
            "HAMMOND_BENCHMARK_EXECUTABLE=$<TARGET_FILE:hammond_benchmark>")
        list(APPEND HAMMOND_TEST_TARGETS hammond_benchmark)
    endif()

    if(TEST python_test_cli_unicode)
        set_property(TEST python_test_cli_unicode APPEND PROPERTY ENVIRONMENT
            "HAMMOND_BENCHMARK_EXECUTABLE=$<TARGET_FILE:hammond_benchmark>"
            "HAMMOND_MODEL_INFO_EXECUTABLE=$<TARGET_FILE:hammond_model_info>"
            "HAMMOND_PARAMETER_INFO_EXECUTABLE=$<TARGET_FILE:hammond_parameter_info>")
        list(APPEND HAMMOND_TEST_TARGETS
            hammond_benchmark hammond_model_info hammond_parameter_info)
    endif()

    foreach(test_source IN LISTS HAMMOND_PYTHON_TESTS)
        get_filename_component(test_name "${test_source}" NAME_WE)
        set_property(TEST "python_${test_name}" APPEND PROPERTY ENVIRONMENT
            "HAMMOND_CONSOLE_TRACE_EXECUTABLE=$<TARGET_FILE:hammond_console_trace>")
    endforeach()
    list(APPEND HAMMOND_TEST_TARGETS hammond_console_trace)

    foreach(test_source IN LISTS HAMMOND_PYTHON_TESTS)
        get_filename_component(test_name "${test_source}" NAME_WE)
        set_property(TEST "python_${test_name}" APPEND PROPERTY ENVIRONMENT
            "HAMMOND_PEDAL_TRACE_EXECUTABLE=$<TARGET_FILE:hammond_pedal_trace>")
    endforeach()
    list(APPEND HAMMOND_TEST_TARGETS hammond_pedal_trace)

    if(TARGET test_control_file_input)
        target_link_libraries(test_control_file_input PRIVATE hammond_control_file_input)
        set_tests_properties(test_control_file_input PROPERTIES TIMEOUT 30 LABELS "registration;filesystem")
    endif()
    foreach(registration_test python_test_registration_cli python_test_registration_cli_admission
                              python_test_render_controls python_test_render_controls_admission
                              python_test_starter_registration_generator
                              python_test_starter_registration_oracle python_test_starter_auditions)
        if(TEST ${registration_test})
            set_property(TEST ${registration_test} APPEND PROPERTY ENVIRONMENT
                "HAMMOND_REGISTRATION_EXECUTABLE=$<TARGET_FILE:hammond_registration>"
                "HAMMOND_RENDER_EXECUTABLE=$<TARGET_FILE:hammond_render>"
                "HAMMOND_STARTER_GENERATOR_EXECUTABLE=$<TARGET_FILE:hammond_generate_starter_registrations>"
                "HAMMOND_TEST_PROFILE=${HAMMOND_COMPILED_PROFILE}")
            set_tests_properties(${registration_test} PROPERTIES TIMEOUT 90 LABELS "registration;offline")
        endif()
    endforeach()
    list(APPEND HAMMOND_TEST_TARGETS hammond_registration hammond_generate_starter_registrations)

    # Unlike invoking CTest directly, this target first builds its required inputs.
    add_custom_target(check
        COMMAND "${CMAKE_CTEST_COMMAND}" --output-on-failure --no-tests=error -C "$<CONFIG>"
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
        DEPENDS hammond_profile ${HAMMOND_TEST_TARGETS}
        USES_TERMINAL)
endif()

# Component-scoped installation is defined after all targets and tests.
include(cmake/InstallHammondTools.cmake)
include(cmake/InstallRegistrationTools.cmake)
include(cmake/InstallContactReferenceTools.cmake)
include(cmake/InstallContactGridConversionTools.cmake)
include(cmake/InstallSourceLeakageTools.cmake)
include(cmake/InstallCrossoverTools.cmake)
include(cmake/InstallCaptureTools.cmake)
include(cmake/InstallStandalone.cmake)

if(BUILD_TESTING AND TEST python_test_registration_install)
    set_property(TEST python_test_registration_install APPEND PROPERTY ENVIRONMENT
        "HAMMOND_TEST_CMAKE=${CMAKE_COMMAND}"
        "HAMMOND_TEST_BUILD_DIR=${CMAKE_BINARY_DIR}"
        "HAMMOND_TEST_CONFIG=$<CONFIG>"
        "HAMMOND_TEST_CMAKE_GENERATOR=${CMAKE_GENERATOR}"
        "HAMMOND_TEST_CMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
        "HAMMOND_INSTALL_BINDIR=${CMAKE_INSTALL_BINDIR}"
        "HAMMOND_INSTALL_DATADIR=${CMAKE_INSTALL_DATADIR}"
        "HAMMOND_REGISTRATION_EXECUTABLE=$<TARGET_FILE:hammond_registration>")
    set_tests_properties(python_test_registration_install PROPERTIES
        TIMEOUT 180 LABELS "registration;install;relocation")
endif()

if(HAMMOND_BUILD_STANDALONE AND BUILD_TESTING)
    add_test(NAME test_standalone_install
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/apps/standalone/native_tests/test_standalone_install.py")
    set(_hammond_standalone_test_environment
        "PYTHONDONTWRITEBYTECODE=1"
        "HAMMOND_TEST_CMAKE=${CMAKE_COMMAND}"
        "HAMMOND_TEST_BUILD_DIR=${CMAKE_BINARY_DIR}"
        "HAMMOND_TEST_CONFIG=$<CONFIG>"
        "HAMMOND_STANDALONE_EXECUTABLE=$<TARGET_FILE:hammond_standalone>"
        "HAMMOND_SDL2_ROOT=${HAMMOND_SDL2_ROOT}"
        "HAMMOND_INSTALL_BINDIR=${CMAKE_INSTALL_BINDIR}"
        "HAMMOND_INSTALL_DATADIR=${CMAKE_INSTALL_DATADIR}"
        "HAMMOND_TEST_ENABLE_MIDI=$<BOOL:${HAMMOND_ENABLE_MIDI}>"
        "HAMMOND_STANDALONE_CAPABILITIES=${CMAKE_CURRENT_BINARY_DIR}/generated/standalone-capabilities.json")
    if(HAMMOND_ENABLE_MIDI)
        list(APPEND _hammond_standalone_test_environment
            "HAMMOND_RTMIDI_PREPARED_ROOT=$<TARGET_PROPERTY:hammond_rtmidi,HAMMOND_RTMIDI_PREPARED_ROOT>"
            "HAMMOND_RTMIDI_BACKEND=$<TARGET_PROPERTY:hammond_rtmidi,HAMMOND_RTMIDI_BACKEND>")
    else()
        list(APPEND _hammond_standalone_test_environment
            "HAMMOND_RTMIDI_PREPARED_ROOT=" "HAMMOND_RTMIDI_BACKEND=")
    endif()
    set_tests_properties(test_standalone_install PROPERTIES
        TIMEOUT 90 LABELS "standalone;native"
        ENVIRONMENT "${_hammond_standalone_test_environment}")
endif()

if(HAMMOND_BUILD_VST3 AND BUILD_TESTING)
    add_test(NAME test_native_install
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/plugins/vst3/tests/test_native_install.py")
    get_target_property(HAMMOND_NATIVE_INSTALL_BUNDLE HammondB3 SMTG_PLUGIN_PACKAGE_PATH)
    set_tests_properties(test_native_install PROPERTIES
        TIMEOUT 240
        ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1;HAMMOND_TEST_CMAKE=${CMAKE_COMMAND};HAMMOND_TEST_BUILD_DIR=${CMAKE_BINARY_DIR};HAMMOND_TEST_CONFIG=$<CONFIG>;HAMMOND_TEST_PROFILE=${HAMMOND_COMPILED_PROFILE};HAMMOND_TEST_VST3_BUNDLE=${HAMMOND_NATIVE_INSTALL_BUNDLE};HAMMOND_TEST_NATIVE_MODULE=$<TARGET_FILE:HammondB3>;HAMMOND_TEST_NATIVE_ABI=$<TARGET_FILE:test_native_abi>;HAMMOND_INSTALL_LIBDIR=${CMAKE_INSTALL_LIBDIR}")
endif()
