from pathlib import Path
src=Path('src')
base=Path('../V-DYNAMIC-WEATHER-MASTER/src')
s=(base/'Weather.cpp').read_text(encoding='utf-8')
def replace(a,b):
    global s
    assert a in s,a
    s=s.replace(a,b)
replace('"TraceDirect"}','"TraceDirect","Occupancy"}')
replace('pso[9]','pso[10]')
replace('volume[5]','volume[6]')
replace('id==4?9:5+id','id==5?11:id==4?9:5+id')
replace('r.SrvCpuHandle(id)','r.SrvCpuHandle(id==5?10:id)')
replace('Lab(Renderer& renderer):r(renderer),d(r.Device()){','U grid;\n    Lab(Renderer& renderer,U densityGrid):r(renderer),d(r.Device()),grid(densityGrid){')
replace('ranges[3]','ranges[5]')
replace('1,8,0,9}}','1,8,0,9},{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,5,0,10},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,9,0,11}}')
replace('DescriptorTable={3,ranges}', 'DescriptorTable={5,ranges}')
replace('r.BindPoint<=8','r.BindPoint<=9')
replace('i<9;i++','i<10;i++')
for i in [2,3]:replace(f'texture({i},192,48,192,',f'texture({i},32*grid,8*grid,UINT16(32*grid),')
replace('texture(4,192','texture(5,(32*grid+5)/6,(8*grid+5)/6,UINT16((32*grid+5)/6),DXGI_FORMAT_R32_FLOAT);\n        texture(4,192')
replace('TIMESTAMP,9,0','TIMESTAMP,10,0')
replace('timer=buffer(72,true)','timer=buffer(80,true)')
replace('j.flags<1024','j.scale==1')
replace('j.route<=11&&j.capture<=2','j.route<=18&&j.capture<=4')
replace('j.capture==2||','j.capture==2||j.capture==4||')
replace('noise_ms,prep_ms','noise_ms,prep_ms,occupancy_ms,q9')
replace('if((i==0&&fi==0)||(i!=0&&!clear))', '''bool reuse=(j.route==8&&fi!=0&&!(j.flags&1048576));
                    if((i==0&&fi==0)||(i!=0&&!clear&&!reuse))''')
replace('pass(i,48,12,48)','pass(i,8*grid,2*grid,8*grid)')
replace('if(i)timestamp(i+1);','''if(i==2){
                        timestamp(9);
                        if(!clear&&!reuse&&!(j.flags&2048)){
                            auto* b=volume[5].Get(); TransitionResource(l,b,srv,uav);
                            pass(9,(32*grid+5)/6,(8*grid+5)/6,(32*grid+5)/6);
                            TransitionResource(l,b,uav,srv);
                        }
                    }
                    if(i)timestamp(i+1);''')
replace('TIMESTAMP,0,9,timer','TIMESTAMP,0,10,timer')
replace('<<prep<<"\\n"', '<<prep<<","<<1000.*(times[3]-times[9])/frequency<<","<<times[9]<<"\\n"')
replace('Lab lab(r); Job j{};', '''U grid=argc>4?U(std::stoul(argv[4])):6;
            check(grid==6||grid==9||grid==12,"grid");
            Lab lab(r,grid); Job j{};''')
replace('double prep=elapsed(prepare);','''p.mix=float(grid);
            double prep=elapsed(prepare);''')
replace('return s;','''if(route==12)s.eyeZ=12000*k;
        if(route==13)s.eyeZ=12000*(1-k);
        if(route==14)s.fov=1.14f-.78f*k;
        if(route==15)s.seconds=36*k;
        if(route==16){s.eyeX=-5300;s.eyeZ=3600*k;s.yaw=-.08f;}
        if(route==17){s.eyeY=1600*k;s.eyeZ=1400*k;}
        if(route==18){s.eyeZ=6500*k;s.yaw+=.15f*k;}
        return s;''')
replace('if(capture){\n                    std::ofstream out', '''if(capture&&j.capture>=3){
                    std::ofstream dst(j.id+"-"+std::to_string(f)+".rgb",std::ios::binary);
                    std::string pixels(3ull*n,'\\0');
                    for(size_t k=0;k<n;k++)for(int c=0;c<3;c++){
                        const float v=std::max(0.f,a[k*4+c]);
                        const float x=std::clamp((v*(2.51f*v+.03f))/(v*(2.43f*v+.59f)+.14f),0.f,1.f);
                        const float y=x<.0031308f?12.92f*x:1.055f*std::pow(x,1/2.4f)-.055f;
                        pixels[k*3+c]=char(std::lround(255*y));
                    }
                    dst.write(pixels.data(),pixels.size());check(dst.good(),"RGB output");
                }else if(capture){
                    std::ofstream out''')
replace('auto resident=allocated;', '''auto resident=allocated;
        ComPtr<IDXGIFactory4> factory; ComPtr<IDXGIAdapter3> adapter;
        DXGI_QUERY_VIDEO_MEMORY_INFO info{};
        if(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))&&
           SUCCEEDED(factory->EnumAdapterByLuid(d->GetAdapterLuid(),IID_PPV_ARGS(&adapter)))&&
           SUCCEEDED(adapter->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info)))
            Log("local budget=%llu usage=%llu",info.Budget,info.CurrentUsage);''')
(src/'Weather.cpp').write_text(s,encoding='utf-8')
s=(base/'WeatherVisualAdapter.h').read_text(encoding='utf-8').replace('>23','>24')
s=s.replace('s.fov!=prev.fov','s.idA!=prev.idA||s.idB!=prev.idB||s.idC!=prev.idC||std::abs(s.inner-prev.inner)>.045f||std::abs(s.outer-prev.outer)>.045f||s.fov!=prev.fov')
(src/'WeatherVisualAdapter.h').write_text(s,encoding='utf-8')
p=Path('scripts/run.py')
s=p.read_text()
if 'grid=6' not in s:
    s=s.replace('limit=125','limit=125,grid=6').replace("'jobs.txt',mode]","'jobs.txt',mode,str(grid)]")
    p.write_text(s)
