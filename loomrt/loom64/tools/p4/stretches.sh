#!/bin/sh
# loom64: the three timing stretches of the Practice playthrough (room 9, room 34, late: 300 ticks each),
# in parallel, against the playthrough's references. GPLv2+.
#   tools/p4/stretches.sh P4.PRG OUTDIR [PEEK settings in the environment pass through]
# Prints each stretch's result line, its "composed:" line (field 5: C64 seconds) and its pictures' compare.
cd "$(dirname "$0")/../.." || exit 1
P=$1; O=$2
F=../build/loom64/full/practice
mkdir -p "$O"
rot() { python3 -c "import struct,sys;f=int(sys.argv[1]);r=open('$F/rots.bin','rb').read();print(0xFF000000 if f<=1 else struct.unpack_from('<I',r,4*(f-2))[0])" "$1"; }
for a in 28309 49015 63647; do
	b=$((a + 299)); d=$O/s$a; rm -rf "$d"; mkdir -p "$d"
	python3 tools/vice/p3.py --p4 --progress 50 --from $a $(rot $a) "$P" $F/replay.bin $F/ref.trace \
		../build/loom64/loom.l64src "$d" $b $(cat ../build/loom64/disks/disks.list) > "$d/run.log" 2>&1 &
done
wait
for a in 28309 49015 63647; do
	echo "== $a"; grep -h "composed:" "$O/s$a/run.log" | head -1; tail -2 "$O/s$a/run.log"
	# the pictures: every 10th tick's VIC-II state against loomrt's (not for a build that composes otherwise
	# than loomrt, gfx_motion: NOVIC=1)
	[ -n "$NOVIC" ] || python3 tools/p4/viccmp.py --subset $F/ref.vic "$O/s$a/c64.vic" 2>&1 | tail -1 | sed 's/^/pictures: /'
done
