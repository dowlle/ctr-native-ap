# Optional Archipelago network transport for the normal game executable.
#
# Off by default. With -DCTR_EXPANDED_AP=ON and -DCTR_AP_NATIVE_DIR=<ctr-native-ap
# checkout>, the transport (ap/ap_net.cpp and the parsers it needs) is compiled
# from that checkout as an isolated C++17 static library and linked into
# crash_team_racing_expanded. ArchipelagoSession owns the explicit connection
# and adapts AdventureSession's hosted pads to the bound AP room.
include_guard(GLOBAL)

if(NOT CTR_AP_NATIVE_DIR OR NOT IS_ABSOLUTE "${CTR_AP_NATIVE_DIR}")
    message(FATAL_ERROR "CTR_EXPANDED_AP needs CTR_AP_NATIVE_DIR set to an absolute ctr-native-ap checkout")
endif()
set(CTR_AP_NATIVE_DIR "${CTR_AP_NATIVE_DIR}" CACHE PATH "ctr-native-ap checkout providing the AP transport" FORCE)
set(_ap "${CTR_AP_NATIVE_DIR}/ap")
set(_ap_release "${CTR_AP_NATIVE_DIR}/tools/release")
foreach(_page IN ITEMS presents copyright)
    configure_file("${_ap_release}/${_page}-ap.png" "resources/intro/${_page}.png" COPYONLY)
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${_ap_release}/archipelago-credits.toml" "${CMAKE_CURRENT_SOURCE_DIR}/resources/credits/expanded.toml")
file(READ "${_ap_release}/archipelago-credits.toml" _ap_credits)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/resources/credits/expanded.toml" _base_credits)
string(REPLACE "\"Project Lead and Development\"" "\"CTR Expanded Lead and Development\"" _base_credits "${_base_credits}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/resources/credits/expanded.toml" "${_ap_credits}\n${_base_credits}")
# Anzu's credited victory model and its paired texture page.
foreach(_ext IN ITEMS ctr vrm)
    set(_pose "assets/podium/oxide_podium_win.${_ext}")
    configure_file("${CTR_AP_NATIVE_DIR}/${_pose}" "${_pose}" COPYONLY)
endforeach()
set(_ap_vendor "${_ap}/vendor")
foreach(_dep IN ITEMS apclientpp wswrap/include websocketpp asio/include json/include)
    if(NOT IS_DIRECTORY "${_ap_vendor}/${_dep}")
        message(FATAL_ERROR "Missing ${_ap_vendor}/${_dep}. Run ap/vendor/fetch-deps.sh in the AP checkout.")
    endif()
endforeach()

enable_language(CXX)
set(OPENSSL_USE_STATIC_LIBS TRUE)
set(ZLIB_USE_STATIC_LIBS TRUE)
find_package(OpenSSL REQUIRED)
find_package(ZLIB REQUIRED)
find_package(Threads REQUIRED)

# The updater follows one release line: a GitHub "owner/name", and the start of
# its archive names. Empty turns it off. It never falls back to the native
# client's line (ap_update_names.h).
set(CTR_AP_UPDATE_REPOSITORY "" CACHE STRING "GitHub repository whose signed releases update this build")
set(CTR_AP_UPDATE_ARCHIVE "ctr-archipelago-expanded-" CACHE STRING "Start of the archive names in those releases")

# Play Solo asks the engine for its tracks and
# save slots (platform/archipelago_solo.c).
set(_links platform/archipelago_link.c)
foreach(_file launch_request link_handoff link_host link_pending link_register link_register_win link_route steam_route fs_utf8 lap_upload_key)
    list(APPEND _links "${CTR_AP_NATIVE_DIR}/platform/native_${_file}.c")
