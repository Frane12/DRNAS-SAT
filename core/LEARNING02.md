# DRNAS structural CORE 0.2

An opt-in portfolio layer over the existing unified CORE, not a rewrite or a new theorem prover. Five benign mathematical CNF families (graph coloring, matching, Horn, parity rings, mixed planted) produce paired SAT/UNSAT controls and independent generator labels. Distinct size bands and fresh seeds separate train, validation and blind. Every solver decision still uses CORE's original model or proof verifier; only independently verified outcomes count.

Learning chooses from existing structural modes and two bounded ordered portfolios. SQLite persists training successes and unresolved cases by structural signature and engine digest. It does not derive new proof facts, alter the existing rule memory, or learn from holdout outcomes. Cross-cycle split provenance and one-shot blind consumption are enforced. No certified coverage loss and strict coverage gain versus the persisted incumbent (initially default) are required on validation **and** blind before a promoted policy can be produced. Promotion is a local artifact, not automatic deployment.

```sh
python core/runtime_audit.py
bash core/build.sh
python core/runtime_audit.py --seal-build
python core/tests.py
python core/learning_tests.py
for split in train validation blind; do python core/learning.py generate "$split" "$split"; done
taskset -c <cpu> python core/learning.py cycle --train train --validation validation --blind blind --memory learning.sqlite --out result
```
Only when emitted, use `python core/run.py input.cnf new.cert --learned-policy result/promoted-policy.json`. The loader accepts only the matching engine digest and allowlisted plans; its policy is configuration, never evidence. Linux learning invokes a fail-closed native execve/execveat filter and the existing verifier. No reference solver is imported or called from this path. This is not a security sandbox for arbitrary third-party binaries or a formal guarantee about what a modified kernel could implement internally.

`core/learning_compare.py` is separate offline benchmarking with matched input digest, CPU, per-arm solve and audit caps. Use the exact CORE 0.1.2 b31785f checkout and compile the pinned reference tools in the existing preparation script. Absent tools are explicitly unavailable. No results are imputed. The daily workflow does not run these offline references. Compare a separate prospective benchmark, not promotion panels. Coverage measured on the synthetic structural generator families does not imply unseen-family generalization.

The cron workflow remains inactive until enabled on the default branch. It restores the last successful scheduled SQLite artifact, then uses new seeds. Successful proof logs and policy artifacts are retained; no merge or deployment occurs. Preserve a durable backup if memory must outlive Actions retention.

The learning runner additionally checks the reviewed runtime-source manifest, system-library allowlist (no RPATH/RUNPATH), and the build's binary hashes before entering the audited native portfolio. Allowlist refreshes are explicit review events against the pinned structural baseline; a build attestation is local, not a signature against a malicious maintainer who edits both CI and the manifest. Hashes constrain provenance, not semantic behavior.
