#include "DLSSPostFx.h"
#include "DLSS.h"
#include "Engine/Core/Log.h"
#include "Engine/Profiler/Profiler.h"
#include "Engine/Scripting/Plugins/PluginManager.h"
#include "Engine/Graphics/GPUContext.h"
#include "Engine/Graphics/RenderBuffers.h"
#include "Engine/Graphics/RenderContext.h"
#include "Engine/Graphics/RenderTargetPool.h"
#include "Engine/Graphics/Textures/GPUTexture.h"
#include "Engine/Renderer/RenderList.h"

DLSSPostFx::DLSSPostFx(const SpawnParams& params)
    : PostProcessEffect(params)
{
    Location = PostProcessEffectLocation::CustomUpscale;
    Order = 1000; // Run after other effects when rendering at the full resolution (they share the location)
}

static float GetRenderScale(const RenderContext& renderContext)
{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
    return renderContext.Task->RenderingPercentage * renderContext.Task->RenderScale;
PRAGMA_ENABLE_DEPRECATION_WARNINGS
}

bool DLSSPostFx::CanRender(const RenderContext& renderContext) const
{
    if (GetRenderScale(renderContext) > 1.0f || renderContext.Buffers->GetWidth() < 64 || renderContext.Buffers->GetHeight() < 32)
        return false; // DLSS might not work with smaller views
    if (EnumHasNoneFlags(renderContext.View.Flags, ViewFlags::CustomPostProcess))
        return false;

    auto dlss = PluginManager::GetPlugin<DLSS>();
    return PostProcessEffect::CanRender() && dlss && dlss->GetSupport() == DLSSSupport::Supported;
}

void DLSSPostFx::PreRender(GPUContext* context, RenderContext& renderContext)
{
    // Not used unless picked below (renderer skips custom upscaling at the full resolution)
    _isNative = false;
    Location = PostProcessEffectLocation::CustomUpscale;
    if (!CanRender(renderContext))
        return;

    if (GetRenderScale(renderContext) < 1.0f)
    {
        // Override upscaling location to happen before PostFx
        renderContext.List->Setup.UpscaleLocation = RenderingUpscaleLocation::BeforePostProcessing;
    }
    else
    {
        // There is no upscaling at the full resolution so replace TAA (only in views that use it) by running right before it
        if (renderContext.List->Settings.AntiAliasing.Mode != AntialiasingMode::TemporalAntialiasing || !renderContext.List->Setup.UseTemporalAAJitter)
            return;
        _isNative = true;
        Location = PostProcessEffectLocation::BeforePostProcessingPass;
    }

    // Enable temporal jitter
    renderContext.List->Setup.UseTemporalAAJitter = true;
    renderContext.List->Settings.AntiAliasing.TAA_JitterSpread = 1.0f; // DLSS expects samples to cover the whole pixel

    // Disable anti-aliasing
    renderContext.List->Settings.AntiAliasing.Mode = AntialiasingMode::None;

    // Render Motion Vectors at full-res
    renderContext.List->Setup.UseMotionVectors = true;
    renderContext.List->Settings.MotionBlur.MotionVectorsResolution = ResolutionMode::Full;
}

static void DrawInput(GPUContext* context, GPUTexture* input, GPUTexture* output)
{
    context->ResetState();
    context->SetViewportAndScissors((float)output->Width(), (float)output->Height());
    context->SetRenderTarget(output->View());
    context->Draw(input);
    context->ResetRenderTarget();
}

void DLSSPostFx::Render(GPUContext* context, RenderContext& renderContext, GPUTexture* input, GPUTexture* output)
{
    PROFILE_GPU_CPU("DLSS");

    // Motion vectors are not rendered until their shader gets loaded (eg. first frames of the game), so show those frames without DLSS
    if (!renderContext.Buffers->MotionVectors->IsAllocated())
    {
        DrawInput(context, input, output);
        return;
    }

    // DLSS requries output texture to have UAV
    // TODO: when running in RenderingUpscaleLocation::BeforePostProcessingPass add UAV to tempBuffer in Renderer (maybe add api to PostProcessEffect to declare output info?)
    GPUTexture* dlssOutput = output;
    if (!dlssOutput->IsUnorderedAccess())
    {
        GPUTextureDescription desc = output->GetDescription();
        desc.Flags &= ~GPUTextureFlags::BackBuffer;
        desc.Flags |= GPUTextureFlags::UnorderedAccess;
        dlssOutput = RenderTargetPool::Get(desc);
    }

    // Run DLSS
    auto dlss = PluginManager::GetPlugin<DLSS>();
    // Jitter is in clip-space (Y up), DLSS uses pixels in the same directions as motion vectors (Y down)
    const Float2 pixelOffset(renderContext.View.TemporalAAJitter.X * renderContext.View.ScreenSize.X * 0.5f, renderContext.View.TemporalAAJitter.Y * renderContext.View.ScreenSize.Y * -0.5f);
    const DLSSQuality quality = _isNative ? DLSSQuality::DLAA : dlss->Quality;
    if (dlss->_ngx.TemporalResolve(context, renderContext, input, dlssOutput, quality, pixelOffset))
    {
        // Show the frame without DLSS and stop using it (renderer goes back to the regular anti-aliasing and upscaling)
        LOG(Error, "DLSS failed, disabling it.");
        dlss->_support = DLSSSupport::NotSupported;
        if (dlssOutput != output)
            RenderTargetPool::Release(dlssOutput);
        DrawInput(context, input, output);
        return;
    }

    // Geometry drawn later on must not use jitter (the same as after TAA)
    renderContext.View.IsTaaResolved = true;

    // Copy back results
    if (dlssOutput != output)
    {
        PROFILE_GPU("Copy");
        context->CopyResource(output, dlssOutput);
        RenderTargetPool::Release(dlssOutput);
    }
}
