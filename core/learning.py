"""Opt-in finite structural portfolio selection, not automatic theorem invention."""
from functools import lru_cache
import argparse, fcntl, hashlib, itertools, json, os, random, secrets, sqlite3, tempfile, time
from pathlib import Path
from verify import parse_cnf

PLANS={
 'default':(('default',None,1),),
 'regional5':(('regional5',None,1),),
 'freedom-narrow':(('freedom','narrow',1),),
 'freedom-wide':(('freedom','wide',1),),
 'freedom-bridge':(('freedom','bridge',1),),
 'bridge-regional':(('freedom','bridge',.4),('regional5',None,.6)),
 'regional-bridge':(('regional5',None,.6),('freedom','bridge',.4)),
}
FAMILIES=('horn-path','hall','triangle-color','xor-ring','planted-mixed')
VERDICTS={'SAT','UNSAT'}
def digest(path): return hashlib.sha256(path.read_bytes()).hexdigest()
def binary():
    return Path(__file__).parent/'bin/drnas-core'
def signature(path):
    n,c=parse_cnf(path)
    widths=tuple(sum(len(x)==k for x in c) for k in (1,2,3))
    return 'unit' if widths[0] else ('binary' if widths[1]>len(c)/2 else 'wide')
@lru_cache(maxsize=1)
def verified_runtime():
    from runtime_audit import runtime_gate
    runtime_gate()

def solve(src,dst,plan,seconds,audit):
    verified_runtime()
    from run import run
    if not 0<seconds<=300 or not 0<audit<=300 or plan not in PLANS or dst.exists():
        raise ValueError('invalid bound, plan, or existing proof')
    t=time.monotonic(); deadline=t+seconds+audit
    attempts=[]
    with tempfile.TemporaryDirectory(dir=dst.parent) as tmp:
        for i,(mode,profile,fraction) in enumerate(PLANS[plan]):
            remaining=min(seconds*fraction,t+seconds-time.monotonic())
            if remaining<=.01: break
            evidence=Path(tmp)/str(i)
            r=run(src,evidence,remaining,mode,min(audit,max(.01,deadline-time.monotonic()-remaining)),strategy_profile=profile,structural_guard=True)
            attempts.append(r)
            if r['status'] in VERDICTS:
                if time.monotonic()>deadline or not evidence.is_file():break
                os.link(evidence,dst)
                return dict(status=r['status'],plan=plan,attempts=attempts,wall_s=time.monotonic()-t)
    return dict(status='UNKNOWN',plan=plan,attempts=attempts,wall_s=time.monotonic()-t)
def solve_promoted(src,dst,seconds,audit,path):
    policy=json.loads(path.read_text())
    if policy.get('version')!=1 or not policy.get('verified_promotion') or policy.get('binary_sha256')!=digest(binary()):
        raise ValueError('policy is unpromoted or belongs to a different engine')
    return solve(src,dst,policy['plans'].get(signature(src),'default'),seconds,audit)
def make(f,n,sat,rng):
    if f=='horn-path':
        c=[(1,)]+[(-i,i+1) for i in range(1,n)]
        if not sat:c.append((-n,))
    elif f=='hall':
        jobs=n;machines=n if sat else n-1;n=jobs*machines
        c=[]
        for j in range(jobs):c.append(tuple(1+j*machines+i for i in range(machines)))
        for i in range(machines):c += [(-1-a*machines-i,-1-b*machines-i) for a,b in itertools.combinations(range(jobs),2)]
    elif f=='triangle-color':
        # Independently complete 3-coloring of tripartite graph; K4 decoy.
        k=n;n*=3
        v=lambda j,b:1+3*j+b
        c=[tuple(v(j,i) for i in range(3)) for j in range(k)]
        e={(i,j) for i,j in itertools.combinations(range(k),2) if i%3!=j%3 and rng.random()<.6}
        if not sat:e.update(itertools.combinations(range(4),2))
        c += [(-v(i,b),-v(j,b)) for i,j in sorted(e) for b in range(3)]
    elif f=='xor-ring':
        bits=[rng.randrange(2) for _ in range(n)];c=[]
        for i in range(n):
            j=(i+1)%n; parity=bits[i]^bits[j]^int(not sat and i==0)
            for x,y in itertools.product((0,1),repeat=2):
                if x^y!=parity:c.append(((i+1)*(-1 if x else 1),(j+1)*(-1 if y else 1)))
    else:
        bits=[rng.randrange(2) for _ in range(n)];c=[]
        while len(c)<3*n:
            z=tuple(v*rng.choice((-1,1)) for v in rng.sample(range(1,n+1),3))
            if any(bits[abs(x)-1]==(x>0) for x in z):c.append(z)
        if not sat:
            # Satisfiable planted base plus an independently impossible unit chain.
            c.extend([(n+1,),(-(n+1),n+2),(-(n+2),)]);n+=2
    perm=list(range(1,n+1));rng.shuffle(perm)
    c=[tuple(perm[abs(x)-1]*(1 if x>0 else -1) for x in row) for row in c];rng.shuffle(c)
    return f'p cnf {n} {len(c)}\n'+''.join(' '.join(map(str,row))+' 0\n' for row in c)
