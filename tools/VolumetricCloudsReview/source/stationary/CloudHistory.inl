// Ресурсы принадлежат одному последовательному standalone probe.
constexpr UINT64 DenoiseRawStride = 64;
constexpr UINT64 DenoiseHistoryStride = 64;
constexpr UINT64 DenoiseResultStride = 80;

struct DenoiseSettings
{
    UINT enabled, sampling, mode, frames, width, height, seed, primary, timing, resetTest, compact;
    bool Active() const { return enabled != 0; }
};

UINT ReadDenoiseNumber(const wchar_t* name, UINT maximum)
{
    wchar_t digits[8]{};
    SetLastError(ERROR_SUCCESS);
    const DWORD length = GetEnvironmentVariableW(name,digits,std::size(digits));
    if (!length && GetLastError() == ERROR_ENVVAR_NOT_FOUND)
        return 0;
    if (!length || length >= std::size(digits))
        Fail("Invalid denoise option length");
    UINT result = 0;
    for (DWORD index = 0; index < length; ++index)
    {
        if (digits[index] < L'0' || digits[index] > L'9')
            Fail("Invalid denoise number");
        result = 10u * result + UINT(digits[index] - L'0');
    }
    if (result > maximum)
        Fail("Denoise option outside range");
    return result;
}

DenoiseSettings ReadDenoiseSettings()
{
    return {
        ReadViewOption(L"OGSR_DENOISE",1), ReadViewOption(L"OGSR_DENOISE_SAMPLING",2),
        ReadViewOption(L"OGSR_DENOISE_MODE",4), ReadDenoiseNumber(L"OGSR_DENOISE_FRAMES",96),
        ReadDenoiseNumber(L"OGSR_DENOISE_WIDTH",1600), ReadDenoiseNumber(L"OGSR_DENOISE_HEIGHT",900),
        ReadDenoiseNumber(L"OGSR_DENOISE_SEED",1024), ReadDenoiseNumber(L"OGSR_DENOISE_PRIMARY",12288),
        ReadViewOption(L"OGSR_DENOISE_TIMING",1), ReadViewOption(L"OGSR_DENOISE_RESET_TEST",1),
        ReadViewOption(L"OGSR_DENOISE_COMPACT",1)
    };
}

void PrepareDenoiseCases(std::vector<SharedCloudCase>& scenes, const DenoiseSettings& settings)
{
    wchar_t selection[96]{};
    const DWORD length = GetEnvironmentVariableW(L"OGSR_DENOISE_SCENE",selection,std::size(selection));
    if (length >= std::size(selection))
        Fail("Denoise fixture name exceeds capacity");
    if (length)
    {
        const std::wstring_view expected(selection,length);
        if (expected==L"two_state" || expected==L"three_state")
        {
            const auto fixture=std::find_if(scenes.begin(),scenes.end(),[](const auto& scene) {
                return scene.name=="legacy_interrupted";
            });
            if (fixture==scenes.end())
                Fail("Missing original transition fixture");
            auto shot=*fixture;
            shot.timeline=DiversityTransition();
            if (expected==L"two_state")
            {
                shot.name="two_state";
                shot.timeline->kind=clouds::WeatherTimelineKind::TwoState;
            }
            else
                shot.name="three_state";
            scenes={shot};
        }
        else
            std::erase_if(scenes,[&](const auto& scene) {
                return std::wstring(scene.name.begin(),scene.name.end()) != expected;
            });
    }
    if (scenes.empty() || !settings.frames || !settings.width || !settings.height ||
        settings.width * settings.height < 256u)
        Fail("Denoise requires a fixture, an extent and a frame count");
    if (settings.resetTest && (scenes.size() != 1 || settings.frames != 20 || settings.timing))
        Fail("Reset fixture requires one scene and 20 captured frames");

    auto fixtures = std::move(scenes);
    scenes.clear();
    for (auto shot : fixtures)
    {
        const auto base = shot.name;
        shot.width = settings.width;
        shot.height = settings.height;
        for (UINT index = 1; index <= settings.frames; ++index)
        {
            shot.name = base + "_d" + std::to_string(index);
            shot.denoiseStep = index;
            if (settings.resetTest)
            {
                if (index == 3) shot.groundYaw += 18.0;
                if (index == 5) shot.groundWindSeconds += 1.0;
                if (index == 7) { shot.width += 2; shot.resizeProbe = true; }
                if (index == 9) shot.weather = clouds::StaticWeatherMode::Overcast;
                if (index == 11) ++shot.epoch;
                if (index == 12) shot.denoiseFault = 1;
                if (index == 13) shot.denoiseFault = 2;
                if (index == 14) shot.denoiseFault = 3;
                if (index == 15) shot.denoiseMode = 0;
                if (index == 17) shot.denoiseMode = settings.mode;
                if (index == 18) shot.denoiseSampling = settings.sampling == 1 ? 2 : 1;
                if (index == 20) ++shot.epoch;
            }
            scenes.push_back(shot);
            shot.resizeProbe = false;
            shot.denoiseFault = 0;
        }
    }
}

