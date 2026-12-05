#!/usr/bin/env bash
# Rehearsal of legs/freeze_write.py and legs/freeze_check.py (DECLARATION-QPD-EXEC M-7).  Synthetic: a throwaway git repo
# under $1 holding a byte copy of round.toml; never the real FREEZE.json.  Pinned interpreter + PYTHONPATH = kit export.
# p6b copy (KIT RE-PIN, DECLARATION-QPD-EXEC-KITPIN.md): rehearse_freeze.sh (kept unedited, evidence of rehearse_freeze.log) with the
# old KIT-TREE literal d9b02673 replaced by the pinned d87a6d8c in w1v and w4 (w4's sed otherwise hits the KIT RE-PIN note's
# 'old KIT-TREE' line, which freeze_write.py does not read); PYTHONPATH = kit-p6b-qpd-1a1a0c1.  Every case unchanged.
set -uo pipefail
work=${1:?scratch dir}; legs=$(cd "$(dirname "$0")/../.." && pwd); round=$legs/../round.toml; instr=$legs/../INSTRUMENTS.txt
PY=${PY:?pinned python}; pass=0; n=0
expect() {  # expect <id> <want-rc> <want-token|-> <desc> -- cmd...
  local id=$1 want=$2 tok=$3 desc=$4; shift 5
  out=$("$@" 2>&1); rc=$?; last=$(printf '%s\n' "$out" | grep '^RESULT' | tail -1)
  n=$((n+1)); ok=0
  if [ "$rc" = "$want" ] && { [ "$tok" = - ] || [[ $last == *" $tok" ]]; }; then ok=1; pass=$((pass+1)); fi
  echo "CASE $id expect rc=$want $tok got rc=$rc [$last] $([ $ok = 1 ] && echo PASS || echo FAIL) -- $desc"
}
rm -rf "$work"; mkdir -p "$work/repo"; cd "$work/repo"; git init -q .; cp "$round" round.toml; cp "$instr" INSTRUMENTS.txt
git add round.toml INSTRUMENTS.txt; git -c user.name=r -c user.email=r@x commit -q -m freeze; c=$(git rev-parse HEAD)
W="$PY $legs/freeze_write.py"; C="$PY $legs/freeze_check.py"
expect c0 2 FREEZE "freeze_check: FREEZE.json absent" -- $C round.toml
expect w1 0 - "freeze_write: writes FREEZE.json; round-trips through load_freeze" -- $W round.toml $c --instruments INSTRUMENTS.txt --repo .
expect w1v 0 - "the written file equals the inputs (commit_utc = committer time, config/raw sha = kit loader)" -- \
  $PY -c "
import json,sys,subprocess,datetime
from pathlib import Path
from hvb.config.load import load_round
d=json.load(open('FREEZE.json')); lr=load_round(Path('round.toml'))
ct=int(subprocess.check_output(['git','show','-s','--format=%ct','$c']))
want=datetime.datetime.fromtimestamp(ct,datetime.timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ')
ok=d['config_sha256']==lr.config_sha256 and d['raw_sha256']==lr.raw_sha256 and d['round_id']==lr.round.round.id and d['commit_utc']==want and d['kit_tree']=='d87a6d8c6f959705499cfb10b36c21ab3fb267ff'
print('RESULT verify rc=%d'%(0 if ok else 1)); sys.exit(0 if ok else 1)"
expect c1 0 - "freeze_check: the written FREEZE.json is accepted" -- $C round.toml
expect w2 2 FREEZE-EXISTS "freeze_write: an existing FREEZE.json is refused, never overwritten" -- $W round.toml $c --instruments INSTRUMENTS.txt --repo .
cp FREEZE.json FREEZE.good
python3 -c "import json;d=json.load(open('FREEZE.good'));d['config_sha256']='0'*64;open('FREEZE.json','w').write(json.dumps(d))"
expect c2 2 FREEZE "freeze_check: config sha edited" -- $C round.toml
python3 -c "import json;d=json.load(open('FREEZE.good'));d['kit_tree']='1'*40;open('FREEZE.json','w').write(json.dumps(d))"
expect c3 2 FREEZE "freeze_check: kit tree edited" -- $C round.toml
python3 -c "import json;d=json.load(open('FREEZE.good'));d['extra']='x';open('FREEZE.json','w').write(json.dumps(d))"
expect c4 2 FREEZE "freeze_check: extra field (strict FreezeInfo)" -- $C round.toml
python3 -c "import json;d=json.load(open('FREEZE.good'));d['raw_sha256']='0'*64;open('FREEZE.json','w').write(json.dumps(d))"
expect c5 2 FREEZE "freeze_check: raw sha edited" -- $C round.toml
cp FREEZE.good FREEZE.json; printf '\n# edit\n' >> round.toml
expect c6 2 FREEZE "freeze_check: live round file edited after the freeze" -- $C round.toml
rm FREEZE.json
expect w3 2 FREEZE-INPUT "freeze_write: round file differs from its committed bytes" -- $W round.toml $c --instruments INSTRUMENTS.txt --repo .
git checkout -q round.toml; sed -i 's/KIT-TREE d87a6d8c6f959705499cfb10b36c21ab3fb267ff/KIT-TREE 2222222222222222222222222222222222222222/' INSTRUMENTS.txt
expect w4 2 FREEZE-INPUT "freeze_write: export tree != INSTRUMENTS.txt KIT-TREE" -- $W round.toml $c --instruments INSTRUMENTS.txt --repo .
echo "RESULT rehearse_freeze rc=$([ $pass = $n ] && echo 0 || echo 1) cases=$n pass=$pass (synthetic)"
[ $pass = $n ]
