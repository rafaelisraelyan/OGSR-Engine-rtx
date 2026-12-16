"""Проверка переоценки на границах пустых узлов. Интерполяция корня плотности."""
import outer
from form import _one


def transform(hlsl):
    s=outer.transform(hlsl)
    s=_one(s,'        InnerOut[i]=two;',
           '''        InnerOut[i]=lerp(two,sqrt(max(two,0)),beltWeight());''')
    return _one(s,'density=NearField.SampleLevel(Clamp,uv,0).x*mask;',
        '''float root=NearField.SampleLevel(Clamp,uv,0).x;
                    // Точное обращение (1-w)*sigma + w*sqrt(sigma) в том числе в смеси погод.
                    float den=belt+sqrt(belt*belt+4.*(1.-belt)*root);
                    float mapped=2.*root/max(den,1.e-12);
                    density=mapped*mapped*mask;''')
