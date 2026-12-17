package main

import (
	"fmt"
	"sort"
)

// disk: what one disk side holds, by resource
type disk struct {
	n     int // 1..
	cap   int // blocks for resources
	used  int
	has   map[resID]bool
	order []resID
}

func (d *disk) free() int { return d.cap - d.used }

func (d *disk) add(r *resource) {
	if d.has[r.resID] {
		return
	}
	d.has[r.resID] = true
	d.order = append(d.order, r.resID)
	d.used += r.blocks()
}

type layout struct {
	disks  []*disk
	res    map[resID]*resource
	bundle map[int][]resID // room -> everything it needs
	swaps  map[string]int  // per playthrough: disk changes
	notes  []string
	// the last walk's disk changes: entering room at visit (index), from disk to disk
	changes []change
	walks   map[string][]change // per playthrough
}

type change struct{ visit, room, from, to int }

func (l *layout) size(ids []resID, d *disk) int {
	n := 0
	for _, id := range ids {
		if !d.has[id] {
			n += l.res[id].blocks()
		}
	}
	return n
}

func (l *layout) put(d *disk, ids []resID) {
	for _, id := range ids {
		d.add(l.res[id])
	}
}

var homeBundles = true

// visitNeeds: one room visit of a playthrough and the resources it uses
type visitNeeds struct {
	room  int
	needs []resID
}

// next: the disk to change to for needs, counting on from cur; nil if no disk holds them all
func (l *layout) next(cur *disk, needs []resID) *disk {
	for k := 1; k < len(l.disks); k++ {
		if d := l.disks[(cur.n-1+k)%len(l.disks)]; l.size(needs, d) == 0 {
			return d
		}
	}
	return nil
}

// walk plays a playthrough over the disks and counts its swaps: the player stays on a disk while it
// holds everything a visit needs. With fix, a visit no disk serves gets what is missing added: to the
// current disk if it fits (no swap), else to the room's home disk, else to any disk with room.
func (l *layout) walk(visits []visitNeeds, home map[int]*disk, fix bool) (int, error) {
	cur := l.disks[0]
	n := 0
	l.changes = nil
	for i, v := range visits {
		if l.size(v.needs, cur) == 0 {
			continue
		}
		if fix && l.size(v.needs, cur) <= cur.free() {
			l.put(cur, v.needs)
			continue
		}
		next := l.next(cur, v.needs)
		if next == nil && fix {
			for _, d := range append([]*disk{home[v.room]}, l.disks...) {
				if d != nil && d != cur && l.size(v.needs, d) <= d.free() {
					l.put(d, v.needs)
					next = d
					break
				}
			}
		}
		if next == nil {
			return 0, fmt.Errorf("a visit of room %d is served by no disk", v.room)
		}
		l.changes = append(l.changes, change{i, v.room, cur.n, next.n})
		cur = next
		n++
	}
	return n, nil
}

// plan cuts the game into disks (LOOM64PORT.md 4.5: a swap happens on a journey, not in a scene):
//  1. The first playthrough is cut in time: a disk holds everything a run of consecutive room
//     visits uses, as many visits as fit. A later visit to an earlier room gets the copies it needs.
//  2. Every room's home disk (the first that has the room) also gets the room's whole bundle (what
//     any visit of it used, in any playthrough) where that fits: off the tested paths, its home disk
//     still serves a room. Rooms no playthrough visits go with the nearest room by number.
//  3. The other playthroughs are played over the disks; what they miss is added (fix in walk).
//  4. Resources no playthrough uses (spare) go wherever there is room, onto every disk that has it.
//
// Correctness never depends on the layout: the engine asks for a disk holding a missing resource.
// first, other: blocks per disk for resources (disk 1 also holds the engine).
func plan(res map[resID]*resource, bundle map[int][]resID, plays map[string][]visitNeeds, playOrder []string,
	allRooms []int, spare []resID, first, other int) (*layout, error) {
	l := &layout{res: res, bundle: bundle, swaps: map[string]int{}, walks: map[string][]change{}}

	// 1. the first playthrough, in time
	cur := l.newDisk(first)
	for _, v := range plays[playOrder[0]] {
		if l.size(v.needs, cur) > cur.free() {
			cur = l.newDisk(other)
			if l.size(v.needs, cur) > cur.free() {
				return nil, fmt.Errorf("a visit of room %d alone does not fit a disk", v.room)
			}
		}
		l.put(cur, v.needs)
	}

	// 2. home disks
	home := map[int]*disk{}
	var unvisited []int
	for _, room := range allRooms {
		for _, d := range l.disks {
			if d.has[resID{rtRoomLogic, room}] {
				home[room] = d
				break
			}
		}
		if home[room] == nil {
			unvisited = append(unvisited, room)
		}
	}
	for _, room := range unvisited {
		near := -1
		for r := range home {
			if near < 0 || abs(r-room) < abs(near-room) || abs(r-room) == abs(near-room) && r < near {
				near = r
			}
		}
		for _, d := range append([]*disk{home[near]}, l.disks...) {
			if l.size(bundle[room], d) <= d.free() {
				l.put(d, bundle[room])
				home[room] = d
				l.notes = append(l.notes, fmt.Sprintf("room %d (no playthrough visits it) on disk %d, near room %d", room, d.n, near))
				break
			}
		}
		if home[room] == nil {
			d := l.newDisk(other)
			l.put(d, bundle[room])
			home[room] = d
		}
	}
	short := 0
	for _, room := range allRooms {
		if !homeBundles {
			break
		}
		if d := home[room]; l.size(bundle[room], d) <= d.free() {
			l.put(d, bundle[room])
		} else {
			short++
		}
	}
	if short > 0 {
		l.notes = append(l.notes, fmt.Sprintf("%d rooms' home disks lack room for their whole bundle", short))
	}

	// 3. the other playthroughs
	for _, name := range playOrder[1:] {
		if _, err := l.walk(plays[name], home, true); err != nil {
			return nil, fmt.Errorf("%s: %v", name, err)
		}
	}

	// 4. spare resources: each at least once, then onto every disk with room for it
	for _, id := range spare {
		placed := false
		for k := len(l.disks) - 1; k >= 0; k-- {
			if d := l.disks[k]; d.free() >= res[id].blocks() {
				d.add(res[id])
				placed = true
			}
		}
		if !placed {
			l.newDisk(other).add(res[id])
		}
	}

	for _, name := range playOrder {
		s, err := l.walk(plays[name], home, false)
		if err != nil {
			return nil, fmt.Errorf("%s: %v", name, err)
		}
		l.swaps[name] = s
		l.walks[name] = l.changes
	}
	return l, nil
}

func (l *layout) newDisk(capacity int) *disk {
	d := &disk{n: len(l.disks) + 1, cap: capacity, has: map[resID]bool{}}
	l.disks = append(l.disks, d)
	return d
}

func abs(x int) int {
	if x < 0 {
		return -x
	}
	return x
}

func sortedIDs(m map[resID]bool) []resID {
	var out []resID
	for id := range m {
		out = append(out, id)
	}
	sort.Slice(out, func(i, j int) bool {
		if out[i].typ != out[j].typ {
			return out[i].typ < out[j].typ
		}
		return out[i].id < out[j].id
	})
	return out
}
