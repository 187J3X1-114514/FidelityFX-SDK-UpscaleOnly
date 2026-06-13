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

#include <algorithm>
#include <cmath>
#include <cfloat>
#include <cwchar>
#include <string.h>

#include <FidelityFX/host/ffx_fsr3.h>
#include <FidelityFX/host/ffx_fsr3upscaler.h>
#define FFX_CPU
#ifdef __clang__
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wsign-compare"
#endif

#include <FidelityFX/gpu/ffx_core.h>
#include <FidelityFX/gpu/fsr3/ffx_fsr3_resources.h>
#include <ffx_object_management.h>

#include "ffx_fsr3_private.h"
#include "../fsr3upscaler/ffx_fsr3upscaler_private.h"

static FfxErrorCode validateBackendInterface(const FfxInterface* backend)
{
    FFX_RETURN_ON_ERROR(backend, FFX_ERROR_INCOMPLETE_INTERFACE);
    FFX_RETURN_ON_ERROR(backend->fpGetSDKVersion, FFX_ERROR_INCOMPLETE_INTERFACE);
    FFX_RETURN_ON_ERROR(backend->fpGetDeviceCapabilities, FFX_ERROR_INCOMPLETE_INTERFACE);
    FFX_RETURN_ON_ERROR(backend->fpCreateBackendContext, FFX_ERROR_INCOMPLETE_INTERFACE);
    FFX_RETURN_ON_ERROR(backend->fpDestroyBackendContext, FFX_ERROR_INCOMPLETE_INTERFACE);
    FFX_RETURN_ON_ERROR(backend->fpCreateResource, FFX_ERROR_INCOMPLETE_INTERFACE);
    FFX_RETURN_ON_ERROR(backend->fpDestroyResource, FFX_ERROR_INCOMPLETE_INTERFACE);
    FFX_RETURN_ON_ERROR(backend->fpGetResource, FFX_ERROR_INCOMPLETE_INTERFACE);

    if (backend->scratchBuffer)
    {
        FFX_RETURN_ON_ERROR(backend->scratchBufferSize, FFX_ERROR_INCOMPLETE_INTERFACE);
    }

    return FFX_OK;
}

static FfxFsr3UpscalerContextDescription makeUpscalerDescription(const FfxFsr3ContextDescription* contextDescription)
{
    FfxFsr3UpscalerContextDescription upDesc = {};
    upDesc.flags |= (contextDescription->flags & FFX_FSR3_ENABLE_HIGH_DYNAMIC_RANGE) ? FFX_FSR3UPSCALER_ENABLE_HIGH_DYNAMIC_RANGE : 0;
    upDesc.flags |= (contextDescription->flags & FFX_FSR3_ENABLE_DISPLAY_RESOLUTION_MOTION_VECTORS) ? FFX_FSR3UPSCALER_ENABLE_DISPLAY_RESOLUTION_MOTION_VECTORS : 0;
    upDesc.flags |= (contextDescription->flags & FFX_FSR3_ENABLE_MOTION_VECTORS_JITTER_CANCELLATION) ? FFX_FSR3UPSCALER_ENABLE_MOTION_VECTORS_JITTER_CANCELLATION : 0;
    upDesc.flags |= (contextDescription->flags & FFX_FSR3_ENABLE_DEPTH_INVERTED) ? FFX_FSR3UPSCALER_ENABLE_DEPTH_INVERTED : 0;
    upDesc.flags |= (contextDescription->flags & FFX_FSR3_ENABLE_DEPTH_INFINITE) ? FFX_FSR3UPSCALER_ENABLE_DEPTH_INFINITE : 0;
    upDesc.flags |= (contextDescription->flags & FFX_FSR3_ENABLE_AUTO_EXPOSURE) ? FFX_FSR3UPSCALER_ENABLE_AUTO_EXPOSURE : 0;
    upDesc.flags |= (contextDescription->flags & FFX_FSR3_ENABLE_DYNAMIC_RESOLUTION) ? FFX_FSR3UPSCALER_ENABLE_DYNAMIC_RESOLUTION : 0;
    upDesc.flags |= (contextDescription->flags & FFX_FSR3_ENABLE_DEBUG_CHECKING) ? FFX_FSR3UPSCALER_ENABLE_DEBUG_CHECKING : 0;
    upDesc.flags |= (contextDescription->flags & FFX_FSR3_ENABLE_HDR_UPSCALE_SDR_FINALOUTPUT) ? FFX_FSR3UPSCALER_ENABLE_HIGH_DYNAMIC_RANGE : 0;
    upDesc.maxRenderSize = contextDescription->maxRenderSize;
    upDesc.maxUpscaleSize = contextDescription->maxUpscaleSize;
    upDesc.backendInterface = contextDescription->backendInterfaceUpscaling;
    upDesc.fpMessage = contextDescription->fpMessage;
    return upDesc;
}