endforeach()
add_library(ctr_ap_transport STATIC
    "${_ap}/ap_discord_ipc.cpp"
    "${_ap}/ap_custom_track_download.cpp"
    "${_ap}/ap_track_consent.cpp"
    "${_ap}/ap_track_registry.cpp"
    "${_ap}/ap_net.cpp"
    "${_ap}/ap_seedcfg.cpp"
    "${_ap}/ap_expanded_route.c"
    "${_ap}/ap_expanded_support.cpp"
    "${_ap}/ap_expanded_cup.c"
    "${_ap}/ap_expanded_venue.c"
    "${_ap}/ap_solo.cpp"
    "${_ap}/ap_solo_expanded_rooms.cpp"
    "${_ap}/ap_update_core.cpp"
    "${_ap}/ap_update_net.cpp"
    "${_ap}/ap_contribute.cpp"
    "${_ap}/ap_lap_upload.cpp"
    platform/archipelago_laps.c
    "${_ap}/ap_logic_evidence.cpp"
    "${_ap}/ap_lap_upload_http.cpp"
    "${CTR_AP_NATIVE_DIR}/platform/native_custom_content_verify.c"
    ${_links}
)
set_source_files_properties(${_links} PROPERTIES
    INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/include;${CTR_AP_NATIVE_DIR}/include;${CMAKE_CURRENT_SOURCE_DIR}/externals/SDL/include")
set_source_files_properties("${_ap}/ap_track_registry.cpp" PROPERTIES
    INCLUDE_DIRECTORIES "${CTR_AP_NATIVE_DIR}/include")
# Only the file verifier needs the native custom-content implementation.
# Expanded owns the registry and checks the edition before slot admission.
set_source_files_properties(
    "${_ap}/ap_expanded_venue.c"
    "${CTR_AP_NATIVE_DIR}/platform/native_custom_content_verify.c"
    PROPERTIES COMPILE_DEFINITIONS CTR_CUSTOM_TRACKS
               INCLUDE_DIRECTORIES "${CTR_AP_NATIVE_DIR}/include")
set_source_files_properties("${_ap}/ap_solo.cpp" PROPERTIES
    COMPILE_DEFINITIONS CTR_CUSTOM_TRACKS
    INCLUDE_DIRECTORIES "${CTR_AP_NATIVE_DIR}/include;${CMAKE_CURRENT_SOURCE_DIR}/externals/SDL/include")
set_source_files_properties("${_ap}/ap_update_core.cpp" "${_ap}/ap_update_net.cpp" PROPERTIES
    COMPILE_DEFINITIONS "AP_UPDATE_REPOSITORY=\"${CTR_AP_UPDATE_REPOSITORY}\";AP_UPDATE_ARCHIVE=\"${CTR_AP_UPDATE_ARCHIVE}\"")
set_source_files_properties("${_ap}/ap_contribute.cpp" "${_ap}/ap_lap_upload.cpp" PROPERTIES
    INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/externals/SDL/include")
set_source_files_properties(platform/archipelago_laps.c PROPERTIES
    COMPILE_DEFINITIONS "CTR_INTERNAL;CTR_AP_LAP_UPLOAD"
    COMPILE_OPTIONS "-std=c17;-msse2;-ffunction-sections;-fdata-sections"
    INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR};${CMAKE_CURRENT_SOURCE_DIR}/include;${CMAKE_CURRENT_SOURCE_DIR}/externals/SDL/include")
set_target_properties(ctr_ap_transport PROPERTIES
    LINKER_LANGUAGE CXX CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_include_directories(ctr_ap_transport PRIVATE
    "${_ap_vendor}/apclientpp"
    "${_ap_vendor}/wswrap/include"
    "${_ap_vendor}/websocketpp"
    "${_ap_vendor}/asio/include"
    "${_ap_vendor}/json/include"
    "${_ap}")
target_compile_definitions(ctr_ap_transport PRIVATE
    CTR_AP
    CTR_EXPANDED_AP
    AP_NO_SCHEMA
    ASIO_STANDALONE _WEBSOCKETPP_CPP11_THREAD_=1 _WEBSOCKETPP_CPP11_STL_=1)
if(WIN32)
    target_compile_definitions(ctr_ap_transport PRIVATE _WIN32_WINNT=0x0601 WIN32_LEAN_AND_MEAN)
    target_compile_options(ctr_ap_transport PRIVATE -Wa,-mbig-obj)
endif()
target_compile_options(ctr_ap_transport PRIVATE -O1 "$<$<COMPILE_LANGUAGE:CXX>:-fexceptions;-frtti>")
target_link_libraries(ctr_ap_transport PUBLIC OpenSSL::SSL OpenSSL::Crypto ZLIB::ZLIB Threads::Threads)
if(WIN32)
    target_link_libraries(ctr_ap_transport PUBLIC ws2_32 crypt32 winhttp)
    set_property(TARGET OpenSSL::Crypto APPEND PROPERTY INTERFACE_LINK_LIBRARIES bcrypt)
endif()

target_link_libraries(crash_team_racing_expanded ctr_ap_transport)
set(_session "${CMAKE_CURRENT_SOURCE_DIR}/game/adventure-rules/ArchipelagoSession.c")
set(_venue "${CMAKE_CURRENT_SOURCE_DIR}/game/adventure-rules/ArchipelagoVenue.c")
set(_adapters game/adventure-rules/ArchipelagoBoxes.c "${_session}" "${_venue}" game/adventure-rules/ArchipelagoShop.c game/adventure-rules/ArchipelagoKart.c)
list(APPEND _adapters game/230/custom-content/APSeedRequirements.c platform/custom-content/ap_seed_import.c platform/archipelago_discord.c)
# The trap, DeathLink, time crate, pickup check and race helper rules and the demo camera are the native client's own files.
list(APPEND _adapters "${_ap}/ap_traps.c" "${_ap}/ap_democam.c" "${_ap}/ap_deathlink.c" "${_ap}/ap_relic_runtime.c" "${_ap}/ap_hooks_sanity.c")
list(APPEND _adapters "${_ap}/ap_tizi.c" "${_ap}/ap_tizi_madness.c" "${_ap}/ap_turbogrant.c" "${_ap}/ap_blue_fire.c")
target_sources(crash_team_racing_expanded PRIVATE ${_adapters} platform/archipelago_card.c platform/archipelago_solo.c platform/archipelago_update.c)
set_source_files_properties(${_adapters} PROPERTIES COMPILE_DEFINITIONS "CTR_AP;CTR_AP_RELIC_CALIBRATION")
target_compile_definitions(crash_team_racing_expanded PRIVATE CTR_EXPANDED_AP CTR_AP_LAP_UPLOAD)
# Private test kits may prefill a new slot. Player builds must start empty.
option(CTR_AP_TEST_DEFAULTS "Prefill new AP slots with the local test server" OFF)
if(CTR_AP_TEST_DEFAULTS)
    target_compile_definitions(crash_team_racing_expanded PRIVATE CTR_AP_TEST_DEFAULTS)
endif()
# The pause overlay also consumes the native tracker asset decoder.
set_property(SOURCE ${_adapters} game/230.c main.c platform/archipelago_solo.c platform/archipelago_update.c APPEND PROPERTY INCLUDE_DIRECTORIES "${_ap}")
set_property(TARGET crash_team_racing_expanded PROPERTY LINKER_LANGUAGE CXX)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_link_options(crash_team_racing_expanded PRIVATE -static-libstdc++)
endif()
