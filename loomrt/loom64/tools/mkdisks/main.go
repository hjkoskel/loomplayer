// mkdisks - builds loom64's disk images from loomrt's outputs (LOOM64PORT.md section 5):
//   - the game's logic, z-planes and costume structure (tools/l64export: loom.l64src),
//   - the C64 graphics (tools/c64conv: loom.c64pak),
//   - the SID sounds (sidconv -l64: loom.snd),
//   - which room uses what, in playing order (loomrun --resuse, one log per playthrough).
//
// Every resource becomes its C64 form (forms.go), LZ-packed, and is written as a sector chain
// without a directory entry. Each disk's index (a chain from 17/0, writeDisk) lists every resource:
// where its chain starts on this disk, or which disk to ask for. The output is derived from the game data:
// keep it local. GPLv2+.
package main

import (
	"encoding/binary"
	"flag"
	"fmt"
	"os"
	"path/filepath"
	"sort"
	"strings"

	"loom64/tools/d64"
)

func main() {
	l64src := flag.String("logic", "", "loom.l64src (loomrt tools/l64export)")
	pakPath := flag.String("pack", "", "loom.c64pak (loomrt tools/c64conv)")
	sndPath := flag.String("sounds", "", "loom.snd (loomrt sidconv -l64)")
	uses := flag.String("uses", "", "loomrun --resuse logs, comma separated; the first decides the disk order")
	out := flag.String("out", "", "directory for loom64-N.d81 (or .d64)")
	formatName := flag.String("format", "d81", "d81 (1581, loom64's drive) or d64 (1541)")
	boot := flag.String("boot", "", "the PRG disk 1 boots (\"LOOM64\")")
	engineBlocks := flag.Int("engine", 200, "blocks kept free on disk 1 for the engine")
	overlayBlocks := flag.Int("overlays", 48, "blocks kept free on every disk for code overlays")
	flag.BoolVar(&homeBundles, "homes", true, "every room's home disk also gets everything any visit of it used")
	flag.StringVar(&dumpPath, "dump", "", "also write every resource, unpacked and as stored, into one file (the engine's PC build reads it: tools/p3/host.c)")
	flag.StringVar(&sizesPath, "sizes", "", "also write every resource's sizes (lines: type id unpacked stored; type 0: costume cel offset bytes), for tools/memplan.py")
	planPath := flag.String("plan", "", "also write a disk plan (Markdown): the D64 layout's contents, and the layout D81 disks would get")
	verbs := flag.String("verbs", "all", "verb images: all (every object image that can be one) or seen (only those the playthroughs show)")
	flag.Parse()
	if *l64src == "" || *pakPath == "" || *sndPath == "" || *uses == "" || *out == "" {
		flag.Usage()
		os.Exit(2)
	}
	format := formatD81
	switch *formatName {
	case "d81":
	case "d64":
		format = formatD64
	default:
		fmt.Fprintln(os.Stderr, "mkdisks: -format d81 or d64")
		os.Exit(2)
	}
	if err := run(*l64src, *pakPath, *sndPath, strings.Split(*uses, ","), *out, *boot, *engineBlocks, *overlayBlocks, *verbs, *planPath, format); err != nil {
		fmt.Fprintln(os.Stderr, "mkdisks:", err)
		os.Exit(1)
	}
}

var sizesPath, dumpPath string

// diskFormat: free blocks of an empty disk (outside its directory track), and those kept for the
// index chain (checked when written)
type diskFormat struct {
	name, drive string
	free, index int
	geo         d64.Geometry
}

var (
	formatD81 = diskFormat{"D81", "1581, 80 tracks, 800 KB", 3160, 40, d64.D81}
	formatD64 = diskFormat{"D64", "1541, 35 tracks, 170 KB a side", 664, 24, d64.D64}
	// every disk's index starts here (the loader's one fixed place)
	indexAt = d64.Pos{T: 17, S: 0}
)

