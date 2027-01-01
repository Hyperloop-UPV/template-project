cmake_minimum_required(VERSION 3.14)

project(template-project LANGUAGES ASM C CXX)
include(CTest)
enable_testing()

set(EXECUTABLE ${PROJECT_NAME}.elf)
set(BOARD_NAME "TEST" CACHE STRING "Board key from ADJ boards.json")
if(BOARD_NAME STREQUAL "")
  message(FATAL_ERROR "BOARD_NAME cannot be empty")
endif()
set(STLIB_DIR ${CMAKE_CURRENT_LIST_DIR}/deps/ST-LIB)
set(LD_SCRIPT_INPUT ${STLIB_DIR}/LinkerScript.ld)
set(LD_SCRIPT ${CMAKE_BINARY_DIR}/LinkerScript.ld)

find_package(Python3 COMPONENTS Interpreter REQUIRED)

if(CMAKE_HOST_WIN32)
  set(VENV_PYTHON ${CMAKE_SOURCE_DIR}/virtual/Scripts/python)
else()
  set(VENV_PYTHON ${CMAKE_SOURCE_DIR}/virtual/bin/python)
endif()
if(EXISTS "${VENV_PYTHON}")
  set(PYTHON_FOR_TOOLS "${VENV_PYTHON}")
else()
  set(PYTHON_FOR_TOOLS "${Python3_EXECUTABLE}")
endif()

option(USE_ETHERNET "Enable ethernet peripheral" OFF)
option(TARGET_NUCLEO "Targets the STM32H723 Nucleo development board" OFF)
option(BUILD_EXAMPLES "Build Core/Src/Examples sources" OFF)
option(ITCM_BUILD "Build code in ITCM (fast execution, no wait states)" OFF)
set(ITCM_SIZE "64K" CACHE STRING "ITCM size: 64K, 128K, 192K, or 256K")
option(USE_CCACHE "Use ccache if available" ON)
option(ENABLE_LTO "Enable link-time optimization (LTO)" ON)

if(USE_CCACHE)
  find_program(CCACHE_PROGRAM ccache)
  if(CCACHE_PROGRAM)
    set(CMAKE_C_COMPILER_LAUNCHER ${CCACHE_PROGRAM})
    set(CMAKE_CXX_COMPILER_LAUNCHER ${CCACHE_PROGRAM})
    set(CMAKE_ASM_COMPILER_LAUNCHER ${CCACHE_PROGRAM})
  endif()
endif()

# Preprocess linker script through C preprocessor
add_custom_command(
  OUTPUT ${LD_SCRIPT}
  COMMAND ${CMAKE_C_COMPILER} -E -P -x c
    -D__ITCM_BUILD=$<IF:$<BOOL:${ITCM_BUILD}>,1,0>
    -D__ITCM_SIZE=${ITCM_SIZE}
    -o ${LD_SCRIPT} ${LD_SCRIPT_INPUT}
  DEPENDS ${LD_SCRIPT_INPUT}
  COMMENT "Preprocessing linker script (ITCM_BUILD=${ITCM_BUILD}, ITCM_SIZE=${ITCM_SIZE})"
)

add_custom_target(preprocess_linker_script
  DEPENDS ${LD_SCRIPT}
)

message(STATUS "Template project: CMAKE_CROSSCOMPILING = ${CMAKE_CROSSCOMPILING}")
message(STATUS "Template project: USE_ETHERNET         = ${USE_ETHERNET}")
message(STATUS "Template project: TARGET_NUCLEO        = ${TARGET_NUCLEO}")
message(STATUS "Template project: ITCM_BUILD           = ${ITCM_BUILD}")
message(STATUS "Template project: ITCM_SIZE            = ${ITCM_SIZE}")
message(STATUS "Template project: BOARD_NAME           = ${BOARD_NAME}")

add_subdirectory(${STLIB_DIR})
message(STATUS "Using ST-LIB target: ${STLIB_LIBRARY}")

