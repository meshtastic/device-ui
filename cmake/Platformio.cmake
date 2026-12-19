# --------------------------------------------------------------------------- #
#  Platformio.cmake - discover packages that PlatformIO already downloaded.   #
# --------------------------------------------------------------------------- #
#
# PlatformIO installs every toolchain and Arduino core under
#
#   <core dir>/packages/<package name>
#   <core dir>/packages/<package name>@<version>   (when several versions coexist)
#
# The core dir is $PLATFORMIO_CORE_DIR, or ~/.platformio on Linux/macOS and
# %USERPROFILE%/.platformio on Windows.  Nothing here shells out to the `pio`
# CLI, so configuring CMake does not depend on the PlatformIO virtualenv being
# on PATH; the packages a `pio run` would use are read directly.
#
# Provides:
#
#   pio_find_package(<name> <out-var> [REQUIRED])
#       Directory of an installed package (plain or @<version> suffixed).
#       Overridable with -DPIO_PACKAGE_<UPPER_SNAKE_NAME>_DIR=<path>.
#
#   pio_find_program(<package-dir> <program> <out-var> [REQUIRED])
#       Absolute path of <package-dir>/bin/<program>, with or without a host
#       executable suffix.  Note that these are *host* programs, so the target's
#       CMAKE_EXECUTABLE_SUFFIX must not be applied to them.
#
#   pio_package_version(<dir> <out-var>)
#       "version" field of <dir>/package.json ("" when unavailable).
#
# Discovery can be pointed somewhere else with -DPIO_CORE_DIR=<path>.
#
# Results are returned in the caller's scope and deliberately not cached: a
# toolchain file is re-read on every configure, and a stale cached compiler
# path is much more confusing than a re-discovery.

if(NOT DEFINED PIO_CORE_DIR)
    if(DEFINED ENV{PLATFORMIO_CORE_DIR} AND NOT "$ENV{PLATFORMIO_CORE_DIR}" STREQUAL "")
        set(_pio_core_dir "$ENV{PLATFORMIO_CORE_DIR}")
    elseif(WIN32 AND NOT "$ENV{USERPROFILE}" STREQUAL "")
        set(_pio_core_dir "$ENV{USERPROFILE}/.platformio")
    elseif(NOT "$ENV{HOME}" STREQUAL "")
        set(_pio_core_dir "$ENV{HOME}/.platformio")
    else()
        set(_pio_core_dir "")
    endif()
else()
    set(_pio_core_dir "${PIO_CORE_DIR}")
endif()

file(TO_CMAKE_PATH "${_pio_core_dir}" _pio_core_dir)

set(PIO_CORE_DIR "${_pio_core_dir}"
    CACHE PATH "PlatformIO core directory (the one containing packages/)")
set(PIO_PACKAGES_DIR "${_pio_core_dir}/packages"
    CACHE PATH "PlatformIO package directory")

message(STATUS "PlatformIO core directory: ${PIO_CORE_DIR}")
if(NOT IS_DIRECTORY "${PIO_PACKAGES_DIR}")
    message(STATUS "  (no packages/ here yet - install with 'pio pkg install -g -p <platform>'"
                   " or by building once with 'pio run')")
endif()

function(pio_find_package name out_var)
    cmake_parse_arguments(PF "REQUIRED" "" "" ${ARGN})

    string(TOUPPER "${name}" _upper)
    string(REPLACE "-" "_" _upper "${_upper}")

    set(_found "")
    set(_searched "")

    if(DEFINED PIO_PACKAGE_${_upper}_DIR AND NOT "${PIO_PACKAGE_${_upper}_DIR}" STREQUAL "")
        file(TO_CMAKE_PATH "${PIO_PACKAGE_${_upper}_DIR}" _override)
        list(APPEND _searched "PIO_PACKAGE_${_upper}_DIR=${_override}")
        if(IS_DIRECTORY "${_override}")
            set(_found "${_override}")
        endif()
    endif()

    if(_found STREQUAL "" AND IS_DIRECTORY "${PIO_PACKAGES_DIR}/${name}")
        list(APPEND _searched "${PIO_PACKAGES_DIR}/${name}")
        set(_found "${PIO_PACKAGES_DIR}/${name}")
    endif()

    if(_found STREQUAL "")
        file(GLOB _versioned RELATIVE "${PIO_PACKAGES_DIR}" "${PIO_PACKAGES_DIR}/${name}@*")
        foreach(entry ${_versioned})
            if(IS_DIRECTORY "${PIO_PACKAGES_DIR}/${entry}")
                list(APPEND _searched "${PIO_PACKAGES_DIR}/${entry}")
            endif()
        endforeach()
        # Keep the newest version; CMake's VERSION_LESS handles PlatformIO's
        # dotted revisions such as 1.90301.200702.
        foreach(entry ${_versioned})
            if(NOT IS_DIRECTORY "${PIO_PACKAGES_DIR}/${entry}")
                continue()
            endif()
            string(REGEX REPLACE "^${name}@" "" version "${entry}")
            if(_found STREQUAL "")
                set(_found "${PIO_PACKAGES_DIR}/${entry}")
                set(_found_version "${version}")
            elseif(_found_version VERSION_LESS version)
                set(_found "${PIO_PACKAGES_DIR}/${entry}")
                set(_found_version "${version}")
            endif()
        endforeach()
    endif()

    if(_found STREQUAL "" AND PF_REQUIRED)
        string(REPLACE ";" "\n  - " _searched_pretty "${_searched}")
        if(_searched STREQUAL "")
            set(_searched_pretty "${PIO_PACKAGES_DIR}/${name}")
        endif()
        message(FATAL_ERROR
            "PlatformIO package '${name}' was not found.\n"
            "  Searched:\n  - ${_searched_pretty}\n"
            "  Install it ('pio pkg install -g -p <platform>', or one plain 'pio run' in\n"
            "  the firmware repository) or point CMake at it with\n"
            "  -DPIO_PACKAGE_${_upper}_DIR=<path>.")
    endif()

    set(${out_var} "${_found}" PARENT_SCOPE)
