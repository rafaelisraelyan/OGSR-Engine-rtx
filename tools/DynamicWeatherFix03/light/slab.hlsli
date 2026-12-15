// Только источник повторного рассеяния в единицах E/(4π).
// Фаза 0.83 HG(.76)+0.17 HG(−.27), ω=.98, без отражения от грунта.
// TransportLUT и Clamp объявляет вызывающий шейдер. Порядок [32,24,32] по XYZ.
float slabMSBlend(float tauSun,float tauDown,float sunY,float viewY,float cosScatter,float farWeight){
    float m0=clamp(sunY,.05,1.);
    float x=m0*max(tauSun,0.);
    float y=max(tauDown,0.);
    float u=clamp(viewY,-1.,1.);
    float c=clamp(cosScatter,-1.,1.);
    float2 xy=saturate(log2(1.+float2(x,y)/float2(.12,.24))/log2(float2(401.,201.)));
    float3 tc=(float3(xy,(m0-.05)/.95)*float3(31.,23.,15.)+.5)/float3(32.,24.,32.);
    float4 a=TransportLUT.SampleLevel(Clamp,tc,0);
    float h=phase(c,.5776);
    float broad=dot(a,float4(1.,u,1.5*u*u-.5,h));
    float high=0.;
    [branch]if(farWeight<1.){
        float4 b=TransportLUT.SampleLevel(Clamp,tc+float3(0.,0.,.5),0);
        float r=c-m0*u;
        float twice=2.*r*r-(1.-u*u)*(1.-m0*m0);
        high=dot(b,float4(.5*u*(5.*u*u-3.),r,u*r,twice));
    }
    // За пределом верхней оси продолжаем затухание по медленнейшей собственной моде.
    float slow=exp(-.15756095197*max(0.,x-48.));
    return max(0.,broad+(1.-saturate(farWeight))*high)*slow;
}
float slabMS(float tauSun,float tauDown,float sunY,float viewY,float cosScatter){
    return slabMSBlend(tauSun,tauDown,sunY,viewY,cosScatter,0.);
}
float slabMSFar(float tauSun,float tauDown,float sunY,float viewY,float cosScatter){
    return slabMSBlend(tauSun,tauDown,sunY,viewY,cosScatter,1.);
}