# adj codegen
set(CODEGEN_DIR ${CMAKE_SOURCE_DIR}/Core/Inc/Code_generation)
set(CODEGEN_SRC ${CODEGEN_DIR}/codegen_main.c)

# Locate JSON folder: JSON_ADE or ADJ. Fail only if neither exists.
if(IS_DIRECTORY "${CODEGEN_DIR}/ADJ")
  set(CODEGEN_JSON_DIR "${CODEGEN_DIR}/ADJ")
  set(CODEGEN_JSON_FOLDER "ADJ")
elseif(IS_DIRECTORY "${CODEGEN_DIR}/JSON_ADE")
  set(CODEGEN_JSON_DIR "${CODEGEN_DIR}/JSON_ADE")
  set(CODEGEN_JSON_FOLDER "JSON_ADE")
else()
  message(FATAL_ERROR
    "Neither JSON_ADE nor ADJ folder found in ${CODEGEN_DIR}. "
    "One of them must exist.")
endif()
message(STATUS "Template project: Using adj folder: ${CODEGEN_JSON_FOLDER}")

file(GLOB_RECURSE GENERATOR_JSONS
  CONFIGURE_DEPENDS
  "${CODEGEN_JSON_DIR}/*.json"
)

if(CMAKE_HOST_WIN32)
  set(CODEGEN_EXE ${CMAKE_BINARY_DIR}/codegen.exe)
else()
  set(CODEGEN_EXE ${CMAKE_BINARY_DIR}/codegen)
endif()

add_custom_command(
  OUTPUT ${CODEGEN_EXE}
  COMMAND gcc ${CODEGEN_SRC} -o ${CODEGEN_EXE} -Wall -Wextra -Werror
  DEPENDS
    ${CODEGEN_SRC}
    ${CODEGEN_DIR}/codegen_parser.c
    ${CODEGEN_DIR}/codegen_generator.c
    ${CODEGEN_DIR}/codegen.h
  COMMENT "Compiling codegen.c"
)

add_custom_target(build_codegen DEPENDS ${CODEGEN_EXE})

set(GENERATED_COMMS ${CMAKE_SOURCE_DIR}/Core/Inc/Communications/Comms.hpp)
add_custom_command(
  OUTPUT
  ${GENERATED_COMMS}
  ${GENERATED_ORDER_PACKETS}
  COMMAND ${CODEGEN_EXE} ${BOARD_NAME}
  WORKING_DIRECTORY ${CODEGEN_DIR}
  DEPENDS ${CODEGEN_EXE} ${GENERATOR_JSONS}
  COMMENT "Generating communications code for ${BOARD_NAME}"
)

add_custom_target(run_generator DEPENDS ${GENERATED_COMMS})

