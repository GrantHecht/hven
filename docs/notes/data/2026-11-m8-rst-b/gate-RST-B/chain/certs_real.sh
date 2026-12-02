#!/usr/bin/env bash
# The real RST-B certificate step through the wrapper. usage: certs_real.sh   (log: $RUN/logs/certs-all-r2.log)
source "$(dirname "$0")/env.sh"; source "$(dirname "$0")/cert_leg.sh"
cert_leg $RUN/logs/certs-all-r2.log
