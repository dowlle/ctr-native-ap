cmake_minimum_required(VERSION 3.20)
project(CTR-Native C)
include(CheckCCompilerFlag)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)
set(CTR_NATIVE_VERSION "0.1.0-beta.6.1")

# Archipelago integration: OFF = clean vanilla build; ON = AP mod build.
# Build clean:  cmake -S . -B build
# Build mod:    cmake -S . -B build-ap -DCTR_AP=ON   (outputs ctr_native_ap.exe)
option(CTR_AP "Build with Archipelago integration" OFF)
option(CTR_AP_RELIC_CALIBRATION "Record local Relic reports for private playtests" OFF)
option(CTR_AP_FRAME_CAPTURE "Capture recent AP frame timings on exit without Steam launch arguments" OFF)
option(CTR_AP_CHARACTER_LOOKS "Enable the experimental character look hooks" OFF)
option(CTR_AP_LAP_UPLOAD "Enable the experimental AI lap upload action" OFF)
# CI release packaging (tools/ci/build-clients.sh) sets this ON so the window
# title is the plain version. Local builds leave it OFF and keep the dev
# marker "| Internal" in the title. Title only; no other behaviour changes.
option(CTR_RELEASE_BUILD "Release flavour: window title without the Internal dev marker" OFF)
option(CTR_AP_AUTHORING "Expose Archipelago authoring tools (developer builds only)" OFF)

# Custom-track loader (Baby T Park event spike, rung 1): OFF = retail behaviour;
# ON = hash-verify a configured .lev/.vrm pair and serve it in place of an
# arcade track's BIGFILE subfile group, and make the configured Gem Cup
# destination a single race on it. Every source change is inside
# #ifdef CTR_CUSTOM_TRACKS, so with this OFF the build is identical to main.
#   cmake -S . -B build-ct -DCTR_AP=ON -DCTR_CUSTOM_TRACKS=ON
option(CTR_CUSTOM_TRACKS "Load a hash-verified custom track from disk" OFF)

# Authoring features. Each one also builds without Archipelago (CTR_AP=OFF);
# docs/CUSTOM_TRACKS.md explains the custom track system they belong to.
#   CTR_CUSTOM_PACKAGES  package library, Track Manager, Arcade and Time Trial
#                        custom pages, offline package loader, Saphi catalogue
#                        and install, custom music. Needs CTR_CUSTOM_TRACKS.
#   CTR_BOX_AUTHORING    Box Author Mode, the in-game box placement editor.
#   CTR_AI_LAP_RECORDER  the AI lap recorder. Always compiled into CTR_AP
#                        builds, so this option only matters with CTR_AP=OFF.
# With CTR_AP=ON, CTR_CUSTOM_PACKAGES follows CTR_CUSTOM_TRACKS: the player
# client gets the library and the Arcade custom pages, its rooms stay on the
# Current Seed path. CTR_BOX_AUTHORING follows CTR_AP_AUTHORING: only the box
# authoring download gets it.
#
# The authoring client is the one-switch, no-Archipelago build of all of them:
#   cmake -S . -B build-authoring -DCTR_AUTHORING_CLIENT=ON
# (outputs ctr_native_authoring, never connects to anything but Project Saphi).
option(CTR_CUSTOM_PACKAGES "Custom-track package library, Track Manager and Saphi install" OFF)
option(CTR_BOX_AUTHORING "Box Author Mode (in-game box placement editor)" OFF)
option(CTR_AI_LAP_RECORDER "AI lap recorder without Archipelago" OFF)
option(CTR_AUTHORING_CLIENT "Authoring client without Archipelago: all authoring features" OFF)

if(CTR_AUTHORING_CLIENT)
    if(CTR_AP)
        message(FATAL_ERROR "CTR_AUTHORING_CLIENT is the build without Archipelago. "
            "The Archipelago box authoring download is -DCTR_AP=ON -DCTR_AP_AUTHORING=ON.")
    endif()
    set(CTR_CUSTOM_TRACKS ON)
    set(CTR_CUSTOM_PACKAGES ON)
    set(CTR_BOX_AUTHORING ON)
    set(CTR_AI_LAP_RECORDER ON)
