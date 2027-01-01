"""Run without talking to actual LAN devices or writing real credentials."""
import subprocess as sp
import hashlib, os, tempfile, zipfile
from pathlib import Path

root = Path(__file__).resolve().parent
resources = root/'build/声桥.app/Contents/Resources'
env = dict(os.environ, GOPROXY='off', GOTOOLCHAIN='local', GOWORK='off')
# cgo does not detect edits above lan/ when loading cached objects.
digest = hashlib.sha256(b''.join((root/f).read_bytes() for f in ('mixer.c','mixer.h','resampler.h'))).hexdigest()
env['CGO_CFLAGS'] = '-O2 -DSOURCE_'+digest
win = dict(env, GOOS='windows', GOARCH='amd64', CGO_ENABLED='0')
for cmd, e in [(['go','test','-count=1','-timeout','40s','./...'],env),
               (['go','vet','./...'],env),(['go','vet','./...'],win),
               (['go','test','-c','-o',str(root/'build/sender-test.exe')],win)]:
    sp.run(cmd, cwd=root/'lan', env=e, check=True)
with tempfile.TemporaryDirectory(prefix='lan-test-') as temp:
    d = Path(temp)
    (d/'Menu.swift').write_text((root/'MenuBar.swift').read_text().split('@main')[0])
    # Exercise the receiver's exact UID lookup. No AudioUnit is created.
    (d/'route.c').write_text('#include "audio_darwin.c"\nunsigned lookup(const char *uid){return resolve(uid); }\n')
    sp.run(['xcrun','clang','-I',root/'lan','-O2','-c',d/'route.c','-o',d/'route.o'],check=True)
    sp.run(['xcrun','swiftc','-swift-version','5','-parse-as-library','DeviceRecords.swift','ReceivingControl.swift',
            'LocalControlServer.swift','LANControl.swift','LANControlTests.swift',
            str(d/'Menu.swift'),str(d/'route.o'),'-framework','AudioUnit','-framework','AudioToolbox','-o',str(d/'lan-test')],cwd=root,check=True)
    sp.run([d/'lan-test',d,resources],check=True,timeout=15)
    assert (d/'test.zip').stat().st_mode & 0o777 == 0o600
    with zipfile.ZipFile(d/'test.zip') as z:
        assert set(z.namelist())=={'Shengqiao.exe','Shengqiao.pair','Windows.txt','LICENSE','GO-LICENSE.txt'}
        assert z.read('Shengqiao.pair')==bytes([7])*32
        assert z.read('Shengqiao.exe')==(resources/'Shengqiao.exe').read_bytes()
        assert z.read('Shengqiao.exe')[:2]==b'MZ'
    assert not list(resources.rglob('*.pair'))
    print('PASS: kit contents, replacement, permissions and no bundled private pairing')
