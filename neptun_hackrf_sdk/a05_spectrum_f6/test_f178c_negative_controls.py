"""Negative controls must reproduce the known defects of exact rejected version.
The old source is materialized with its own headers, not the candidate headers.
Only file/UI diagnostic fixtures; hardware boundary mocked."""
import pathlib,subprocess,tempfile,tarfile,io,os
lane=pathlib.Path(__file__).resolve().parent
repo=lane.parent.parent
base="31fc2bfbed2c824edf85bc4e12fa673cbb4dd90d"
tests=lane/'audit_f178b_negative'
# Old STOP test uses git show for all three revisions; cwd root wrapper.
with tempfile.TemporaryDirectory() as work:
 w=pathlib.Path(work)
 # provide symlink for the read-only historical source access used by stop.py
 (w/'src').symlink_to(repo,target_is_directory=True)
 out=subprocess.check_output(['python3',str(tests/'stop.py')],cwd=w,text=True)
 assert 'F17.8b\nwide LIVE STOP: stop=0 save=0 live=1 enabled=1' in out
 assert 'wide LIVE FULL: stop=0 save=0 live=1 enabled=1' in out
 print('D01 old STOP and FULL incorrectly no-op, exact negative PASS')
 (w/'src').unlink();(w/'src').mkdir()
 raw=subprocess.check_output(['git','archive',base,'neptun_hackrf_sdk/a05_spectrum_f6','neptun_hackrf_sdk/p07a','neptun_hackrf_sdk/a04_f3'],cwd=repo)
 with tarfile.open(fileobj=io.BytesIO(raw),mode='r:') as z:z.extractall(w/'src',filter='data')
 out=subprocess.check_output(['python3',str(tests/'csv_routes.py')],cwd=w,text=True)
 assert 'CSV press cancels pending, selects SAVE: selected=10000 opens=0 start=0 stop=0 save=1' in out
 assert 'directory error subsequently switches REF OFF' in out
 print('D03/D06 old Select converts OPEN to SAVE; directory failure subsequently REF OFF')
 out=subprocess.check_output(['python3',str(tests/'completion.py')],cwd=w,text=True)
 assert 'cold first read accepted then projection fails' in out and 'old ref pointer overwritten without relabel/repaint on projection fail' in out
 assert 'pending encoder replay after read' in out
 print('D04/D05 old partial archive commit and deferred encoder replay reproduced')