static FfxErrorCode createUpscalerSharedResources(FfxFsr3Context_Private* contextPrivate)
{
    FfxFsr3UpscalerSharedResourceDescriptions resourceDescs = {};
    FFX_VALIDATE(ffxFsr3UpscalerGetSharedResourceDescriptions(&contextPrivate->upscalerContext, &resourceDescs));

    wchar_t name[256] = {};
    for (FfxUInt32 i = 0; i < contextPrivate->sharedResourceCount; ++i)
    {
        FfxCreateResourceDescription dilatedDepth = resourceDescs.dilatedDepth;
        swprintf(name, 255, L"%ls%u", resourceDescs.dilatedDepth.name, i);
        dilatedDepth.name = name;
        FFX_VALIDATE(contextPrivate->backendInterfaceSharedResources.fpCreateResource(
            &contextPrivate->backendInterfaceSharedResources,
            &dilatedDepth,
            contextPrivate->effectContextIdSharedResources,
            &contextPrivate->sharedResources[FFX_FSR3_RESOURCE_IDENTIFIER_DILATED_DEPTH_0 + (i * FFX_FSR3_RESOURCE_IDENTIFIER_UPSCALED_COUNT)]));

        FfxCreateResourceDescription dilatedMotionVectors = resourceDescs.dilatedMotionVectors;
        swprintf(name, 255, L"%ls%u", resourceDescs.dilatedMotionVectors.name, i);
        dilatedMotionVectors.name = name;
        FFX_VALIDATE(contextPrivate->backendInterfaceSharedResources.fpCreateResource(
            &contextPrivate->backendInterfaceSharedResources,
            &dilatedMotionVectors,
            contextPrivate->effectContextIdSharedResources,
            &contextPrivate->sharedResources[FFX_FSR3_RESOURCE_IDENTIFIER_DILATED_MOTION_VECTORS_0 + (i * FFX_FSR3_RESOURCE_IDENTIFIER_UPSCALED_COUNT)]));

        FfxCreateResourceDescription reconstructedPrevNearestDepth = resourceDescs.reconstructedPrevNearestDepth;
        swprintf(name, 255, L"%ls%u", resourceDescs.reconstructedPrevNearestDepth.name, i);
        reconstructedPrevNearestDepth.name = name;
        FFX_VALIDATE(contextPrivate->backendInterfaceSharedResources.fpCreateResource(
            &contextPrivate->backendInterfaceSharedResources,
            &reconstructedPrevNearestDepth,
            contextPrivate->effectContextIdSharedResources,
            &contextPrivate->sharedResources[FFX_FSR3_RESOURCE_IDENTIFIER_RECONSTRUCTED_PREVIOUS_NEAREST_DEPTH_0 + (i * FFX_FSR3_RESOURCE_IDENTIFIER_UPSCALED_COUNT)]));
    }

    return FFX_OK;
}

