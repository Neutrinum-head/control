"""Retain the historical F17.8 FileSink byte and batching oracle.
Only obsolete old button/stop mocks are replaced by test_f178c_ui_contract.
The existing test file is kept unchanged for the exact historical baseline."""
import ast,pathlib,tempfile,subprocess
base=pathlib.Path(__file__).resolve().parent
tree=ast.parse((base/'test_f178_storage.py').read_text())
def literal(name):return next(ast.literal_eval(n.value) for n in tree.body if isinstance(n,ast.Assign) and any(isinstance(t,ast.Name) and t.id==name for t in n.targets))
pre=literal('pre').split('enum class LabState',1)[0]
tail=literal('tail').split('int main()',1)[0]+'int main(){printf("F178C storage batching retained: %u writes\\n",batches());}'
s=(base/'main.cpp').read_text()
sink=s[s.index('static F10E_STORAGE_ATTR bool write_exact'):s.index('// The stock SDK retains absolute Hz.')]
old=subprocess.check_output(['git','show','160166e53dd35422d9dfbde8ff1d0cbc2d8320a3:neptun_hackrf_sdk/a05_spectrum_f6/main.cpp'],cwd=base,text=True)
prior=old[old.index('struct FileSink {'):old.index('// The stock SDK retains absolute Hz.')].replace('struct FileSink {','struct BaselineFileSink {')
with tempfile.TemporaryDirectory() as t:
    src=pathlib.Path(t)/'storage.cpp';exe=pathlib.Path(t)/'test'
    src.write_text(pre+sink+prior+tail)
    for flags in [['-O2'],['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all']]:
        subprocess.run(['g++','-std=c++17','-I'+str(base),*flags,str(src),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