endfunction()

function(pio_find_program package_dir program out_var)
    cmake_parse_arguments(PF "REQUIRED" "" "" ${ARGN})

    set(_result "")
    if(package_dir)
        # Toolchain binaries are executables of the build host: plain, .exe on
        # Windows, plus whatever the host platform module reports.
        foreach(_suffix "" "${CMAKE_HOST_EXECUTABLE_SUFFIX}" ".exe")
            set(_candidate "${package_dir}/bin/${program}${_suffix}")
            if(EXISTS "${_candidate}")
                set(_result "${_candidate}")
                break()
            endif()
        endforeach()
    endif()

    if(_result STREQUAL "" AND PF_REQUIRED)
        message(FATAL_ERROR
            "Compiler '${program}' is not in '${package_dir}/bin'.\n"
            "  The installed toolchain revision probably differs from the one expected.\n"
            "  Re-run the matching 'pio pkg install' / 'pio run', override the package\n"
            "  location with -DPIO_PACKAGE_<NAME>_DIR=<path>, or skip discovery entirely\n"
            "  and pass -DCMAKE_CXX_COMPILER=<absolute path to a compiler>.")
    endif()

    set(${out_var} "${_result}" PARENT_SCOPE)
endfunction()

function(pio_package_version dir out_var)
    set(_version "")
    if(EXISTS "${dir}/package.json")
        file(READ "${dir}/package.json" _json)
        string(REGEX MATCH "\"version\"[ \t\r\n]*:[ \t\r\n]*\"([^\"]+)\"" _match "${_json}")
        set(_version "${CMAKE_MATCH_1}")
    endif()
    set(${out_var} "${_version}" PARENT_SCOPE)
endfunction()

function(pio_find_platform name out_var)
    set(_found "")
    if(IS_DIRECTORY "${PIO_CORE_DIR}/platforms/${name}")
        set(_found "${PIO_CORE_DIR}/platforms/${name}")
    else()
        file(GLOB _versioned "${PIO_CORE_DIR}/platforms/${name}@*")
        foreach(entry ${_versioned})
            if(IS_DIRECTORY "${entry}/boards")
                set(_found "${entry}")
                break()
            endif()
        endforeach()
    endif()
    set(${out_var} "${_found}" PARENT_SCOPE)
endfunction()

# Read "<key>/<subkey>" out of <platform>/boards/<board>.json.  Returns "" when
# the platform, the board or the key is unavailable so callers can fall back.
function(pio_board_property platform board path out_var)
    set(_value "")
    set(_json "")
    pio_find_platform("${platform}" _platform_dir)
    if(_platform_dir AND NOT "${board}" STREQUAL "")
        set(_json "${_platform_dir}/boards/${board}.json")
    endif()
    if(_json AND EXISTS "${_json}")
        file(READ "${_json}" _content)
        string(REPLACE "/" ";" _parts "${path}")
        string(JSON _read ERROR_VARIABLE _err GET "${_content}" ${_parts})
        if(_err STREQUAL "NOTFOUND")
            set(_value "${_read}")
        endif()
    elseif(_platform_dir AND NOT "${board}" STREQUAL "")
        message(WARNING "PlatformIO board '${board}' is not in ${_platform_dir}/boards/")
    endif()
    set(${out_var} "${_value}" PARENT_SCOPE)
