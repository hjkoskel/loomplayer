#!/bin/sh
# loom64 step 6 (LOOM64PLAYABLE.md), the PC part: a whole playthrough to the credits. loomrt's trace and
# C64-mode VIC-II states (every EVERY-th tick), the replay made from them, then loom64's engine and compose
# on the PC (tools/p3/host.c) through the same ticks; the traces and the VIC-II states must be equal.
#   fullhost.sh NAME INPUT FRAMES OUTDIR [EVERY (default 10)]
# Run from loom64/ after `make ../build/loom64/p3/p3host ../build/loom64/loom.l64res`. GPLv2+.
set -e
name=$1 input=$2 frames=$3 out=$4 every=${5:-10}
rt=../build
mkdir -p "$out"
$rt/loomrun ../../originalLoom --frames "$frames" --input "$input" --sound adlib --trace "$out/ref.trace" \
	--l64timer "$out/ref.timer" >/dev/null
python3 tools/p3/replay.py "$input" "$out/ref.trace" "$out/ref.timer" "$frames" "$out/replay.bin"
$rt/loomrun ../../originalLoom --frames "$frames" --input "$input" --sound adlib \
	--c64 $rt/c64/loom.c64pak --vic-every "$every" "$out/ref.vic" >/dev/null
P4_VIC="$out/host.vic" P4_VIC_EVERY="$every" ../build/loom64/p3/p3host ../build/loom64/loom.l64res "$out/replay.bin" \
	"$out/host.trace" | tail -1
echo "$name: trace"
python3 tools/p3/compare.py ../build/loom64/loom.l64src "$out/ref.trace" "$out/host.trace" "$frames"
echo "$name: VIC-II states"
python3 tools/p4/viccmp.py "$out/ref.vic" "$out/host.vic"