FfxErrorCode ffxFsr3ContextCreate(FfxFsr3Context* context, FfxFsr3ContextDescription* contextDescription)
{
    FFX_STATIC_ASSERT(sizeof(FfxFsr3Context) >= sizeof(FfxFsr3Context_Private));
    FFX_RETURN_ON_ERROR(context, FFX_ERROR_INVALID_POINTER);
    FFX_RETURN_ON_ERROR(contextDescription, FFX_ERROR_INVALID_POINTER);

    if ((contextDescription->flags & FFX_FSR3_ENABLE_INTERPOLATION_ONLY) != 0)
    {
        return FFX_ERROR_INVALID_ARGUMENT;
    }

    memset(context, 0, sizeof(FfxFsr3Context_Private));
    FfxFsr3Context_Private* contextPrivate = (FfxFsr3Context_Private*)(context);
    contextPrivate->description = *contextDescription;
    contextPrivate->backendInterfaceUpscaling = contextDescription->backendInterfaceUpscaling;
    contextPrivate->backendInterfaceSharedResources = contextDescription->backendInterfaceUpscaling;
    contextPrivate->asyncWorkloadSupported = (contextDescription->flags & FFX_FSR3_ENABLE_ASYNC_WORKLOAD_SUPPORT) != 0;
    contextPrivate->sharedResourceCount = contextPrivate->asyncWorkloadSupported ? FSR3_MAX_QUEUED_FRAMES : 1;

    FFX_VALIDATE(validateBackendInterface(&contextPrivate->backendInterfaceUpscaling));

    FfxFsr3UpscalerContextDescription upDesc = makeUpscalerDescription(contextDescription);
    FFX_VALIDATE(ffxFsr3UpscalerContextCreate(&contextPrivate->upscalerContext, &upDesc));

    contextPrivate->effectContextIdSharedResources = reinterpret_cast<FfxFsr3UpscalerContext_Private*>(&contextPrivate->upscalerContext)->effectContextId;
    FFX_VALIDATE(createUpscalerSharedResources(contextPrivate));

    return FFX_OK;
}

FfxErrorCode ffxFsr3ContextGetGpuMemoryUsage(
    FfxFsr3Context* context,
    FfxEffectMemoryUsage* pUpscalerUsage,
    FfxEffectMemoryUsage* pOpticalFlowUsage,
    FfxEffectMemoryUsage* pFrameGenerationUsage)
{
    FFX_RETURN_ON_ERROR(context, FFX_ERROR_INVALID_POINTER);

    FfxFsr3Context_Private* contextPrivate = (FfxFsr3Context_Private*)(context);

    if (nullptr != pUpscalerUsage)
    {
        memset(pUpscalerUsage, 0, sizeof(FfxEffectMemoryUsage));
        FFX_VALIDATE(ffxFsr3UpscalerContextGetGpuMemoryUsage(&contextPrivate->upscalerContext, pUpscalerUsage));
    }

    if (nullptr != pOpticalFlowUsage)
    {
        memset(pOpticalFlowUsage, 0, sizeof(FfxEffectMemoryUsage));
    }

    if (nullptr != pFrameGenerationUsage)
    {
        memset(pFrameGenerationUsage, 0, sizeof(FfxEffectMemoryUsage));
    }

    return FFX_OK;
}

FfxErrorCode ffxFsr3ContextGenerateReactiveMask(FfxFsr3Context* context, const FfxFsr3GenerateReactiveDescription* params)
{
    FFX_RETURN_ON_ERROR(context, FFX_ERROR_INVALID_POINTER);
    FFX_RETURN_ON_ERROR(params, FFX_ERROR_INVALID_POINTER);

    FfxFsr3Context_Private* contextPrivate = (FfxFsr3Context_Private*)(context);

    FfxFsr3UpscalerGenerateReactiveDescription fsr3Params = {};
    fsr3Params.commandList = params->commandList;
    fsr3Params.colorOpaqueOnly = params->colorOpaqueOnly;
    fsr3Params.colorPreUpscale = params->colorPreUpscale;
    fsr3Params.outReactive = params->outReactive;
    fsr3Params.renderSize = params->renderSize;
    fsr3Params.scale = params->scale;
    fsr3Params.cutoffThreshold = params->cutoffThreshold;
    fsr3Params.binaryValue = params->binaryValue;
    fsr3Params.flags = params->flags;

    return ffxFsr3UpscalerContextGenerateReactiveMask(&contextPrivate->upscalerContext, &fsr3Params);
}

FfxErrorCode ffxFsr3DispatchFrameGeneration(const FfxFrameGenerationDispatchDescription* callbackDesc)
{
    FFX_RETURN_ON_ERROR(callbackDesc, FFX_ERROR_INVALID_POINTER);
    return FFX_ERROR_INVALID_ARGUMENT;
}