endfunction()

# pio_check_variant(<variants root> <name> <chip> <variable>)
#     An Arduino build is only complete with variants/<name>/pins_arduino.h, so
#     a name that has no directory is worth reporting while configuring instead
#     of later in an unclear compile error.
function(pio_check_variant root name chip variable)
    if(NOT "${root}" STREQUAL "" AND NOT IS_DIRECTORY "${root}/${name}")
        file(GLOB _pio_variants RELATIVE "${root}" "${root}/*${chip}*")
        list(SORT _pio_variants)
        list(JOIN _pio_variants ", " _pio_variants)
        message(WARNING
            "variants/${name} does not exist in ${root}.\n"
            "  Select a real one with -DPIO_BOARD=<board> or -D${variable}=<name>,\n"
            "  for this chip e.g.: ${_pio_variants}")
    endif()
endfunction()

# --------------------------------------------------------------------------- #
#  Toolchain selection                                                         #
# --------------------------------------------------------------------------- #
#
# pio_resolve_toolchain(<triple> <candidate packages> <out-var>)
#     First package that ships <triple>-g++ wins.

function(pio_resolve_toolchain triple candidates out_dir)
    set(_dir "")
    set(_bin "")
    set(_tried "")

    foreach(pkg ${candidates})
        pio_find_package(${pkg} _pkg_dir)
        if(NOT _pkg_dir)
            list(APPEND _tried "${PIO_PACKAGES_DIR}/${pkg} (not installed)")
            continue()
        endif()
        pio_find_program(${_pkg_dir} ${triple}-g++ _cxx)
        if(_cxx)
            set(_dir "${_pkg_dir}")
            break()
        endif()
        list(APPEND _tried "${_pkg_dir} (no ${triple}-g++)")
    endforeach()

    if(NOT _dir)
        string(REPLACE ";" "\n  - " _tried_pretty "${_tried}")
        message(FATAL_ERROR
            "No PlatformIO toolchain providing '${triple}-g++' was found.\n"
            "  Tried:\n  - ${_tried_pretty}\n"
            "  Install the toolchain by running one PlatformIO build for this board\n"
            "  ('pio run -e <env>'), or point CMake straight at a compiler with\n"
            "  -DCMAKE_CXX_COMPILER=<absolute path> (and -DCMAKE_C_COMPILER).")
    endif()

    set(${out_dir} "${_dir}" PARENT_SCOPE)
endfunction()

