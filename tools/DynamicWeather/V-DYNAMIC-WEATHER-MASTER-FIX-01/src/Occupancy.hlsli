Texture3D<float> Bounds:register(t5);
RWTexture3D<float> MaxOut:register(u9);
groupshared uint full;
// Блок 6³ плюс ореол по вокселю со всех сторон. Поле не расширяется за поддержку Mass.
[numthreads(8,8,8)]
void Occupancy(uint3 g:SV_GroupID,uint3 l:SV_GroupThreadID,uint idx:SV_GroupIndex){
    if(idx==0)full=0;
    GroupMemoryBarrierWithGroupSync();
    int3 p=clamp(int3(g*6+l)-1,0,int3(extent*Mix)-1);
    float2 v=Mass.Load(int4(p,0));
    if(any(v>0))InterlockedMax(full,asuint(v.x+v.y*1.12));
    GroupMemoryBarrierWithGroupSync();
    if(idx==0)MaxOut[g]=asfloat(full);
}