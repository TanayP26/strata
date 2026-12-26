"""Build, check and run Strata v2 without modifying the original sample rows."""
import os
from pathlib import Path
from datetime import datetime
from shutil import which
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
os.chdir(root)
if os.name=='nt':
    ucrt=Path('C:/msys64/ucrt64/bin')
    if ucrt.is_dir():
        os.environ['PATH']=str(ucrt)+os.pathsep+os.environ['PATH']
for name in ('cmake','ctest','ninja','g++'):
    if not which(name):
        sys.exit('Missing tool: '+name)
def run(*args, **options):
    print('>', *args,flush=True)
    return subprocess.run(args,check=True,**options)

build=root/'build-v2'
run('cmake','-S','.', '-B',str(build),'-G','Ninja','-DCMAKE_BUILD_TYPE=Release',
    '-DCMAKE_CXX_COMPILER='+Path(which('g++')).as_posix())
run('cmake','--build',str(build),'--parallel','4')
run('ctest','--test-dir',str(build),'--output-on-failure')
exe=str(build/('strata.exe' if os.name=='nt' else 'strata'))
actual=run(exe,'replay',input=Path('examples/session.txt').read_bytes(),stdout=subprocess.PIPE)
if actual.stdout.splitlines()!=Path('examples/expected.txt').read_bytes().splitlines():
    sys.exit('Example trade tape mismatch')
output=root/'runs'/datetime.now().strftime('%Y%m%d-%H%M%S-%f')
output.mkdir(parents=True)
for file,args in [('mixed',['mixed','256000']),('depth',['depth'])]:
    with (output/(file+'.csv')).open('wb') as dest:
        run(exe,*args,stdout=dest)
with (output/'compiler.txt').open('wb') as dest:
    run('g++','--version',stdout=dest)
run(sys.executable,'tools/v2.py',str(output))