file(GLOB_RECURSE METADATA_SOURCES
  CONFIGURE_DEPENDS
  ${CMAKE_SOURCE_DIR}/Core/*.c
  ${CMAKE_SOURCE_DIR}/Core/*.cpp
  ${CMAKE_SOURCE_DIR}/Core/*.h
  ${CMAKE_SOURCE_DIR}/Core/*.hpp
)

set(METADATA_OUTPUT ${CMAKE_SOURCE_DIR}/Core/Src/Runes/generated_metadata.cpp)
set(METADATA_TEMPLATE ${CMAKE_SOURCE_DIR}/tools/binary_metadata_template.cpp)
set(METADATA_SCRIPT ${CMAKE_SOURCE_DIR}/tools/generate_binary_metadata.py)

list(REMOVE_ITEM METADATA_SOURCES ${METADATA_OUTPUT})

add_custom_command(
  OUTPUT ${METADATA_OUTPUT}
  COMMAND ${PYTHON_FOR_TOOLS} ${METADATA_SCRIPT}
  WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
  DEPENDS
  ${METADATA_SCRIPT}
  ${METADATA_TEMPLATE}
  ${METADATA_SOURCES}
  COMMENT "Generating binary metadata"
)

add_custom_target(generate_binary_metadata
  DEPENDS ${METADATA_OUTPUT}
)

if(CMAKE_CROSSCOMPILING)
  file(GLOB_RECURSE SOURCE_C CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/Core/*.c)
  file(GLOB_RECURSE SOURCE_CPP CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/Core/*.cpp)
  file(GLOB_RECURSE SOURCE_H CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/Core/*.h)
  file(GLOB_RECURSE SOURCE_HPP CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/Core/*.hpp)

  # code generation is not to be compiled for board
  list(FILTER SOURCE_C   EXCLUDE REGEX "/Code_generation/")
  list(FILTER SOURCE_CPP EXCLUDE REGEX "/Code_generation/")
  list(FILTER SOURCE_H   EXCLUDE REGEX "/Code_generation/")
  list(FILTER SOURCE_HPP EXCLUDE REGEX "/Code_generation/")

  if(NOT BUILD_EXAMPLES)
    file(GLOB_RECURSE EXAMPLE_CPP CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/Core/Src/Examples/*.cpp)
    list(REMOVE_ITEM SOURCE_CPP ${EXAMPLE_CPP})
  endif()

  set(EXAMPLE_SELECTED OFF)
  # If an EXAMPLE_* macro is injected through CXX flags, mark the build as
  # example-selected so main.cpp can disable only the default main().
  if(BUILD_EXAMPLES)
    if(CMAKE_CXX_FLAGS MATCHES "(^|[ \t])-DEXAMPLE_[A-Za-z0-9_]+")
      set(EXAMPLE_SELECTED ON)
      message(STATUS "Template project: EXAMPLE_* detected, disabling default main()")
    endif()
  endif()

  add_executable(${EXECUTABLE}
    ${SOURCE_C}
    ${SOURCE_CPP}
    ${SOURCE_H}
    ${SOURCE_HPP}

    $<$<BOOL:${CMAKE_CROSSCOMPILING}>:${STLIB_DIR}/StartupCode.s>
  )

  add_dependencies(${EXECUTABLE} preprocess_linker_script)

  target_link_libraries(${EXECUTABLE} PRIVATE
    ${STLIB_LIBRARY}
  )

  set_target_properties(${EXECUTABLE} PROPERTIES
    CXX_STANDARD 23
    CXX_STANDARD_REQUIRED YES
    C_STANDARD 17
    C_STANDARD_REQUIRED YES
    LINK_DEPENDS ${LD_SCRIPT}
  )

  target_compile_definitions(${EXECUTABLE} PRIVATE
    $<$<BOOL:${EXAMPLE_SELECTED}>:EXAMPLE_SELECTED>
    $<$<BOOL:${USE_ETHERNET}>:STLIB_ETH>
    $<IF:$<BOOL:${TARGET_NUCLEO}>,NUCLEO,BOARD>
    $<IF:$<BOOL:${TARGET_NUCLEO}>,HSE_VALUE=8000000,HSE_VALUE=25000000>
    __ITCM_BUILD=$<IF:$<BOOL:${ITCM_BUILD}>,1,0>
    __ITCM_SIZE=${ITCM_SIZE}
  )

  target_compile_options(${EXECUTABLE} PRIVATE
    $<$<BOOL:${CMAKE_CROSSCOMPILING}>:-mcpu=cortex-m7>
    $<$<BOOL:${CMAKE_CROSSCOMPILING}>:-mfpu=fpv5-d16>
    $<$<BOOL:${CMAKE_CROSSCOMPILING}>:-mfloat-abi=hard>
    $<$<BOOL:${CMAKE_CROSSCOMPILING}>:-mthumb>
    $<$<BOOL:${CMAKE_CROSSCOMPILING}>:-specs=nosys.specs>
    $<$<CONFIG:Debug>:-g>
    $<$<CONFIG:RelWithDebInfo>:-g>
    -ffunction-sections
    -fdata-sections
    -fno-exceptions

    $<$<AND:$<BOOL:${ENABLE_LTO}>,$<NOT:$<CONFIG:DEBUG>>>:-flto=auto>

    -Wno-psabi

    $<$<COMPILE_LANGUAGE:C>:-w>

    $<$<COMPILE_LANGUAGE:CXX>:-Wall>
    # $<$<COMPILE_LANGUAGE:CXX>:-Wpedantic>
    $<$<COMPILE_LANGUAGE:CXX>:-Werror>
    $<$<COMPILE_LANGUAGE:CXX>:-fno-use-cxa-atexit>
    $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>
  )

  target_include_directories(${EXECUTABLE} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Core/Inc
  )

  target_link_options(${EXECUTABLE} PRIVATE
    $<$<BOOL:${CMAKE_CROSSCOMPILING}>:-T${LD_SCRIPT}>
    $<$<BOOL:${CMAKE_CROSSCOMPILING}>:-mcpu=cortex-m7>
    $<$<BOOL:${CMAKE_CROSSCOMPILING}>:-mthumb>
    $<$<BOOL:${CMAKE_CROSSCOMPILING}>:-mfpu=fpv5-d16>
    $<$<BOOL:${CMAKE_CROSSCOMPILING}>:-mfloat-abi=hard>
    $<$<BOOL:${CMAKE_CROSSCOMPILING}>:-specs=nosys.specs>
    $<$<BOOL:${CMAKE_CROSSCOMPILING}>:-lc>
    $<$<BOOL:${CMAKE_CROSSCOMPILING}>:-lm>
    $<$<BOOL:${CMAKE_CROSSCOMPILING}>:-lnosys>
    $<$<BOOL:${CMAKE_CROSSCOMPILING}>:-Wl,-Map=${PROJECT_NAME}.map,--cref>
    $<$<BOOL:${CMAKE_CROSSCOMPILING}>:-Wl,--gc-sections>

    $<$<AND:$<BOOL:${ENABLE_LTO}>,$<NOT:$<CONFIG:DEBUG>>>:-flto>
  )

  add_dependencies(${EXECUTABLE} run_generator generate_binary_metadata)


  # Post-build: Copy binary to out/build/latest.elf and create marker for BOARD builds
  add_custom_command(TARGET ${EXECUTABLE} POST_BUILD
    # Create output directory
    COMMAND ${CMAKE_COMMAND} -E make_directory
    ${CMAKE_SOURCE_DIR}/out/build
    # Copy the built binary to out/build/latest.elf
    COMMAND ${CMAKE_COMMAND} -E copy
    $<TARGET_FILE:${EXECUTABLE}>
    ${CMAKE_SOURCE_DIR}/out/build/latest.elf
    COMMENT "Copying ${EXECUTABLE} to out/build/latest.elf"
  )

  # Create or remove marker file for BOARD builds (used by preflash_check.py)
  if(NOT TARGET_NUCLEO)
    add_custom_command(TARGET ${EXECUTABLE} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E touch ${CMAKE_SOURCE_DIR}/out/build/board_build_marker
      COMMENT "Creating BOARD build marker for pre-flash check"
    )
  else()
    add_custom_command(TARGET ${EXECUTABLE} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E remove -f ${CMAKE_SOURCE_DIR}/out/build/board_build_marker
      COMMENT "Removing BOARD build marker (NUCLEO build)"
    )
  endif()
endif()

if(PROJECT_IS_TOP_LEVEL)
  execute_process(
    COMMAND ${CMAKE_COMMAND} -E create_symlink
    ${CMAKE_BINARY_DIR}/compile_commands.json
    ${CMAKE_CURRENT_SOURCE_DIR}/compile_commands.json
  )
endif()