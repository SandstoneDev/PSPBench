# Generates the "Full tables" part of RESULTS.md from a MEMBENCH log.
# usage: python tools/mktables.py ../results/membench/<log>.txt out.md
import sys
log = open(sys.argv[1], encoding='utf-8').read().splitlines()
sec = None; cells = {}; win = []; rd = []; lat = []; loads = []; solo = []; con = []
for ln in log:
    if ln.startswith('## '): sec = ln[3:].split(':')[0]; continue
    if not ln or ln.startswith('===') : continue
    f = ln.split(';')
    if sec == 'copy/set' and len(f) > 14: cells[(f[0], f[2], int(f[3]))] = (f[4], float(f[11]), float(f[12]), float(f[13]))
    elif sec == 'winners': win.append(f)
    elif sec == 'read': rd.append(f)
    elif sec == 'latency': lat.append(f)
    elif sec == 'ge_loads': loads.append(f)
    elif sec == 'cpu_solo': solo.append(f)
    elif sec == 'contention': con.append(f)
sizes = [1024, 4096, 16384, 65536, 262144, 1048576, 4194304]
sn = {1024:'1K',4096:'4K',16384:'16K',65536:'64K',262144:'256K',1048576:'1M',4194304:'4M'}
meth = ['libc','libcv','kern','kernv','cde','vfpu','vfpwb','swunc','dmac','ge32','ge16','gefil']
titles = {'RR':'Copy RAM→RAM (cold)','RV':'Copy RAM→VRAM (cold)','VR':'Copy VRAM→RAM (cold)','VV':'Copy VRAM→VRAM (cold)',
          'uRR':'Copy RAM→RAM, CPU reads the source uncached','hot':'Copy RAM→RAM, buffers already in L1 (hot)','setR':'Set RAM (cold)','setV':'Set VRAM (cold)'}
o = []
o.append('### Full copy/set tables, MB/s (10^6 B/s), best of 5 [M]\n')
spread = max((c[1] - c[2]) / c[1] for c in cells.values() if c[0] == 'OK' and c[1] > 0)
o.append(f'Bold = fastest method for that size. The median is within {100 * spread:.1f}% of the best in every cell; every run is in the raw log.\n')
for r in ['RR','RV','VR','VV','uRR','hot','setR','setV']:
    cols = [s for s in sizes if any((r,m,s) in cells for m in meth)]
    best = {s: max(cells[(r,m,s)][1] for m in meth if (r,m,s) in cells) for s in cols}
    o.append(f'\n**{titles[r]}** (`{r}`)\n')
    o.append('| method | ' + ' | '.join(sn[s] for s in cols) + ' |')
    o.append('|---|' + '---:|'*len(cols))
    for m in meth:
        if not any((r,m,s) in cells for s in cols): continue
        row = []
        for s in cols:
            c = cells.get((r,m,s))
            if not c: row.append('–'); continue
            v = f'{c[1]:.1f}' if c[0]=='OK' else c[0]
            row.append(f'**{v}**' if c[0]=='OK' and c[1]==best[s] else v)
        o.append(f'| {m} | ' + ' | '.join(row) + ' |')
o.append('\n### Read bandwidth, 1 MB sweep, MB/s [M]\n')
o.append('| method | RAM | VRAM |\n|---|---:|---:|')
d = {}
for f in rd: d.setdefault(f[0], {})[f[1]] = float(f[2])
for k, v in d.items(): o.append(f'| {k} | {v["RAM"]:.1f} | {v["VRAM"]:.1f} |')
o.append('\n### Dependent-load latency (pointer chase, 131072 loads, best of 5) [M]\n')
o.append('| test | region | ns | CPU cycles |\n|---|---|---:|---:|')
for f in lat: o.append(f'| {f[0]} | {f[1]} | {float(f[4]):.1f} | {float(f[6]):.1f} |')
o.append('\n### GE loads alone [M]\n')
o.append('| load | what | Mtri/s alone | passes | cov % |\n|---|---|---:|---:|---:|')
blk = {f[0]: float(f[16]) for f in con if f[1]=='none (block)'}
for f in loads: o.append(f'| {f[0]} | {f[1]} | {blk[f[0]]:.2f} | {f[3]} | {float(f[5]):.2f} |')
o.append('\n### Contention, both directions (median of 3 runs) [M]\n')
o.append('`CPU solo` = the same 16 KB-chunk loop with the GE idle. `CPU ×` = CPU MB/s with the GE drawing ÷ CPU solo. `GE ×` = GE Mtri/s with the CPU hammering ÷ GE alone.\n')
sol = {f[0]: float(f[4]) for f in solo}
for L in ['geoR','geoV','fill']:
    o.append(f'\n**GE load `{L}`** (alone: {blk[L]:.2f} Mtri/s)\n')
    o.append('| CPU hammer | CPU solo MB/s | CPU MB/s with GE | CPU × | GE Mtri/s | GE × |\n|---|---:|---:|---:|---:|---:|')
    for f in con:
        if f[0] != L or f[1] in ('none (block)',): continue
        cs = f'{sol[f[1]]:.1f}' if f[1] in sol else '–'
        cg = f'{float(f[11]):.1f}' if f[1] in sol else '–'
        cx = f'{float(f[12]):.2f}' if f[1] in sol else '–'
        o.append(f'| {f[1]} | {cs} | {cg} | {cx} | {float(f[16]):.2f} | {float(f[17]):.3f} |')
from collections import Counter
polled = [f for f in con if f[1] != 'none (block)']
valid = sum(v == '1' for f in con for v in f[2:5])
ends = Counter(e for f in polled for e in f[18:21])
peeks = sorted(set(p for f in polled for p in f[21:24]))
o.append('')
o.append(f'Runs valid: {valid} of {len(con) * 3}. The {len(polled) * 3} polled runs were ended by: '
         + ', '.join(f'{name} {n}' for name, n in sorted(ends.items()))
         + f'; busy peek values seen: {peeks}. The {(len(con) - len(polled)) * 3} "none (block)" runs used a blocking sceGuSync.')
open(sys.argv[2], 'w', encoding='utf-8').write('\n'.join(o) + '\n')
print(len(cells), 'cells;', len(win), 'winners')
