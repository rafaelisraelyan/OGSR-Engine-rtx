"""Подстановка второго варианта формы FIX-03 в LF-источник на основе P7."""


def _one(s,old,new):
    if s.count(old)!=1:
        raise ValueError(f'Вариант P7 несовместим с изменением {old[:50]}')
    return s.replace(old,new,1)


def initial(hlsl):
    if '\r' in hlsl:
        raise ValueError('Ожидается HLSL с переводами строк LF')
    # Верхние выпуклости когерентны с материнским потоком, основание спокойнее.
    # Ранее ближайшие клеточные максимумы влияли на разрушение всего контура.
    hlsl = _one(hlsl,'float occupied=smoothstep(-.031,.153,cut-(.043+.033*sparse));',
        '''float up=smoothstep(.12,.74,t);
    float ridge=.11*tips.y+.062*tips.z+.051*fine.y;
    float folded=cut+edge*(up*ridge-.047*(1-up)*rim);
    float occupied=smoothstep(-.047,.169,folded-(.043+.033*sparse));''')
    # Разные воздушные потоки изгибают оси полос независимо при общей адвекции.
    hlsl = _one(hlsl,'float2 r=float2(.87*w.x+.49*w.y,.87*w.y-.49*w.x);',
        '''w+=float2(wet.z,-wet.x)*(.18+.43*drop)+drift.zy*(.37-.58*drop);
    float2 r=float2(.87*w.x+.49*w.y,.87*w.y-.49*w.x);''')
    return _one(hlsl,'float gap=.59*drift.y+.42*strands.x+.38*wet.x+.21*strands.y;',
        '''float gap=.44*drift.y+.46*strands.x+.34*wet.x+.22*strands.y+.22*strands.z;''')


def transform(hlsl):
    # Чуть сужаем переход, сохраняя центр занятой доли и прежний множитель.
    hlsl = _one(initial(hlsl),'smoothstep(-.047,.169,folded','smoothstep(-.038,.160,folded')
    # Поперечные полосы более узкие в группах, с отдельным ритмом вдоль ветра.
    return _one(hlsl,'r.x*.263,y*.047,r.y*.135','r.x*.338,y*.047,r.y*.156')
