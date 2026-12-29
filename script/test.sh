#!/bin/bash
# Run DspTests split across processes: script/test.sh [shards] [gtest args...]
# Prints each shard's failures and one total; exits non-zero if any shard fails.
set -u
root="$(cd "$(dirname "$0")/.." && pwd)"
bin="$root/build/test/DspTests_artefacts/Release/DspTests"
shards="${1:-4}"; shift || true
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
pids=()
for ((i = 0; i < shards; ++i)); do
  GTEST_TOTAL_SHARDS=$shards GTEST_SHARD_INDEX=$i \
    "$bin" --gtest_brief=1 "$@" >"$out/$i.log" 2>&1 &
  pids+=($!)
done
status=0
for i in "${!pids[@]}"; do
  wait "${pids[$i]}" || { status=1; echo "--- shard $i failed"; grep -B8 'FAILED' "$out/$i.log" || tail -20 "$out/$i.log"; }
done
awk '/PASSED/ {n += $4} END {print n " tests passed"}' "$out"/*.log
[ $status = 0 ] || echo "FAILED: see the shards above"
exit $status