struct DenoiseResolveOptions
{
    UINT width, height, mode, generation;
    UINT reset, panorama, fault, padding;
    Float4 lowBounds, highBounds;
};
static_assert(sizeof(DenoiseResolveOptions)==16*sizeof(UINT));

ComPtr<ID3D12RootSignature> DenoiseLayout(ID3D12Device* device)
{
    D3D12_ROOT_PARAMETER parameters[6]{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[0].Constants = {0,0,sizeof(DenoiseResolveOptions)/sizeof(UINT)};
    for (UINT i = 1; i <= 3; ++i)
    {
        parameters[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        parameters[i].Descriptor = {i-1,0};
    }
    for (UINT i = 4; i <= 5; ++i)
    {
        parameters[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        parameters[i].Descriptor = {i-4,0};
    }
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = std::size(parameters);
    desc.pParameters = parameters;
    ComPtr<ID3DBlob> serialized;
    ThrowIfFailed(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,
        &serialized,nullptr), "Serialize denoise root signature");
    ComPtr<ID3D12RootSignature> layout;
    ThrowIfFailed(device->CreateRootSignature(0,serialized->GetBufferPointer(),
        serialized->GetBufferSize(),IID_PPV_ARGS(&layout)), "Create denoise root signature");
    return layout;
}

struct DenoiseBuffer
{
    ComPtr<ID3D12Resource> resource;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;

    void SetState(ID3D12GraphicsCommandList* list, D3D12_RESOURCE_STATES next)
    {
        if (next != state)
        {
            TransitionResource(list,resource.Get(),state,next);
            state = next;
        }
    }
    D3D12_GPU_VIRTUAL_ADDRESS Address() const { return resource->GetGPUVirtualAddress(); }
};

class CloudHistory
{
public:
    explicit CloudHistory(ID3D12Device* device, DenoiseSettings settings) : device(device), settings(settings)
    {
        if (settings.timing && settings.resetTest)
            Fail("Reset evidence requires readback");
        layout = DenoiseLayout(device);
        temporal = Pipeline(device,layout.Get(),"CloudResolve.hlsl","ResolveTemporal",true,"-denoise");
        spatial = Pipeline(device,layout.Get(),"CloudResolve.hlsl","ResolveSpatial",true,"-denoise");
        compose = Pipeline(device,layout.Get(),"CloudResolve.hlsl","ComposeResolved",true,"-denoise");
        constexpr UINT rankBytes = 32u*32u*32u;
        ranks = Buffer(device,rankBytes,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
        std::ifstream file(ExecutableDirectory()/"stbn.bin",std::ios::binary);
        std::array<char,rankBytes> data{};
        if (!file.read(data.data(),data.size()) || file.peek()!=std::char_traits<char>::eof())
            Fail("Missing or wrong-sized STBN rank asset");
        void* mapped = nullptr;
        const D3D12_RANGE noRead{0,0};
        ThrowIfFailed(ranks->Map(0,&noRead,&mapped),"Map STBN mask");
        std::memcpy(mapped,data.data(),data.size());
        ranks->Unmap(0,nullptr);
    }

    template<class... InputFields>
    void Prepare(UINT newWidth, UINT newHeight, UINT step, UINT newFault, bool panorama,
        UINT frameMode, UINT frameSampling, Float4 frameLowBounds,
        const InputFields&... fields)
    {
        std::vector<char> next;
        const auto append = [&]<class T>(const T& field) {
            const auto* start = reinterpret_cast<const char*>(&field);
            next.insert(next.end(),start,start+sizeof(field));
        };
        append(frameMode);
        append(frameSampling);
        (append(fields),...);
        mode = frameMode;
        sampling = frameSampling;
        lowBounds = frameLowBounds;
        const bool resized = width != newWidth || height != newHeight;
        if (resized)
        {
            width = newWidth;
            height = newHeight;
            raw = Allocate(DenoiseRawStride);
            history[0] = Allocate(DenoiseHistoryStride);
            history[1] = Allocate(DenoiseHistoryStride);
            filtered = {};
            result = Allocate(DenoiseResultStride);
        }
        if (SpatialEnabled() && !filtered.resource)
            filtered = Allocate(DenoiseHistoryStride);
        reset = resized || step == 1 || key != next;
        if (reset)
        {
            key = std::move(next);
            ++generation;
            sequence = 0;
        }
        fault = newFault;
        projectionPanorama = panorama;
    }

    void BeginTrace(ID3D12GraphicsCommandList* list)
    {
        raw.SetState(list,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const UINT options[]{sampling,sequence,settings.seed,fault};
        list->SetComputeRoot32BitConstants(21,4,options,0);
        list->SetComputeRootUnorderedAccessView(18,raw.Address());
        list->SetComputeRootShaderResourceView(19,ranks->GetGPUVirtualAddress());
    }

    void Record(ID3D12GraphicsCommandList* list, ID3D12Resource* output, ID3D12QueryHeap* queries, UINT tick)
    {
        auto& before = history[published];
        auto& after = history[1-published];
        raw.SetState(list,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        before.SetState(list,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        after.SetState(list,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const DenoiseResolveOptions options{width,height,mode,generation,reset,projectionPanorama,fault,0,
            lowBounds,{6.4f,7.45f,48.0f,0.0f}};
        list->SetComputeRootSignature(layout.Get());
        list->SetComputeRoot32BitConstants(0,sizeof(options)/sizeof(UINT),&options,0);
        list->SetComputeRootShaderResourceView(1,raw.Address());
        list->SetComputeRootShaderResourceView(2,before.Address());
        list->SetComputeRootUnorderedAccessView(4,after.Address());
        Dispatch(list,queries,tick,temporal.Get());
        after.SetState(list,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

        TransitionResource(list,output,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->SetComputeRootShaderResourceView(3,output->GetGPUVirtualAddress());
        auto* estimate = &after;
        if (SpatialEnabled())
        {
            filtered.SetState(list,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            list->SetComputeRootShaderResourceView(2,after.Address());
            list->SetComputeRootUnorderedAccessView(4,filtered.Address());
            Dispatch(list,queries,tick+2,spatial.Get());
            filtered.SetState(list,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            estimate = &filtered;
        }
        else
        {
            list->EndQuery(queries,D3D12_QUERY_TYPE_TIMESTAMP,tick+2);
            list->EndQuery(queries,D3D12_QUERY_TYPE_TIMESTAMP,tick+3);
        }

        result.SetState(list,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        list->SetComputeRootShaderResourceView(2,estimate->Address());
        list->SetComputeRootShaderResourceView(3,output->GetGPUVirtualAddress());
        list->SetComputeRootUnorderedAccessView(5,result.Address());
        Dispatch(list,queries,tick+4,compose.Get());
        TransitionResource(list,output,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    }

    UINT64 RawBytes() const { return UINT64(width)*height*DenoiseRawStride; }
    UINT64 ResultBytes() const { return UINT64(width)*height*DenoiseResultStride; }

    void Copy(ID3D12GraphicsCommandList* list, ID3D12Resource* readback, UINT64 offset, bool copyRaw)
    {
        if (copyRaw)
        {
            raw.SetState(list,D3D12_RESOURCE_STATE_COPY_SOURCE);
            list->CopyBufferRegion(readback,offset,raw.resource.Get(),0,RawBytes());
            offset += RawBytes();
        }
        result.SetState(list,D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyBufferRegion(readback,offset,result.resource.Get(),0,ResultBytes());
    }

    void PublishCompleted()
    {
        published = 1-published;
        ++sequence;
    }

    void Invalidate() { key.clear(); }

    UINT Generation() const { return generation; }
    UINT Sequence() const { return sequence; }
    UINT Mode() const { return mode; }
    UINT Sampling() const { return sampling; }
    bool Reset() const { return reset; }

private:
    DenoiseBuffer Allocate(UINT64 stride) const
    {
        return {Buffer(device,UINT64(width)*height*stride,D3D12_HEAP_TYPE_DEFAULT,
            D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS)};
    }

    bool SpatialEnabled() const { return mode == 1u || mode == 4u; }

    void Dispatch(ID3D12GraphicsCommandList* list, ID3D12QueryHeap* queries, UINT tick,
        ID3D12PipelineState* state) const
    {
        list->EndQuery(queries,D3D12_QUERY_TYPE_TIMESTAMP,tick);
        list->SetPipelineState(state);
        list->Dispatch((width+7u)/8u,(height+7u)/8u,1);
        list->EndQuery(queries,D3D12_QUERY_TYPE_TIMESTAMP,tick+1);
    }

    ID3D12Device* device;
    DenoiseSettings settings;
    ComPtr<ID3D12RootSignature> layout;
    ComPtr<ID3D12PipelineState> temporal, spatial, compose;
    ComPtr<ID3D12Resource> ranks;
    DenoiseBuffer raw, history[2], filtered, result;
    std::vector<char> key;
    UINT width = 0, height = 0, generation = 0, sequence = 0, published = 0, fault = 0;
    UINT mode = 0, sampling = 0;
    Float4 lowBounds{};
    bool reset = true, projectionPanorama = false;
};
