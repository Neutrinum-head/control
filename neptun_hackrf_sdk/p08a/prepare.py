#!/usr/bin/env python3
from pathlib import Path
import shutil, subprocess
sdk=Path(__file__).resolve().parent
root=Path('mayhem')
m0=root/'firmware/application/external/neptun_ui_lab'
assert (m0/'main.cpp').read_bytes()==(sdk.parent/'p07a/main.cpp').read_bytes()
assert subprocess.check_output(['git','-C',str(root),'hash-object','firmware/application/file.hpp'],text=True).strip()=='45c2cfc68831889c977ff867804dc0f7d099664c'
assert not (m0/'profile_reader.hpp').exists()
shutil.copyfile(sdk/'profile_reader.hpp',m0/'profile_reader.hpp')
shutil.copyfile(sdk/'main.cpp',m0/'main.cpp')
print('P08A_PROFILE_PREPARED')
