/* ovlsearch: chooses which engine functions stay resident and which overlay bank each of the others
 * goes to (LOOM64PORT.md 15), by simulating the overlay trampoline over a recorded call sequence.
 *
 * Input (from ovlplan.py): a text header "N R W" (functions, resident bytes, window bytes), N lines
 * "size calls name place", then the sequence as int32: a function's index on entry, -1 on return, -2 at
 * a tick. place: "-" for the search to choose, 0 resident, or a named bank: a hand-made placement
 * (src/p4/overlays.extra) the search keeps and plans around; other functions may join a named bank.
 * Output: N lines "bank name" (0 resident, a named bank by its name), and the cost on stderr.
 *
 * The start: the plan START ("ovlsearch INPUT [START]", the plan before: the search then only improves
 * on it); what it does not place, greedily: the densest functions resident, the rest packed in banks.
 *
 * The trampoline (src/lib/ovl.s): a call into a function of another bank goes through its stub, which
 * loads the bank if it is not the one in the window (a DMA of the bank's bytes); on return the bank of
 * the innermost stub call still active is loaded again if it was replaced. A call within a bank, or to
 * resident code, is direct. Cost: bytes copied plus a fixed price per load and per stub call, plus (LAMBDA) a price
 * for each byte the plan keeps resident: its resident code, and 5 bytes a bank (src/lib/ovl.s's table).
 * BANKS: the most banks of its own (the named ones are counted apart).
 *
 * Search: from a start, moves of one function to another bank
 * (or in and out of the resident set), kept when the cost falls, until no move helps. GPLv2+. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAXF 512
#define MAXB 128
#define STUB_COST 120 /* cycles a stub call costs, in bytes copied (the DMA moves about one a cycle) */
#define LOAD_COST 60  /* and a bank's load, besides its bytes (src/lib/ovl.s load: the DMA's set-up) */

static int n, R, W, nseq, *seq;
static int size[MAXF], calls[MAXF];
static char name[MAXF][64];
static int bank[MAXF], bsize[MAXB], nb, rused;
static int rcost;      /* the resident bytes the plan takes: the resident code, and 5 a bank (its table entry) */
static double lambda;  /* what a resident byte costs, in bytes copied (ovlsearch's third argument) */
static int nbmax = MAXB - 1; /* the most banks: the named ones, and as many of its own as the fourth argument */
static int fixed[MAXF], nlab;        /* the hand-placed functions; banks 1..nlab are the named ones */
static char label[MAXB][64];
static long long maxTick;

/* the sequence as ticks: each tick starts with no engine function on the stack, so it costs the same
 * whenever it starts with the same bank in the window. Identical ticks are kept once (utick), and a
 * simulation computes each distinct tick once per starting bank. */
static int nticks, nuniq, *tickOf;   /* the ticks in order, as distinct-tick numbers */
static int *ustart, *ulen;           /* a distinct tick's events in seq */
static int gen = 1;                  /* memo generation: one per simulation */
static int (*memoGen)[MAXB];
static long long (*memoCost)[MAXB];
static unsigned char (*memoEnd)[MAXB];

static void ticks(void) {
	int i, start = 0, cap = 1024, hcap = 1 << 20, *hash;
	tickOf = malloc(sizeof(int) * (size_t)(nseq + 1));
	ustart = malloc(sizeof(int) * (size_t)cap), ulen = malloc(sizeof(int) * (size_t)cap);
	hash = calloc((size_t)hcap, sizeof(int)); /* distinct tick + 1, 0 empty */
	for (i = 0; i <= nseq; i++) {
		if (i < nseq && seq[i] != -2) continue;
		if (i > start) {
			unsigned h = 2166136261u;
			int k, len = i - start, slot;
			for (k = start; k < i; k++) h = (h ^ (unsigned)seq[k]) * 16777619u;
			for (slot = (int)(h & (unsigned)(hcap - 1));; slot = (slot + 1) & (hcap - 1)) {
				int u = hash[slot] - 1;
				if (u < 0) {
					if (nuniq == cap) {
						cap *= 2;
						ustart = realloc(ustart, sizeof(int) * (size_t)cap);
						ulen = realloc(ulen, sizeof(int) * (size_t)cap);
					}
					ustart[nuniq] = start, ulen[nuniq] = len;
					hash[slot] = ++nuniq;
					tickOf[nticks++] = nuniq - 1;
					break;
				}
				if (ulen[u] == len && !memcmp(seq + ustart[u], seq + start, sizeof(int) * (size_t)len)) {
					tickOf[nticks++] = u;
					break;
				}
			}
		}
		start = i + 1;
	}
	free(hash);
	memoGen = calloc((size_t)nuniq, sizeof *memoGen);
	memoCost = calloc((size_t)nuniq, sizeof *memoCost);
	memoEnd = calloc((size_t)nuniq, sizeof *memoEnd);
	fprintf(stderr, "%d ticks, %d distinct\n", nticks, nuniq);
}

