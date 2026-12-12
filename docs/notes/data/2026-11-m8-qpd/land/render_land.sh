#!/usr/bin/env bash
# land/render_land.sh <SHIP-token> <landing-sha> [out]   (DECLARATION-QPD-EXEC M-15)
# Writes the LAND round from land/round.toml.in: the token selects one row of land/SUBSTITUTIONS.tsv, the landing sha fills
# @LANDING_SHA@; nothing else changes.  Refuses (rc 2) an unknown token, a sha that is not 40 lowercase hex, an existing output,
# or any '@' token left in the output.  Prints the sha256 of the template, the table and the output.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
tok=${1:?token}; land=${2:?landing sha}; out=${3:-$here/round.toml}
[[ $land =~ ^[0-9a-f]{40}$ ]] || { echo "RENDER rc=2 BAD-SHA $land" >&2; exit 2; }
[[ -e $out ]] && { echo "RENDER rc=2 EXISTS $out" >&2; exit 2; }
row=$(awk -F'\t' -v t="$tok" '!/^#/ && $1==t' "$here/SUBSTITUTIONS.tsv")
[[ -n $row && $(printf '%s\n' "$row" | wc -l) -eq 1 ]] || { echo "RENDER rc=2 TOKEN $tok" >&2; exit 2; }
IFS=$'\t' read -r _t arm sha opts <<<"$row"
t=$(<"$here/round.toml.in")
t=${t//@SHIP_ARM@/$arm}; t=${t//@SHIP_SHA@/$sha}; t=${t//@SHIP_OPTIONS@/$opts}; t=${t//@LANDING_SHA@/$land}
if grep -q '@[A-Z_]*@' <<<"$t"; then echo "RENDER rc=2 UNSUBSTITUTED" >&2; exit 2; fi
printf '%s\n' "$t" > "$out"
echo "RENDER token=$tok arm=$arm ship_sha=$sha landing_sha=$land template_sha256=$(sha256sum <"$here/round.toml.in" | cut -d' ' -f1) table_sha256=$(sha256sum <"$here/SUBSTITUTIONS.tsv" | cut -d' ' -f1) out=$out out_sha256=$(sha256sum <"$out" | cut -d' ' -f1)"
