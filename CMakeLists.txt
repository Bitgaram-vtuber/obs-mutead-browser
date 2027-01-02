# SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later
cmake_minimum_required(VERSION 3.28)

project(mutead VERSION 1.2.4 LANGUAGES CXX)

# Plugin version compiled into the DLL (Settings header, update check, User-Agent).
# CI passes -DMUTEAD_PLUGIN_VERSION=<resolved version> so the DLL and the installer built
# in the same run always share one version. When empty, the project() version above is used.
set(MUTEAD_PLUGIN_VERSION "" CACHE STRING "Override MuteAd plugin version (defaults to PROJECT_VERSION)")
string(STRIP "${MUTEAD_PLUGIN_VERSION}" MUTEAD_EFFECTIVE_VERSION)
if(MUTEAD_EFFECTIVE_VERSION STREQUAL "")
	set(MUTEAD_EFFECTIVE_VERSION "${PROJECT_VERSION}")
endif()
# Strip a leading v/V so "v1.2.3" and "1.2.3" produce the same MUTEAD_VERSION string.
string(REGEX REPLACE "^[vV]" "" MUTEAD_EFFECTIVE_VERSION "${MUTEAD_EFFECTIVE_VERSION}")
if(MUTEAD_EFFECTIVE_VERSION STREQUAL "")
	message(FATAL_ERROR "MuteAd: MUTEAD_PLUGIN_VERSION did not contain a version")
endif()

if(NOT WIN32)
	message(FATAL_ERROR "MuteAd is a Windows-only OBS Studio plugin.")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
	message(FATAL_ERROR "MuteAd only supports 64-bit builds (x64).")
endif()

