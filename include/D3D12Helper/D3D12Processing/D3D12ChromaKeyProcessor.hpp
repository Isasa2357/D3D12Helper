#pragma once
#include <D3D12Helper/D3D12Processing/D3D12ProcessingContext.hpp>
#include <D3D12Helper/D3D12Gpu/D3D12ResourceView.hpp>
#include <D3D12Helper/D3D12Framework/D3D12ComputePipeline.hpp>

namespace D3D12CoreLib::Processing {

class D3D12ChromaKeyProcessor {
public:
    void Initialize(D3D12ProcessingContext& context);

    void RecordChromaKey(D3D12CommandContext& context, D3D12Resource& src, D3D12Resource& dst,
        const ChromaKeyDesc& desc, const D3D12ProcessingStateDesc& state = {});

    // The external owner keeps borrowed resources alive through GPU completion.
    void RecordChromaKeyView(D3D12CommandContext& context, D3D12ResourceView src, D3D12ResourceView dst,
        const ChromaKeyDesc& desc, const D3D12ProcessingStateDesc& explicitState);

    D3D12Resource CreateOutputTexture(D3D12Core& core, UINT width, UINT height, DXGI_FORMAT format,
        D3D12_RESOURCE_STATES initialState = D3D12_RESOURCE_STATE_COMMON) const;

private:
    D3D12ProcessingContext* m_context = nullptr;
    D3D12ComputePipeline m_pipeline;
};

} // namespace D3D12CoreLib::Processing
