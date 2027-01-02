"""FAC-01 isolated host tests. Input is the verified, expanded F9.2 tree."""
from pathlib import Path
import os, argparse, subprocess, tempfile
here=Path(__file__).resolve().parents[1]
hp=here.parent
ap=argparse.ArgumentParser()
ap.add_argument('root',type=Path)
ap.add_argument('--ubsan',action='store_true')
a=ap.parse_args()
root=a.root.resolve()
tests=root/'audit_f92/hunter/tests'
flags=['-std=c++17','-Wall','-Wextra','-Werror','-DFR_NO_PATH=101']
if a.ubsan: flags+=['-fsanitize=undefined','-fno-sanitize-recover=all']
with tempfile.TemporaryDirectory() as td:
    # All HLOG headers must resolve to the same overlay even under quoted includes.
    import shutil
    inc=Path(td)/'hlog'
    inc.mkdir()
    for folder in [hp/'hlog_f43_srr',root/'audit_f92/hlog',here/'hlog']:
        for f in folder.glob('*.hpp'):
            shutil.copyfile(f,inc/f.name)
    shutil.copyfile(here/'hlog/main.cpp',inc/'main.cpp')
    for folder in [root/'audit_f92/hunter/candidate',here/'hunter',here/'shared',here/'dsp']:
        for f in folder.glob('*.hpp'):
            shutil.copyfile(f,inc/f.name)
    includes=[inc,hp/'hlog_f43_srr/mock_ui',tests,root]
    ui_includes=[inc,hp/'hlog_f43_srr/mock_ui',hp/'hlog_f43_srr/mock',tests,root]
    subprocess.run(['g++','-std=c++17','-Os','-Wall','-Wextra','-Werror','-DHP03_M0_NAMESPACE_TEST','-fsyntax-only',*['-I'+str(i) for i in ui_includes],str(inc/'main.cpp')],check=True)
    print("PASS HLOG UI syntax",flush=True)
    if not os.environ.get('GITHUB_ACTIONS') and os.environ.get('FAC_UI_ONLY'): exit(0)
    # Keep each test source synchronized with the header snapshot throughout both passes.
    sources=sorted((here/'tests').glob('test_*.cpp'))
    for f in sources:shutil.copyfile(f,inc/f.name)
    for opt in ['-Os','-O2']:
        for source in [inc/f.name for f in sources]:
            if not os.environ.get('GITHUB_ACTIONS') and os.environ.get('FAC_ONE') and source.stem!=os.environ['FAC_ONE']:continue
            print(opt,source.name,flush=True)
            exe=Path(td)/'probe.exe'
            subprocess.run(['g++',*flags,opt,*['-I'+str(i) for i in includes],str(source),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True,timeout=20)