def generate(where,split,seed,count):
    where.mkdir()
    rng=random.Random(seed)
    rows=[]
    for f in FAMILIES:
        for i in range(count):
            # Inherited structural size differs across splits, not only literals/seeds.
            n={'train':5,'validation':13,'blind':21}[split]+i
            for sat in (True,False):
                name=f'{f}-{i}-{"sat" if sat else "unsat"}'
                p=where/(name+'.cnf');p.write_text(make(f,n,sat,rng))
                rows.append(dict(file=p.name,sha256=digest(p),verdict='SAT' if sat else 'UNSAT',family=f,order=n))
    (where/'manifest.json').write_text(json.dumps(dict(split=split,seed=seed,rows=rows),indent=2))
def open_panel(where,split):
    m=json.loads((where/'manifest.json').read_text())
    assert m['split']==split and m['rows']
    assert len({r['sha256'] for r in m['rows']})==len(m['rows'])
    for row in m['rows']:
        assert row['file']==Path(row['file']).name and digest(where/row['file'])==row['sha256'] and row['verdict'] in VERDICTS
    return m['rows']
def cycle(args):
    out=args.out;out.mkdir()
    panels={s:open_panel(getattr(args,s),s) for s in ('train','validation')}
    blind_lock=digest(args.blind/'manifest.json')
    seen=set();sizes=set()
    db=sqlite3.connect(args.memory)
    db.executescript('CREATE TABLE IF NOT EXISTS observation (binary TEXT, sha TEXT, ctx TEXT, plan TEXT, verdict TEXT, wall REAL, PRIMARY KEY(binary,sha,plan)); CREATE TABLE IF NOT EXISTS spent (sha TEXT PRIMARY KEY); CREATE TABLE IF NOT EXISTS roles (sha TEXT PRIMARY KEY, split TEXT); CREATE TABLE IF NOT EXISTS structural_roles (family TEXT, ord INTEGER, split TEXT, PRIMARY KEY(family,ord));')
    def register(split,rows):
        hashes={r['sha256'] for r in rows}; strata={(r['family'],r['order']) for r in rows}
        if seen&hashes or sizes&strata:raise ValueError('overlap between frozen splits')
        with db:
            for r in rows:
                known=db.execute('SELECT split FROM roles WHERE sha=?',(r['sha256'],)).fetchone()
                if known and known[0]!=split: raise ValueError('cross-cycle split reuse')
                if split!='train' and db.execute('SELECT 1 FROM observation WHERE sha=?',(r['sha256'],)).fetchone():
                    raise ValueError('holdout previously used for training')
                key=(r['family'],r['order'],split)
                group=db.execute('SELECT split FROM structural_roles WHERE family=? AND ord=?',key[:2]).fetchone()
                if group and group[0]!=split:raise ValueError('cross-cycle structural split reuse')
                db.execute('INSERT OR IGNORE INTO roles VALUES (?,?)',(r['sha256'],split))
                db.execute('INSERT OR IGNORE INTO structural_roles VALUES (?,?,?)',key)
        seen.update(hashes);sizes.update(strata)
    for split,rows in panels.items():register(split,rows)
    b=digest(binary())
    db.execute('CREATE TABLE IF NOT EXISTS incumbent (binary TEXT PRIMARY KEY, policy TEXT NOT NULL)')
    stored=db.execute('SELECT policy FROM incumbent WHERE binary=?',(b,)).fetchone()
    incumbent=json.loads(stored[0]) if stored else {}
    if any(v not in PLANS for v in incumbent.values()):raise ValueError('invalid persisted incumbent')
    evidence=out/'proofs';evidence.mkdir()
    logs=[]
    def evaluate(split,policy,train=False,arm='selected'):
        results={}
        directory=getattr(args,split)
        for row in panels[split]:
            p=directory/row['file'];assert digest(p)==row['sha256']
            ctx=signature(p);chosen=policy(ctx)
            dst=evidence/('%s-%s-%s-%s.cert'%(split,arm,chosen,p.stem))
            r=solve(p,dst,chosen,args.seconds,args.audit)
            status=r['status'];results[row['sha256']]=status
            logs.append(dict(split=split,arm=arm,source=row,context=ctx,result=r))
            if status in VERDICTS and row['verdict']!=status:
                raise RuntimeError('independent verified answer and generator label disagree')
            if train:
                db.execute('INSERT OR REPLACE INTO observation VALUES (?,?,?,?,?,?)',(b,row['sha256'],ctx,chosen,status,r['wall_s']))
        return results
    for plan in PLANS:evaluate('train',lambda _,p=plan:p,True,'train')
    policy={}
    for ctx,plan,count,t in db.execute("SELECT ctx,plan,SUM(verdict IN ('SAT','UNSAT')),SUM(wall) FROM observation WHERE binary=? GROUP BY ctx,plan ORDER BY ctx,3 DESC,4,plan",(b,)):
        if plan in PLANS:policy.setdefault(ctx,plan)
    def compare(split):
        a=evaluate(split,lambda ctx:incumbent.get(ctx,'default'),arm='incumbent')
        c=evaluate(split,lambda x:policy.get(x,'default'))
        gained=sum(c[k] in VERDICTS and a[k] not in VERDICTS for k in a)
        lost=sum(a[k] in VERDICTS and c[k] not in VERDICTS for k in a)
        return dict(gained=gained,lost=lost,passed=gained>0 and lost==0)
    validation=compare('validation');blind=None
    if validation['passed']:
        if digest(args.blind/'manifest.json')!=blind_lock:raise ValueError('sealed blind manifest changed')
        panels['blind']=open_panel(args.blind,'blind')
        db.commit()
        register('blind',panels['blind'])
        with db:
            db.executemany('INSERT INTO spent VALUES (?)',[(r['sha256'],) for r in panels['blind']])
        blind=compare('blind')
    report=dict(version=1,binary_sha256=b,plans=policy,verified_promotion=bool(blind and blind['passed']),validation=validation,blind=blind,blind_manifest_sha256=blind_lock)
    report['incumbent_before']=incumbent
    if report['verified_promotion']:
        db.execute('INSERT OR REPLACE INTO incumbent VALUES (?,?)',(b,json.dumps(policy,sort_keys=True)))
    report['incumbent_after']=policy if report['verified_promotion'] else incumbent
    db.commit();db.close()
    (out/'decision.json').write_text(json.dumps(report,indent=2)+'\n')
    (out/'attempts.json').write_text(json.dumps(logs,indent=2)+'\n')
    if report['verified_promotion']:(out/'promoted-policy.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report))
def main():
    p=argparse.ArgumentParser(description=__doc__);sub=p.add_subparsers(dest='task',required=True)
    g=sub.add_parser('generate');g.add_argument('where',type=Path);g.add_argument('split',choices=['train','validation','blind']);g.add_argument('--seed',type=int);g.add_argument('--count',type=int,choices=range(1,7),default=1)
    c=sub.add_parser('cycle')
    for k in ('train','validation','blind','out','memory'):c.add_argument('--'+k,type=Path,required=True)
    c.add_argument('--seconds',type=float,default=1);c.add_argument('--audit',type=float,default=1)
    a=p.parse_args()
    if a.task=='generate':generate(a.where,a.split,secrets.randbits(128) if a.seed is None else a.seed,a.count)
    else:
        with open(str(a.memory)+'.lock','a') as lock:
            fcntl.flock(lock,fcntl.LOCK_EX)
            cycle(a)
if __name__=='__main__':main()
