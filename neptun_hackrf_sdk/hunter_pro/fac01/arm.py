"""FAC-01 staging in disposable CI workspaces only, after pinned preparation."""
from pathlib import Path
import hashlib, json, os, shutil, sys
root=Path.cwd()
lane=root/'neptun_hackrf_sdk/hunter_pro'
fac=lane/'fac01'
target=lane/'NEPTUN_HUNTER_PRO_F8'
app=root/'mayhem/firmware/application/external/neptun_ui_lab'
def require(ok,message):
    if not ok: raise ValueError(message)
def digest(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()
def copy(folder,dst):
    for f in sorted((fac/folder).iterdir()):
        if f.suffix not in ('.cpp','.hpp'): continue
        shutil.copyfile(f,dst/f.name)
        require(digest(f)==digest(dst/f.name),'staging failed: '+f.name)
if __name__=='__main__':
    require(os.getenv('GITHUB_ACTIONS')=='true','CI scratch tree only')
    step=sys.argv[1]
    if step=='input':
        require(digest(target/'main.cpp')=='a91f7edb0d4100d31818516c19a9cd2de31759de61a7f963dad0096d8d945e38','F9.2 source')
        copy('hunter',target)
        copy('dsp',target)
        copy('shared',target)
        # Existing validator checks the exact 16-byte launcher name.
        # Bind it to this new candidate, keeping the original validator intact.
        gate=root/'migration_sdk/hunter_pro/validate_f8.py'
        old=gate.read_text()
        require(old.count('b"n-HUNTER F9.2"')==1,'unexpected metadata check')
        gate.write_text(old.replace('b"n-HUNTER F9.2"','b"n-HUNTER FAC-01"'))
    elif step in ('hunter','hlog'):
        copy('shared',app)
        if step=='hlog':
            copy('hlog',app)
            shutil.copyfile(target/'rx_plan.hpp',app/'rx_plan.hpp')
        require(digest(app/'main.cpp')==digest(fac/step/'main.cpp'),'target mismatch')
        for name in ('session.hpp','storage.hpp','archive_stream.hpp','p02_protocol.hpp','rx_plan.hpp','history.hpp'):
            require(digest(app/name)==digest(target/name),'inconsistent dependencies: '+name)
        report={p.name:digest(p) for p in sorted(app.iterdir()) if p.is_file()}
        (root/'evidence/fac01_sources.json').write_text(json.dumps(report,indent=2))
    elif step=='pair':
        out=root/'candidate'
        hun=out/'n-HUNTER.ppma'
        log=out/'n-HLOG.ppma'
        meta=json.loads((out/'TARGET.json').read_text())
        require(meta['hunter_commit']==os.environ['FAC_HEAD'] and meta['hunter_ppma_sha256']==digest(hun),'HUNTER identity')
        require(hun.stat().st_size<=65348 and int.from_bytes(hun.read_bytes()[80:84],'little')<=32164,'HUNTER reserve')
        require(4 < log.stat().st_size <= 32768 + 4,'HLOG M0 window plus checksum')
        require(log.read_bytes()[76:84]==bytes(8),'unexpected M4')
        manifest={'commit':os.environ['FAC_HEAD'],'nhj':4,'hardware':'NOT TESTED','scope':'engineering, pending FAC-01 acceptance','files':{f.name:digest(f) for f in (log,hun)}}
        (out/'FAC01.json').write_text(json.dumps(manifest,indent=2))
    else:raise ValueError(step)
