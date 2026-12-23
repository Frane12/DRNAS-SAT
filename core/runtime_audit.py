"""Reviewed-source and linked-library gates; fingerprints are not semantic proofs."""
import argparse,hashlib,json,re,subprocess
from pathlib import Path
ROOT=Path(__file__).resolve().parent
REVIEW_BASE='9bed67436e462e66e4fbade406ba1376186c2655'
TOP_PY={'run.py','verify.py','learning.py','runtime_audit.py','rule_utility.py','operator_verify.py','symbolic_verify.py'}
ALLOW_LIBS={'libcrypto.so.3','libstdc++.so.6','libgcc_s.so.1','libc.so.6','libm.so.6','libpthread.so.0','libdl.so.2'}
BINARIES=('drnas-core','check-rup','factor-test')
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def units(root):
    paths={root/'build.sh',*(root/k for k in TOP_PY)}
    for p in root.glob('*'):
        if p.suffix in ('.h','.hpp','.c','.cc','.cpp') and not p.stem.endswith('_tests'):
            paths.add(p)
    for p in (root/'vendor').rglob('*'):
        if p.is_file() and p.suffix in ('.h','.hpp','.c','.cc','.cpp','.py'):
            paths.add(p)
    if any(p.is_symlink() or not p.is_file() for p in paths):raise ValueError('invalid runtime source')
    return {p.relative_to(root).as_posix():sha(p) for p in sorted(paths)}
def source_gate(root=ROOT):
    m=json.loads((root/'runtime-review.json').read_text())
    if m.get('base')!=REVIEW_BASE or m.get('files')!=units(root):
        raise ValueError('unreviewed CORE runtime source/build change')
    return sha(root/'runtime-review.json')
def links(p):
    data=subprocess.run(['readelf','-d',str(p)],text=True,capture_output=True,check=True,timeout=4).stdout
    names=set(re.findall(r'\(NEEDED\).*?\[([^]]+)\]',data))
    if not names or names-ALLOW_LIBS or re.search(r'\((?:RUNPATH|RPATH)\)',data):
        raise ValueError('unapproved CORE dynamic dependency')
    return sorted(names)
def build_record(root=ROOT):
    review=source_gate(root)
    return dict(review_sha256=review,binaries={k:dict(sha256=sha(root/'bin'/k),needed=links(root/'bin'/k)) for k in BINARIES})
def runtime_gate(root=ROOT):
    if json.loads((root/'bin'/'structural-learning-build.json').read_text())!=build_record(root):
        raise ValueError('CORE runtime does not match scoped build attestation')
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--seal-build',action='store_true');a=p.parse_args()
    if a.seal_build:
        (ROOT/'bin'/'structural-learning-build.json').write_text(json.dumps(build_record(),indent=2)+'\n')
    else:source_gate()
    print('CORE structural provenance gate PASS')
if __name__=='__main__':main()
