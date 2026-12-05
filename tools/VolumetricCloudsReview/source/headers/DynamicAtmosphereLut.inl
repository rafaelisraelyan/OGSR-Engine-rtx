struct MediumKey
{
    Input atmosphere;
    Grid grid;
    float groundAlbedo;

    bool operator==(const MediumKey& other) const
    {
        return std::memcmp(&atmosphere, &other.atmosphere, sizeof(Input)) == 0 &&
            grid.width == other.grid.width && grid.height == other.grid.height &&
            grid.zenith == other.grid.zenith && grid.azimuth == other.grid.azimuth &&
            grid.steps == other.grid.steps && groundAlbedo == other.groundAlbedo;
    }
};

MediumKey KeyForMedium(Model medium, Grid grid, float albedo)
{
    medium.irradiance = {};
    return {PackMedium(medium),grid,albedo};
}

class DynamicAtmosphereLut
{
public:
    struct Generation
    {
        const uint64_t id;
        const double aerosol;
        const Model medium;
        const MediumKey key;
        ComPtr<ID3D12Resource> tau, psi, input, diagnostics, validation;
        uint64_t lastUse = 0, readyFence = 0, requestedFrame = 0;
        UINT nextRow = 0;
        bool tauBaked = false;
        Generation(uint64_t id, double aerosol, Model medium, Grid grid, float albedo)
            : id(id), aerosol(aerosol), medium(medium), key(KeyForMedium(medium, grid, albedo)) {}
    };

    DynamicAtmosphereLut(Renderer& renderer, ID3D12RootSignature* layout,
        const TransportFixture& fixture, Grid grid, ID3D12Resource* tau, ID3D12Resource* psi)
        : renderer_(renderer), layout_(layout), original_(fixture.medium), grid_(grid),
          albedo_(float(fixture.groundAlbedo))
    {
        tauPso_ = Pipeline(renderer.Device(), layout, "AtmosphereLutProbe.hlsl", "BakeTransmittance");
        rowPso_ = Pipeline(renderer.Device(), layout, "AtmosphereTransport.hlsl", "BakeMultipleRow");
        baseline_ = std::make_shared<Generation>(1, 1.0, original_, grid, albedo_);
        baseline_->tau = tau;
        baseline_->psi = psi;
        baseline_->readyFence = renderer.LastSubmittedFenceValue();
        active_ = baseline_;
    }

    void Request(double aerosol, uint64_t frame)
    {
        publishedNow_ = false;
        cacheHit_ = false;
        rejectedNow_ = 0;
        const Model medium = [&] { auto m = original_; m.mieExtinction *= aerosol; return m; }();
        const auto key = KeyForMedium(medium, grid_, albedo_);
        if (pending_ && !(pending_->key == key))
        {
            rejectedNow_ = pending_->id;
            Retire(pending_);
            pending_.reset();
        }
        if (pending_ && renderer_.IsFenceComplete(pending_->readyFence))
        {
            Validate(*pending_);
            Retire(active_);
            active_ = std::move(pending_);
            publishedNow_ = true;
        }
        if (!(key == active_->key))
        {
            if (key == baseline_->key)
            {
                Retire(active_);
                active_ = baseline_;
                cacheHit_ = true;
                publishedNow_ = true;
            }
            else if (!pending_)
            {
                pending_ = Create(aerosol, medium);
                pending_->requestedFrame = frame;
            }
        }
        std::erase_if(retired_, [&](const auto& generation) {
            return generation->lastUse == 0 || renderer_.IsFenceComplete(generation->lastUse);
        });
    }

