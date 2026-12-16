"""P4. Завесы по варианту C из rain-alt.json. Морфология Cu сохранена из P3."""
if __package__:
    from . import detail2
else:
    import detail2


def apply(s):
    sub = detail2.detail._sub
    s = sub(detail2.apply(s),
            'float2 w=fall+(.24+.67*drop)*drift.xy+.15*wet.yz;',
            '''float2 w=fall+(.35+1.35*drop)*drift.xy+.27*wet.yz
                  +.68*drop*float2(drift.z,-drift.x);''')
    s = sub(s, 'return patch*intensity;',
            '''// Нормировка общей вертикальной толщины на seed 71, режим 14.
    return .889*patch*intensity;''')
    return sub(s, '''[branch] if((Shape&2u)!=0) {
            intensity=rainVeil02(q,fall,y,bottom,wet,f.z,storm);''',
               '''[branch] if((Shape&2u)!=0 && storm>0) {
            intensity=lerp(rainCover*intensity,rainVeil02(q,fall,y,bottom,wet,f.z,storm),storm);''')
