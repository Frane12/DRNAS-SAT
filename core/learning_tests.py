"""Public runner/portfolio smoke test; no performance claim."""
import itertools,json,tempfile,subprocess,sys
from pathlib import Path
from learning import make,digest
import random

def brute(text):
    l=text.splitlines(); n=int(l[0].split()[2]);c=[list(map(int,x.split()))[:-1] for x in l[1:]]
    return any(all(any(bool(a[abs(x)-1])==(x>0) for x in z) for z in c) for a in itertools.product((0,1),repeat=n))
for f,n in [('horn-path',4),('xor-ring',4),('triangle-color',4),('hall',3),('planted-mixed',5)]:
    for sat in (True,False): assert brute(make(f,n,sat,random.Random(1)))==sat
root=Path(__file__).parent
with tempfile.TemporaryDirectory() as work:
    d=Path(work); inp=d/'s.cnf';inp.write_text('p cnf 2 2\n1 0\n-1 2 0\n')
    # Unpromoted policy is rejected even on a trivial CNF.
    policy=d/'policy.json';policy.write_text(json.dumps(dict(version=1,verified_promotion=False,binary_sha256=digest(root/'bin/drnas-core'),plans={})))
    cmd=[sys.executable,str(root/'run.py'),str(inp),str(d/'result'),'--learned-policy',str(policy)]
    assert subprocess.run(cmd,capture_output=True).returncode!=0
    assert not (d/'result').exists()
    # Synthetic gate fixture exercises promoted entry point, not measured promotion.
    policy.write_text(json.dumps(dict(version=1,verified_promotion=True,binary_sha256=digest(root/'bin/drnas-core'),plans={'unit':'regional-bridge'})))
    assert json.loads(subprocess.check_output(cmd,text=True))['status']=='SAT'
    before=(d/'result').read_bytes()
    assert subprocess.run(cmd,capture_output=True).returncode!=0 and (d/'result').read_bytes()==before
print('learning public entry point and independent tiny generator controls PASS')

# A local trusted manifest and source both have to match; reject either mutation.
from runtime_audit import source_gate
import shutil
with tempfile.TemporaryDirectory() as work:
    frozen=Path(work);m=json.loads((root/'runtime-review.json').read_text())
    for name in ['runtime-review.json',*m['files']]:
        path=frozen/name;path.parent.mkdir(parents=True,exist_ok=True)
        shutil.copyfile(root/name,path)
    source_gate(frozen)
    target=frozen/'run.py';raw=target.read_bytes();target.write_bytes(raw+b'\n# mutation\n')
    try: source_gate(frozen)
    except ValueError: pass
    else: raise AssertionError('mutated runtime accepted')
    target.write_bytes(raw)
    m['files']['run.py']='0'*64;(frozen/'runtime-review.json').write_text(json.dumps(m))
    try: source_gate(frozen)
    except ValueError: pass
    else: raise AssertionError('mutated manifest accepted')
print('review manifest/source mutation controls PASS')
