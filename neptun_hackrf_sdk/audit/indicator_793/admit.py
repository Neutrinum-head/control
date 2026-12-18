#!/usr/bin/env python3
"""Exact immutable #793 bench admission, no code or firmware change."""
import hashlib,json,pathlib,struct,sys,zipfile,subprocess
C='a9bb8e9bddb9092d9503ff5758e31007216a8751'
RUN=50244964582
SHA='75607e8173ff41af73ac7f2fa74eb595ca32e54053e653a14f9b6029b13093d5'
ARCHIVES={'17204877018':'16351b4dfc50b64417846c67d826e96d896da46fd327eec09cd0fc5ca80dbc0a','17204742014':'d0c05c7ea00b584176a9bbf24b9b12d7312a25cd7f66a50e2068c526358a4a71'}
def req(ok,msg):
    if not ok: raise ValueError(msg)
def digest(b): return hashlib.sha256(b).hexdigest()
def read(p): return json.loads(pathlib.Path(p).read_text())
def run(d):
    d=pathlib.Path(d)
    evidence=[read(d/name) for name in ['run.json','jobs.json','artifacts.json','operator.json']]
    rr,jj,aa,op=evidence
    req(rr['id']==RUN and rr['head_sha']==C and rr['run_number']==793 and rr['event']=='pull_request' and rr['conclusion']=='success','CI identity')
    j={x['name']:x for x in jj['jobs']}
    req(all(j[n]['conclusion']=='success' for n in ['source','native (indicator)','native (rf_cal)']),'CI jobs')
    steps={s['name']:s for s in j['native (indicator)']['steps']}
    for name in ['Exact SDK configure and native component compile','Register exact root and compile prelink','PRO P0 independent NIN1 link and physical budget evidence','Select actual bounded M0 link footprint','PRO P1/P2/P3 bounded Pro static qualification','Pro stock linker negative control and preserve static development package','Upload Pro static development candidate']:
        req(steps[name]['conclusion']=='success',name)
    a={str(x['id']):x for x in aa['artifacts']}
    archives={}
    for id,sha in ARCHIVES.items():
        req(a[id]['workflow_run']['head_sha']==C and a[id]['workflow_run']['id']==RUN and not a[id]['expired'] and a[id]['digest']=='sha256:'+sha,'artifact identity')
        path=d/(id+'.zip')
        req(digest(path.read_bytes())==sha,'archive SHA-256')
        z=zipfile.ZipFile(path)
        req(z.testzip() is None and len(set(z.namelist()))==len(z.namelist()),'archive CRC/unique members')
        archives[id]=z
    z,s=archives.values()
    get=lambda archive,name: json.loads(archive.read(name))
    r=get(s,'PRO_STATIC_REPORT.json'); t=get(s,'TARGET.json')
    p0=get(z,'pro_p0_budget.json'); p1=get(z,'pro_p1_extended_link.json'); p2=get(z,'pro_p2_package.json'); p3=get(z,'pro_p3_static.json'); m4=get(z,'m4_linked.json')
    req(t['candidate_commit']==C and t['sdk']=='n_261211' and t['board']=='PRALINE' and t['gcc']=='9.2.1' and t['commit']=='5a2d755e436bfb364c1058334e7387ba322cc96a' and t['hackrf']=='3088846ec851347982610c6255da45f237a17b83','target')
    req(r['status']==p1['status']==p3['status']=='PRO_P3_STATIC_PASS' and p1['linker_restore']=='PASS' and p2['status']=='PRO_P2_DIAGNOSTIC_PASS' and p0['status']=='PRO_P0_BUDGET_MEASURED','original qualification')
    req(r['stock_link_negative']==r['stock_firmware']==r['root_object']=='PASS' and r['candidate_tu_abi']==r['abi']['entries']==393 and r['negative_fixtures']==12 and r['regression_apps']==5,'ABI and regressions')
    req(r['hardware_audit_allowed'] is t['hardware_audit_allowed'] is r['release_allowed'] is False,'original report retains static-only scope')
    req(get(z,'A08_pro_firmware_qa.json')['pass'] and get(z,'root_link_budget.json')['status']=='LINKED_ROOT_OBJECT_MATCH' and get(z,'abi_candidate/candidate_ABI_report.json')['fields_compared']==393 and get(z,'abi_common/E4B_report.json')['fields_compared']==393,'underlying evidence')
    req('overflowed by 5272 bytes' in z.read('pro_stock_negative.log').decode(),'stock negative control')
    b=z.read('pro_p2_candidate.ppma.unqualified')
    req(digest(b)==SHA==r['candidate_sha256']==t['candidate_sha256']==p2['sha256']==p3['combined']['sha256'],'PPMA SHA-256')
    base,entry,version,firm=struct.unpack_from('<4I',b)
    off=struct.unpack_from('<I',b,80)[0]; image=b[off:-4]
    req(len(b)==62496 and len(b)%4==0 and 65536-len(b)==3040>=2048,'physical reserve')
    req(sum(x[0] for x in struct.iter_unpack('<I',b))&0xffffffff==0,'checksum')
    req((version,firm,b[76:80])==(3,0xf30eccf7,b'NIN1'),'header')
    req(off==38040==p0['selected_linked_m0_bytes']==p1['m0_bytes'] and len(image)==24452==p0['m4_image_bytes']==m4['image_bytes'],'M0/M4 geometry')
    req(digest(image)==m4['sha256']==p0['m4_sha256'],'M4 digest')
    req(base==0x10080000+len(image) and entry&1 and base<=entry&~1 and (entry&~1)+2<=base+off,'entry/base')
    req(r['loader']==p3['loader'] and r['loader']['loader_model']=='PASS' and r['loader']['shared_reserve_bytes']==3040,'loader report')
    ram=bytearray(65536); ram[len(image):len(image)+off]=b[:off]; ram[:len(image)+4]=b[off:]
    req(len(ram)==65536 and ram[:len(image)]==image and ram[len(image):len(image)+4]==b[-4:] and ram[len(image)+4:len(image)+off]==b[4:off],'loader copy model')
    req(op=={'candidate_commit':C,'candidate_sha256':SHA,'board':'PRALINE','firmware':'n_261211','target_confirmed':True,'backup_ppma_and_settings_confirmed':True,'controlled_audit_approved':True},'explicit exact-candidate confirmations')
    # This gate is scoped solely to the reviewed immutable candidate.
    # Separate record: never edit the original static-only report.
    return {'status':'CONTROLLED_HW_AUDIT_ADMITTED','candidate_commit':C,'source_run':RUN,'source_run_number':793,'candidate_sha256':SHA,'candidate_bytes':len(b),'board':'PRALINE','firmware':'n_261211','shared_reserve_bytes':65536-len(b),'archive_sha256':ARCHIVES,'static_pass':True,'binary_verified':True,'operator_confirmation':op,'scope':'controlled bench testing only; physical RX/timing/heap/stack and functional acceptance pending','hardware':'NOT_TESTED','release_allowed':False,'bench_sequence':['cold start, UI version and settings recovery','MUT 1/2/4/6 channels, independent frequencies and widths, inside and outside shared IQ span','controlled CW and pulse generator, generator off, compare #774/#786 physical RX and pulse response','SND/ACT/MIX, GUARD alarm, AUTO/AR, preview APPLY/CANCEL','10 START/STOP cycles, EXIT/re-entry, 600 s continuous, record gap/SET/DMA/DSP/IPC and reject/rail counters','confirm settings persistence and rollback readiness'],'rollback':'Restore previous backed-up PPMA and settings; no firmware or FPGA change. Stop on fault, Guru, loss of control, corrupt SD or unexpected RF/ownership state.'}
if __name__=='__main__':
    result=run(sys.argv[1])
    pathlib.Path(sys.argv[2]).write_text(json.dumps(result,indent=2)+'\n')
    print(result['status'],result['candidate_sha256'])
