#!/usr/bin/env bash
# Derives the LANE-NLP5 H0 roster (DECLARATION-QPD-EXEC A-6) to stdout, from committed sources only:
#   - the five NLP5 problems and each one's CENSUS label: readings/stabe-cells.txt (blob ec8bc88e, DECL:360; PREFREEZE-GATES-r4
#     line 8), its `STAB-E NLP-46 nlp <problem> <label> ...` lines, in file order;
#   - cross-check: every tools/tasks_nlp5_x.tsv (blob a2508b8b, EXEC M-5) line of that problem has that label as its base label
#     (the text before the first `+`), and the problem sets are equal;
#   - H0 (A-6): "their census labels with no ens_member / x0_perturb_* keys, budget_facts 250000 and wall 300 s" -> label = the
#     census label, budget_facts column 250000, seed column `-` (no seed; runcells2 task-file format, tools/runcells2.py), and the
#     name <problem>__NLP-46__<label>__H0 (the NLP-46 naming of tasks_nlp5_x.tsv with member H0).  The wall is the I-25 table's.
#   derive_h0_roster.sh > legs/lane_nlp5/tasks_lane_nlp5_h0.tsv        (rc 2 on any check failure; nothing on stdout then)
set -euo pipefail
round=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
census="$round/readings/stabe-cells.txt"; nlp5="$round/tools/tasks_nlp5_x.tsv"
die() { echo "DERIVE-FAIL $*" >&2; exit 2; }
[ "$(git hash-object "$census")" = ec8bc88eae015e4de7c1fde27d6ddf9118a8a877 ] || die "readings/stabe-cells.txt is not blob ec8bc88e"
[ "$(git hash-object "$nlp5")" = a2508b8b33e49794fd80dc313c1f8006665776a3 ] || die "tools/tasks_nlp5_x.tsv is not blob a2508b8b"
lines=$(awk '$1=="STAB-E" && $2=="NLP-46" {print $4"\t"$5}' "$census")
[ "$(printf '%s\n' "$lines" | grep -c .)" = 5 ] || die "census has $(printf '%s\n' "$lines" | grep -c .) STAB-E NLP-46 lines, not 5"
[ "$(printf '%s\n' "$lines" | cut -f1 | sort)" = "$(cut -f2 "$nlp5" | sort -u)" ] || die "census NLP-46 problems != tasks_nlp5_x.tsv problems"
out=""
while IFS=$'\t' read -r p l; do
  case "$l" in ""|*+*|*ens_member*|*x0_perturb*) die "census label '$l' of $p is not a bare label" ;; esac
  bad=$(awk -F'\t' -v p="$p" -v l="$l" '$2==p { split($3, a, "+"); if (a[1] != l) print $1 }' "$nlp5" | head -1)
  [ -z "$bad" ] || die "tasks_nlp5_x.tsv $bad: base label != census label $l of $p"
  out+="${p}__NLP-46__${l}__H0"$'\t'"$p"$'\t'"$l"$'\t'250000$'\t'-$'\n'
done <<< "$lines"
printf '%s' "$out"