func run(l64src, pakPath, sndPath string, usePaths []string, outDir, bootPath string, engineBlocks, overlayBlocks int, verbMode, planPath string, format diskFormat) error {
	g, err := readLogic(l64src)
	if err != nil {
		return err
	}
	p, err := readPack(pakPath)
	if err != nil {
		return err
	}
	snd, err := readSounds(sndPath)
	if err != nil {
		return err
	}
	var plays []*usage
	playNames := map[*usage]string{}
	var playOrder []string
	for _, path := range usePaths {
		u, err := readUsage(path)
		if err != nil {
			return err
		}
		plays = append(plays, u)
		name := strings.TrimSuffix(filepath.Base(path), filepath.Ext(path))
		playNames[u] = name
		playOrder = append(playOrder, name)
	}

	// verb images: every object image that can become one (or only those seen); an image several
	// rooms have is a resource of its own, numbered, the others stay with their room
	hashRooms := map[uint32]map[int]bool{}
	for k, h := range g.hashes {
		if hashRooms[h] == nil {
			hashRooms[h] = map[int]bool{}
		}
		hashRooms[h][k[0]] = true
	}
	vimgID := map[uint32]int{}
	var vimgOrder []uint32
	roomVerbs := map[int]map[int]verbRef{} // room -> objNr -> verb image
	ownVerbs, seenVerbs := 0, 0
	addVerb := func(room, obj int) {
		h, ok := g.hashes[[2]int{room, obj}]
		if !ok || p.vimgs[h] == nil {
			return
		}
		if roomVerbs[room] == nil {
			roomVerbs[room] = map[int]verbRef{}
		}
		if _, done := roomVerbs[room][obj]; done {
			return
		}
		if len(hashRooms[h]) == 1 {
			roomVerbs[room][obj] = verbRef{-1, p.vimgs[h]}
			ownVerbs++
			return
		}
		id, ok := vimgID[h]
		if !ok {
			id = len(vimgOrder)
			vimgID[h] = id
			vimgOrder = append(vimgOrder, h)
		}
		roomVerbs[room][obj] = verbRef{id, nil}
	}
	for _, u := range plays { // seen first: they get the low numbers
		for _, v := range u.visits {
			room := v.room
			var objs []int
			for o := range v.verbs {
				objs = append(objs, o)
			}
			sort.Ints(objs)
			for _, o := range objs {
				addVerb(room, o)
			}
		}
	}
	for _, m := range roomVerbs {
		seenVerbs += len(m)
	}
	if verbMode == "all" {
		var keys [][2]int
		for k := range g.hashes {
			keys = append(keys, k)
		}
		sort.Slice(keys, func(i, j int) bool {
			return keys[i][0] < keys[j][0] || keys[i][0] == keys[j][0] && keys[i][1] < keys[j][1]
		})
		for _, k := range keys {
			addVerb(k[0], k[1])
		}
	} else if verbMode != "seen" {
		return fmt.Errorf("-verbs: all or seen")
	}
	if len(vimgOrder) > 256 {
		return fmt.Errorf("%d verb images, the index holds 256", len(vimgOrder))
	}

	// every resource in its C64 form
	res := map[resID]*resource{}
	add := func(r *resource) { res[r.resID] = r }
	var rooms []int
	for room := range g.rooms {
		rooms = append(rooms, room)
	}
	sort.Ints(rooms)
	for _, room := range rooms {
		core, locals, err := roomSplit(room, g.rooms[room].data)
		if err != nil {
			return err
		}
		add(packed(resID{rtRoomLogic, room}, core))
		if locals != nil {
			add(locals)
		}
		c := p.rooms[room]
		if c == nil {
			return fmt.Errorf("room %d: not in the C64 pack", room)
		}
		bg, err := roomBG(room, c, g.masks[room])
		if err != nil {
			return err
		}
		add(bg)
		ro, err := roomObjects(room, p, g, roomVerbs[room])
		if err != nil {
			return err
		}
		add(ro)
	}
	// cels in the order the game first draws them (the practice playthrough first), and per room
	celOrder := map[[2]int]int{}
	roomCels := map[int][][2]int{}
	roomCelSeen := map[[2]int]bool{}
	for _, u := range plays {
		for _, k := range u.order {
			if _, ok := celOrder[k]; !ok {
				celOrder[k] = len(celOrder)
			}
		}
		for room, ks := range u.cels {
			for _, k := range ks {
				if !roomCelSeen[[2]int{room, k[0]<<16 | k[1]}] {
					roomCelSeen[[2]int{room, k[0]<<16 | k[1]}] = true
					roomCels[room] = append(roomCels[room], k)
				}
			}
		}
	}
	missingCels := 0
	records := map[int]map[int]int{}
	for id, c := range g.costumes {
		r, missing, rec, err := costumeForm(id, c, p, celOrder)
		if err != nil {
			return err
		}
		missingCels += missing
		records[id] = rec
		add(r)
	}
	for _, room := range rooms {
		cl, err := roomCelList(room, roomCels[room], records)
		if err != nil {
			return err
		}
		add(cl)
	}
	for id, s := range g.scripts {
		add(packed(resID{rtScript, id}, s))
	}
	// the SID sounds are all on disk 1, with the resident data: the C64 unpacks them into the REU at boot
	// (the driver reads them from there in small pieces while they play), so no room bundle copies them
	var bootSounds []*resource
	ids := map[int]bool{}
	for id := range snd.blobs {
		ids[id] = true
	}
	for _, id := range sortedInts(ids) {
		r := packed(resID{rtSound, id}, snd.blobs[id])
		add(r)
		bootSounds = append(bootSounds, r)
	}
	for i, h := range vimgOrder {
		v := p.vimgs[h]
		add(packed(resID{rtVerbImage, i}, append([]byte{byte(v.wc), byte(v.hc)}, v.data...)))
	}
	colours := append(append(append([]byte(nil), p.ega...), p.pal...), colourRanks(p.pal)...)
	resident := []*resource{packed(resID{rtResident, 0}, p.font), packed(resID{rtResident, 1}, colours),
		packed(resID{rtResident, 2}, g.objects), packed(resID{rtResident, 3}, snd.driver)}
	if g.charW == nil {
		return fmt.Errorf("the logic source has no charset widths (CHRW): rebuild it with l64export")
	}
	resident = append(resident, packed(resID{rtResident, 4}, g.charW), packed(resID{rtResident, 5}, g.charRows))
	for _, r := range resident {
		add(r)
	}
	resident = append(resident, bootSounds...)

	if dumpPath != "" {
		// "L64RES1\0", then per resource: u8 type, u8 id, u32 unpacked length, u32 stored length, the
		// bytes of each; then a 0 type
		b := []byte("L64RES1\x00")
		for _, id := range sortedIDs(keys(res)) {
			r := res[id]
			b = append(b, byte(id.typ), byte(id.id))
			b = binary.LittleEndian.AppendUint32(b, uint32(len(r.unpacked)))
			b = binary.LittleEndian.AppendUint32(b, uint32(len(r.stored)))
			b = append(append(b, r.unpacked...), r.stored...)
		}
		if err := os.WriteFile(dumpPath, append(b, 0), 0o644); err != nil {
			return err
		}
	}

	typeOf := map[int]int{tCostume: rtCostume, tScript: rtScript} // (sounds: on disk 1, read at boot)
	if sizesPath != "" {
		var lines []string
		for _, id := range sortedIDs(keys(res)) {
			r := res[id]
			lines = append(lines, fmt.Sprintf("%d %d %d %d", id.typ, id.id, len(r.unpacked), len(r.stored)))
		}
		// cels: "0 costume offset bytes" (type 0); a costume's structure is its size minus its cels
		var cels [][2]int
		for k := range celSizes {
			cels = append(cels, k)
		}
		sort.Slice(cels, func(i, j int) bool {
			return cels[i][0] < cels[j][0] || cels[i][0] == cels[j][0] && cels[i][1] < cels[j][1]
		})
		for _, k := range cels {
			lines = append(lines, fmt.Sprintf("0 %d %d %d", k[0], k[1], celSizes[k]))
		}
		if err := os.WriteFile(sizesPath, []byte(strings.Join(lines, "\n")+"\n"), 0o644); err != nil {
			return err
		}
	}
	// what a visit needs: the room's data, its shared verb images, and what the visit used
	needs := func(room int, uses map[[2]int]bool) []resID {
		set := map[resID]bool{}
		if g.rooms[room] != nil {
			set[resID{rtRoomLogic, room}] = true
			if res[resID{rtRoomLocals, room}] != nil {
				set[resID{rtRoomLocals, room}] = true
			}
			set[resID{rtRoomBG, room}] = true
			set[resID{rtRoomObj, room}] = true
			set[resID{rtCelList, room}] = true
			for _, v := range roomVerbs[room] {
				if v.shared >= 0 {
					set[resID{rtVerbImage, v.shared}] = true
				}
			}
		}
		for k := range uses {
			if k[0] == tRoom {
				continue
			}
			if id := (resID{typeOf[k[0]], k[1]}); res[id] != nil {
				set[id] = true
			}
		}
		return sortedIDs(set)
	}
	playNeeds := map[string][]visitNeeds{}
	for _, u := range plays {
		for _, v := range u.visits {
			playNeeds[playNames[u]] = append(playNeeds[playNames[u]], visitNeeds{v.room, needs(v.room, v.uses)})
		}
	}
	// bundles: what each room needs over all visits
	bundle := map[int][]resID{}
	inBundle := map[resID]bool{}
	otherRooms := map[int]bool{}
	allVisited := map[int]bool{}
	for _, u := range plays {
		for _, v := range u.visits {
			allVisited[v.room] = true
		}
	}
	bundleRooms := append([]int(nil), rooms...) // and visited "rooms" without data (0 at boot): only their uses
	for room := range allVisited {
		if g.rooms[room] == nil {
			bundleRooms = append(bundleRooms, room)
		}
	}
	for _, room := range bundleRooms {
		set := map[resID]bool{}
		if g.rooms[room] != nil {
			set[resID{rtRoomLogic, room}] = true
			if res[resID{rtRoomLocals, room}] != nil {
				set[resID{rtRoomLocals, room}] = true
			}
			set[resID{rtRoomBG, room}] = true
			set[resID{rtRoomObj, room}] = true
			set[resID{rtCelList, room}] = true
			for _, v := range roomVerbs[room] {
				if v.shared >= 0 {
					set[resID{rtVerbImage, v.shared}] = true
				}
			}
		}
		for _, u := range plays {
			for k := range u.uses[room] {
				if k[0] == tRoom {
					if k[1] != room {
						otherRooms[k[1]] = true
					}
					continue
				}
				id := resID{typeOf[k[0]], k[1]}
				if res[id] != nil {
					set[id] = true
				}
			}
		}
		bundle[room] = sortedIDs(set)
		for id := range set {
			inBundle[id] = true
		}
	}
	if os.Getenv("MKDISKS_BUNDLES") != "" {
		for _, room := range sortedInts(allVisited) {
			n, per := 0, map[int]int{}
			for _, id := range bundle[room] {
				n += res[id].blocks()
				per[id.typ] += res[id].blocks()
			}
			fmt.Printf("bundle room %2d: %3d blocks %v\n", room, n, per)
		}
		var cs []*resource
		for _, r := range res {
			if r.typ == rtCostume {
				cs = append(cs, r)
			}
		}
		sort.Slice(cs, func(i, j int) bool { return len(cs[i].stored) > len(cs[j].stored) })
		for _, r := range cs[:15] {
			fmt.Printf("%v: %d -> %d bytes\n", r.resID, len(r.unpacked), len(r.stored))
		}
	}
	// what no playthrough uses (besides resident data): spare, wherever there is room
	var every []resID
	everyBlocks := 0
	for _, id := range sortedIDs(keys(res)) {
		if !inBundle[id] && id.typ != rtResident && id.typ != rtSound {
			every = append(every, id)
			everyBlocks += res[id].blocks()
		}
	}

	residentBlocks := 0
	for _, r := range resident {
		residentBlocks += r.blocks()
	}
	layoutFor := func(f diskFormat) (*layout, error) {
		full := f.free - f.index
		l, err := plan(res, bundle, playNeeds, playOrder, rooms, every,
			full-engineBlocks-overlayBlocks-residentBlocks, full-overlayBlocks)
		if err != nil {
			return nil, fmt.Errorf("%s: %v", f.name, err)
		}
		for _, r := range resident {
			l.disks[0].add(r)
		}
		l.disks[0].cap += residentBlocks
		return l, nil
	}
	l, err := layoutFor(format)
	if err != nil {
		return err
	}
	if planPath != "" {
		// the disk plan: the format written, then the other one for comparison
		layouts, formats := []*layout{l}, []diskFormat{format}
		for _, f := range []diskFormat{formatD81, formatD64} {
			if f.name != format.name {
				lo, err := layoutFor(f)
				if err != nil {
					return err
				}
				layouts, formats = append(layouts, lo), append(formats, f)
			}
		}
		doc := planDoc{res: res, playOrder: playOrder, plays: playNeeds, engine: engineBlocks, overlays: overlayBlocks}
		if err := doc.write(planPath, layouts, formats); err != nil {
			return err
		}
		fmt.Printf("%s: written\n", planPath)
	}

	// report
	byType := map[int][3]int{}
	for _, r := range res {
		t := byType[r.typ]
		t[0]++
		t[1] += len(r.unpacked)
		t[2] += len(r.stored)
		byType[r.typ] = t
	}
	fmt.Printf("%-16s %5s %9s %9s\n", "resources", "count", "C64 form", "on disk")
	tot := [3]int{}
	for t := rtRoomLogic; t <= rtLast; t++ {
		v := byType[t]
		fmt.Printf("%-16s %5d %9d %9d (%2.0f%%)\n", typeNames[t], v[0], v[1], v[2], 100*float64(v[2])/float64(max(v[1], 1)))
		for k := range tot {
			tot[k] += v[k]
		}
	}
	fmt.Printf("%-16s %5d %9d %9d (%2.0f%%)\n", "total", tot[0], tot[1], tot[2], 100*float64(tot[2])/float64(tot[1]))
	fmt.Printf("verb images: %d shared, %d with their room (objects that can show one: %d seen in the playthroughs)\n", len(vimgOrder), ownVerbs, seenVerbs)
	fmt.Printf("costume cels the C64 pack lacks: %d\n", missingCels)
	maxStored, maxUnpacked, maxRoom := 0, 0, 0
	for _, r := range res {
		maxStored = max(maxStored, len(r.stored))
		if r.typ == rtRoomBG {
			n := len(r.unpacked)
			if o := res[resID{rtRoomObj, r.id}]; o != nil {
				n += len(o.unpacked)
			}
			maxRoom = max(maxRoom, n)
		} else {
			maxUnpacked = max(maxUnpacked, len(r.unpacked))
		}
		if r.typ == rtRoomObj && len(r.unpacked) > maxObjects {
			return fmt.Errorf("%v: %d bytes, more than its place in the REU (src/gfx/compose.h BIG_VOBJ)", r.resID, len(r.unpacked))
		}
	}
	fmt.Printf("largest resource on disk %d bytes, unpacked %d (a room's background and objects: %d)\n", maxStored, maxUnpacked, maxRoom)
	if maxRoom > 0x10000 {
		return fmt.Errorf("a room's background and objects take %d bytes: the C64 keeps them in 64 KB of its REU", maxRoom)
	}
	fmt.Printf("spare (no playthrough uses them): %d resources, %d blocks\n", len(every), everyBlocks)
	if len(otherRooms) > 0 {
		fmt.Printf("rooms read while in another room (not bundled): %v\n", sortedInts(otherRooms))
	}
	for _, n := range l.notes {
		fmt.Println(n)
	}
	copies := map[resID]int{}
	for _, d := range l.disks {
		for id := range d.has {
			copies[id]++
		}
	}
	dupBlocks := 0
	for id, n := range copies {
		dupBlocks += (n - 1) * res[id].blocks()
	}
	fmt.Printf("%d disks, %d blocks in copies\n", len(l.disks), dupBlocks)
	if os.Getenv("MKDISKS_COPIES") != "" {
		var ids []resID
		for id := range copies {
			ids = append(ids, id)
		}
		sort.Slice(ids, func(i, j int) bool {
			return (copies[ids[i]]-1)*res[ids[i]].blocks() > (copies[ids[j]]-1)*res[ids[j]].blocks()
		})
		per := map[int]int{}
		for _, id := range ids {
			per[id.typ] += (copies[id] - 1) * res[id].blocks()
		}
		fmt.Println("copies by type:", per)
		for _, id := range ids[:25] {
			fmt.Printf("  %v: %d copies of %d blocks\n", id, copies[id], res[id].blocks())
		}
	}
	for _, d := range l.disks {
		var rs []int
		for _, id := range d.order {
			if id.typ == rtRoomLogic {
				rs = append(rs, id.id)
			}
		}
		sort.Ints(rs)
		fmt.Printf("  disk %d: %3d of %3d blocks, rooms %v\n", d.n, d.used, d.cap, rs)
	}
	for _, name := range playOrder {
		fmt.Printf("%s: %d disk swaps\n", name, l.swaps[name])
	}

	// the disks
	if err := os.MkdirAll(outDir, 0o755); err != nil {
		return err
	}
	var bootPRG []byte
	if bootPath != "" {
		if bootPRG, err = os.ReadFile(bootPath); err != nil {
			return err
		}
	}
	where := map[resID]uint16{}
	for _, d := range l.disks {
		for id := range d.has {
			where[id] |= 1 << (d.n - 1)
		}
	}
	if len(l.disks) > 16 {
		return fmt.Errorf("%d disks: the index's disk masks hold 16", len(l.disks))
	}
	var list []string
	for _, d := range l.disks {
		img := d64.NewImage(format.geo, fmt.Sprintf("LOOM64 DISK %d/%d", d.n, len(l.disks)), fmt.Sprintf("L%d", d.n))
		img.Reserve(indexAt)
		if d.n == 1 && bootPRG != nil {
			if _, err := img.AddPRG("LOOM64", bootPRG); err != nil {
				return err
			}
		}
		if err := writeDisk(img, d, l, where, format.index); err != nil {
			return fmt.Errorf("disk %d: %v", d.n, err)
		}
		path := filepath.Join(outDir, fmt.Sprintf("loom64-%d.%s", d.n, strings.ToLower(format.name)))
		if err := img.Write(path); err != nil {
			return err
		}
		fmt.Printf("%s: %d blocks free\n", path, img.Free())
		list = append(list, path)
	}
	return os.WriteFile(filepath.Join(outDir, "disks.list"), []byte(strings.Join(list, "\n")+"\n"), 0o644)
}