# pio_pick_toolchain(<triple> <candidate packages>)
#     Sets the compilers and the matching binutils, so CMake never mixes the
#     host 'ar'/'ranlib' into target archives.  An explicitly passed
#     -DCMAKE_CXX_COMPILER always wins over discovery.
macro(pio_pick_toolchain triple pio_candidates)
    # A toolchain file is read more than once per configure; PIO_RESOLVED_CXX_COMPILER
    # tells our own choice apart from a user supplied -DCMAKE_CXX_COMPILER.
    if(CMAKE_CXX_COMPILER AND NOT (CMAKE_CXX_COMPILER STREQUAL "${PIO_RESOLVED_CXX_COMPILER}"))
        message(STATUS "Using the explicitly given compiler ${CMAKE_CXX_COMPILER};"
                       " PlatformIO toolchain discovery skipped")
        if(NOT CMAKE_C_COMPILER)
            get_filename_component(_pio_sibling_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
            if(EXISTS "${_pio_sibling_bin}/${triple}-gcc")
                set(CMAKE_C_COMPILER "${_pio_sibling_bin}/${triple}-gcc")
            endif()
            unset(_pio_sibling_bin)
        endif()
    else()
        pio_resolve_toolchain("${triple}" "${pio_candidates}" _piopicked_package)
        pio_apply_toolchain("${triple}" _piopicked_package)
        set(PIO_RESOLVED_CXX_COMPILER "${CMAKE_CXX_COMPILER}")
        unset(_piopicked_package)
    endif()
endmacro()

# Assign the compiler plus the matching binutils, so CMake never mixes in the
# host 'ar'/'ranlib' when creating archives for the target.
macro(pio_apply_toolchain triple pio_package_dir)
    # Compilers: xtensa/riscv packages ship -gcc, a few only -cc.
    pio_find_program("${${pio_package_dir}}" ${triple}-gcc _pio_cc)
    if(NOT _pio_cc)
        pio_find_program("${${pio_package_dir}}" ${triple}-cc _pio_cc)
    endif()
    pio_find_program("${${pio_package_dir}}" ${triple}-g++ _pio_cxx REQUIRED)

    set(CMAKE_C_COMPILER "${_pio_cc}")
    set(CMAKE_CXX_COMPILER "${_pio_cxx}")
    if(_pio_cc)
        set(CMAKE_ASM_COMPILER "${_pio_cc}")
    endif()

    # Pass the matching binutils on so archives get built for the target; leave
    # out anything the package does not carry, so CMake can still search for it.
    foreach(_pio_tool AR:ar RANLIB:ranlib OBJCOPY:objcopy OBJDUMP:objdump NM:nm SIZE:size STRIP:strip)
        string(REPLACE ":" ";" _pio_tool_parts "${_pio_tool}")
        list(GET _pio_tool_parts 0 _pio_tool_name)
        list(GET _pio_tool_parts 1 _pio_tool_prog)
        pio_find_program("${${pio_package_dir}}" ${triple}-${_pio_tool_prog} _pio_tool_path)
        if(_pio_tool_path)
            set(CMAKE_${_pio_tool_name} "${_pio_tool_path}")
        endif()
    endforeach()

    unset(_pio_cc)
    unset(_pio_cxx)
    unset(_pio_tool_parts)
    unset(_pio_tool_name)
    unset(_pio_tool_prog)
    unset(_pio_tool_path)
endmacro()

# --------------------------------------------------------------------------- #
#  pio_setup_esp(<chip>)  -  ESP32 / ESP32-S3 / ... via arduino-espressif32    #
# pio_sdk_machine_flags(<flag file> <fallback> <out>)
#     Picks the machine switches (-m...) out of one of the SDK's flag lists, so a
#     RISC-V chip gets its -march without the core's -g/-std/-Wno-... style flags.
#     <fallback> covers an SDK that ships no flag list (core 2.x).
function(pio_sdk_machine_flags flagfile fallback out)
    set(_machines "")
    if(EXISTS "${flagfile}")
        # Split on blanks and keep the whole switches that start with -m; a plain
        # search for '-m' would also pick the middle of e.g. -Wno-missing-field-...
        file(STRINGS "${flagfile}" _lines)
        foreach(_line IN LISTS _lines)
            string(REGEX REPLACE "[ 	]+" ";" _switches "${_line}")
            foreach(_switch IN LISTS _switches)
                if(_switch MATCHES "^-m")
                    list(APPEND _machines "${_switch}")
                endif()
            endforeach()
        endforeach()
        list(JOIN _machines " " _machines)
    endif()
    if(NOT _machines)
        set(_machines "${fallback}")
    endif()
    string(STRIP "${_machines}" _machines)
    set(${out} "${_machines}" PARENT_SCOPE)
endfunction()

# --------------------------------------------------------------------------- #
#
# Called from a toolchain file, so everything it sets lands in the top-level
# scope.  Sets PIO_TARGET, PIO_TARGET_FAMILY ("esp"), PIO_ARDUINO_FRAMEWORK_DIR,
# PIO_ESP_SDK_DIR, PIO_ESP_VARIANT, PIO_TARGET_INCLUDE_DIRS and the compiler /
# flag variables.

macro(pio_setup_esp chip)
    set(PIO_TARGET "${chip}")
    set(PIO_TARGET_FAMILY "esp")
    set(CMAKE_SYSTEM_NAME Generic)

    # The ESP32-C2/C3/C5/C6 and the P4 are RISC-V, the rest of the family Xtensa.
    if("${chip}" MATCHES "^esp32(c[0-9]|p[0-9])")
        set(_pio_esp_arch riscv)
    else()
        set(_pio_esp_arch xtensa)
    endif()
    set(CMAKE_SYSTEM_PROCESSOR "${_pio_esp_arch}")
    # Bare metal: nothing to link against until a linker script is supplied, so
    # the compiler check builds a static library instead of an executable.
    set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
    set(CMAKE_EXECUTABLE_SUFFIX ".elf")

    pio_find_package(framework-arduinoespressif32 PIO_ARDUINO_FRAMEWORK_DIR)
    pio_package_version("${PIO_ARDUINO_FRAMEWORK_DIR}" _pio_esp_core_version)

    # Arduino core 3.x (IDF 5 based) builds with the multi-arch toolchain and
    # ships the prebuilt IDF in a second package; core 2.x used the per-chip
    # toolchain and kept the SDK inside the framework.
    if(_pio_esp_arch STREQUAL riscv)
        # One multilib toolchain covers every RISC-V chip and is named after the
        # ISA, not the chip: riscv32-esp-elf-g++.
        if(_pio_esp_core_version VERSION_GREATER_EQUAL 3.0)
            set(_pio_tc_candidates toolchain-riscv32-esp-elf toolchain-riscv32-esp)
        else()
            set(_pio_tc_candidates toolchain-riscv32-esp toolchain-riscv32-esp-elf)
        endif()
        set(_pio_tc_triple riscv32-esp-elf)
    else()
        if(_pio_esp_core_version VERSION_GREATER_EQUAL 3.0)
            set(_pio_tc_candidates toolchain-xtensa-esp-elf toolchain-xtensa-${chip})
        else()
            set(_pio_tc_candidates toolchain-xtensa-${chip} toolchain-xtensa-esp-elf)
        endif()
        set(_pio_tc_triple xtensa-${chip}-elf)
    endif()
    pio_pick_toolchain(${_pio_tc_triple} "${_pio_tc_candidates}")

    # Board metadata is optional; -DPIO_BOARD=<board> picks the exact variant
    # (pins_arduino.h) and its extra defines out of the installed platform.
    pio_board_property(espressif32 "${PIO_BOARD}" build/variant _pio_esp_board_variant)
    if(NOT PIO_ESP_VARIANT)
        if(_pio_esp_board_variant)
            set(PIO_ESP_VARIANT "${_pio_esp_board_variant}")
        else()
            set(PIO_ESP_VARIANT "${chip}")
        endif()
    endif()
    if(PIO_ARDUINO_FRAMEWORK_DIR)
        pio_check_variant("${PIO_ARDUINO_FRAMEWORK_DIR}/variants" "${PIO_ESP_VARIANT}"
                          "${chip}" "PIO_ESP_VARIANT")
    endif()
    pio_board_property(espressif32 "${PIO_BOARD}" build/extra_flags _pio_esp_board_flags)

    # Prebuilt ESP-IDF: tools/sdk/<chip> for core 2.x, <chip>/ inside the
    # -libs package for core 3.x.
    pio_find_package(framework-arduinoespressif32-libs _pio_esp_libs_dir)
    if(NOT PIO_ESP_SDK_DIR)
        set(PIO_ESP_SDK_DIR "")
        foreach(_pio_cand "${PIO_ARDUINO_FRAMEWORK_DIR}/tools/sdk/${chip}" "${_pio_esp_libs_dir}/${chip}")
            if(_pio_cand AND EXISTS "${_pio_cand}")
                set(PIO_ESP_SDK_DIR "${_pio_cand}")
                break()
            endif()
        endforeach()
    endif()

    set(_pio_esp_flags "")
    set(PIO_TARGET_INCLUDE_DIRS "")
    if(PIO_ESP_SDK_DIR AND EXISTS "${PIO_ESP_SDK_DIR}/flags/includes")
        # The framework describes its own include search path and sdkconfig
        # defines; hand both to gcc the same way platform.txt does: the listed
        # -iwithprefixbefore entries are relative to <sdk>/include.  Handing
        # them over as response files keeps the command line short (which also
        # matters on Windows hosts).
        set(_pio_esp_flags "${_pio_esp_flags} -iprefix \"${PIO_ESP_SDK_DIR}/include/\"")
        foreach(_pio_flagfile defines includes)
            if(EXISTS "${PIO_ESP_SDK_DIR}/flags/${_pio_flagfile}")
                set(_pio_esp_flags "${_pio_esp_flags} @${PIO_ESP_SDK_DIR}/flags/${_pio_flagfile}")
            endif()
        endforeach()

        # Flash-layout specific sdkconfig.h (qio_qspi, dio_opi, ...).
        if(NOT PIO_ESP_MEMORY_TYPE)
            foreach(_pio_mt qio_qspi dio_qspi qio_opi dio_opi opi_opi opi_qspi)
                if(EXISTS "${PIO_ESP_SDK_DIR}/${_pio_mt}/include/sdkconfig.h")
                    set(PIO_ESP_MEMORY_TYPE "${_pio_mt}")
                    break()
                endif()
            endforeach()
        endif()
        list(APPEND PIO_TARGET_INCLUDE_DIRS "${PIO_ESP_SDK_DIR}/${PIO_ESP_MEMORY_TYPE}/include")
        # The kernel's own header directory is part of every Xtensa SDK include list
        # but of none of the RISC-V ones, and LVGL includes its "atomic.h" by bare
        # name (src/osal/lv_freertos.c).  Same headers, one path per chip style.
        set(_pio_kernel_inc "${PIO_ESP_SDK_DIR}/include/freertos/FreeRTOS-Kernel/include/freertos")
        if(EXISTS "${_pio_kernel_inc}/atomic.h")
            list(APPEND PIO_TARGET_INCLUDE_DIRS "${_pio_kernel_inc}")
        endif()
        unset(_pio_kernel_inc)
    endif()

    if(PIO_ARDUINO_FRAMEWORK_DIR)
        list(APPEND PIO_TARGET_INCLUDE_DIRS
            "${PIO_ARDUINO_FRAMEWORK_DIR}/cores/esp32"
            "${PIO_ARDUINO_FRAMEWORK_DIR}/variants/${PIO_ESP_VARIANT}"
        )
        # Bundled Arduino libraries (FS, WiFi, SD, ...).  A PlatformIO build only
        # adds the ones a project actually depends on; making the whole set
        # visible keeps CMake out of the way, and the libraries still have to be
        # compiled/linked by the firmware build.
        file(GLOB _pio_arduinolibs RELATIVE "${PIO_ARDUINO_FRAMEWORK_DIR}/libraries"
             "${PIO_ARDUINO_FRAMEWORK_DIR}/libraries/*/src")
        foreach(_pio_lib ${_pio_arduinolibs})
            list(APPEND PIO_TARGET_INCLUDE_DIRS "${PIO_ARDUINO_FRAMEWORK_DIR}/libraries/${_pio_lib}")
        endforeach()
        unset(_pio_arduinolibs)
    endif()

    list(FILTER PIO_TARGET_INCLUDE_DIRS EXCLUDE REGEX "^$")
    list(REMOVE_DUPLICATES PIO_TARGET_INCLUDE_DIRS)
    include_directories(SYSTEM ${PIO_TARGET_INCLUDE_DIRS})

    # ARDUINO / ARDUINO_ARCH_ESP32 / ESP32=ESP32 are what the core's platform.txt
    # passes; ARCH_ESP32 is the platform macro this library selects on.
    add_compile_definitions(ARDUINO=100 ARDUINO_ARCH_ESP32 "ESP32=ESP32" ARCH_ESP32)

    # The machine flags come from the flag list that SDK was built with -
    # -mlongcalls and friends on Xtensa, -march=rv32imac_zicsr_zifencei on the
    # RISC-V chips - because guessing them per chip is how a library ends up with
    # objects the firmware cannot link.  What those files hold besides that is the
    # core's own build style (-g, -Wno-..., -std=), which this project sets itself.
    pio_sdk_machine_flags("${PIO_ESP_SDK_DIR}/flags/c_flags" "-mlongcalls" _pio_esp_cflags)
    pio_sdk_machine_flags("${PIO_ESP_SDK_DIR}/flags/cpp_flags" "-mlongcalls" _pio_esp_cxxflags)

    set(CMAKE_C_FLAGS_INIT
        "${_pio_esp_cflags} ${_pio_esp_flags} ${_pio_esp_board_flags} ${PIO_TARGET_EXTRA_FLAGS}")
    set(CMAKE_CXX_FLAGS_INIT
        "${_pio_esp_cxxflags} ${_pio_esp_flags} ${_pio_esp_board_flags} ${PIO_TARGET_EXTRA_FLAGS}")
    set(CMAKE_ASM_FLAGS_INIT
        "${_pio_esp_cflags} ${_pio_esp_board_flags} ${PIO_TARGET_EXTRA_FLAGS}")

    if(NOT PIO_ARDUINO_FRAMEWORK_DIR)
        message(WARNING
            "framework-arduinoespressif32 is not installed: the ${chip} compiler works\n"
            "but no Arduino headers are available.  Install it with\n"
            "  pio pkg install -g -p espressif32\nor run one 'pio run' for this board.")
    endif()

    message(STATUS "PlatformIO target '${chip}' (${_pio_esp_arch})")
    message(STATUS "  compiler   ${CMAKE_CXX_COMPILER}")
    message(STATUS "  framework  ${PIO_ARDUINO_FRAMEWORK_DIR} (${_pio_esp_core_version})")
    message(STATUS "  variant    ${PIO_ESP_VARIANT}")
    message(STATUS "  esp-idf    ${PIO_ESP_SDK_DIR} [${PIO_ESP_MEMORY_TYPE}]")

    unset(_pio_esp_flags)
    unset(_pio_esp_core_version)
    unset(_pio_esp_libs_dir)
    unset(_pio_esp_board_variant)
    unset(_pio_esp_board_flags)
    unset(_pio_tc_candidates)
endmacro()

# --------------------------------------------------------------------------- #
#  pio_setup_rp(<chip>)  -  RP2040 / RP2350 via earlephilhower arduino-pico    #
# --------------------------------------------------------------------------- #
#
# <chip> is the core's chip name: rp2040, rp2350 or rp2350-riscv.
#
# Like the ESP setup this leans on what the core already ships instead of
# repeating its bookkeeping: lib/<chip>/platform_inc.txt and lib/core_inc.txt
# describe the pico-sdk include tree, lib/platform_def.txt and
# lib/<chip>/platform_def.txt the sdk defines, both as gcc response files.
#
# Called from a toolchain file, so everything it sets lands in the top-level
# scope.  Sets PIO_TARGET, PIO_TARGET_FAMILY ("rp"), PIO_ARDUINO_FRAMEWORK_DIR,
# PIO_RP_VARIANT, PIO_TARGET_INCLUDE_DIRS and the compiler / flag variables.

macro(pio_setup_rp chip)
    set(PIO_TARGET "${chip}")
    set(PIO_TARGET_FAMILY "rp")
    set(CMAKE_SYSTEM_NAME Generic)
    set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
    set(CMAKE_EXECUTABLE_SUFFIX ".elf")

    # A board descriptor ("-DPIO_BOARD=rpipico2") is authoritative for the chip,
    # the variant and the board defines; without one <chip> decides.
    pio_board_property(raspberrypi "${PIO_BOARD}" build/mcu _pio_rp_board_mcu)
    if(_pio_rp_board_mcu)
        set(_pio_rp_chip "${_pio_rp_board_mcu}")
    else()
        set(_pio_rp_chip "${chip}")
    endif()

    if(_pio_rp_chip MATCHES "riscv$")
        set(CMAKE_SYSTEM_PROCESSOR riscv)
        pio_pick_toolchain(riscv32-unknown-elf
            "toolchain-riscv-rp2350;toolchain-rp2040-earlephilhower")
        # -march/-mabi of the RISC-V flavor of the RP2350 core.
        set(_pio_rp_cpuflags "-march=rv32imac_zicsr_zifencei_zba_zbb_zbs_zbkb -mabi=ilp32")
    else()
        set(CMAKE_SYSTEM_PROCESSOR arm)
        pio_pick_toolchain(arm-none-eabi
            "toolchain-rp2040-earlephilhower;toolchain-gccarmnoneeabi")
        # Same core flags as the framework's platformio-build.py, minus '-mcmse':
        # with TrustZone-M enabled the toolchain refuses the NEON/Helium headers
        # ("ARMv8-M Security Extensions incompatible with selected FPU"), and a
        # plain library build needs no secure-mode entry veneers.
        if(_pio_rp_chip STREQUAL "rp2040")
            set(_pio_rp_cpuflags "-march=armv6-m -mcpu=cortex-m0plus -mthumb")
        else()
            set(_pio_rp_cpuflags
                "-mcpu=cortex-m33 -mthumb -march=armv8-m.main+fp+dsp -mfloat-abi=softfp")
        endif()
    endif()

    pio_board_property(raspberrypi "${PIO_BOARD}" build/variant _pio_rp_board_variant)
    if(NOT PIO_RP_VARIANT)
        if(_pio_rp_board_variant)
            set(PIO_RP_VARIANT "${_pio_rp_board_variant}")
        elseif(_pio_rp_chip MATCHES "rp2350")
            # The core has no variants/rp2350; these are its pin-agnostic ones.
            set(PIO_RP_VARIANT "generic_rp2350")
        else()
            set(PIO_RP_VARIANT "generic")
        endif()
    endif()

    pio_find_package(framework-arduinopico PIO_ARDUINO_FRAMEWORK_DIR)
    set(_pio_rp_flags "")
    set(PIO_TARGET_INCLUDE_DIRS "")
    if(PIO_ARDUINO_FRAMEWORK_DIR)
        string(REGEX REPLACE "-riscv$" "" _pio_rp_chip_stem "${_pio_rp_chip}")
        pio_check_variant("${PIO_ARDUINO_FRAMEWORK_DIR}/variants" "${PIO_RP_VARIANT}"
                          "${_pio_rp_chip_stem}" "PIO_RP_VARIANT")
        # Same order as tools/platformio-build.py: the include and define lists
        # the core ships, then the shared core sources and the board variant
        # (pins_arduino.h).
        set(_pio_rp_prefix "-iprefix\"${PIO_ARDUINO_FRAMEWORK_DIR}\"")
        foreach(_pio_rp_file "lib/${_pio_rp_chip}/platform_inc.txt" "lib/core_inc.txt"
                             "lib/platform_def.txt" "lib/${_pio_rp_chip}/platform_def.txt")
            if(EXISTS "${PIO_ARDUINO_FRAMEWORK_DIR}/${_pio_rp_file}")
                string(APPEND _pio_rp_flags " @${PIO_ARDUINO_FRAMEWORK_DIR}/${_pio_rp_file}")
            endif()
        endforeach()
        foreach(_pio_cand "cores/rp2040" "cores/rp2040/api/deprecated"
                          "cores/rp2040/api/deprecated-avr-comp" "include"
                          "variants/${PIO_RP_VARIANT}")
            if(EXISTS "${PIO_ARDUINO_FRAMEWORK_DIR}/${_pio_cand}")
                list(APPEND PIO_TARGET_INCLUDE_DIRS "${PIO_ARDUINO_FRAMEWORK_DIR}/${_pio_cand}")
                string(APPEND _pio_rp_flags " -I\"${PIO_ARDUINO_FRAMEWORK_DIR}/${_pio_cand}\"")
            endif()
        endforeach()
        # Bundled Arduino libraries (WiFi, SDFS, PicoHTTP, ...).  Like the ESP
        # setup the whole set stays visible; a PlatformIO build would only add
        # the libraries a project actually uses.
        file(GLOB _pio_rp_libs RELATIVE "${PIO_ARDUINO_FRAMEWORK_DIR}/libraries"
             "${PIO_ARDUINO_FRAMEWORK_DIR}/libraries/*/src")
        foreach(_pio_lib ${_pio_rp_libs})
            list(APPEND PIO_TARGET_INCLUDE_DIRS "${PIO_ARDUINO_FRAMEWORK_DIR}/libraries/${_pio_lib}")
            string(APPEND _pio_rp_flags " -I\"${PIO_ARDUINO_FRAMEWORK_DIR}/libraries/${_pio_lib}\"")
        endforeach()
        unset(_pio_rp_libs)
    else()
        message(WARNING
            "framework-arduinopico is not installed: the ${chip} compiler works but no\n"
            "Arduino/pico headers are available.  Install it with\n"
            "  pio pkg install -g -p raspberrypi\nor run one 'pio run' for this board.")
    endif()

    # ARCH_RP2040 is the platform macro this library uses for the whole pico
    # family, RP2350 included; the pico_*.h switches come from the core's own
    # platform_def.txt when it is there.
    #
    # __FREERTOS is opt-in for the core (PIO_FRAMEWORK_ARDUINO_ENABLE_FREERTOS)
    # and does two things: its FreeRTOS.h refuses to work without it, and the
    # kernel under cores/rp2040/freertos is only compiled into the firmware with
    # it.  This library runs its async helpers on that kernel, so the default is
    # on; a firmware build that leaves FreeRTOS disabled gets undefined task
    # symbols at link time and has to enable the same option.
    add_compile_definitions(ARDUINO=10810 ARDUINO_ARCH_RP2040 ARCH_RP2040 __FREERTOS=1)
    if(NOT PIO_ARDUINO_FRAMEWORK_DIR)
        if(_pio_rp_chip STREQUAL "rp2040")
            add_compile_definitions(PICO_ON_DEVICE=1 PICO_RP2040=1)
        else()
            add_compile_definitions(PICO_ON_DEVICE=1 PICO_RP2350=1 PICO_RP2040=0)
        endif()
    endif()
    pio_board_property(raspberrypi "${PIO_BOARD}" build/extra_flags _pio_rp_board_flags)

    # A panel needs LGFX_DRIVER plus the board's own LovyanGFX device class.  None
    # of the classes under include/graphics/LGFX work on a pico yet - even
    # LGFX_GENERIC.h configures ESP SPI hosts - so the #error in
    # DisplayDriverFactory.cpp is left to point a pico board author at that gap.

    set(_pio_rp_all "${_pio_rp_prefix}${_pio_rp_flags} ${_pio_rp_cpuflags}")
    string(APPEND _pio_rp_all " -ffunction-sections -fdata-sections")
    string(APPEND _pio_rp_all " ${_pio_rp_board_flags} ${PIO_TARGET_EXTRA_FLAGS}")
    string(STRIP "${_pio_rp_all}" _pio_rp_all)
    set(CMAKE_C_FLAGS_INIT "${_pio_rp_all}")
    set(CMAKE_CXX_FLAGS_INIT "${_pio_rp_all}")
    set(CMAKE_ASM_FLAGS_INIT "${_pio_rp_all}")

    message(STATUS "PlatformIO target '${chip}' (${_pio_rp_chip})")
    message(STATUS "  compiler   ${CMAKE_CXX_COMPILER}")
    message(STATUS "  framework  ${PIO_ARDUINO_FRAMEWORK_DIR}")
    message(STATUS "  variant    ${PIO_RP_VARIANT}")

    unset(_pio_rp_all)
    unset(_pio_rp_flags)
    unset(_pio_rp_prefix)
    unset(_pio_rp_chip)
    unset(_pio_rp_cpuflags)
    unset(_pio_rp_chip_stem)
    unset(_pio_rp_board_variant)
    unset(_pio_rp_board_flags)
endmacro()
