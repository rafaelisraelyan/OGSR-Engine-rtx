from run import *
src=root/'src'
s=(src/'Compact.cpp').read_text(encoding='utf8')
def sub(a,b):
 global s
 assert s.count(a)==1,a
 s=s.replace(a,b)
sub('r.BindPoint<=11','r.BindPoint<=12')
sub('Res volume[8],timer;','''Res volume[10],timer;
    // Отдельная куча стенда. Слоты 16, 18, 19 принадлежат LUT и локальному уровню.
    ComPtr<ID3D12DescriptorHeap> descriptors;
    D3D12_CPU_DESCRIPTOR_HANDLE cpu(UINT i){
        auto h=descriptors->GetCPUDescriptorHandleForHeapStart();
        h.ptr+=SIZE_T(i)*d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        return h;
    }
    void transportTable(){
        constexpr UINT bytes=32*24*32*8;
        std::ifstream input(ExecutableDirectory()/"slab.lut",std::ios::binary|std::ios::ate);
        check(input.good()&&input.tellg()==bytes,"slab table");
        input.seekg(0);
        D3D12_RESOURCE_DESC a{};a.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        a.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;a.SampleDesc.Count=1;
        a.Width=bytes;a.Height=a.DepthOrArraySize=a.MipLevels=1;
        D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_UPLOAD;
        Res upload;
        ok(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&a,D3D12_RESOURCE_STATE_GENERIC_READ,
              nullptr,IID_PPV_ARGS(&upload)));
        char* memory=nullptr;D3D12_RANGE empty{};
        ok(upload->Map(0,&empty,(void**)&memory));
        input.read(memory,bytes);upload->Unmap(0,nullptr);check(input.good(),"LUT read");
        r.ExecuteImmediate([&](ID3D12GraphicsCommandList* l){
            D3D12_TEXTURE_COPY_LOCATION dst{},source{};
            dst.pResource=volume[8].Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            source.pResource=upload.Get();source.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            source.PlacedFootprint.Footprint={DXGI_FORMAT_R16G16B16A16_FLOAT,32,24,32,256};
            TransitionResource(l,dst.pResource,srv,D3D12_RESOURCE_STATE_COPY_DEST);
            l->CopyTextureRegion(&dst,0,0,0,&source,nullptr);
            TransitionResource(l,dst.pResource,D3D12_RESOURCE_STATE_COPY_DEST,srv);
        },"slab-upload");
        check(r.GpuIdleConfirmed()&&!r.DeviceRemoved()&&!r.DebugErrorCount(),"LUT fence");
    }''')
s=s.replace('r.SrvCpuHandle(','cpu(').replace('r.SrvHeap()','descriptors.Get()').replace('r.SrvGpuHandle(0)','descriptors->GetGPUDescriptorHandleForHeapStart()')
sub('ranges[9]','ranges[12]')
sub('11,0,15}};', '''11,0,15},
        {D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,8,0,16},{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,9,0,18},
        {D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,12,0,19}};
        D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,20,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};
        ok(d->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&descriptors)));''')
sub('DescriptorTable={9,ranges}', 'DescriptorTable={12,ranges}')
sub('D3D12_QUERY_HEAP_DESC desc{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,12,0};','''texture(8,32,24,32,DXGI_FORMAT_R16G16B16A16_FLOAT);
        transportTable();
        texture(9,192,72,192,DXGI_FORMAT_R16G16_FLOAT);
        D3D12_QUERY_HEAP_DESC desc{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,13,0};''')
sub('timer=buffer(96,true)','timer=buffer(104,true)')
sub('grid==6 && lit==6','grid==6')
sub('q10,q11\\n','q10,q11,q12,nested_ms\\n')
sub('<<times[11]<<"\\n"', '<<times[11]<<","<<times[12]<<","<<1000.*(times[12]-times[9])/frequency<<"\\n"')
sub('(times[3]-times[9])','(times[3]-times[12])')
sub('TIMESTAMP,0,12,timer','TIMESTAMP,0,13,timer')
sub('pso[12]', 'pso[13]')
sub('"Prefilter","Interior"', '"Prefilter","Interior","Nested"')
s=s.replace('i<12;i++','i<13;i++')
sub('timestamp(9);','''timestamp(9);
                        if(!clear&&!reuse&&(p.options&32)){
                            auto* fine=volume[9].Get();TransitionResource(l,fine,srv,uav);
                            pass(12,48,18,48);
                            TransitionResource(l,fine,uav,srv);
                        }
                        timestamp(12);''')
sub('j.filter<=2','j.filter<=3')
(src/'Branch.cpp').write_text(s,encoding='utf8')

