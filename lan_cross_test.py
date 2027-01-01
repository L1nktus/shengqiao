"""Optional Windows/Mac interoperability test, local only with a new test bottle."""
import os
from pathlib import Path
import subprocess as sp
import tempfile

root = Path(__file__).resolve().parent
cx = Path('/Applications/CrossOver.app/Contents/SharedSupport/CrossOver/bin')
with tempfile.TemporaryDirectory(prefix='shengqiao-interop-') as tmp:
    bottle = str(Path(tmp)/'test')
    exe = str(Path(tmp)/'sender-test.exe')
    env = dict(os.environ, WINEDEBUG='-all', GOTOOLCHAIN='local', GOPROXY='off',
               GOWORK='off', SQ_TEST_WINE=str(cx/'wine'), SQ_TEST_BOTTLE=bottle,
               SQ_TEST_EXE=exe)
    sp.run(['go','test','-c','-o',exe],cwd=root/'lan',check=True,
           env=dict(env,GOOS='windows',GOARCH='amd64',CGO_ENABLED='0'))
    sp.run([cx/'cxbottle','--bottle',bottle,'--create','--template','win10_64'],
           check=True,env=env,timeout=60,stdout=sp.DEVNULL,stderr=sp.DEVNULL)
    sp.run(['go','test','-count=1','-v','-run','^TestCrossPlatform$','-timeout','65s'],
           cwd=root/'lan',check=True,env=env,timeout=90)