FfxErrorCode ffxFsr3ContextDispatchUpscale(FfxFsr3Context* context, const FfxFsr3DispatchUpscaleDescription* dispatchParams)
{
    FFX_RETURN_ON_ERROR(context, FFX_ERROR_INVALID_POINTER);
    FFX_RETURN_ON_ERROR(dispatchParams, FFX_ERROR_INVALID_POINTER);

    FfxFsr3Context_Private* contextPrivate = (FfxFsr3Context_Private*)(context);
    contextPrivate->deltaTime = FFX_MAXIMUM(0.0f, FFX_MINIMUM(1.0f, dispatchParams->frameTimeDelta / 1000.0f));

    const FfxUInt32 sharedResourceIndexUpscaling = dispatchParams->frameID % contextPrivate->sharedResourceCount;
    contextPrivate->dilatedDepth = contextPrivate->backendInterfaceSharedResources.fpGetResource(
        &contextPrivate->backendInterfaceSharedResources,
        contextPrivate->sharedResources[FFX_FSR3_RESOURCE_IDENTIFIER_DILATED_DEPTH_0 +
        (sharedResourceIndexUpscaling * FFX_FSR3_RESOURCE_IDENTIFIER_UPSCALED_COUNT)]);
    contextPrivate->dilatedMotionVectors = contextPrivate->backendInterfaceSharedResources.fpGetResource(
        &contextPrivate->backendInterfaceSharedResources,
        contextPrivate->sharedResources[FFX_FSR3_RESOURCE_IDENTIFIER_DILATED_MOTION_VECTORS_0 +
        (sharedResourceIndexUpscaling * FFX_FSR3_RESOURCE_IDENTIFIER_UPSCALED_COUNT)]);
    contextPrivate->reconstructedPrevNearestDepth = contextPrivate->backendInterfaceSharedResources.fpGetResource(
        &contextPrivate->backendInterfaceSharedResources,
        contextPrivate->sharedResources[FFX_FSR3_RESOURCE_IDENTIFIER_RECONSTRUCTED_PREVIOUS_NEAREST_DEPTH_0 +
        (sharedResourceIndexUpscaling * FFX_FSR3_RESOURCE_IDENTIFIER_UPSCALED_COUNT)]);

    FfxFsr3UpscalerDispatchDescription fsr3DispatchParams = {};
    fsr3DispatchParams.commandList = dispatchParams->commandList;
    fsr3DispatchParams.color = dispatchParams->color;
    fsr3DispatchParams.depth = dispatchParams->depth;
    fsr3DispatchParams.motionVectors = dispatchParams->motionVectors;
    fsr3DispatchParams.exposure = dispatchParams->exposure;
    fsr3DispatchParams.reactive = dispatchParams->reactive;
    fsr3DispatchParams.transparencyAndComposition = dispatchParams->transparencyAndComposition;
    fsr3DispatchParams.output = dispatchParams->upscaleOutput;
    fsr3DispatchParams.jitterOffset = dispatchParams->jitterOffset;
    fsr3DispatchParams.motionVectorScale = dispatchParams->motionVectorScale;
    fsr3DispatchParams.renderSize = dispatchParams->renderSize;
    fsr3DispatchParams.enableSharpening = dispatchParams->enableSharpening;
    fsr3DispatchParams.sharpness = dispatchParams->sharpness;
    fsr3DispatchParams.frameTimeDelta = dispatchParams->frameTimeDelta;
    fsr3DispatchParams.preExposure = dispatchParams->preExposure;
    fsr3DispatchParams.reset = dispatchParams->reset;
    fsr3DispatchParams.cameraNear = dispatchParams->cameraNear;
    fsr3DispatchParams.cameraFar = dispatchParams->cameraFar;
    fsr3DispatchParams.cameraFovAngleVertical = dispatchParams->cameraFovAngleVertical;
    fsr3DispatchParams.viewSpaceToMetersFactor = dispatchParams->viewSpaceToMetersFactor;
    fsr3DispatchParams.dilatedDepth = contextPrivate->dilatedDepth;
    fsr3DispatchParams.dilatedMotionVectors = contextPrivate->dilatedMotionVectors;
    fsr3DispatchParams.reconstructedPrevNearestDepth = contextPrivate->reconstructedPrevNearestDepth;

    if (dispatchParams->flags & FFX_FSR3_UPSCALER_FLAG_DRAW_DEBUG_VIEW)
    {
        fsr3DispatchParams.flags |= FFX_FSR3UPSCALER_DISPATCH_DRAW_DEBUG_VIEW;
    }

    return ffxFsr3UpscalerContextDispatch(&contextPrivate->upscalerContext, &fsr3DispatchParams);
}