/* one tick from bank cur in the window: its cost, and the bank in the window after it */
static long long simTick(int u, int *curp) {
	static int st[4096], via[4096], act[4096];
	int sp = 0, ap = 0, cur = *curp, i, end = ustart[u] + ulen[u];
	long long cost = 0;
	for (i = ustart[u]; i < end; i++) {
		int x = seq[i];
		if (x == -1) {
			sp--;
			if (via[sp]) {
				int need;
				ap--;
				need = ap ? act[ap - 1] : 0;
				if (need && need != cur) cost += bsize[need] + LOAD_COST, cur = need;
			}
			continue;
		}
		{
			int cb = sp ? bank[st[sp - 1]] : 0, b = bank[x], v = b && b != cb;
			if (v) {
				cost += STUB_COST;
				act[ap++] = b;
				if (cur != b) cost += bsize[b] + LOAD_COST, cur = b;
			}
			st[sp] = x, via[sp] = v, sp++;
		}
	}
	*curp = cur;
	return cost;
}

static long long simulate(void) {
	int t, cur = 0;
	long long cost = 0;
	maxTick = 0;
	gen++;
	for (t = 0; t < nticks; t++) {
		int u = tickOf[t];
		long long c;
		if (memoGen[u][cur] == gen) {
			c = memoCost[u][cur];
			cur = memoEnd[u][cur];
		} else {
			int start = cur;
			c = simTick(u, &cur);
			memoGen[u][start] = gen, memoCost[u][start] = c, memoEnd[u][start] = (unsigned char)cur;
		}
		cost += c;
		if (c > maxTick) maxTick = c;
	}
	return cost;
}

static void sizes(void) {
	int i;
	memset(bsize, 0, sizeof bsize);
	rused = 0;
	for (i = 0; i < n; i++)
		if (bank[i]) bsize[bank[i]] += size[i];
		else rused += size[i];
	for (rcost = rused, i = 1; i < MAXB; i++)
		if (bsize[i]) rcost += 5;
}

/* what the search minimises: the bytes copied, and the resident bytes at their price */
static long long total(void) {
	return simulate() + (long long)(lambda * rcost);
}

static int cmpDensity(const void *a, const void *b) {
	int x = *(const int *)a, y = *(const int *)b;
	double dx = (double)calls[x] / (size[x] + 1), dy = (double)calls[y] / (size[y] + 1);
	return dx < dy ? 1 : dx > dy ? -1 : 0;
}

