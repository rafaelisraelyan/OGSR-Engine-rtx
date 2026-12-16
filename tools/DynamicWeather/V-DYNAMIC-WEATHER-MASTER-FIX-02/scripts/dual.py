from pathlib import Path
src=Path('src')
s=(src/'p5.hlsl').read_text(encoding="utf-8")
def sub(a,b):
 global s
 assert s.count(a)==1,a
 s=s.replace(a,b)
# Различаем непустой ореол для точного поля и дополнительный для грубого уровня.
sub('// Блок 6³ плюс ореол по вокселю со всех сторон. Поле не расширяется за поддержку Mass.', '// Поддержка полной формы 2 и префильтра 4 вокселя. Допустимо только при 6/км.')
sub('uint halo=(Options&1)?4u:2u;', 'uint halo=4u;')
sub('mx=dot(density,float2(1,1.12));','if(any(density>0))mx=all(offset>=1)&&all(offset<=5)?2.:1.;')
sub('if(Bounds.Load(int4(g,0))==0){','''float support=Bounds.Load(int4(g,0));
            bool fineOnly=protect>=1||nextBlock*scale<=14.5+bias;
            if(support<(fineOnly?1.5:.5)){''')
# Расстояние между выборками ближе к исходному у развитых фронтов.
sub('h1=lerp(.029,.0145,guard);','h1=lerp(.022,.0145,guard);')
# До исчезновения тонкой границы высокочастотное размытие ограничено.
sub('.5+.045*', '.5+.13*')
# Общую поправку к освещению включаем также на наиболее ярких краях.
sub('mu>.925', 'mu>.86')
sub('smoothstep(.925,.99,mu)', 'smoothstep(.86,.99,mu)')
# Переход на дальний LOD после снижения углового размера. Резкие окрестности диска защищены.
sub('float3 through=airT(d,depth);', '''float3 through=airT(d,depth);
        // Для Cu длинный путь света и камеры не заменяем цветом диска.
        // Видимую долю тени моделируем интегралом столба выше.''')
(src/'p6.hlsl').write_text(s,encoding='utf-8')

