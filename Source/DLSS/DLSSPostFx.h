#pragma once

#include "Engine/Graphics/PostProcessEffect.h"

/// <summary>
/// DLSS effect renderer. Upscales views rendered at lower resolution (render scale below 100%), and replaces Temporal Anti-Aliasing of views rendered at the full resolution (DLAA).
/// </summary>
API_CLASS(Namespace="NVIDIA") class DLSS_API DLSSPostFx : public PostProcessEffect
{
    DECLARE_SCRIPTING_TYPE(DLSSPostFx);

private:
    // True if the view that is being rendered uses DLSS at the full resolution (set in PreRender)
    bool _isNative = false;

public:
    // [PostProcessEffect]
    bool CanRender(const RenderContext& renderContext) const override;
    void PreRender(GPUContext* context, RenderContext& renderContext) override;
    void Render(GPUContext* context, RenderContext& renderContext, GPUTexture* input, GPUTexture* output) override;
};
