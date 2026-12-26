"""Build a self-contained report using Python's standard library."""
import csv, json, sys
from pathlib import Path
base=Path(__file__).resolve().parents[1]
folder=Path(sys.argv[1]) if len(sys.argv)>1 else base/'results'
def read(file):
    with (folder/file).open(encoding='utf-8-sig') as f:
        return list(csv.DictReader(f))
m,d=read('mixed.csv'),read('depth.csv')
def require(ok):
    if not ok: raise ValueError('Incomplete or inconsistent v2 output')
require(len(m)==12 and len(d)==216)
for seed in range(271828,271834):
    pair=[r for r in m if int(r['seed'])==seed]
    require(len(pair)==2 and {r['allocator'] for r in pair}=={'pool','default'})
    require(pair[0]['digest']==pair[1]['digest'])
    for r in pair:
        require(sum(int(r[k]) for k in ['posts','cancels','amends','markets','iocs','foks'])==int(r['commands']))
require(len({r['commands'] for r in m})==1)
for r in d:
    require(0<=float(r['fill'])<=float(r['reference_64'])+1e-12<=1.000000000001)
require({(float(r['seconds']),int(r['regime']),int(r['ahead']),int(r['cap'])) for r in d}==
        {(t,z,a,c) for t in (.25,1,2) for z in (0,1) for a in (0,2,4,8) for c in (5,6,8,10,12,16,24,32,64)})
template=(base/'tools/v2.html').read_text(encoding='utf8')
def encode(rows):return json.dumps(rows).replace('<',r'\u003c')
page=template.replace('MIXED_DATA',encode(m)).replace('DEPTH_DATA',encode(d))
label='Windows · Core i7-14700HX · GCC 16.2.0' if len(sys.argv)==1 else 'Local run'
target=base/'Strata_v2.html' if len(sys.argv)==1 else folder/'Strata_local_v2.html'
target.write_text(page.replace('RUN_LABEL',label),encoding='utf8')
print('Verified six paired digests and 216 depth cases.',target)
