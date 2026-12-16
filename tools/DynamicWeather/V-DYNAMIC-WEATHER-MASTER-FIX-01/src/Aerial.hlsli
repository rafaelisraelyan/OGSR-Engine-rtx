// Эксперимент AP-3. Подключать после Air2.hlsli.
// L — взвешенная радианс облаков и осадков, T — остаток серого пропускания.
// Участок до облаков из одного среднего расстояния не заменяет точную квадратуру.
float3 applyAerial(float3 L,float T,float3 d,float distanceKm,float directWeight){
#if OLD_SKY
    return L;
#else
    
    float t=max(0,distanceKm),h=max(Y,0);
    float dz=max(-h,t*(d.y+t*(1-d.y*d.y)/(3*planetKm)));
    float2 a=dz/heightsKm;
    float2 meanRho=(1-exp(-a))/max(.0001,abs(a))*sign(a);
    meanRho=lerp(1-.5*a,meanRho,step(.001,abs(a)))*exp(-h/heightsKm);
    float3 tauR=t*betaR_km*meanRho.x;
    float tauM=t*betaM_km*meanRho.y;
    float3 tau=tauR+tauM;
    float3 tr=exp(-tau);
    float3 factor=lerp(1-.5*tau,(1-tr)/max(.0001,tau),step(.001,tau));
    // Эффективные высоты двух разных профилей. Для заката высота особенно важна.
    float3 ld=lightDir();
    float mu=clamp(dot(ld,d),-1,1);
    float gain=Sun<-.086?lunarGain():1;
    float3 r=incoming(max(0,h+.43*dz),ld.y)*gain;
    float3 m=incoming(max(0,h+min(.42*dz,1.15)),ld.y)*gain;
    float3 rayIn=tauR*r;
    float3 mieIn=.9*tauM*m;
    float3 primary=rayIn*(.75*(1+mu*mu))+mieIn*phase(mu,.8);
    float3 f=.5*(1-exp(-1.75*(betaR_km*meanRho.x*8+.9*betaM_km*meanRho.y*1.2)));
    float3 diffuse=(rayIn+mieIn)*f/(1-f);
    float3 front=solarUnit*factor*(saturate(directWeight)*primary+diffuse);
    return tr*L+(1-T)*front;
#endif
}
