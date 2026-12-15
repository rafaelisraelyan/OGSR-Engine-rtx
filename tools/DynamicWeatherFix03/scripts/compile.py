from run import *
def compile(v,host):
 assert v.isalnum() and host.isalnum() and not (root/'build'/v).exists()
 before=budget()
 assert before['free'][1]>90.05*2**30 and before['used']<1.4*2**30
 for d in (root,root/'src',root/'src'/'stand',root/'build',root/'scripts',root/'tmp'):
  assert not d.stat().st_file_attributes&1024
 files=[root/'src'/(host+'.cpp'),root/'src'/(v+'.hlsl'),root/'scripts/compact.cmd',root/'src/WeatherVisualAdapter.h',*sorted((root/'src/stand').glob('*'))]
 assert all(p.stat().st_nlink==1 and not p.stat().st_file_attributes&1024 for p in files)
 cmd=['cmd.exe','/d','/c','scripts\\compact.cmd',v,host]
 m=dict(start=now(),before=before,cmd=cmd,source={p.relative_to(root).as_posix():sha(p) for p in files})
 path=root/'data'/('build-'+v+'.json')
 path.write_text(json.dumps(m,indent=2))
 r=subprocess.run(cmd,cwd=root)
 loc=root/'build'/v
 if host=='Branch' and not r.returncode:
  lut=root/'light/slab.bin'
  assert sha(lut)=='558f9e2999d504bb3c39693f1a0b27c44b8021ed47193dd8dba401304f9ae68d'
  shutil.copyfile(lut,loc/'slab.lut')
 files=[p for p in loc.glob('*') if p.suffix in ('.exe','.dxbc','.hlsl','.lut')]
 m.update(end=now(),exit=r.returncode,product={p.name:sha(p) for p in files},after=budget())
 path.write_text(json.dumps(m,indent=2))
 assert not r.returncode and len(files)==(16 if host=="Branch" else 14) and sha(loc/'Weather.hlsl')==sha(root/'src'/(v+'.hlsl'))
if __name__=='__main__':compile(*sys.argv[1:])
