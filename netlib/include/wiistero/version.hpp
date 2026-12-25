#pragma once

// Generated from include/wiistero/version.hpp.in by CMake. See docs/reference/versioning.md.

/// Release version: <trystero-version><stage><N>, for example "0.27.0r5" (the 5th stable Wiistero release that speaks
/// the Trystero 0.27.0 wire protocol) or "0.27.0a3" (the 3rd alpha).
#define WIISTERO_VERSION_STRING "0.27.0a9"
/// The Trystero version whose wire protocol this release speaks and is interoperable with.
#define WIISTERO_PROTOCOL_VERSION "0.27.0"
/// "a" (alpha), "b" (beta), "rc" (release candidate) or "r" (stable release).
#define WIISTERO_STAGE "a"
/// The N of the release version.
#define WIISTERO_REVISION 9
/// Platform-only rebuild number (-pK suffix), 0 for a plain release.
#define WIISTERO_PLATFORM_PATCH 0
/// Version of the Platform SPI (include/wiistero/spi/platform.h) this library implements.
#define WIISTERO_SPI_VERSION 1
/// Name of the platform module this library was built with (for example "hosted").
#define WIISTERO_PLATFORM_NAME "nds"
