// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors

// The complex sample type of the whole core, on its own so a header that only names samples does not read the ring buffer (<thread>, ...).
#pragma once
#include <complex>

namespace dect2 {
using cf32 = std::complex<float>;
} // namespace dect2
