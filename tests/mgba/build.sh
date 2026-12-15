#!/bin/sh
set -eu
cd "$(dirname "$0")"
# Use the same library and header configuration. See the ABI assertions in run.c.
: "${MGBA_INCLUDE:?Set MGBA_INCLUDE to the directory containing mgba/core/core.h}"
: "${MGBA_LIB:?Set MGBA_LIB to the directory containing libmgba}"
cc -O2 ${CPPFLAGS:-} -I"$MGBA_INCLUDE" run.c -L"$MGBA_LIB" -lmgba -Wl,-rpath,"$MGBA_LIB" -o run
