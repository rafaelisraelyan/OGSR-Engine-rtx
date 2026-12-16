from analyze import *
def enhance():
 rows={r['file']:r for r in csv.DictReader(open('data/LOSSLESS.csv',encoding='utf-8-sig'))}
 path=root/'Watch.html'
 s=path.read_text(encoding="utf-8")
 if 'const matched=' in s:return
 data={}
 for k,roi in [('side',(330,292,1098,772)),('storms',(1152,256,1920,736)),('sparse',(480,500,1248,980))]:
  p=rows[f'runs/r18equal{k}/{k}-0.rgb']['png']
  dst='media/equal-crop-'+k+'.png'
  im=Image.open(p);im.crop(roi).save(dst)
  data[k]=[p,dst]
 s=s.replace("let key='side'","const matched="+json.dumps(data)+"\nlet key='side'")
 s=s.replace("'+full+' / '+steps", "'+steps+' / '+steps")
 s=s.replace(" $('openA').href=$('base').src='media/r18'+key+'.png'"," $('openA').href=$('base').src=steps===full?'media/r18'+key+'.png':matched[key][0]")
 s=s.replace(" $('a').src='media/cropr18'+key+'.png'"," $('a').src=steps===full?'media/cropr18'+key+'.png':matched[key][1]")
 grid='<h2>Остальные сцены при 192 шагах</h2><p>Нажмите на изображение, чтобы открыть полный размер. Слева R18, справа P7.</p>'
 for k,label in [('mixed','Смешанная'),('partly','Переменная'),('clear','Ясная')]:
  grid+='<div class="grid">'
  for name,tag in [('R18','r18equal'),('P7','p7hd')]:
   f=rows[f'runs/{tag}{k}/{k}-0.rgb']['png']
   grid+=f'<figure class="movie"><a href="{f}"><img src="{f}" loading="lazy" alt="{name} · {label}"></a><figcaption>{name} · {label}</figcaption></figure>'
  grid+='</div>'
 s=s.replace('<footer>',grid+'<footer>').replace('История выключена.','История выключена. При смене бюджета слева автоматически открывается соответствующий кадр R18. Число шагов задаёт бюджет, их фактическое распределение различается.')
 path.write_text(s,encoding="utf-8")
if __name__=='__main__':enhance()
