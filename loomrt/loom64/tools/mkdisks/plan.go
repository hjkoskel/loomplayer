package main

import (
	"fmt"
	"os"
	"sort"
	"strings"
)

// planDoc writes the disk plan (mkdisks -plan): what each disk holds, for every disk format laid out.
type planDoc struct {
	res       map[resID]*resource
	playOrder []string
	plays     map[string][]visitNeeds
	engine    int
	overlays  int
}

// ranges: "1-8, 12, 20-21"
func ranges(ids []int) string {
	sort.Ints(ids)
	var parts []string
	for i := 0; i < len(ids); {
		j := i
		for j+1 < len(ids) && ids[j+1] == ids[j]+1 {
			j++
		}
		if j > i {
			parts = append(parts, fmt.Sprintf("%d-%d", ids[i], ids[j]))
		} else {
			parts = append(parts, fmt.Sprint(ids[i]))
		}
		i = j + 1
	}
	if len(parts) == 0 {
		return "-"
	}
	return strings.Join(parts, ", ")
}

func kb(blocks int) string { return fmt.Sprintf("%d KB", (blocks*254+512)/1024) }

func (p *planDoc) write(path string, layouts []*layout, formats []diskFormat) error {
	var b strings.Builder
	w := func(format string, a ...any) { fmt.Fprintf(&b, format, a...) }

	w("# loom64 disk plan\n\n")
	w("Written by `make disks` (`tools/mkdisks -plan`) with the disk images; do not edit by hand.\n")
	w("How the layout is made: [LOOM64PORT.md](../LOOM64PORT.md) section 5. A block is one sector, 254 bytes\n")
	w("of data. Resource numbers are the game's own (rooms, costumes, scripts, sounds).\n\n")

	// the resources, once
	w("## Resources\n\n| Type | Count | Unpacked | On disk (blocks) |\n|---|---|---|---|\n")
	total, totalBlocks := 0, 0
	for t := rtRoomLogic; t <= rtLast; t++ {
		n, u, bl := 0, 0, 0
		for _, r := range p.res {
			if r.typ == t {
				n++
				u += len(r.unpacked)
				bl += r.blocks()
			}
		}
		total += n
		totalBlocks += bl
		w("| %s | %d | %d KB | %d (%s) |\n", typeNames[t], n, (u+512)/1024, bl, kb(bl))
	}
	w("| **total** | %d | | **%d (%s)** |\n\n", total, totalBlocks, kb(totalBlocks))

	// the formats side by side
	w("## Formats compared\n\n| | " + strings.Join(names(formats), " | ") + " |\n|---|" + strings.Repeat("---|", len(formats)) + "\n")
	row := func(label string, f func(l *layout, fm diskFormat) string) {
		w("| %s |", label)
		for i, l := range layouts {
			w(" %s |", f(l, formats[i]))
		}
		w("\n")
	}
	row("drive", func(_ *layout, f diskFormat) string { return f.drive })
	row("blocks for resources per disk", func(l *layout, f diskFormat) string {
		return fmt.Sprintf("%d (disk 1: %d)", f.free-f.index-p.overlays, l.disks[0].cap)
	})
	row("disks", func(l *layout, _ diskFormat) string { return fmt.Sprint(len(l.disks)) })
	row("blocks used", func(l *layout, _ diskFormat) string {
		n := 0
		for _, d := range l.disks {
			n += d.used
		}
		return fmt.Sprint(n)
	})
	row("of which copies", func(l *layout, _ diskFormat) string { return fmt.Sprint(copyBlocks(l)) })
	for _, name := range p.playOrder {
		row("disk swaps, "+name, func(l *layout, _ diskFormat) string { return fmt.Sprint(l.swaps[name]) })
	}
	w("\nEvery disk also keeps %d blocks free for code overlays and some for its index (", p.overlays)
	for i, f := range formats {
		if i > 0 {
			w(", ")
		}
		w("%s: %d", f.name, f.index)
	}
	w(");\ndisk 1 keeps %d more for the engine. The first column is the format written (%s, `make disks`);\n", p.engine, formats[0].name)
	w("the others are layouts for comparison (`DISK_FORMAT=` chooses).\n\n")

	for i, l := range layouts {
		p.format(&b, l, formats[i])
	}
	return os.WriteFile(path, []byte(b.String()), 0o644)
}

