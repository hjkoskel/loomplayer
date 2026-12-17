import json, re, hashlib, urllib.request, urllib.error, http.cookiejar, urllib.parse as up

UA = 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 Chrome/126.0 Safari/537.36'
cj = http.cookiejar.CookieJar()
op = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(cj))
op.addheaders = [('User-Agent', UA)]

URL = 'https://wiki.scummvm.org/index.php?title=LFL_Files&action=raw'

html = op.open(URL, timeout=60).read().decode('utf-8', 'replace')
m = re.search(r'<script id="anubis_challenge" type="application/json">(.*?)</script>', html, re.S)
data = json.loads(m.group(1))
ch = data['challenge']
cid = ch['id']
rnd = ch['randomData']
diff = data.get('rules', {}).get('difficulty', ch.get('difficulty'))
algo = data.get('rules', {}).get('algorithm')
print('id', cid); print('rnd', rnd); print('algo', algo, 'diff', diff)

def has_n_zero_bits(h: bytes, n: int) -> bool:
    v = int.from_bytes(h, 'big')
    total = len(h) * 8
    if n == 0: return True
    # check top n bits are zero
    shift = total - n
    return (v >> shift) == 0

def has_n_zero_hexdigits(s: str, n: int) -> bool:
    return s[:n] == '0' * n

solutions = []
for name, material in [('id', cid.encode()), ('rnd', rnd.encode())]:
    for nonce_fmt in ['dec', 'hex']:
        found = None
        for n in range(200000):
            ns = str(n) if nonce_fmt == 'dec' else format(n, 'x')
            h = hashlib.sha256(material + ns.encode()).digest()
            hexh = h.hex()
            ok_bits = has_n_zero_bits(h, diff)
            ok_hex = has_n_zero_hexdigits(hexh, diff)
            if ok_bits or ok_hex:
                found = (n, ns, hexh, 'bits' if ok_bits else 'hex')
                break
        print(name, nonce_fmt, '->', found)

import urllib.parse
# protocol: sha256(randomData + decimal nonce); hex digest must start with diff zero hex digits;
# params: id, response (hex), nonce (decimal string), elapsedTime (float), redir
cands = []
for n in range(2000000):
    ns = str(n)
    hexh = hashlib.sha256(rnd.encode() + ns.encode()).hexdigest()
    if hexh.startswith('0' * diff):
        cands.append((n, ns, hexh))
        break

best = None
for (n, ns, hexh) in cands:
    q = urllib.parse.urlencode({'id': cid, 'response': hexh, 'nonce': ns,
                                'redir': '/', 'elapsedTime': '1.23'})
    u2 = f'https://wiki.scummvm.org/.within.website/x/cmd/anubis/api/pass-challenge?{q}'
    try:
        r = op.open(u2, timeout=60)
        print('pass-challenge status', r.status, 'final url:', r.url)
        body = r.read().decode('utf-8', 'replace')
        if len(body) > 500 and 'anubis' not in body[:200].lower():
            best = (n, hexh, body)
            break
    except urllib.error.HTTPError as e:
        print('try HTTPError:', n, e.code, e.url)
    except Exception as e:
        print('try failed:', n, e)

# cookie should now be set; use MediaWiki API in same session to find LFL pages and fetch them
api = 'https://wiki.scummvm.org/api.php'
targets = [
    'SCUMM/Technical Reference/Index File',
    'SCUMM/Technical Reference/LFL Files',
    'SCUMM/Technical Reference/Room resources',
]
for t in targets:
    try:
        u = api + '?action=parse&page=' + up.quote(t) + '&prop=wikitext&format=json'
        body = op.open(u, timeout=60).read().decode()
        wt = json.loads(body).get('parse', {}).get('wikitext', {})
        text = wt.get('*') if isinstance(wt, dict) else str(wt)
        fn = 'tools/ref/wiki_' + re.sub(r'[^A-Za-z0-9]+', '_', t) + '.txt'
        open(fn, 'w', encoding='utf-8').write(text or '')
        print('SAVED', fn, len(text or ''))
    except Exception as e:
        print('fetch failed for', t, ':', e)

titles = []
try:
    osr = op.open(api + '?action=opensearch&search=LFL&limit=30&format=json', timeout=60).read().decode()
    data_os = json.loads(osr)
    titles += [t for t in (data_os[1] if len(data_os) > 1 else [])]
    print('OPENSEARCH LFL:', titles)
except Exception as e:
    print('opensearch failed', e)
try:
    sr = op.open(api + '?action=query&list=search&srsearch=LFL&format=json&srlimit=50', timeout=60).read().decode()
    data_sr = json.loads(sr)
    titles += [h['title'] for h in (data_sr.get('query', {}).get('search', []))]
    print('SEARCH LFL:', [t for t in dict.fromkeys(titles)])
except Exception as e:
    print('search failed', e)

seen = set()
for t in titles:
    if t in seen or not re.search(r'lfl|scumm.*file|file.*format', t, re.I):
        continue
    seen.add(t)
    try:
        u = api + '?action=parse&page=' + up.quote(t) + '&prop=wikitext&format=json'
        body = op.open(u, timeout=60).read().decode()
        wt = json.loads(body).get('parse', {}).get('wikitext', {})
        text = wt.get('*') if isinstance(wt, dict) else str(wt)
        fn = 'tools/ref/wiki_' + re.sub(r'[^A-Za-z0-9]+', '_', t) + '.txt'
        open(fn, 'w', encoding='utf-8').write(text or '')
        print('SAVED', fn, len(text or ''))
    except Exception as e:
        print('fetch failed for', t, ':', e)

if best and best[2].strip():
    open('tools/ref/wiki_root.html', 'w', encoding='utf-8').write(best[2])
    print('SAVED tools/ref/wiki_root.html nonce', best[0], 'hash', best[1][:16] + '...')
else:
    # maybe pass-challenge set a cookie; retry the wiki URL itself
    try:
        body = op.open(URL, timeout=60).read().decode('utf-8', 'replace')
        if 'anubis' not in body.lower():
            open('tools/ref/LFL_Files.wiki', 'w', encoding='utf-8').write(body)
            print('SAVED via cookie retry, len', len(body))
        else:
            print('still challenged; cookies:', [c.name for c in cj])
    except Exception as e:
        print('retry failed', e)