set(MUTEAD_ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Qt dialog sources are compiled with AUTOMOC enabled (required by the Qt6 Widgets build).
set(CMAKE_AUTOMOC ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# ---------------------------------------------------------------------------
# OBS Studio SDK (libobs)
# ---------------------------------------------------------------------------
# When built standalone, CMAKE_PREFIX_PATH must point at an OBS SDK prefix that
# contains libobsConfig.cmake (headers, obs.lib, cmake targets) together with the
# OBS pre-built dependency prefixes (obs-deps, qt6) for SIMDe / w32-pthreads.
if(NOT TARGET OBS::libobs)
	find_package(libobs REQUIRED)
endif()
if(NOT TARGET OBS::obs-frontend-api AND NOT TARGET OBS::frontend-api)
	find_package(obs-frontend-api REQUIRED)
endif()

# Qt 6 Widgets: supplied by the OBS pre-built Qt6 dependency prefix in CMAKE_PREFIX_PATH
# (the same Qt that OBS Studio itself uses, so dialogs inherit the active OBS theme).
find_package(Qt6 REQUIRED COMPONENTS Widgets)

# ---------------------------------------------------------------------------
# WebView2 SDK (Evergreen runtime only; no Chromium is bundled)
# ---------------------------------------------------------------------------
set(MUTEAD_WEBVIEW2_VERSION "1.0.4443.33" CACHE STRING "Microsoft.Web.WebView2 NuGet package version")
set(MUTEAD_WEBVIEW2_SHA256
    "a570cb0767db31c525040c4f889aa32cedbd71ff92d5fc2e0e98b85f9530d44b"
    CACHE STRING "SHA256 of the WebView2 NuGet package")
set(MUTEAD_WEBVIEW2_DIR "" CACHE PATH "Pre-extracted WebView2 SDK 'build/native' directory (optional)")

if(NOT MUTEAD_WEBVIEW2_DIR)
	set(_mutead_wv2_root "${CMAKE_BINARY_DIR}/_deps/webview2-sdk")
	set(_mutead_wv2_nupkg
	    "${_mutead_wv2_root}/microsoft.web.webview2.${MUTEAD_WEBVIEW2_VERSION}.nupkg")
	if(NOT EXISTS "${_mutead_wv2_root}/pkg/build/native/include/WebView2.h"
	   AND NOT EXISTS "${_mutead_wv2_root}/build/native/include/WebView2.h")
		file(MAKE_DIRECTORY "${_mutead_wv2_root}")
		message(STATUS "MuteAd: downloading WebView2 SDK ${MUTEAD_WEBVIEW2_VERSION}")
		file(
			DOWNLOAD
			"https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/${MUTEAD_WEBVIEW2_VERSION}/microsoft.web.webview2.${MUTEAD_WEBVIEW2_VERSION}.nupkg"
			"${_mutead_wv2_nupkg}"
			EXPECTED_HASH "SHA256=${MUTEAD_WEBVIEW2_SHA256}"
			TLS_VERIFY ON
			STATUS _mutead_wv2_status)
		list(GET _mutead_wv2_status 0 _mutead_wv2_code)
		if(NOT _mutead_wv2_code EQUAL 0)
			list(GET _mutead_wv2_status 1 _mutead_wv2_message)
			file(REMOVE "${_mutead_wv2_nupkg}")
			message(FATAL_ERROR "MuteAd: failed to download the WebView2 SDK: ${_mutead_wv2_message}")
		endif()
		file(ARCHIVE_EXTRACT INPUT "${_mutead_wv2_nupkg}" DESTINATION "${_mutead_wv2_root}")
	endif()
	set(MUTEAD_WEBVIEW2_DIR "${_mutead_wv2_root}/pkg/build/native")
	# CMake's ARCHIVE_EXTRACT may strip the single top-level "pkg/" directory of the .nupkg.
	if(NOT EXISTS "${MUTEAD_WEBVIEW2_DIR}/include/WebView2.h"
	   AND EXISTS "${_mutead_wv2_root}/build/native/include/WebView2.h")
		set(MUTEAD_WEBVIEW2_DIR "${_mutead_wv2_root}/build/native")
	endif()
endif()

set(MUTEAD_WEBVIEW2_INCLUDE_DIR "${MUTEAD_WEBVIEW2_DIR}/include")
set(MUTEAD_WEBVIEW2_LOADER_LIB "${MUTEAD_WEBVIEW2_DIR}/x64/WebView2LoaderStatic.lib")
if(NOT EXISTS "${MUTEAD_WEBVIEW2_INCLUDE_DIR}/WebView2.h")
	message(FATAL_ERROR "MuteAd: WebView2.h was not found under MUTEAD_WEBVIEW2_DIR=${MUTEAD_WEBVIEW2_DIR}")
endif()
if(NOT EXISTS "${MUTEAD_WEBVIEW2_LOADER_LIB}")
	message(FATAL_ERROR "MuteAd: WebView2LoaderStatic.lib was not found under ${MUTEAD_WEBVIEW2_DIR}/x64")
endif()

# ---------------------------------------------------------------------------
# Rust filter engine (mutead-filter-core + mutead-filter-ffi staticlib)
# ---------------------------------------------------------------------------
find_program(
	CARGO_EXECUTABLE
	NAMES cargo cargo.exe
	HINTS "$ENV{CARGO_HOME}/bin" "$ENV{USERPROFILE}/.cargo/bin" "$ENV{HOME}/.cargo/bin"
	REQUIRED)
if(NOT EXISTS "${MUTEAD_ROOT_DIR}/Cargo.toml")
	message(FATAL_ERROR "MuteAd: Cargo.toml was not found in ${MUTEAD_ROOT_DIR}")
endif()

set(MUTEAD_RUST_TARGET "x86_64-pc-windows-msvc")
set(MUTEAD_RUST_TARGET_DIR "${CMAKE_BINARY_DIR}/cargo-target" CACHE PATH "Cargo target directory")
set(MUTEAD_RUST_LIBRARY "${MUTEAD_RUST_TARGET_DIR}/${MUTEAD_RUST_TARGET}/release/mutead_filter_ffi.lib")

file(GLOB_RECURSE MUTEAD_RUST_SOURCES CONFIGURE_DEPENDS
	"${MUTEAD_ROOT_DIR}/crates/*.rs"
	"${MUTEAD_ROOT_DIR}/crates/*/Cargo.toml"
	"${MUTEAD_ROOT_DIR}/crates/*/cbindgen.toml")
list(APPEND MUTEAD_RUST_SOURCES "${MUTEAD_ROOT_DIR}/Cargo.toml" "${MUTEAD_ROOT_DIR}/Cargo.lock")

add_custom_command(
	OUTPUT "${MUTEAD_RUST_LIBRARY}"
	COMMAND "${CMAKE_COMMAND}" -E env "CARGO_TARGET_DIR=${MUTEAD_RUST_TARGET_DIR}"
		"${CARGO_EXECUTABLE}" build --release --locked --manifest-path "${MUTEAD_ROOT_DIR}/Cargo.toml"
		-p mutead-filter-ffi --target "${MUTEAD_RUST_TARGET}"
	WORKING_DIRECTORY "${MUTEAD_ROOT_DIR}"
	DEPENDS ${MUTEAD_RUST_SOURCES}
	COMMENT "Building mutead-filter-ffi (Rust static library, ${MUTEAD_RUST_TARGET})"
	VERBATIM)
add_custom_target(mutead_filter_ffi_build DEPENDS "${MUTEAD_RUST_LIBRARY}")

# ---------------------------------------------------------------------------
# Plugin module
# ---------------------------------------------------------------------------
set(MUTEAD_SOURCES
	src/audio-capture.cpp
	src/audio-capture.hpp
	src/filter-ffi.cpp
	src/filter-ffi.hpp
	src/filter-service.cpp
	src/filter-service.hpp
	src/mutead-source.cpp
	src/mutead-source.hpp
	src/plugin-main.cpp
	src/settings-dialog.cpp
	src/settings-dialog.hpp
	src/util.hpp
	src/webview-runtime.cpp
	src/webview-runtime.hpp
	src/wgc-capture.cpp
	src/wgc-capture.hpp)

add_library(mutead MODULE ${MUTEAD_SOURCES})
add_dependencies(mutead mutead_filter_ffi_build)

set_target_properties(mutead PROPERTIES
	PREFIX "" OUTPUT_NAME "mutead" FOLDER "MuteAd"
	# Safe link-time optimization for the Release plugin (MSVC /GL + /LTCG).
	INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)

target_compile_definitions(mutead
	PRIVATE
		WIN32_LEAN_AND_MEAN
		NOMINMAX
		UNICODE
		_UNICODE
		_WIN32_WINNT=0x0A00
		WINVER=0x0A00
		MUTEAD_VERSION="${MUTEAD_EFFECTIVE_VERSION}")

target_compile_options(mutead PRIVATE
	$<$<CXX_COMPILER_ID:MSVC>:/utf-8 /permissive- /Zc:__cplusplus /EHsc /W3 /MP>
	# Release-only size/speed: intrinsic functions, faster code, global data optimization.
	$<$<AND:$<CXX_COMPILER_ID:MSVC>,$<CONFIG:Release>>:/Oi /Ot /Gw /Gy>)
target_link_options(mutead PRIVATE $<$<AND:$<CXX_COMPILER_ID:MSVC>,$<CONFIG:Release>>:/OPT:REF /OPT:ICF>)

target_include_directories(mutead
	PRIVATE
		"${MUTEAD_ROOT_DIR}/src"
		"${MUTEAD_ROOT_DIR}/crates/mutead-filter-ffi/include"
		"${MUTEAD_WEBVIEW2_INCLUDE_DIR}")

if(TARGET OBS::obs-frontend-api)
	set(MUTEAD_OBS_FRONTEND_API OBS::obs-frontend-api)
else()
	set(MUTEAD_OBS_FRONTEND_API OBS::frontend-api)
endif()

target_link_libraries(mutead
	PRIVATE
		OBS::libobs
		${MUTEAD_OBS_FRONTEND_API}
		Qt6::Widgets
		"${MUTEAD_WEBVIEW2_LOADER_LIB}"
		"${MUTEAD_RUST_LIBRARY}"
		d3d11
		dxgi
		dcomp
		d3dcompiler
		ole32
		oleaut32
		user32
		gdi32
		advapi32
		shell32
		shlwapi
		winhttp
		mmdevapi
		dwmapi
		ntdll
		windowsapp
		runtimeobject
		coremessaging)

# ---------------------------------------------------------------------------
# Install layout (matches the OBS 33 plugin folder: bin/64bit + data)
# ---------------------------------------------------------------------------
install(
	TARGETS mutead
	RUNTIME DESTINATION "bin/64bit" COMPONENT Runtime
	LIBRARY DESTINATION "bin/64bit" COMPONENT Runtime)

install(
	FILES "${MUTEAD_ROOT_DIR}/data/locale/ko-KR.ini" "${MUTEAD_ROOT_DIR}/data/locale/en-US.ini"
	DESTINATION "data/locale"
	COMPONENT Runtime)

message(STATUS "MuteAd: WebView2 SDK           = ${MUTEAD_WEBVIEW2_DIR}")
message(STATUS "MuteAd: Cargo                  = ${CARGO_EXECUTABLE}")
message(STATUS "MuteAd: plugin version         = ${MUTEAD_EFFECTIVE_VERSION}")