func names(fs []diskFormat) []string {
	var out []string
	for _, f := range fs {
		out = append(out, f.name)
	}
	return out
}

func copyBlocks(l *layout) int {
	copies := map[resID]int{}
	for _, d := range l.disks {
		for id := range d.has {
			copies[id]++
		}
	}
	n := 0
	for id, c := range copies {
		n += (c - 1) * l.res[id].blocks()
	}
	return n
}

func (p *planDoc) format(b *strings.Builder, l *layout, f diskFormat) {
	w := func(format string, a ...any) { fmt.Fprintf(b, format, a...) }
	w("## %s: %d disks\n\n", f.name, len(l.disks))

	first := map[resID]int{} // the first disk that has a resource
	for _, d := range l.disks {
		for id := range d.has {
			if _, ok := first[id]; !ok {
				first[id] = d.n
			}
		}
	}
	idsOf := func(d *disk, typ int, copies bool) []int {
		var out []int
		for id := range d.has {
			if id.typ == typ && (first[id] != d.n) == copies {
				out = append(out, id.id)
			}
		}
		return out
	}
	// overview
	w("| Disk | Used | Rooms | Rooms copied here | Costumes | Scripts | Sounds |\n|---|---|---|---|---|---|---|\n")
	for _, d := range l.disks {
		w("| %d | %d of %d | %s | %s | %d | %d | %d |\n", d.n, d.used, d.cap, ranges(idsOf(d, rtRoomLogic, false)),
			ranges(idsOf(d, rtRoomLogic, true)), len(idsOf(d, rtCostume, false))+len(idsOf(d, rtCostume, true)),
			len(idsOf(d, rtScript, false))+len(idsOf(d, rtScript, true)),
			len(idsOf(d, rtSound, false))+len(idsOf(d, rtSound, true)))
	}
	w("\nA room is listed under the first disk that has it; later disks have copies, for later visits.\n\n")

	// each disk
	for _, d := range l.disks {
		per := map[int]int{}
		for id := range d.has {
			per[id.typ] += l.res[id].blocks()
		}
		w("### %s disk %d\n\n%d of %d blocks (%s): ", f.name, d.n, d.used, d.cap, kb(d.used))
		var parts []string
		for t := rtRoomLogic; t <= rtLast; t++ {
			if per[t] > 0 {
				parts = append(parts, fmt.Sprintf("%s %d", typeNames[t], per[t]))
			}
		}
		w("%s.\n\n", strings.Join(parts, ", "))
		w("| Contents | First on this disk | Copies (also on an earlier disk) |\n|---|---|---|\n")
		line := func(label string, typ int) {
			a, c := idsOf(d, typ, false), idsOf(d, typ, true)
			if len(a)+len(c) > 0 {
				w("| %s | %s | %s |\n", label, ranges(a), ranges(c))
			}
		}
		line("rooms (logic, background, objects)", rtRoomLogic)
		line("costumes", rtCostume)
		line("scripts", rtScript)
		line("sounds", rtSound)
		line("shared verb images", rtVerbImage)
		line("resident data", rtResident)
		w("\n")
	}

	// the playthroughs over the disks
	for _, name := range p.playOrder {
		ch := l.walks[name]
		w("### Disk changes in the %s playthrough (%d)\n\n", name, len(ch))
		if len(ch) == 0 {
			w("None.\n\n")
			continue
		}
		visits := p.plays[name]
		w("| Room visit | Entering room | Disk |\n|---|---|---|\n")
		for _, c := range ch {
			w("| %d of %d | %d | %d -> %d |\n", c.visit+1, len(visits), c.room, c.from, c.to)
		}
		w("\n")
	}
}