    // Работа выполняется в списке того же кадра, который читает active_.
    int Record(ID3D12GraphicsCommandList* list, ID3D12DescriptorHeap* frameDescriptors)
    {
        work_ = -2;
        if (!pending_ || pending_->readyFence)
            return work_;
        auto& next = *pending_;
        ID3D12DescriptorHeap* heaps[]{frameDescriptors};
        list->SetDescriptorHeaps(1,heaps);
        list->SetComputeRootSignature(layout_);
        list->SetComputeRootShaderResourceView(0,next.input->GetGPUVirtualAddress());
        list->SetComputeRootUnorderedAccessView(1,next.diagnostics->GetGPUVirtualAddress());
        const UINT tauOptions[]{TauWidth,TauHeight,0,0};
        list->SetComputeRoot32BitConstants(3,4,tauOptions,0);
        const auto increment = renderer_.Device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        const auto cpu = frameDescriptors->GetCPUDescriptorHandleForHeapStart().ptr+4*increment;
        const auto gpu = frameDescriptors->GetGPUDescriptorHandleForHeapStart().ptr+4*increment;
        auto* device = renderer_.Device();
        device->CreateShaderResourceView(next.tau.Get(),nullptr,{cpu});
        device->CreateUnorderedAccessView(next.tau.Get(),nullptr,nullptr,{cpu+increment});
        device->CreateUnorderedAccessView(next.psi.Get(),nullptr,nullptr,{cpu+2*increment});
        if (!next.tauBaked)
        {
            list->SetPipelineState(tauPso_.Get());
            const UINT batch[]{0,0,0,512};
            list->SetComputeRoot32BitConstants(2,4,batch,0);
            list->SetComputeRootDescriptorTable(6,{gpu+increment});
            list->Dispatch(TauWidth/8,TauHeight/8,1);
            TransitionResource(list,next.tau.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            work_ = -1;
        }
        else
        {
            list->SetPipelineState(rowPso_.Get());
            const UINT batch[]{0,0,grid_.steps,0};
            const Options options{grid_.width,grid_.height,grid_.zenith,grid_.azimuth,next.nextRow,0,albedo_,MinSeriesDenominator};
            list->SetComputeRoot32BitConstants(2,4,batch,0);
            list->SetComputeRoot32BitConstants(4,8,&options,0);
            list->SetComputeRootDescriptorTable(5,{gpu});
            list->SetComputeRootDescriptorTable(7,{gpu+2*increment});
            list->Dispatch(grid_.width,1,1);
            InsertUavBarrier(list,next.psi.Get());
            InsertUavBarrier(list,next.diagnostics.Get());
            if (next.nextRow+1 == grid_.height)
            {
                TransitionResource(list,next.psi.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                    D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                TransitionResource(list,next.diagnostics.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                    D3D12_RESOURCE_STATE_COPY_SOURCE);
                list->CopyBufferRegion(next.validation.Get(),0,next.diagnostics.Get(),0,DiagnosticBytes());
            }
            work_ = int(next.nextRow);
        }
        return work_;
    }

    void Submitted(uint64_t fence)
    {
        active_->lastUse = fence;
        if (work_ == -2)
            return;
        pending_->lastUse = fence;
        if (work_ < 0)
            pending_->tauBaked = true;
        else if (++pending_->nextRow == grid_.height)
            pending_->readyFence = fence;
    }

    const Generation& Active() const { return *active_; }
    void WriteEvent(std::ostream& csv, uint64_t frame, double request, uint64_t consumedFence) const
    {
        csv << frame << ',' << request << ',' << active_->aerosol << ',' << active_->id << ','
            << (pending_ ? pending_->id : 0) << ',' << work_ << ',' << rejectedNow_ << ',' << publishedNow_
            << ',' << cacheHit_ << ',' << active_->readyFence << ',' << consumedFence << ','
            << active_->requestedFrame << ',' << retired_.size() << '\n';
        if (!csv) Fail("Write atmospheric generation event");
    }

private:
    UINT64 DiagnosticBytes() const { return UINT64(grid_.width)*grid_.height*sizeof(Diagnostic); }

    void Validate(const Generation& generation) const
    {
        const D3D12_RANGE range{0,DiagnosticBytes()}, noRead{0,0};
        void* data = nullptr;
        ThrowIfFailed(generation.validation->Map(0,&range,&data),"Read complete LUT validation");
        const auto* cells = static_cast<const Diagnostic*>(data);
        bool valid = true;
        for (UINT i = 0; i < grid_.width*grid_.height; ++i)
            valid = valid && cells[i].state.w == 1.0f && cells[i].state.z < 2e-5f;
        generation.validation->Unmap(0,&noRead);
        if (!valid) Fail("Completed atmospheric generation does not match acceptance bounds");
    }

    std::shared_ptr<Generation> Create(double aerosol, const Model& medium)
    {
        auto next = std::make_shared<Generation>(++lastId_, aerosol, medium, grid_, albedo_);
        auto* device = renderer_.Device();
        next->tau = Texture(device,TauWidth,TauHeight);
        next->psi = Texture(device,grid_.width,grid_.height);
        next->input = Buffer(device,sizeof(Input),D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
        next->diagnostics = Buffer(device,DiagnosticBytes(),
            D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        next->validation = Buffer(device,DiagnosticBytes(),D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
        const D3D12_RANGE noRead{0,0};
        void* map = nullptr;
        ThrowIfFailed(next->input->Map(0,&noRead,&map),"Map pending medium");
        std::memcpy(map,&next->key.atmosphere,sizeof(Input));
        next->input->Unmap(0,nullptr);
        return next;
    }

    void Retire(const std::shared_ptr<Generation>& generation)
    {
        if (generation != baseline_)
            retired_.push_back(generation);
    }

    Renderer& renderer_;
    ID3D12RootSignature* layout_;
    const Model original_;
    const Grid grid_;
    const float albedo_;
    ComPtr<ID3D12PipelineState> tauPso_, rowPso_;
    std::shared_ptr<Generation> baseline_, active_, pending_;
    std::vector<std::shared_ptr<Generation>> retired_;
    uint64_t lastId_ = 1, rejectedNow_ = 0;
    int work_ = -2;
    bool publishedNow_ = false, cacheHit_ = false;
};
