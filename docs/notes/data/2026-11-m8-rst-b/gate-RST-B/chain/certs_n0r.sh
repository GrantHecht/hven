#!/usr/bin/env bash
# RST-B N0r certificate step (DEVIATIONS item 11): the same wrapper as certs_real.sh, BINARIES-n0r.txt in place of BINARIES.txt, arm N0r only.
# log: $RUN/logs/certs-n0r.log
source "$(dirname "$0")/env.sh"; source "$(dirname "$0")/cert_leg.sh"
export BIN=$RUN/BINARIES-n0r.txt
cert_leg $RUN/logs/certs-n0r.log --name N0r
