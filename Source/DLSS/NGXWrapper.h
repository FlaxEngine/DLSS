#pragma once

#include "Types.h"
#include "Engine/Core/Types/BaseTypes.h"
#include "Engine/Core/Collections/Array.h"
#include "Engine/Core/Math/Vector2.h"
#include "Engine/Graphics/RenderTask.h"

struct NVSDK_NGX_Parameter;
struct NVSDK_NGX_Handle;
class GPUTexture;
class GPUContext;
class RenderBuffers;

struct NGXParams
{
    Int2 SrcSize = Int2::Zero;
    Int2 DstSize = Int2::Zero;
    DLSSQuality Quality = DLSSQuality::Balanced;

    friend bool operator==(const NGXParams& lhs, const NGXParams& rhs)
    {
        return lhs.SrcSize == rhs.SrcSize
            && lhs.DstSize == rhs.DstSize
            && lhs.Quality == rhs.Quality;
    }

    friend bool operator!=(const NGXParams& lhs, const NGXParams& rhs)
    {
        return !(lhs == rhs);
    }
};

class NGXWrapper
{
    // DLSS instance (holds temporal history) of a single view.
    struct View
    {
        const RenderBuffers* Buffers; // Null if replaced by a new instance and waits for the release
        NGXParams Params;
        NVSDK_NGX_Handle* Handle;
        uint64 LastFrameUsed;
    };

private:
    bool _initialized = false;
    RendererType _rendererType;
    NVSDK_NGX_Parameter* _capabilityParameters = nullptr;
    Array<View> _views;
    NVSDK_NGX_Parameter* _parametersObject = nullptr;

public:
    bool Initialize(uint32 appId, const StringAnsi& projectId, DLSSSupport& support);
    void Shutdown();
    void QueryRecommendedSettings(const Int2& displaySize, DLSSRecommendedSettings& output, DLSSQuality quality) const;
    /// <summary>
    /// Runs DLSS.
    /// </summary>
    /// <returns>True if failed (output is not modified), otherwise false.</returns>
    bool TemporalResolve(GPUContext* context, RenderContext& renderContext, GPUTexture* input, GPUTexture* output, DLSSQuality quality, const Float2& pixelOffset);

    /// <summary>
    /// Releases DLSS instances of the views that stopped using it. Called every frame, also when DLSS is not used anymore.
    /// </summary>
    void ReleaseUnusedViews();

private:
    void ReleaseFeature(NVSDK_NGX_Handle* handle) const;
};
