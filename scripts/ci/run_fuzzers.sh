#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2025-2026 Sami Mäkinen
#
# Runs every fuzz target of a KNX_BUILD_FUZZERS build, as many at a time as
# there are processors, starting from fuzz/corpus. New inputs go to
# <build>/fuzz-corpus and failing ones to <build>/fuzz-findings.
#
#   scripts/ci/run_fuzzers.sh <build directory> <seconds per target> [target...]
set -eu

build=$1
seconds=$2
shift 2
root=$(cd "$(dirname "$0")/../.." && pwd)
[ $# -gt 0 ] || set -- $(cd "$root/fuzz/corpus" && ls)

mkdir -p "$build/fuzz-findings" "$build/fuzz-logs"
export build seconds root
export UBSAN_OPTIONS="${UBSAN_OPTIONS:-print_stacktrace=1}"

status=0
printf '%s\n' "$@" | xargs -P "$(nproc)" -I{} sh -c '
    mkdir -p "$build/fuzz-corpus/{}"
    if "$build/{}" -max_total_time="$seconds" -timeout=10 -rss_limit_mb=2048 -max_len=1024 \
        -artifact_prefix="$build/fuzz-findings/{}-" \
        "$build/fuzz-corpus/{}" "$root/fuzz/corpus/{}" > "$build/fuzz-logs/{}.log" 2>&1
    then
        echo "ok    {}: $(grep -E "^#[0-9]+.*DONE" "$build/fuzz-logs/{}.log")"
    else
        echo "FAIL  {}"
        grep -v "^#" "$build/fuzz-logs/{}.log" | tail -n 60
        exit 1
    fi' || status=1
exit $status