int main(int argc, char **argv) {
	FILE *f;
	int i, order[MAXF], improved, pass;
	long long best;
	static int placed[MAXF];
	if (argc < 2 || !(f = fopen(argv[1], "rb"))) { fprintf(stderr, "usage: ovlsearch INPUT [START [LAMBDA [BANKS]]]\n"); return 2; }
	lambda = argc > 3 ? atof(argv[3]) : 0;
	if (fscanf(f, "%d %d %d", &n, &R, &W) != 3 || n > MAXF) return 1;
	for (i = 0; i < n; i++) {
		char place[64];
		int b;
		if (fscanf(f, "%d %d %63s %63s", &size[i], &calls[i], name[i], place) != 4) return 1;
		if (!strcmp(place, "-")) continue;
		fixed[i] = 1;
		if (!strcmp(place, "0")) continue;
		for (b = 1; b <= nlab && strcmp(label[b], place); b++) ;
		if (b > nlab) {
			if (++nlab >= MAXB) return 1;
			strcpy(label[b], place);
		}
		bank[i] = b;
	}
	fgetc(f);
	{
		long at = ftell(f), end;
		fseek(f, 0, SEEK_END);
		end = ftell(f);
		fseek(f, at, SEEK_SET);
		nseq = (int)((end - at) / 4);
		seq = malloc((size_t)nseq * 4);
		if (fread(seq, 4, (size_t)nseq, f) != (size_t)nseq) return 1;
	}
	fclose(f);
	ticks();

	/* the start: the densest resident while they fit, the rest packed into banks in that order */
	for (i = 0; i < n; i++) order[i] = i;
	qsort(order, (size_t)n, sizeof order[0], cmpDensity);
	nb = nlab;
	if (argc > 4 && nlab + atoi(argv[4]) < nbmax) nbmax = nlab + atoi(argv[4]);
	for (i = 0; i < n; i++) placed[i] = fixed[i];
	if (argc > 2 && (f = fopen(argv[2], "r"))) { /* the start plan: its numbered banks after the named */
		char line[256], b[64], fn[64];
		int map[1000] = { 0 }; /* its banks numbered again: the named ones may have emptied some */
		while (fgets(line, sizeof line, f))
			if (line[0] != '#' && sscanf(line, "%63s %63s", b, fn) == 2) {
				int k = atoi(b);
				for (i = 0; i < n && strcmp(name[i], fn); i++) ;
				if (i == n || fixed[i] || k >= 1000) continue;
				if (b[0] < '0' || b[0] > '9') { /* a named bank it joined */
					for (k = 1; k <= nlab && strcmp(label[k], b); k++) ;
					if (k <= nlab) bank[i] = k, placed[i] = 1;
					continue;
				}
				if (k && !map[k]) {
					if (nb + 1 > nbmax) continue;
					map[k] = ++nb;
				}
				bank[i] = map[k], placed[i] = 1;
			}
		fclose(f);
	}
	memset(bsize, 0, sizeof bsize);
	for (rused = 0, i = 0; i < n; i++)
		if (placed[i] && bank[i]) bsize[bank[i]] += size[i];
		else if (placed[i]) rused += size[i];
	for (i = 0; i < n; i++) {
		int k = order[i], b;
		if (placed[k]) continue;
		if (calls[k] && rused + size[k] <= R) { bank[k] = 0, rused += size[k]; continue; }
		for (b = nlab + 1; b <= nb && bsize[b] + size[k] > W; b++) ;
		if (b > nb) nb = b;
		if (nb > nbmax) { fprintf(stderr, "too many banks\n"); return 1; }
		bank[k] = b, bsize[b] += size[k];
	}
	sizes();
	best = total();
	fprintf(stderr, "start: %d banks (%d named), resident %d bytes (%d with the bank table), cost %lld\n", nb, nlab, rused,
	        rcost, best);

	/* moves: each called function to every other bank (a new bank too) or the resident set */
	for (pass = 0, improved = 1; improved && pass < 20; pass++) {
		improved = 0;
		for (i = 0; i < n; i++) {
			int k = order[i], from = bank[k], to, bestTo = from;
			if (!calls[k] || fixed[k]) continue;
			for (to = 0; to <= nb + 1 && to <= nbmax; to++) {
				long long c;
				if (to == from) continue;
				if (to == 0 ? rused + size[k] > R : bsize[to] + size[k] > W) continue;
				bank[k] = to;
				sizes();
				c = total();
				if (c < best) best = c, bestTo = to;
				bank[k] = from;
				sizes();
			}
			if (bestTo != from) {
				bank[k] = bestTo;
				sizes();
				if (bestTo > nb) nb = bestTo;
				improved = 1;
			}
		}
		fprintf(stderr, "pass %d: cost %lld, resident %d bytes (%d with the bank table)\n", pass, best, rused, rcost);
	}
	/* renumber the banks, dropping empty ones */
	{
		int map[MAXB] = { 0 }, m, b;
		for (b = 1; b <= nlab; b++) map[b] = b;
		for (m = nlab, b = nlab + 1; b <= nb; b++)
			if (bsize[b]) map[b] = ++m;
		for (i = 0; i < n; i++) bank[i] = bank[i] ? map[bank[i]] : 0;
		nb = m;
		sizes();
	}
	best = simulate();
	fprintf(stderr, "result: resident %d bytes (%d with the bank table), %d banks of up to %d, %.1f KB a tick on average, at most %.1f KB\n", rused, rcost, nb, W,
	        best / 1024.0 / nticks, maxTick / 1024.0);
	for (i = 0; i < n; i++)
		if (bank[i] && bank[i] <= nlab) printf("%s %s\n", label[bank[i]], name[i]);
		else printf("%d %s\n", bank[i] ? bank[i] - nlab : 0, name[i]);
	return 0;
}
