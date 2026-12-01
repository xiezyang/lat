#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
set -eu
emulator=$(readlink -f "$1")
source_file=$(readlink -f "$2")
arch=$3
if ! command -v nasm >/dev/null 2>&1 || ! command -v ld.lld >/dev/null 2>&1; then
    echo 'SKIP: nasm and ld.lld are required'
    exit 77
fi
workdir=$(mktemp -d)
trap 'rm -rf "$workdir"' EXIT HUP INT TERM
case "$arch" in
    i386) format=elf32; emulation=elf_i386 ;;
    x86_64) format=elf64; emulation=elf_x86_64 ;;
    *) echo "Unsupported architecture: $arch" >&2; exit 2 ;;
esac
nasm -f "$format" "$source_file" -o "$workdir/guest.o"
ld.lld -m "$emulation" -static "$workdir/guest.o" -o "$workdir/guest"
# Hardware extended-precision instructions require a 6600 model/host. The
# ordinary integration invocation uses the helper path unless explicitly set.
float80=${LATX_TEST_FLOAT80:-0}
stacks=0
fast_modes=0
if [ "$float80" != 0 ]; then
    stacks='0 1'
    fast_modes='0 0x1fffffffff'
fi
for stack in $stacks; do
    for fast in $fast_modes; do
        LATX_AOT=0 LATX_KZT=0 LATX_MT=0 LATX_SOFTFPU=2 \
            LATX_SOFTFPU_FAST=$fast LATX_FLOAT80=$float80 LATX_STACK=$stack \
            LATX_128CAL=0 timeout 30 "$emulator" "$workdir/guest"
        echo "PASS: $arch x87 state stack=$stack fast=$fast float80=$float80"
    done
done
