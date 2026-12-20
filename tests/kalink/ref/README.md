# KA Link reference server (test code)

Upstream: `~/ka-link` (the KA session's CC0 library), commit `0b85ba7`.
Files: `include/kalink/{kalink.h,json.h}`, `src/{platform,conn,json,iq,server}.cpp` and the private headers `src/{platform,conn}.h`. `client.cpp` is not vendored.
Licence: CC0 1.0. Namespace `kalink::` (OnAir's own client is `dect2::kalink::`, so there is no clash).
Used only by the `kalink_interop` test, never linked into the app.

## Changes from upstream (the KA session takes these upstream)

1. `src/platform.cpp`: `#define NOMINMAX` is now guarded with `#ifndef NOMINMAX` (dect2core already defines it on Windows).
2. Build only (CMakeLists.txt of OnAir, not a file here): MinGW ignores the `#pragma comment(lib, ...)` lines, so `ws2_32` and `bcrypt` are linked explicitly.

Everything else is byte-for-byte upstream.
