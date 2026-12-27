# See LICENSE file in the project root for license information.

find_program(RSTREAM_CARGO cargo NO_CMAKE_FIND_ROOT_PATH)
set(RSTREAM_WEBTTY_RUST_TARGET "$ENV{RSTREAM_WEBTTY_RUST_TARGET}" CACHE STRING "Rust target triple for the WebTTY crypto library")
set(cargo_output "${PROJECT_BINARY_DIR}/webtty-crypto")
set(cargo_profile_dir "${cargo_output}")
set(cargo_options --release --locked --target-dir "${cargo_output}")
if(RSTREAM_WEBTTY_RUST_TARGET)
  if(RSTREAM_WEBTTY_RUST_TARGET MATCHES "^mips")
    list(APPEND cargo_options -Zbuild-std)
  endif()
  list(APPEND cargo_options --target "${RSTREAM_WEBTTY_RUST_TARGET}")
  set(cargo_profile_dir "${cargo_output}/${RSTREAM_WEBTTY_RUST_TARGET}")
endif()

set(archive "${cargo_profile_dir}/release/${CMAKE_STATIC_LIBRARY_PREFIX}rstream_webtty_crypto${CMAKE_STATIC_LIBRARY_SUFFIX}")

# A target such as rstream-tunnel must remain buildable without a Rust toolchain.
# Fail on the WebTTY dependency even if a previous build left an archive behind.
if(NOT RSTREAM_WEBTTY_RUST_TARGET AND CMAKE_CROSSCOMPILING)
  set(crypto_error "Set RSTREAM_WEBTTY_RUST_TARGET for the WebTTY cross build")
elseif(NOT RSTREAM_CARGO)
  set(crypto_error "The WebTTY tools require Rust and Cargo 1.89 or newer")
endif()

if(crypto_error)
  add_custom_target(rstream-build-webtty-crypto
    BYPRODUCTS "${archive}"
    COMMAND "${CMAKE_COMMAND}" -E echo "${crypto_error}"
    COMMAND "${CMAKE_COMMAND}" -E false
    VERBATIM)
else()
  add_custom_command(
    OUTPUT "${archive}"
    COMMAND "${RSTREAM_CARGO}" build ${cargo_options}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    DEPENDS Cargo.lock Cargo.toml src/lib.rs src/composite.rs
    VERBATIM)
  add_custom_target(rstream-build-webtty-crypto DEPENDS "${archive}")
endif()

add_library(rstream-webtty-crypto STATIC IMPORTED GLOBAL)
set_target_properties(rstream-webtty-crypto PROPERTIES IMPORTED_LOCATION "${archive}")
add_dependencies(rstream-webtty-crypto rstream-build-webtty-crypto)

if(WIN32)
  set(crypto_platform_libs bcrypt ntdll userenv ws2_32 advapi32 synchronization)
elseif(APPLE)
  set(crypto_platform_libs iconv)
else()
  set(crypto_platform_libs ${CMAKE_DL_LIBS} m)
endif()
set_property(TARGET rstream-webtty-crypto PROPERTY INTERFACE_LINK_LIBRARIES "${crypto_platform_libs}")
