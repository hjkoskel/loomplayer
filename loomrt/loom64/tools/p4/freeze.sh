#!/bin/sh
# loom64: copy the built test program (p4.prg, its overlays, labels, map and bank list) into DIR, so runs
# can go on from it while the tree is rebuilt. GPLv2+.   tools/p4/freeze.sh DIR
cd "$(dirname "$0")/../.." || exit 1
B=../build/loom64
mkdir -p "$1/obj/p4/split"
cp $B/p4.prg $B/p4.prg.ovl $B/p4.lbl $B/p4.map "$1/" && cp $B/obj/p4/split/stubs.s.banks "$1/obj/p4/split/"
