// This file is part of the FidelityFX SDK.
//
// Copyright (C) 2024 Advanced Micro Devices, Inc.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files(the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and /or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions :
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.

#pragma once

#include <FidelityFX/host/ffx_interface.h>

// Frame Interpolation runtime is intentionally removed in this VK-only build.
// These constants remain so ffx_fsr3.h keeps its public ABI-compatible context size and flags.
#define FFX_FRAMEINTERPOLATION_VERSION_MAJOR (1)
#define FFX_FRAMEINTERPOLATION_VERSION_MINOR (1)
#define FFX_FRAMEINTERPOLATION_VERSION_PATCH (3)
#define FFX_FRAMEINTERPOLATION_CONTEXT_COUNT (1)
#define FFX_FRAMEINTERPOLATION_CONTEXT_SIZE  (FFX_SDK_DEFAULT_CONTEXT_SIZE)

typedef enum FfxFrameInterpolationDispatchFlags
{
    FFX_FRAMEINTERPOLATION_DISPATCH_DRAW_DEBUG_TEAR_LINES       = (1 << 0),
    FFX_FRAMEINTERPOLATION_DISPATCH_DRAW_DEBUG_RESET_INDICATORS = (1 << 1),
    FFX_FRAMEINTERPOLATION_DISPATCH_DRAW_DEBUG_VIEW             = (1 << 2),
    FFX_FRAMEINTERPOLATION_DISPATCH_DRAW_DEBUG_PACING_LINES     = (1 << 3),
    FFX_FRAMEINTERPOLATION_DISPATCH_RESERVED_1                  = (1 << 4),
    FFX_FRAMEINTERPOLATION_DISPATCH_RESERVED_2                  = (1 << 5),
} FfxFrameInterpolationDispatchFlags;