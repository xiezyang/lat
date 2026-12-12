#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
set -eu
emulator=$(readlink -f "$1")
source_file=$(readlink -f "$2")
save_restore_file=$(readlink -f "$3")
exceptions_file=$(readlink -f "$4")
case "$5" in
    i386) format=elf32; emulation=elf_i386 ;;
    x86_64) format=elf64; emulation=elf_x86_64 ;;
    *) echo "Unsupported architecture: $5" >&2; exit 2 ;;
esac
if [ "${LATX_TEST_HARD_FLOAT80:-0}" != 1 ]; then
    echo 'SKIP: set LATX_TEST_HARD_FLOAT80=1 on 6600 hardware'
    exit 77
fi
if ! command -v nasm >/dev/null 2>&1 || ! command -v ld.lld >/dev/null 2>&1; then
    echo 'SKIP: nasm and ld.lld are required'
    exit 77
fi
workdir=$(mktemp -d)
trap 'rm -rf "$workdir"' EXIT HUP INT TERM
# Do not set LATX_STACK: the new mode must select the hardware stack.
set -- env -i HOME="$workdir" PATH="$PATH" LC_ALL=C LATX_AOT=0 LATX_KZT=0 \
    LATX_SOFTFPU=0 LATX_SOFTFPU_FAST=0 LATX_FLOAT80=0 LATX_HARD_FLOAT80=1
for fputag in 0 1; do
    nasm -f "$format" -DTEST_FPUTAG="$fputag" "$source_file" \
        -o "$workdir/guest.o"
    ld.lld -m "$emulation" -static "$workdir/guest.o" -o "$workdir/guest"
    timeout 30 "$@" LATX_FPUTAG="$fputag" "$emulator" "$workdir/guest"
    timeout 30 "$@" LATX_FPUTAG="$fputag" LATX_VPAES=1 \
        "$emulator" "$workdir/guest"
done

# Check the saved bytes and restore independently constructed stack images.
for case_id in 0 1; do
    nasm -f "$format" -DTEST_CASE="$case_id" "$save_restore_file" \
        -o "$workdir/save-restore.o"
    ld.lld -m "$emulation" -static "$workdir/save-restore.o" \
        -o "$workdir/save-restore"
    timeout 30 "$@" LATX_FPUTAG=1 "$emulator" "$workdir/save-restore"
done

# Only the denormal case still raises SIGFPE at WAIT, after printing P.
ulimit -c 0
for case_id in 0 1 2 3 4 5; do
    nasm -f "$format" -DTEST_CASE="$case_id" "$exceptions_file" \
        -o "$workdir/exceptions.o"
    ld.lld -m "$emulation" -static "$workdir/exceptions.o" \
        -o "$workdir/exceptions"
    rc=0
    timeout 30 "$@" LATX_FPUTAG=0 "$emulator" "$workdir/exceptions" \
        >"$workdir/exception.out" 2>"$workdir/exception.err" || rc=$?
    expected_rc=0
    if [ "$case_id" = 2 ]; then
        expected_rc=136
    fi
    if [ "$rc" != "$expected_rc" ] || [ "$(cat "$workdir/exception.out")" != P ]; then
        echo "FAILED: exception case $case_id, exit $rc" >&2
        cat "$workdir/exception.err" >&2
        exit 1
    fi
done

# Nonzero legacy settings must fail before guest code can run.
for conflicting in LATX_SOFTFPU=1 LATX_SOFTFPU_FAST=1 LATX_FLOAT80=1; do
    if timeout 30 "$@" "$conflicting" "$emulator" "$workdir/guest" \
        >"$workdir/rejected" 2>&1; then
        echo "FAILED: accepted conflicting $conflicting" >&2
        exit 1
    fi
    grep -q 'LATX_HARD_FLOAT80 requires' "$workdir/rejected"
done