FfxErrorCode ffxFsr3ContextDispatchFrameGenerationPrepare(FfxFsr3Context* context, const FfxFsr3DispatchFrameGenerationPrepareDescription* dispatchParams)
{
    FFX_RETURN_ON_ERROR(context, FFX_ERROR_INVALID_POINTER);
    FFX_RETURN_ON_ERROR(dispatchParams, FFX_ERROR_INVALID_POINTER);
    return FFX_ERROR_INVALID_ARGUMENT;
}

FfxErrorCode ffxFsr3ConfigureFrameGeneration(FfxFsr3Context* context, const FfxFrameGenerationConfig* config)
{
    FFX_RETURN_ON_ERROR(context, FFX_ERROR_INVALID_POINTER);
    FFX_RETURN_ON_ERROR(config, FFX_ERROR_INVALID_POINTER);
    return FFX_ERROR_INVALID_ARGUMENT;
}

FfxErrorCode ffxFsr3SkipPresent(FfxFsr3Context* context)
{
    FFX_RETURN_ON_ERROR(context, FFX_ERROR_INVALID_POINTER);
    return FFX_ERROR_INVALID_ARGUMENT;
}

FfxErrorCode ffxFsr3ContextDestroy(FfxFsr3Context* context)
{
    FFX_RETURN_ON_ERROR(context, FFX_ERROR_INVALID_POINTER);
    FfxFsr3Context_Private* contextPrivate = (FfxFsr3Context_Private*)(context);

    for (FfxUInt32 i = 0; i < FFX_FSR3_RESOURCE_IDENTIFIER_COUNT; ++i)
    {
        ffxSafeReleaseResource(&contextPrivate->backendInterfaceSharedResources, contextPrivate->sharedResources[i], contextPrivate->effectContextIdSharedResources);
    }

    FFX_VALIDATE(ffxFsr3UpscalerContextDestroy(&contextPrivate->upscalerContext));
    memset(context, 0, sizeof(FfxFsr3Context_Private));

    return FFX_OK;
}

float ffxFsr3GetUpscaleRatioFromQualityMode(FfxFsr3QualityMode qualityMode)
{
    return ffxFsr3UpscalerGetUpscaleRatioFromQualityMode((FfxFsr3UpscalerQualityMode)qualityMode);
}

FfxErrorCode ffxFsr3GetRenderResolutionFromQualityMode(
    uint32_t* renderWidth, uint32_t* renderHeight, uint32_t displayWidth, uint32_t displayHeight, FfxFsr3QualityMode qualityMode)
{
    return ffxFsr3UpscalerGetRenderResolutionFromQualityMode(renderWidth, renderHeight, displayWidth, displayHeight, (FfxFsr3UpscalerQualityMode)qualityMode);
}

int32_t ffxFsr3GetJitterPhaseCount(int32_t renderWidth, int32_t displayWidth)
{
    return ffxFsr3UpscalerGetJitterPhaseCount(renderWidth, displayWidth);
}

FfxErrorCode ffxFsr3GetJitterOffset(float* outX, float* outY, int32_t index, int32_t phaseCount)
{
    return ffxFsr3UpscalerGetJitterOffset(outX, outY, index, phaseCount);
}

FFX_API bool ffxFsr3ResourceIsNull(FfxResource resource)
{
    return ffxFsr3UpscalerResourceIsNull(resource);
}

FFX_API FfxVersionNumber ffxFsr3GetEffectVersion()
{
    return FFX_SDK_MAKE_VERSION(FFX_FSR3_VERSION_MAJOR, FFX_FSR3_VERSION_MINOR, FFX_FSR3_VERSION_PATCH);
}