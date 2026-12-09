import json, sys
src, dst, limit = sys.argv[1], sys.argv[2], int(sys.argv[3])
data = json.load(open(src))
with open(dst, 'w') as f:
    for t in data[:limit]:
        out = []
        for k in ('initial', 'final'):
            s = t[k]
            out += [s['pc'], s['s'], s['p'], s['a'], s['x'], s['y'], s['dbr'], s['d'], s['pbr'], s['e'], len(s['ram'])]
            for a, v in s['ram']: out += [a, v]
        out.append(len(t['cycles']))
        f.write(t['name'].replace(' ', '_') + ' ' + ' '.join(map(str, out)) + '\n')