endif()
if(CTR_AP)
    if((CTR_CUSTOM_PACKAGES AND NOT CTR_CUSTOM_TRACKS) OR (CTR_BOX_AUTHORING AND NOT CTR_AP_AUTHORING))
        message(FATAL_ERROR "With CTR_AP=ON, CTR_CUSTOM_PACKAGES comes from CTR_CUSTOM_TRACKS and "
            "CTR_BOX_AUTHORING from CTR_AP_AUTHORING. Do not set them directly.")
    endif()
    set(CTR_CUSTOM_PACKAGES ${CTR_CUSTOM_TRACKS})
    set(CTR_BOX_AUTHORING ${CTR_AP_AUTHORING})
    set(CTR_AI_LAP_RECORDER OFF) # always present in an AP build; no define needed
elseif(CTR_AP_AUTHORING)
    message(FATAL_ERROR "CTR_AP_AUTHORING needs CTR_AP=ON. For the build without "
        "Archipelago use -DCTR_AUTHORING_CLIENT=ON.")
endif()
if(CTR_CUSTOM_PACKAGES AND NOT CTR_CUSTOM_TRACKS)
    message(FATAL_ERROR "CTR_CUSTOM_PACKAGES needs CTR_CUSTOM_TRACKS=ON")
endif()

if(NOT CMAKE_C_COMPILER_TARGET MATCHES "i.86" AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "i.86")
    set(CMAKE_C_FLAGS "-m32 ${CMAKE_C_FLAGS}")
    # The AP mod enables CXX (apclientpp/asio); it must be -m32 too or its
    # objects are 64-bit and fail to link against the 32-bit engine.
    set(CMAKE_CXX_FLAGS "-m32 ${CMAKE_CXX_FLAGS}")
    set(CMAKE_EXE_LINKER_FLAGS "-m32 ${CMAKE_EXE_LINKER_FLAGS}")
endif()

set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE NEVER)

