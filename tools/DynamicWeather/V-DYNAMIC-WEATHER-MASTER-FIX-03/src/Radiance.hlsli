struct CloudLight{float3 sun;float3 dome;float2 angular;};
CloudLight prepareCloud(float mu){
    CloudLight c;
    c.sun=solarUnit*lightColor();
    c.dome=.5*(skyL(float3(.8,.6,0))+skyL(float3(-.8,.6,0)));
    c.angular=float2(.98*(.83*phase(mu,.76)+.17*phase(mu,-.27)),mu);
    return c;
}
// v.z — столб к Солнцу. Видимость неба и оптический путь вниз независимы.
// Изолированный тест slab не включает атмосферную и небесную подсветку.
float3 source03(float4 v,CloudLight co,float down,float viewY,float farW){
    float tau=max(0,v.z),up=saturate(v.w),mult=saturate(Lighting);
    float direct=exp(-tau)*co.angular.x;
    float higher=slabMSBlend(tau,down,lightDir().y,viewY,co.angular.y,farW);
    float3 dome=co.dome*(.43*up+.22*sqrt(up)*mult);
    return co.sun*(direct+mult*higher)+dome;
}