func keys(m map[resID]*resource) map[resID]bool {
	out := map[resID]bool{}
	for k := range m {
		out[k] = true
	}
	return out
}

func sortedInts(m map[int]bool) []int {
	var out []int
	for k := range m {
		out = append(out, k)
	}
	sort.Ints(out)
	return out
}

// colourRanks: loomrt's colour distance (c64.c col_dist) between each two C64 colours, as its rank among
// all the distances (equal distances, equal ranks). loom64 only compares distances, so the ranks (one
// byte each) choose the same colours: 16 x 16 bytes, [a*16+b].
func colourRanks(pal []byte) []byte {
	dist := func(a, b int) int {
		dr := int(pal[a*3]) - int(pal[b*3])
		dg := int(pal[a*3+1]) - int(pal[b*3+1])
		db := int(pal[a*3+2]) - int(pal[b*3+2])
		return 3*dr*dr + 4*dg*dg + 2*db*db
	}
	var vals []int
	seen := map[int]bool{}
	for a := 0; a < 16; a++ {
		for b := 0; b < 16; b++ {
			if d := dist(a, b); !seen[d] {
				seen[d] = true
				vals = append(vals, d)
			}
		}
	}
	sort.Ints(vals)
	rank := map[int]int{}
	for i, v := range vals {
		rank[v] = i
	}
	out := make([]byte, 256)
	for a := 0; a < 16; a++ {
		for b := 0; b < 16; b++ {
			out[a*16+b] = byte(rank[dist(a, b)])
		}
	}
	return out
}
