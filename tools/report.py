"""Rebuild the offline explorer from the C++ driver's CSV files. Standard library only."""
import csv
import json
from pathlib import Path
from statistics import median
root = Path(__file__).resolve().parents[1]
def read(name):
    with (root/'results'/name).open(encoding='utf-8') as f:
        return [{k: float(v) if v else None for k,v in row.items()} for row in csv.DictReader(f)]
data,bench = read('study.csv'),read('bench.csv')
assert len(data)==72 and len(bench)==5
assert all(abs(sum(row[k] for k in ('fill','ask_gone','timeout'))-1)<1e-11 for row in data)
trials=[r for r in data if r['paths']]
stats={'paths':sum(r['paths'] for r in trials),
       'covered':sum(r['ci_low']<=r['fill']<=r['ci_high'] for r in trials),
       'n':len(trials),'err':max(abs(r['mc_fill']-r['fill']) for r in trials),
       'speed':median(r['commands_per_second'] for r in bench),
       'p99':median(r['p99_ns'] for r in bench)}
page=(root/'tools/template.html').read_text(encoding='utf-8')
(root/'Strata.html').write_text(page.replace('DATA_ROWS',json.dumps(data)).replace('STATS_JSON',json.dumps(stats)),encoding='utf-8')
print(stats)
