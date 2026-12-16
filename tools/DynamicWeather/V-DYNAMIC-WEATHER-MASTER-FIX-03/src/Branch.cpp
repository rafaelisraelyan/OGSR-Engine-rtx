#include "Renderer.h"
#include "Window.h"
#include "WeatherVisualAdapter.h"
#include <d3dcompiler.h>
#include <d3d12shader.h>
#include <array>
#include <iostream>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <thread>
#include <stdexcept>
using namespace weather;
using namespace std::chrono;
namespace fs=std::filesystem;
using Clock=steady_clock;
double elapsed(Clock::time_point t){return duration<double,std::milli>(Clock::now()-t).count();}
const char* names[]={"Noise","Weather","Density","Light","Trace","Resolve","Composite","Atmosphere","TraceDirect","Occupancy","Prefilter","Interior","Nested"};
void check(bool v,const char* why){if(!v)throw std::runtime_error(why);}
void ok(HRESULT h){ThrowIfFailed(h,"Weather DX12");}
void bake(const fs::path& path) {
    for(auto name:names){
        ComPtr<ID3DBlob> code,msg;
        HRESULT hr=D3DCompileFromFile(path.c_str(),nullptr,D3D_COMPILE_STANDARD_FILE_INCLUDE,name,"cs_5_1",
          D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_ENABLE_STRICTNESS,0,&code,&msg);
        if(msg)std::cerr<<(const char*)msg->GetBufferPointer();
        ok(hr);
        ComPtr<ID3D12ShaderReflection> reflection;
        ok(D3DReflect(code->GetBufferPointer(),code->GetBufferSize(),IID_PPV_ARGS(&reflection)));
        D3D12_SHADER_DESC d{};ok(reflection->GetDesc(&d));
        D3D12_SHADER_BUFFER_DESC cb{};ok(reflection->GetConstantBufferByName("Frame")->GetDesc(&cb));
        check(cb.Size==sizeof(Params),"ABI");
        UINT x,y,z;reflection->GetThreadGroupSize(&x,&y,&z);
        std::cout<<name<<" ABI="<<cb.Size<<" instructions="<<d.InstructionCount<<" temp="<<d.TempRegisterCount
                 <<" threads="<<x<<","<<y<<","<<z<<" resources=";
        for(UINT i=0;i<d.BoundResources;i++){
            D3D12_SHADER_INPUT_BIND_DESC r{};ok(reflection->GetResourceBindingDesc(i,&r));
            check(!r.Space&&r.BindCount==1&&r.BindPoint<=12,"binding");std::cout<<r.Name<<":"<<r.BindPoint<<" ";
        }
        std::cout<<"\n";
        ok(D3DWriteBlobToFile(code.Get(),fs::path(std::string(name)+".dxbc").c_str(),FALSE));
    }
}
struct Job {
    std::string id;
    U w,h,frames,warm,scene,scale,steps,flags,seed,route,capture;
    float sun,wind,dt,pitch,yaw,fov,exposure,lighting;
    U filter,shape,options,band;
    Snapshot at(U frame) const {
        float t=dt*frame,k=float(frame)/std::max(1u,frames-1);
        Snapshot s{scene,scene,scene,seed,0,0,t,wind,sun,0,0,yaw,fov,65,pitch,1};
        if(route==1){s.eyeX=400*k;s.eyeZ=350*k;s.yaw+=.34f*k;s.eyeY+=180*k;}
        if(route==2){if(frame>=4)s.yaw+=.85f;}
        if(route==3){s.idA=3;s.idB=16;s.idC=1;s.inner=std::min(1.f,k*1.6f);s.outer=std::max(0.f,(k-.625f)/.375f);}
        if(route==4){s.sunElevation=38.f-55.f*k;s.eyeX=300*k;}
        if(route==5){s.idA=0;s.idB=1;s.idC=3;s.inner=std::min(1.f,k*2);s.outer=std::max(0.f,k*2-1);}
        if(route==6){s.idA=3;s.idB=16;s.idC=1;s.inner=.42f;s.outer=0;}
        if(route==7){s.idA=3;s.idB=16;s.idC=16;s.inner=.42f;s.outer=0;}
        if(route==8)s.seconds=0;
        if(route==9){s.eyeX=-5400;s.eyeZ=10500;s.yaw=.65f;}
        if(route==10){s.idA=3;s.idB=16;s.idC=1;s.inner=.42f;s.outer=frame<2?0.f:.3f*k;}
        if(route==11){s.seconds=frame*.25f;s.eyeX=140*k;}
        if(route==12)s.eyeZ=12000*k;
        if(route==13)s.eyeZ=12000*(1-k);
        if(route==14)s.fov=1.14f-.78f*k;
        if(route==15)s.seconds=36*k;
        if(route==16){s.eyeX=-5300;s.eyeZ=3600*k;s.yaw=-.08f;}
        if(route==17){s.eyeY=1600*k;s.eyeZ=1400*k;}
        if(route==18){s.eyeZ=6500*k;s.yaw+=.15f*k;}
        return s;
    }
};
using Res=ComPtr<ID3D12Resource>;
constexpr auto srv=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,uav=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
struct Lab {
    Renderer& r; ID3D12Device* d;
    ComPtr<ID3D12RootSignature> sig;
    ComPtr<ID3D12PipelineState> pso[13];
    ComPtr<ID3D12QueryHeap> q;
    Res volume[10],timer;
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
    }
    UINT64 frequency=0,allocated=0,baseBytes=0;
    Res make(D3D12_RESOURCE_DESC desc,bool read=false,bool tex=false){
        D3D12_HEAP_PROPERTIES heap{};heap.Type=read?D3D12_HEAP_TYPE_READBACK:D3D12_HEAP_TYPE_DEFAULT;
        desc.MipLevels=1;desc.SampleDesc.Count=1;
        if(!read)desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        Res out;
        ok(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,read?D3D12_RESOURCE_STATE_COPY_DEST:(tex?srv:D3D12_RESOURCE_STATE_COMMON),nullptr,IID_PPV_ARGS(&out)));
        allocated+=d->GetResourceAllocationInfo(0,1,&desc).SizeInBytes;
        return out;
    }
    Res buffer(UINT64 size,bool read=false){
        D3D12_RESOURCE_DESC v{};v.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;v.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        v.Width=size;v.Height=v.DepthOrArraySize=1;return make(v,read);
    }
    void texture(UINT id,UINT x,UINT y,UINT16 z,DXGI_FORMAT format){
        D3D12_RESOURCE_DESC v{};v.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE3D;v.Width=x;v.Height=y;v.DepthOrArraySize=z;v.Format=format;
        volume[id]=make(v,false,true);
        d->CreateShaderResourceView(volume[id].Get(),nullptr,cpu(id>=5?2*id:id));
        d->CreateUnorderedAccessView(volume[id].Get(),nullptr,nullptr,cpu(id>=5?2*id+1:id==4?9:5+id));
    }
    U grid,lit;
    Lab(Renderer& renderer,U densityGrid,U lightGrid):r(renderer),d(r.Device()),grid(densityGrid),lit(lightGrid){
        auto start=Clock::now();
        D3D12_DESCRIPTOR_RANGE ranges[12]={{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,5,0,0,0},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,4,0,0,5},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,8,0,9},{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,5,0,10},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,9,0,11},{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,6,0,12},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,10,0,13},{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,7,0,14},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,11,0,15},
        {D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,8,0,16},{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,9,0,18},
        {D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,12,0,19}};
        D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,20,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};
        ok(d->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&descriptors)));
        D3D12_ROOT_PARAMETER rp[6]{};
        rp[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;rp[0].Constants={0,0,36};
        rp[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;rp[1].DescriptorTable={12,ranges};
        for(U i=0;i<4;i++){rp[i+2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;rp[i+2].Descriptor={4+i,0};}
        D3D12_STATIC_SAMPLER_DESC ss[2]{};
        for(U i=0;i<2;i++){
            auto& s=ss[i];s.ShaderRegister=i;s.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            s.AddressU=s.AddressV=s.AddressW=i?D3D12_TEXTURE_ADDRESS_MODE_CLAMP:D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            s.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;s.MaxAnisotropy=1;
        }
        D3D12_ROOT_SIGNATURE_DESC rd{6,rp,2,ss,D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> blob,err;
        ok(D3D12SerializeRootSignature(&rd,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&err));
        ok(d->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&sig)));
        for(int i=0;i<13;i++){
            auto path=ExecutableDirectory()/(std::string(names[i])+".dxbc");
            ComPtr<ID3DBlob> data;ok(D3DReadFileToBlob(path.c_str(),&data));
            D3D12_COMPUTE_PIPELINE_STATE_DESC v{};v.pRootSignature=sig.Get();v.CS={data->GetBufferPointer(),data->GetBufferSize()};
            Log("PSO start %s",names[i]);ok(d->CreateComputePipelineState(&v,IID_PPV_ARGS(&pso[i])));
        }
        Log("PSO total_ms=%.4f",elapsed(start));start=Clock::now();
        texture(0,64,64,64,DXGI_FORMAT_R8G8B8A8_UNORM);
        texture(1,192,1,192,DXGI_FORMAT_R16G16B16A16_FLOAT);
        texture(2,32*grid,8*grid,UINT16(32*grid),DXGI_FORMAT_R16G16_FLOAT);
        texture(3,32*lit,8*lit,UINT16(32*lit),DXGI_FORMAT_R16G16B16A16_FLOAT);
        texture(5,(32*grid+5)/6,(8*grid+5)/6,UINT16((32*grid+5)/6),DXGI_FORMAT_R32_FLOAT);
        texture(4,192,96,1,DXGI_FORMAT_R16G16B16A16_FLOAT);
        texture(6,96,24,96,DXGI_FORMAT_R16G16_FLOAT);
        texture(7,192,20,192,DXGI_FORMAT_R16_FLOAT);
        texture(8,32,24,32,DXGI_FORMAT_R16G16B16A16_FLOAT);
        transportTable();
        texture(9,192,72,192,DXGI_FORMAT_R16G16_FLOAT);
        D3D12_QUERY_HEAP_DESC desc{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,13,0};
        ok(d->CreateQueryHeap(&desc,IID_PPV_ARGS(&q)));ok(r.Queue()->GetTimestampFrequency(&frequency));timer=buffer(104,true);
        baseBytes=allocated;Log("base_alloc_ms=%.4f base_bytes=%llu frequency=%llu",elapsed(start),baseBytes,frequency);
    }
    void execute(const Job& j){
        check(j.scale==1&&j.dt>=0&&j.dt<20&&std::isfinite(j.dt),"flags or time");
        check(j.frames>=1&&j.frames<=24&&!j.warm&&j.capture&&j.route<=18&&j.capture<=4,"job");
        Params first=WeatherVisualAdapter::Pack(j.at(0),j.at(0),j.w,j.h,0,j.scale,j.steps,j.flags,j.exposure,j.lighting);
        UINT n=j.w*j.h,w=(j.w+j.scale-1)/j.scale,h=(j.h+j.scale-1)/j.scale;
        auto start=Clock::now();allocated=baseBytes;
        const bool empty=!first.a&&!first.b&&!first.c;
        const bool direct=j.scale==1&&(j.flags&512);
        check((j.flags>>21)<=24&&(!empty||!(j.flags>>21)),"debug input");
        check(!((j.flags&2048)&&(j.flags>>21)==6),"occupancy debug needs bounds");
        check(!(j.flags&65536)||!direct,"spatial needs raw");
        check(j.steps<=768||(j.flags&16),"reference steps");
        check(!(j.flags&64)||!empty,"slab input");
        // Специализация полноразмерного кадра без накопления. Вход истории не читается.
        check(direct && !(j.flags&1) && !(j.flags>>21) && !(j.options&8) && grid==6,"raw only");
        Res raw=buffer(32),history[]={buffer(32ull*n),buffer(32)},result=buffer(16ull*n);
        auto resident=allocated;
        ComPtr<IDXGIFactory4> factory; ComPtr<IDXGIAdapter3> adapter;
        DXGI_QUERY_VIDEO_MEMORY_INFO info{};
        if(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))&&
           SUCCEEDED(factory->EnumAdapterByLuid(d->GetAdapterLuid(),IID_PPV_ARGS(&adapter)))&&
           SUCCEEDED(adapter->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info)))
            Log("local budget=%llu usage=%llu",info.Budget,info.CurrentUsage);
        Res copy=buffer(j.capture?48ull*n:16,true);
        Log("job=%s allocation_ms=%.4f committed=%llu incl_read=%llu",j.id.c_str(),elapsed(start),resident,allocated);
        std::ofstream csv(j.id+".csv"),packed(j.id+".params",std::ios::binary);
        csv<<"frame,warm,sky,field,density,light,trace,resolve,compose,total,record,wall,fence,frequency,q0,q1,q2,q3,q4,q5,q6,q7,bytes,utc_ms,wait_ms,noise_ms,prep_ms,occupancy_ms,q9,prefilter_ms,interior_ms,q10,q11,q12,nested_ms\n";
        csv<<std::setprecision(10);
        for(U fi=0;fi<j.frames+j.warm;fi++){
            auto prepare=Clock::now();bool warm=fi<j.warm;U f=warm?fi:fi-j.warm;
            Params p=WeatherVisualAdapter::Pack(j.at(f),j.at(f?f-1:0),j.w,j.h,f,j.scale,j.steps,j.flags,j.exposure,j.lighting);
            p.mix=float(grid);
            p.filter=j.filter;p.shape=j.shape;p.options=j.options;p.band=j.band;
            check(j.filter<=3&&j.shape<16&&j.band<=3,"experiment");
            if(j.options&1024 && f==3)p.flags|=128; // проверяем смену поколения
            check(j.steps<=1536||w*h<=160*90,"reference limit");
            double prep=elapsed(prepare);
            packed.write((const char*)&p,sizeof(p));
            const bool clear=!p.a&&!p.b&&!p.c;
            Res& target=history[0];double record=0;bool capture=!warm&&j.capture&&(j.capture==2||j.capture==4||f+1==j.frames);
            auto before=Clock::now();Renderer::ImmediateTrace trace;
            r.ExecuteImmediate([&](ID3D12GraphicsCommandList* l){
                auto t=Clock::now();
                l->SetComputeRootSignature(sig.Get());ID3D12DescriptorHeap* heaps[]={descriptors.Get()};l->SetDescriptorHeaps(1,heaps);
                l->SetComputeRoot32BitConstants(0,36,&p,0);l->SetComputeRootDescriptorTable(1,descriptors->GetGPUDescriptorHandleForHeapStart());
                l->SetComputeRootUnorderedAccessView(2,raw->GetGPUVirtualAddress());
                l->SetComputeRootUnorderedAccessView(3,history[1]->GetGPUVirtualAddress());
                l->SetComputeRootUnorderedAccessView(4,target->GetGPUVirtualAddress());
                l->SetComputeRootUnorderedAccessView(5,result->GetGPUVirtualAddress());
                auto timestamp=[&](UINT i){l->EndQuery(q.Get(),D3D12_QUERY_TYPE_TIMESTAMP,i);};
                auto pass=[&](U i,UINT dx,UINT dy,UINT dz){
                    l->SetPipelineState(pso[i].Get());
                    l->Dispatch(dx,dy,dz);
                };
                timestamp(8);
                for(U i=0;i<4;i++){
                    if(i==1){
                        timestamp(0);
                        TransitionResource(l,volume[4].Get(),srv,uav);
                        pass(7,24,12,1);
                        TransitionResource(l,volume[4].Get(),uav,srv);
                        timestamp(1);
                    }
                    // Внутри задания seed, внешние параметры и вариант неизменны. Время,
                    // веса фронта, источник и камера сверяются с предыдущим кадром.
                    const Snapshot cur=j.at(f), prev=j.at(f?f-1:0);
                    const bool fixed=f && cur.seconds==prev.seconds && cur.inner==prev.inner && cur.outer==prev.outer &&
                        cur.idA==prev.idA && cur.idB==prev.idB && cur.idC==prev.idC && !(p.flags&1048576) &&
                        !((j.options&1024)&&f==3);
                    const bool reuse=fixed && (i!=3 || (cur.sunElevation==prev.sunElevation &&
                        cur.eyeX==prev.eyeX && cur.eyeY==prev.eyeY && cur.eyeZ==prev.eyeZ && cur.fov==prev.fov));
                    if((i==0&&fi==0)||(i!=0&&!clear&&!reuse)){
                        auto* a=volume[i].Get();TransitionResource(l,a,srv,uav);
                        if(!i)pass(i,16,16,16);else if(i==1)pass(i,24,1,24);else if(i==2)pass(i,8*grid,2*grid,8*grid);else pass(i,8*lit,2*lit,8*lit);
                        TransitionResource(l,a,uav,srv);
                    }
                    if(i==2){
                        timestamp(9);
                        if(!clear&&!reuse&&(p.options&32)){
                            auto* fine=volume[9].Get();TransitionResource(l,fine,srv,uav);
                            pass(12,48,18,48);
                            TransitionResource(l,fine,uav,srv);
                        }
                        timestamp(12);
                        if(!clear&&!reuse&&!(j.flags&2048)){
                            auto* b=volume[5].Get(); TransitionResource(l,b,srv,uav);
                            pass(9,(32*grid+5)/6,(8*grid+5)/6,(32*grid+5)/6);
                            TransitionResource(l,b,uav,srv);
                        }
                    }
                    if(i)timestamp(i+1);
                    if(i==3){
                        for(U v=6;v<8;v++){
                            if(!clear && !fixed && (p.options&(1u<<(v-6)))){
                                auto* cache=volume[v].Get();TransitionResource(l,cache,srv,uav);
                                if(v==6)pass(10,24,6,24);else pass(11,48,5,48);
                                TransitionResource(l,cache,uav,srv);
                            }
                            timestamp(v+4);
                        }
                    }
                }
                if(!clear){pass(direct?8:4,(w+7)/8,(h+7)/8,1);InsertUavBarrier(l,direct?target.Get():raw.Get());}
                timestamp(5);
                if(!clear&&!direct){pass(5,(j.w+7)/8,(j.h+7)/8,1);InsertUavBarrier(l,target.Get());}
                timestamp(6);
                pass(6,(j.w+7)/8,(j.h+7)/8,1);InsertUavBarrier(l,result.Get());
                timestamp(7);l->ResolveQueryData(q.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0,13,timer.Get(),0);
                auto read=[&](Res& a,UINT64 off,UINT64 bytes){
                    TransitionResource(l,a.Get(),uav,D3D12_RESOURCE_STATE_COPY_SOURCE);
                    l->CopyBufferRegion(copy.Get(),off,a.Get(),0,bytes);
                    TransitionResource(l,a.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,uav);
                };
                if(capture){read(result,0,16ull*n);read(target,16ull*n,32ull*n);}
                else if(fi+1==j.frames+j.warm)read(result,0,16);
                record=elapsed(t);
            },"weather",&trace);
            double wall=elapsed(before);
            check(r.GpuIdleConfirmed()&&!r.DeviceRemoved()&&!r.DebugErrorCount(),"GPU completion");
            UINT64* times=nullptr;ok(timer->Map(0,nullptr,(void**)&times));D3D12_RANGE noWrite{};
            csv<<f<<","<<warm;
            for(int i=1;i<=7;i++){check(times[i]>=times[i-1],"timestamp");csv<<","<<1000.*(times[i]-times[i-1])/frequency;}
            csv<<","<<1000.*(times[7]-times[0])/frequency<<","<<record<<","<<wall<<","<<r.LastSubmittedFenceValue()<<","<<frequency;
            for(int i=0;i<8;i++)csv<<","<<times[i];
            csv<<","<<resident<<","<<duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count()<<","<<duration<double,std::milli>(trace.times[Renderer::ImmediateTrace::Fence]-trace.times[Renderer::ImmediateTrace::Wait]).count()<<","<<1000.*(times[0]-times[8])/frequency<<","<<prep<<","<<1000.*(times[3]-times[12])/frequency<<","<<times[9]<<","<<1000.*(times[10]-times[4])/frequency<<","<<1000.*(times[11]-times[10])/frequency<<","<<times[10]<<","<<times[11]<<","<<times[12]<<","<<1000.*(times[12]-times[9])/frequency<<"\n";timer->Unmap(0,&noWrite);
            if(capture||fi+1==j.frames+j.warm){
                float* a=nullptr;ok(copy->Map(0,nullptr,(void**)&a));
                for(size_t i=0;i<(capture?12ull*n:4);i++)check(std::isfinite(a[i]),"readback invalid");
                if(capture&&j.capture>=3){
                    std::ofstream dst(j.id+"-"+std::to_string(f)+".rgb",std::ios::binary);
                    std::string pixels(3ull*n,'\0');
                    for(size_t k=0;k<n;k++)for(int c=0;c<3;c++){
                        const float v=std::max(0.f,a[k*4+c]);
                        const float x=std::clamp((v*(2.51f*v+.03f))/(v*(2.43f*v+.59f)+.14f),0.f,1.f);
                        const float y=x<.0031308f?12.92f*x:1.055f*std::pow(x,1/2.4f)-.055f;
                        pixels[k*3+c]=char(std::lround(255*y));
                    }
                    dst.write(pixels.data(),pixels.size());check(dst.good(),"RGB output");
                }else if(capture){
                    std::ofstream out(j.id+"-"+std::to_string(f)+".bin",std::ios::binary);
                    out.write((char*)a,48ull*n);check(out.good(),"output");
                }
                if(fi+1==j.frames+j.warm)Log("dispatch readback %s first=%.8g fence=%llu",j.id.c_str(),a[0],r.LastSubmittedFenceValue());
                copy->Unmap(0,&noWrite);
            }
        }
        check(csv.good()&&packed.good(),"receipt");
    }
};
int main(int argc,char** argv){
    try{
        check(argc>=3,"Weather bake source | Weather run jobfile [debug|gbv|pix]");
        if(std::string(argv[1])=="bake"){bake(argv[2]);return 0;}
        check(std::string(argv[1])=="run","mode");
        std::ifstream in(argv[2]);check(in.good(),"jobs");
        std::string mode=argc>3?argv[3]:"normal";
        Renderer::Options opts{};
        opts.debugLayer=mode=="debug"||mode=="gbv";opts.gpuValidation=mode=="gbv";
        Window window;check(window.Create(L"OGSR Weather",320,200,{}),"window");
        Renderer r;r.Initialize(window.Handle(),opts);
        check(!r.UsingWarp()&&r.AdapterName().find(L"RTX")!=std::wstring::npos,"hardware required");
        check(!opts.debugLayer||(r.DebugLayerEnabled()&&r.InfoQueueAvailable()),"debug");
        check(!opts.gpuValidation||r.GpuValidationEnabled(),"GBV");
        check(mode=="normal"||mode=="debug"||mode=="gbv","thermal hold");
        {
            U grid=argc>4?U(std::stoul(argv[4])):6;
            check(grid==6||grid==9||grid==12,"grid");
            U lit=argc>5?U(std::stoul(argv[5])):grid;
            check(lit==6||lit==9||lit==12,"lit");
            Lab lab(r,grid,lit); Job j{};int count=0;
            while(in>>j.id){
                check(j.id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")==std::string::npos&&!fs::exists(j.id+".csv"),"id");
                check(bool(in>>j.w>>j.h>>j.frames>>j.warm>>j.scene>>j.scale>>j.steps>>j.flags>>j.seed>>j.route>>j.capture>>
                      j.sun>>j.wind>>j.dt>>j.pitch>>j.yaw>>j.fov>>j.exposure>>j.lighting>>j.filter>>j.shape>>j.options>>j.band),"parse");
                if(count++)r.Resize(320+(count&1)*32,200+(count&1)*16);
                lab.execute(j);
            }
            check(count&&in.eof(),"empty");
        }
        r.PollDebugMessages("weather completed");r.Shutdown();
        std::cout<<"shutdown debug="<<opts.debugLayer<<" gbv="<<opts.gpuValidation<<" errors="<<r.DebugErrorCount()
                 <<" warnings="<<r.DebugWarningCount()<<" liveNonDevice="<<r.LiveNonDeviceObjectCount()<<"\n";
        return r.DebugErrorCount()||r.LiveNonDeviceObjectCount()?2:0;
    } catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
