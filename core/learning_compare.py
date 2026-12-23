"""Offline-only reference comparison, never imported from the solve path."""
import argparse,json,os,subprocess,sys
from pathlib import Path
import benchmark as b
from learning import digest,open_panel,signature,solve
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('panel',type=Path);p.add_argument('out',type=Path);p.add_argument('--split',choices=['validation','blind'],default='blind')
p.add_argument('--old',type=Path,required=True,help='CORE 0.1.2 b31785f checkout root, compiled')
p.add_argument('--policy',type=Path);p.add_argument('--seconds',type=float,default=5)
a=p.parse_args()
assert len(os.sched_getaffinity(0))==1,'run under taskset on one logical CPU'
assert subprocess.check_output(['git','-C',a.old,'rev-parse','HEAD'],text=True).strip()=='b31785fdfe3752803e91cc1b4cdc9da33eab6497'
a.out.mkdir()
for name in ('proofs','logs','evidence'):(a.out/name).mkdir()
policy={}
if a.policy:
    q=json.loads(a.policy.read_text())
    assert q['verified_promotion'] and q['binary_sha256']==digest(b.ROOT/'bin/drnas-core')
    policy=q['plans']
rows=[]
for r in open_panel(a.panel,a.split):
    cnf=(a.panel/r['file']).resolve(); ident=cnf.stem; cap=a.seconds
    candidate=solve(cnf,a.out/'proofs'/(ident+'.cert'),policy.get(signature(cnf),'default'),cap,5)
    cmd=[sys.executable,a.old/'core/run.py',cnf,(a.out/'proofs'/(ident+'.old.cert')).resolve(),'--seconds',str(cap),'--audit-seconds','5']
    try:old=json.loads(subprocess.run(cmd,capture_output=True,text=True,timeout=cap+5.25).stdout)
    except (subprocess.TimeoutExpired,ValueError):old={'status':'UNRESOLVED_REFERENCE'}
    ref=dict(id=ident,cohort='new',family=r['family'],sha256=r['sha256'],path=cnf)
    results={'core02':candidate,'core012':old}
    for ref_name in ('kissat','cadical'):
        results[ref_name]=b.attempt(ref,ref_name,a.out,cap) if all((b.ROOT/'bin'/x).is_file() for x in (ref_name,'drat-trim')) else {'status':'UNAVAILABLE'}
    assert all(v['status'] not in ('SAT','UNSAT') or v['status']==r['verdict'] for v in results.values())
    rows.append(dict(input=r,arms=results))
(a.out/'summary.json').write_text(json.dumps(rows,indent=2))
