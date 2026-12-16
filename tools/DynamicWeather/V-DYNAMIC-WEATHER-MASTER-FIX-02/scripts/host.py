from pathlib import Path
src=Path('src')
def write(name,s): (src/name).write_text(s,encoding='utf8')
h=(src/'R18.h').read_text(encoding='utf8')
h=h.replace('float inner,y,py,lighting;', 'float inner,y,py,lighting;\n    U filter,shape,options,band;').replace('==128','==144').replace('steps>1536','steps>6144')
write('WeatherVisualAdapter.h',h)
s=(src/'R18.cpp').read_text(encoding='utf8')
def rep(a,b):
 global s
 assert s.count(a)==1,a
 s=s.replace(a,b)
rep('"Occupancy"}','"Occupancy","Prefilter","Interior"}')
rep('r.BindPoint<=9','r.BindPoint<=11')
rep('float sun,wind,dt,pitch,yaw,fov,exposure,lighting;', 'float sun,wind,dt,pitch,yaw,fov,exposure,lighting;\n    U filter,shape,options,band;')
rep('pso[10]','pso[12]')
rep('i<10;i++','i<12;i++')
rep('volume[6]','volume[8]')
rep('id==5?10:id','id>=5?2*id:id')
rep('id==5?11:id==4','id>=5?2*id+1:id==4')
rep('U grid;', 'U grid,lit;')
rep('U densityGrid):r(renderer),d(r.Device()),grid(densityGrid)','U densityGrid,U lightGrid):r(renderer),d(r.Device()),grid(densityGrid),lit(lightGrid)')
rep('ranges[5]', 'ranges[9]')
rep('1,9,0,11}};', '1,9,0,11},{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,6,0,12},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,10,0,13},{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,7,0,14},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,11,0,15}};')
rep('{0,0,32}', '{0,0,36}')
rep('{5,ranges}', '{9,ranges}')
rep('0,32,&p,0','0,36,&p,0')
rep('texture(2,32*grid,8*grid,UINT16(32*grid),DXGI_FORMAT_R16G16_FLOAT);','texture(2,32*grid,8*grid,UINT16(32*grid),DXGI_FORMAT_R16G16B16A16_FLOAT);')
rep('texture(3,32*grid,8*grid,UINT16(32*grid)', 'texture(3,32*lit,8*lit,UINT16(32*lit)')
rep('D3D12_QUERY_HEAP_DESC desc{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,10,0};','''texture(6,96,24,96,DXGI_FORMAT_R16G16B16A16_FLOAT);
        texture(7,192,72,192,DXGI_FORMAT_R16G16B16A16_FLOAT);
        D3D12_QUERY_HEAP_DESC desc{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,12,0};''')
rep('timer=buffer(80,true)','timer=buffer(96,true)')
rep('0,10,timer.Get()', '0,12,timer.Get()')
rep('j.frames<=2048&&j.warm<=256','j.frames<=24&&!j.warm&&j.capture')
rep('j.flags>>21)<=16','j.flags>>21)<=24')
rep('p.mix=float(grid);','''p.mix=float(grid);
            p.filter=j.filter;p.shape=j.shape;p.options=j.options;p.band=j.band;
            check(j.filter<=2&&j.shape<16&&j.band<=3,"experiment");
            if(j.options&1024 && f==3)p.flags|=128; // проверяем смену поколения
            check(j.steps<=1536||w*h<=160*90,"reference limit");''')
rep('occupancy_ms,q9','occupancy_ms,q9,prefilter_ms,interior_ms,q10,q11')
rep('<<times[9]<<"\\n"', '<<times[9]<<","<<1000.*(times[10]-times[4])/frequency<<","<<1000.*(times[11]-times[10])/frequency<<","<<times[10]<<","<<times[11]<<"\\n"')
rep('else pass(i,8*grid,2*grid,8*grid);','else if(i==2)pass(i,8*grid,2*grid,8*grid);else pass(i,8*lit,2*lit,8*lit);')
rep('bool reuse=(j.route==8&&fi!=0&&!(j.flags&1048576));','''// Внутри задания seed, внешние параметры и вариант неизменны. Время,
                    // веса фронта, источник и камера сверяются с предыдущим кадром.
                    const Snapshot cur=j.at(f), prev=j.at(f?f-1:0);
                    const bool fixed=f && cur.seconds==prev.seconds && cur.inner==prev.inner && cur.outer==prev.outer &&
                        cur.idA==prev.idA && cur.idB==prev.idB && cur.idC==prev.idC && !(p.flags&1048576) &&
                        !((j.options&1024)&&f==3);
                    const bool reuse=fixed && (i!=3 || (cur.sunElevation==prev.sunElevation &&
                        cur.eyeX==prev.eyeX && cur.eyeY==prev.eyeY && cur.eyeZ==prev.eyeZ && cur.fov==prev.fov));''')
rep('if(i)timestamp(i+1);','''if(i)timestamp(i+1);
                    if(i==3){
                        for(U v=6;v<8;v++){
                            if(!clear && !fixed && (p.options&(1u<<(v-6)))){
                                auto* cache=volume[v].Get();TransitionResource(l,cache,srv,uav);
                                if(v==6)pass(10,24,6,24);else pass(11,48,18,48);
                                TransitionResource(l,cache,uav,srv);
                            }
                            timestamp(v+4);
                        }
                    }''')
rep('Lab lab(r,grid);','''U lit=argc>5?U(std::stoul(argv[5])):grid;
            check(lit==6||lit==9||lit==12,"lit");
            Lab lab(r,grid,lit);''')
rep('j.exposure>>j.lighting)','j.exposure>>j.lighting>>j.filter>>j.shape>>j.options>>j.band)')
rep('if(mode=="pix")std::this_thread::sleep_for(seconds(2));','check(mode=="normal"||mode=="debug"||mode=="gbv","thermal hold");')
write('Weather.cpp',s)