execute_process(
    COMMAND git rev-parse --short=12 HEAD
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE CTR_NATIVE_GIT_HASH
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
if(NOT CTR_NATIVE_GIT_HASH)
    set(CTR_NATIVE_GIT_HASH "unknown")
endif()

execute_process(
    COMMAND git diff --quiet --exit-code
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    RESULT_VARIABLE CTR_NATIVE_GIT_DIRTY
    ERROR_QUIET
)
if(CTR_NATIVE_GIT_DIRTY EQUAL 0)
    set(CTR_NATIVE_BUILD_ID "${CTR_NATIVE_GIT_HASH}")
else()
    string(TIMESTAMP CTR_NATIVE_BUILD_TIMESTAMP "%Y%m%d%H%M%S" UTC)
    set(CTR_NATIVE_BUILD_ID "${CTR_NATIVE_GIT_HASH}-dirty-${CTR_NATIVE_BUILD_TIMESTAMP}")
endif()

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -msse -Wno-error -g")

function(ctr_native_add_label_warning_if_supported target warning flag_check)
    set(saved_required_flags "${CMAKE_REQUIRED_FLAGS}")
    if(CMAKE_C_COMPILER_ID MATCHES "Clang")
        set(CMAKE_REQUIRED_FLAGS "${CMAKE_REQUIRED_FLAGS} -Werror=unknown-warning-option")
    endif()

    check_c_compiler_flag("${warning}" "${flag_check}")
    set(CMAKE_REQUIRED_FLAGS "${saved_required_flags}")

    if(${flag_check})
        target_compile_options(${target} PRIVATE "${warning}")
    endif()
endfunction()

# SDL3
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
set(SDL_GPU OFF CACHE BOOL "" FORCE)
set(SDL_RENDER OFF CACHE BOOL "" FORCE)
set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
set(SDL_SENSOR OFF CACHE BOOL "" FORCE)
# Native first-run disc picker (issue #334, slice 2) uses SDL_ShowOpenFileDialog.
set(SDL_DIALOG ON CACHE BOOL "" FORCE)
set(SDL_TRAY OFF CACHE BOOL "" FORCE)
set(SDL_POWER OFF CACHE BOOL "" FORCE)
set(SDL_VULKAN OFF CACHE BOOL "" FORCE)
set(SDL_OPENGLES OFF CACHE BOOL "" FORCE)
set(SDL_OFFSCREEN OFF CACHE BOOL "" FORCE)
set(SDL_SNDIO OFF CACHE BOOL "" FORCE)
set(SDL_SNDIO_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_X11_XSCRNSAVER OFF CACHE BOOL "" FORCE)
set(SDL_X11_XTEST OFF CACHE BOOL "" FORCE)
add_subdirectory(externals/SDL)

# CTR Native
add_executable(ctr_native main.c)
if(CTR_AP AND CTR_CUSTOM_TRACKS AND CTR_AP_RELIC_CALIBRATION)
    target_compile_definitions(ctr_native PRIVATE CTR_AP_RELIC_CALIBRATION)
endif()
if(CTR_AP AND CTR_AP_FRAME_CAPTURE)
    target_compile_definitions(ctr_native PRIVATE CTR_AP_FRAME_CAPTURE)
endif()
target_include_directories(ctr_native PRIVATE ${CMAKE_SOURCE_DIR}/include)
if(CTR_RELEASE_BUILD)
    target_compile_definitions(ctr_native PRIVATE CTR_RELEASE_BUILD)
endif()
target_compile_definitions(ctr_native PRIVATE
    CTR_NATIVE
    BUILD=926
    CTR_INTERNAL
    CTR_NATIVE_VERSION=\"${CTR_NATIVE_VERSION}\"
    CTR_NATIVE_BUILD_ID=\"${CTR_NATIVE_BUILD_ID}\"
)

# Custom-track loader. platform/native_custom_tracks.c is part of the main.c
# unity build and its whole body is #ifdef CTR_CUSTOM_TRACKS, so the option only
# has to add compile definitions; with it OFF the file expands to nothing.
#
# The expanded MEMPACK arena comes with it, and is not separable. A retail
# arcade track's resident payload fits the 1.27 MiB retail allocator; the
# custom track this spike loads is 2,470,836 bytes, so the retail-pressure
# window cannot hold it at all and the load would fail in MEMPACK_AllocMem.
# CTR_NATIVE_MEMPACK_RETAIL_PRESSURE=0 selects the 8 MiB arena in
# platform/native_memory.c. Audited for this spike: the allocator, the sector
# arithmetic in LOAD_ReadFile_ex and the pointer-map fixup in LOAD_RunPtrMap are
# all 32-bit-clean with orders of magnitude of headroom. See
# tools/CUSTOM-TRACK-SPIKE.md for the two known deviations the expanded arena
# brings with it.
if(CTR_CUSTOM_TRACKS)
    target_compile_definitions(ctr_native PRIVATE
        CTR_CUSTOM_TRACKS
        CTR_NATIVE_MEMPACK_RETAIL_PRESSURE=0
    )
endif()

# Custom-track packages (library, Track Manager, Arcade custom pages, the
# offline package loader and Saphi install). CTR_CUSTOM_PACKAGES is the one
# switch every guarded call site checks. The AP clients build these sources
# inside the CTR_AP block below; the authoring client without
# Archipelago builds them here, together with the Saphi downloader.
set(CTR_CUSTOM_PACKAGE_SOURCES
    platform/native_custom_package.cpp
    platform/native_custom_package_files.cpp
    platform/native_custom_package_job.cpp
    platform/native_custom_package_owned.c
    platform/native_custom_content_verify.c
    platform/native_custom_offline.c
    platform/native_custom_music.c
    platform/native_custom_records.c
    platform/native_custom_track_library.c
    platform/native_custom_unicode.c
    platform/native_saphi_catalogue.cpp
    platform/native_xdelta_import.cpp
    platform/native_xdelta_decode.c
    vendor/utf8proc/utf8proc.c)

if(NOT CTR_AP)
    if(CTR_CUSTOM_PACKAGES)
        enable_language(CXX)
        set(AP_VENDOR ${CMAKE_SOURCE_DIR}/ap/vendor)
        include(${CMAKE_SOURCE_DIR}/cmake/CustomPackageDeps.cmake)
        # The Saphi downloader needs TLS (OpenSSL on Linux, WinHTTP on Windows),
        # SHA-1/SHA-256 (OpenSSL EVP) and zlib on both, and standalone asio on
        # Linux. Static archives, as in the AP build.
        set(OPENSSL_USE_STATIC_LIBS TRUE)
        set(ZLIB_USE_STATIC_LIBS TRUE)
        find_package(OpenSSL REQUIRED)
        find_package(ZLIB REQUIRED)
        find_package(Threads REQUIRED)
        add_library(custom_package STATIC ${CTR_CUSTOM_PACKAGE_SOURCES}
            ap/ap_custom_track_download.cpp ap/ap_track_registry.cpp ap/ap_track_consent.cpp)
        set_target_properties(custom_package PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
        target_include_directories(custom_package PRIVATE ${CMAKE_SOURCE_DIR}/include
            ${CMAKE_SOURCE_DIR}/ap ${AP_VENDOR}/json/include ${AP_VENDOR}/asio/include
            ${CMAKE_SOURCE_DIR}/vendor/utf8proc)
        target_compile_definitions(custom_package PRIVATE
            CTR_CUSTOM_TRACKS CTR_CUSTOM_PACKAGES CTR_TRACK_IDENTITY_LIVE UTF8PROC_STATIC ASIO_STANDALONE
            CTR_NATIVE_VERSION=\"${CTR_NATIVE_VERSION}\")
        if(WIN32)
            target_compile_definitions(custom_package PRIVATE _WIN32_WINNT=0x0601 WIN32_LEAN_AND_MEAN)
        endif()
        target_compile_options(custom_package PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fexceptions;-frtti>)
        target_link_libraries(custom_package PUBLIC OpenSSL::SSL OpenSSL::Crypto ZLIB::ZLIB Threads::Threads)
        target_compile_definitions(ctr_native PRIVATE CTR_CUSTOM_PACKAGES CTR_XDELTA_IMPORT)
        target_link_libraries(ctr_native custom_package)
        if(WIN32)
            target_link_libraries(ctr_native winhttp ws2_32 crypt32)
        endif()
        target_link_options(ctr_native PRIVATE -static-libstdc++)
    endif()
    if(CTR_BOX_AUTHORING)
        target_compile_definitions(ctr_native PRIVATE CTR_BOX_AUTHORING)
    endif()
    if(CTR_AI_LAP_RECORDER)
        target_compile_definitions(ctr_native PRIVATE CTR_AI_LAP_RECORDER)
    endif()
    if(CTR_AUTHORING_CLIENT)
        # Own exe name, so it can never replace a player's client by accident.
        target_compile_definitions(ctr_native PRIVATE CTR_AUTHORING_CLIENT)
        set_target_properties(ctr_native PROPERTIES OUTPUT_NAME "ctr_native_authoring")
    endif()
endif()

# Archipelago mod build: enable the AP code path and emit a distinct binary
# so the clean and mod exes never clobber each other.
if(CTR_AP)
    target_compile_definitions(ctr_native PRIVATE CTR_AP)
    if(CTR_AP_CHARACTER_LOOKS)
        target_compile_definitions(ctr_native PRIVATE CTR_AP_CHARACTER_LOOKS=1)
    endif()
    if(CTR_AP_AUTHORING)
        target_compile_definitions(ctr_native PRIVATE CTR_AP_AUTHORING CTR_BOX_AUTHORING)
        # The separate box authoring download gets its own exe name, so it can
        # never replace a player's ctr_native_ap(.exe) by accident.
        set_target_properties(ctr_native PROPERTIES OUTPUT_NAME "ctr_native_ap_authoring")
    else()
        set_target_properties(ctr_native PROPERTIES OUTPUT_NAME "ctr_native_ap")
    endif()

    # The shipped Windows player has Explorer VERSIONINFO from the same header
    # used by the client. RC is enabled only for this Windows executable.
    if(WIN32 AND NOT CTR_AP_AUTHORING)
        enable_language(RC)
        set(_ap_version_header "${CMAKE_SOURCE_DIR}/ap/ap_version.h")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_ap_version_header}")
        file(READ "${_ap_version_header}" _ap_version_header_text)
        string(REGEX MATCH "#define CTR_AP_VERSION \"([^\"]+)\"" _ap_version_match "${_ap_version_header_text}")
        if(NOT _ap_version_match)
            message(FATAL_ERROR "Could not read CTR_AP_VERSION from ap/ap_version.h")
        endif()
        set(CTR_AP_FILE_VERSION_STRING "${CMAKE_MATCH_1}")
        string(REGEX MATCH "#define CTR_AP_COMPAT_VERSION \"([^\"]+)\"" _ap_compat_match "${_ap_version_header_text}")
        if(NOT _ap_compat_match)
            message(FATAL_ERROR "Could not read CTR_AP_COMPAT_VERSION from ap/ap_version.h")
        endif()
        set(_ap_compat_version "${CMAKE_MATCH_1}")
        string(REGEX MATCH "^v?([0-9]+)\\.([0-9]+)\\.([0-9]+)$" _ap_numeric_match "${_ap_compat_version}")
        if(NOT _ap_numeric_match)
            message(FATAL_ERROR "CTR_AP_COMPAT_VERSION must be vMAJOR.MINOR.PATCH for Windows VERSIONINFO")
        endif()
        set(CTR_AP_FILE_VERSION_NUMERIC "${CMAKE_MATCH_1},${CMAKE_MATCH_2},${CMAKE_MATCH_3},0")
        configure_file("${CMAKE_SOURCE_DIR}/cmake/ctr_native_ap_version.rc.in"
            "${CMAKE_CURRENT_BINARY_DIR}/ctr_native_ap_version.rc" @ONLY)
        target_sources(ctr_native PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/ctr_native_ap_version.rc")
    endif()

    # Archipelago networking (apclientpp). Compiled as an isolated C++17 static
    # library so the unity C build stays C; the only scope where exceptions /
    # RTTI / -mbig-obj live. wss:// (TLS) + permessage-deflate compression are
    # enabled: the transport is chosen from the URI scheme at runtime, so plain
    # ws:// (e.g. ws://127.0.0.1) keeps working with no behaviour change.
    enable_language(CXX)
    set(AP_VENDOR ${CMAKE_SOURCE_DIR}/ap/vendor)

    # Reproducible-build gate (issue #78): refuse to configure a vendor tree that
    # does not match ap/vendor/versions.lock, and generate ap_vendor_versions.h.
    # Runs before ap_net is defined so a mismatched dep fails fast, not mid-compile.
    include(${CMAKE_SOURCE_DIR}/cmake/APVendorCheck.cmake)

    # TLS + compression backends. Static archives are preferred to match the
    # -static-libstdc++ / -static-libgcc posture of the shipped exe.
    set(OPENSSL_USE_STATIC_LIBS TRUE)
    set(ZLIB_USE_STATIC_LIBS TRUE)
    find_package(OpenSSL REQUIRED)
    find_package(ZLIB REQUIRED)

    add_library(ap_net STATIC ap/ap_net.cpp ap/ap_seedcfg.cpp ap/ap_crash_terminate.cpp
        ap/ap_file_writer.cpp ap/ap_discord_ipc.cpp)
    # Signed in-game updater (issue #301). The box authoring download does not
    # update itself, and its archive is not in the signed manifest.
    if(NOT CTR_AP_AUTHORING)
        target_sources(ap_net PRIVATE ap/ap_update_core.cpp ap/ap_update_net.cpp)
    endif()
    # #89 solo mode: bundled runtime jobs and the private solo server. It uses
    # SDL3's process API, so the library sees SDL's headers.
    target_sources(ap_net PRIVATE ap/ap_solo.cpp ap/ap_save_room.cpp)
    target_link_libraries(ap_net PRIVATE SDL3::SDL3)
    if(CTR_AP_LAP_UPLOAD)
        target_sources(ap_net PRIVATE ap/ap_lap_upload.cpp ap/ap_lap_upload_http.cpp ap/ap_contribute.cpp
                                      ap/ap_logic_evidence.cpp)
        target_compile_definitions(ctr_native PRIVATE CTR_AP_LAP_UPLOAD)
    endif()
    if(CTR_CUSTOM_TRACKS)
        target_sources(ap_net PRIVATE ap/ap_custom_track_download.cpp ap/ap_track_registry.cpp ap/ap_track_consent.cpp)
        target_compile_definitions(ap_net PRIVATE CTR_CUSTOM_TRACKS)
    endif()
    set_target_properties(ap_net PROPERTIES
        LINKER_LANGUAGE CXX CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
    target_include_directories(ap_net PRIVATE
        ${AP_VENDOR}/apclientpp
        ${AP_VENDOR}/wswrap/include
        ${AP_VENDOR}/websocketpp
        ${AP_VENDOR}/asio/include
        ${AP_VENDOR}/json/include
        ${CMAKE_SOURCE_DIR}/ap)
    find_package(Threads REQUIRED)
    target_link_libraries(ap_net PUBLIC OpenSSL::SSL OpenSSL::Crypto ZLIB::ZLIB Threads::Threads)
    target_compile_definitions(ap_net PRIVATE
        CTR_AP
        AP_NO_SCHEMA
        ASIO_STANDALONE _WEBSOCKETPP_CPP11_THREAD_=1 _WEBSOCKETPP_CPP11_STL_=1)
    # wss:// TLS + permessage-deflate stay enabled on every target (release
    # requirement); the Windows networking headers only apply to the mingw target.
    if(WIN32)
        target_compile_definitions(ap_net PRIVATE _WIN32_WINNT=0x0601 WIN32_LEAN_AND_MEAN)
    endif()
    # The box authoring download refuses to dial a room (ap_net_init).
    if(CTR_AP_AUTHORING)
        target_compile_definitions(ap_net PRIVATE CTR_AP_AUTHORING)
    endif()

    # Custom-track packages in an AP build: CTR_CUSTOM_PACKAGES follows
    # CTR_CUSTOM_TRACKS, see the options above. A room still takes its tracks
    # from its own pins; the player client's Custom Content page stays its own,
    # and the library gets a Track Library page next to it.
    if(CTR_CUSTOM_PACKAGES)
        include(${CMAKE_SOURCE_DIR}/cmake/CustomPackageDeps.cmake)
        add_library(custom_package STATIC ${CTR_CUSTOM_PACKAGE_SOURCES})
        set_target_properties(custom_package PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
        target_include_directories(custom_package PRIVATE ${CMAKE_SOURCE_DIR}/include
            ${AP_VENDOR}/json/include ${CMAKE_SOURCE_DIR}/vendor/utf8proc)
        target_compile_definitions(custom_package PRIVATE
            CTR_CUSTOM_TRACKS CTR_CUSTOM_PACKAGES CTR_TRACK_IDENTITY_LIVE UTF8PROC_STATIC
            $<$<BOOL:${CTR_AP_AUTHORING}>:CTR_AP_AUTHORING>)
        target_compile_options(custom_package PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fexceptions;-frtti>)
        target_link_libraries(custom_package PUBLIC Threads::Threads)
        # The xdelta importer (decision 35, 2026-10-28) rides in the package
        # library, so the player and authoring clients build it the same way.
        target_compile_definitions(ctr_native PRIVATE CTR_CUSTOM_PACKAGES CTR_XDELTA_IMPORT)
        target_compile_definitions(ap_net PRIVATE CTR_CUSTOM_PACKAGES)
        target_include_directories(ap_net PRIVATE ${CMAKE_SOURCE_DIR}/include)
        target_link_libraries(ap_net PUBLIC custom_package)
        target_link_libraries(ctr_native custom_package)
    endif()
    target_compile_options(ap_net PRIVATE -O1 -fexceptions -frtti)
    # -Wa,-mbig-obj is a COFF-only assembler flag (mingw); ELF has no such limit.
    if(WIN32)
        target_compile_options(ap_net PRIVATE -Wa,-mbig-obj)
    endif()

    # A C target linking a C++ archive: CMake promotes the link to C++ (g++),
    # pulling in libstdc++. Keep it static to match the -static exe.
    # Winsock (ws2_32) + crypt32 (the Windows system-CA lookup wswrap does on
    # wss:// connections) are Windows-only; standalone-asio needs pthread on Linux
    # (Linux CA validation comes from the static OpenSSL linked into ap_net --
    # note that static OpenSSL also bakes in the BUILD host's OPENSSLDIR, which
    # is why ap_net.cpp resolves the CA store itself before connecting, #170).
    target_link_libraries(ctr_native ap_net)
    if(WIN32)
        target_link_libraries(ctr_native ws2_32 crypt32)
        # WinHTTP: the custom-track downloader and the signed updater (#301).
        if(CTR_CUSTOM_TRACKS OR CTR_AP_LAP_UPLOAD OR NOT CTR_AP_AUTHORING)
            target_link_libraries(ctr_native winhttp)
        endif()
    else()
        target_link_libraries(ctr_native Threads::Threads)
    endif()
    target_link_options(ctr_native PRIVATE -static-libstdc++)
endif()
# Package builds already use OpenSSL for downloads. Keep the accelerator
# inside the package library so the unity translation unit stays independent
# of OpenSSL headers and bare custom-track builds retain the portable digest.
if(TARGET custom_package)
    target_compile_definitions(custom_package PRIVATE CTR_PACKAGE_OPENSSL_SHA256)
    target_compile_definitions(ctr_native PRIVATE CTR_PACKAGE_OPENSSL_SHA256)
    target_link_libraries(custom_package PRIVATE OpenSSL::Crypto)
endif()
# OpenSSL 4's static random provider calls BCryptGenRandom. Keep the system
# import library after Crypto for both AP and standalone authoring builds.
if(WIN32 AND TARGET OpenSSL::Crypto)
    set_property(TARGET OpenSSL::Crypto APPEND PROPERTY INTERFACE_LINK_LIBRARIES bcrypt)
endif()
target_compile_options(ctr_native PRIVATE -O2)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(ctr_native PRIVATE -Wenum-conversion -Wenum-compare -Wswitch-enum -Wformat -Wparentheses)
endif()
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    target_compile_options(ctr_native PRIVATE -Wall -Wstrict-aliasing=2)
    ctr_native_add_label_warning_if_supported(ctr_native -Wfree-labels CTR_HAS_WFREE_LABELS)
elseif(CMAKE_C_COMPILER_ID MATCHES "Clang")
    ctr_native_add_label_warning_if_supported(ctr_native -Wc23-extensions CTR_HAS_WC23_EXTENSIONS)
endif()
target_link_libraries(ctr_native SDL3::SDL3)
target_link_options(ctr_native PRIVATE -static-libgcc)
if(WIN32)
    target_link_options(ctr_native PRIVATE -static)
endif()

# Release hygiene (Linux): split debug info into a .debug sidecar so the
# binary that goes through the gate is byte-identical to what players download.
if(UNIX)
    option(CTR_SPLIT_DEBUG "Strip the binary, keeping symbols in a .debug sidecar" ON)
    set(CTR_STRIP_FLAG "--strip-all" CACHE STRING
        "objcopy strip flavour: --strip-all or --strip-debug (see issue #92 acceptance test)")
    if(CTR_SPLIT_DEBUG)
        add_custom_command(TARGET ctr_native POST_BUILD
            COMMAND ${CMAKE_OBJCOPY} --only-keep-debug "$<TARGET_FILE:ctr_native>" "$<TARGET_FILE:ctr_native>.debug"
            COMMAND ${CMAKE_OBJCOPY} ${CTR_STRIP_FLAG} "$<TARGET_FILE:ctr_native>"
            COMMAND ${CMAKE_OBJCOPY} --add-gnu-debuglink="$<TARGET_FILE:ctr_native>.debug" "$<TARGET_FILE:ctr_native>"
            COMMENT "Split debug info -> $<TARGET_FILE_NAME:ctr_native>.debug")
    endif()
endif()
