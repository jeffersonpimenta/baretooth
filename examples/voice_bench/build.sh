#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# Additional permission under AGPL section 7: see ADDITIONAL-PERMISSION.md
# builds the example for one chip with ESP-IDF v5.5.5 into build-<target>, or build-<target>-ag for the Audio Gateway
# usage: build.sh esp32c3|esp32s3|esp32c6 [ag] [AA:BB:CC:DD:EE:FF to page first]; more options (docs/voice-bench.md) in
# VOICE_BENCH_OPTS, e.g. VOICE_BENCH_OPTS="-DVOICE_BENCH_WB=0 -DVOICE_BENCH_SCO=1"
# uses the ESP-IDF environment already exported (idf.py on PATH), else activates v5.5.5 as installed by the ESP-IDF Installation Manager
set -e
cd "$(dirname "$0")"
target=${1:?target}
shift
ag=
if [ "${1:-}" = ag ]; then
    ag=-ag
    shift
fi
if ! command -v idf.py >/dev/null; then
    while IFS= read -r kv; do export "$kv"; done < <(bash "$HOME/.espressif/tools/activate_idf_v5.5.5.sh" -e)
    export PATH="$IDF_PYTHON_ENV_PATH/bin:$IDF_PATH/tools:$PATH"
fi
# the S3 needs the Xtensa toolchain on PATH; an environment set up for RISC-V targets only may lack it
# (install: python $IDF_PATH/tools/idf_tools.py install xtensa-esp-elf)
if ! command -v xtensa-esp32s3-elf-gcc >/dev/null; then
    for xt in "$HOME"/.espressif/tools/xtensa-esp-elf/*/xtensa-esp-elf/bin; do :; done # the newest, if any
    [ -d "$xt" ] && export PATH="$xt:$PATH"
fi
idf.py -B "build-$target$ag" -DIDF_TARGET="$target" -DSDKCONFIG="build-$target$ag/sdkconfig" \
    ${ag:+-DVOICE_BENCH_AG=1} ${1:+-DVOICE_BENCH_PEER=$1} ${VOICE_BENCH_OPTS:-} build
