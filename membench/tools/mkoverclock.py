# Generates the overclock comparison tables of RESULTS.md from two MEMBENCH logs
# (same build, same console): a stock run and an overclocked run.
# usage: python tools/mkoverclock.py ../results/membench/<stock log> ../results/membench/<overclock log> out.md [en|ru]
import sys
import statistics

def load(path):
    d = {}
    sec = None
    for ln in open(path, encoding='utf-8'):
        ln = ln.rstrip('\n')
        if ln.startswith('cpu_loop_us'):
            d['loop'] = int(ln.split('start=')[1].split()[0])
        if ln.startswith('## '):
            sec = ln[3:].split(':')[0]
            continue
        f = ln.split(';')
        if sec == 'copy/set' and len(f) > 14:
            d[('c', f[0], f[2], int(f[3]))] = float(f[11])
        elif sec == 'read' and len(f) > 3:
            d[('r', f[0], f[1])] = float(f[2])
        elif sec == 'latency' and len(f) > 5:
            d[('l', f[0])] = (f[1], float(f[4]), float(f[6]))
        elif sec == 'cpu_solo' and len(f) > 4:
            d[('s', f[0])] = float(f[4])
        elif sec == 'contention' and len(f) > 20:
            d[('x', f[0], f[1])] = (float(f[12]), float(f[16]), float(f[17]))
    return d

T = {
    'en': {
        'clock': '| | stock | overclock | × |\n|---|---:|---:|---:|',
        'loop': 'CPU timing loop, µs', 'mhz': 'real CPU MHz',
        'meth_h': '**Copy/set rates by method, cells ≥ 16 KB** (overclock ÷ stock)\n\n| method | cells | min × | median × | max × |\n|---|---:|---:|---:|---:|',
        'read_h': '**Read bandwidth, MB/s**\n\n| method | memory | stock | overclock | × |\n|---|---|---:|---:|---:|',
        'lat_h': '**Latency per dependent load**\n\n| test | stock ns | overclock ns | stock ÷ overclock | stock cycles | overclock cycles |\n|---|---:|---:|---:|---:|---:|',
        'solo_h': '**CPU hammers alone (contention section), MB/s**\n\n| hammer | stock | overclock | × |\n|---|---:|---:|---:|',
        'con_h': '**Contention ratios** (CPU × = CPU with GE ÷ CPU alone; GE × = GE with CPU ÷ GE alone)\n\n| GE load | CPU hammer | GE Mtri/s stock → overclock | CPU × stock → overclock | GE × stock → overclock |\n|---|---|---|---|---|',
    },
    'ru': {
        'clock': '| | штатно | разгон | × |\n|---|---:|---:|---:|',
        'loop': 'цикл замера CPU, мкс', 'mhz': 'настоящая частота CPU, МГц',
        'meth_h': '**Скорости копирования/memset по методам, ячейки ≥ 16 КБ** (разгон ÷ штатно)\n\n| метод | ячеек | мин × | медиана × | макс × |\n|---|---:|---:|---:|---:|',
        'read_h': '**Скорость чтения, МБ/с**\n\n| метод | память | штатно | разгон | × |\n|---|---|---:|---:|---:|',
        'lat_h': '**Задержка зависимой загрузки**\n\n| тест | штатно, нс | разгон, нс | штатно ÷ разгон | штатно, тактов | разгон, тактов |\n|---|---:|---:|---:|---:|---:|',
        'solo_h': '**Нагрузки CPU в одиночку (раздел конкуренции), МБ/с**\n\n| нагрузка | штатно | разгон | × |\n|---|---:|---:|---:|',
        'con_h': '**Отношения при конкуренции** (CPU × = CPU с GE ÷ CPU в одиночку; GE × = GE с CPU ÷ GE в одиночку)\n\n| нагрузка GE | нагрузка CPU | GE, млн треуг./с штатно → разгон | CPU × штатно → разгон | GE × штатно → разгон |\n|---|---|---|---|---|',
    },
}

a = load(sys.argv[1])
b = load(sys.argv[2])
t = T[sys.argv[4] if len(sys.argv) > 4 else 'en']
o = []
o.append(t['clock'])
o.append(f"| {t['loop']} | {a['loop']} | {b['loop']} | {a['loop'] / b['loop']:.3f} |")
o.append(f"| {t['mhz']} | {1e7 / a['loop']:.1f} | {1e7 / b['loop']:.1f} | {a['loop'] / b['loop']:.3f} |")
o.append('')
o.append(t['meth_h'])
by = {}
for k in a:
    if isinstance(k, tuple) and k[0] == 'c' and k[3] >= 16384 and k in b:
        by.setdefault(k[2], []).append(b[k] / a[k])
order = ['libc', 'libcv', 'kern', 'kernv', 'cde', 'vfpu', 'vfpwb', 'swunc', 'dmac', 'ge32', 'ge16', 'gefil']
for m in order:
    if m in by:
        r = by[m]
        o.append(f'| {m} | {len(r)} | {min(r):.3f} | {statistics.median(r):.3f} | {max(r):.3f} |')
o.append('')
o.append(t['read_h'])
for k in sorted(k for k in a if isinstance(k, tuple) and k[0] == 'r'):
    o.append(f'| {k[1]} | {k[2]} | {a[k]:.1f} | {b[k]:.1f} | {b[k] / a[k]:.3f} |')
o.append('')
o.append(t['lat_h'])
for k in [k for k in a if isinstance(k, tuple) and k[0] == 'l']:
    o.append(f'| {k[1]} | {a[k][1]:.1f} | {b[k][1]:.1f} | {a[k][1] / b[k][1]:.3f} | {a[k][2]:.1f} | {b[k][2]:.1f} |')
o.append('')
o.append(t['solo_h'])
for k in [k for k in a if isinstance(k, tuple) and k[0] == 's']:
    o.append(f'| {k[1]} | {a[k]:.1f} | {b[k]:.1f} | {b[k] / a[k]:.3f} |')
o.append('')
o.append(t['con_h'])
for k in [k for k in a if isinstance(k, tuple) and k[0] == 'x']:
    if k[2] in ('none (block)', 'spin in L1'):
        continue
    A, B = a[k], b[k]
    o.append(f'| {k[1]} | {k[2]} | {A[1]:.2f} → {B[1]:.2f} | {A[0]:.3f} → {B[0]:.3f} | {A[2]:.3f} → {B[2]:.3f} |')
for k in [k for k in a if isinstance(k, tuple) and k[0] == 'x' and k[2] == 'none (block)']:
    o.append(f'| {k[1]} | none (block) | {a[k][1]:.2f} → {b[k][1]:.2f} (×{b[k][1] / a[k][1]:.3f}) | – | 1.000 → 1.000 |')
open(sys.argv[3], 'w', encoding='utf-8').write('\n'.join(o) + '\n')
print('ok')
