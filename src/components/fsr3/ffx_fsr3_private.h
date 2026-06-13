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

#include <FidelityFX/gpu/fsr3/ffx_fsr3_resources.h>
#include <FidelityFX/host/ffx_fsr3.h>
#include <FidelityFX/host/ffx_fsr3upscaler.h>

#define FSR3_MAX_QUEUED_FRAMES 2

typedef struct FfxFsr3Context_Private {
    FfxFsr3ContextDescription description;
    FfxInterface              backendInterfaceSharedResources;
    FfxInterface              backendInterfaceUpscaling;
    FfxFsr3UpscalerContext    upscalerContext;
    FfxResourceInternal       sharedResources[FFX_FSR3_RESOURCE_IDENTIFIER_COUNT];
    FfxUInt32                 effectContextIdSharedResources;
    float                     deltaTime;
    bool                      asyncWorkloadSupported;
    FfxUInt32                 sharedResourceCount;

    FfxResource               dilatedDepth;
    FfxResource               dilatedMotionVectors;
    FfxResource               reconstructedPrevNearestDepth;
} FfxFsr3Context_Private;