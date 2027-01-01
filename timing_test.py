from pathlib import Path
import struct,subprocess as sp,tempfile,csv,time
with tempfile.TemporaryDirectory() as temp:
    d=Path(temp)
    sp.run(['./build/timing-test',d],check=True)
    raw=d/'arrival-v1.bin'
    assert raw.stat().st_size==1048576 and raw.stat().st_mode&0o777==0o600
    a=list(struct.iter_unpack('<4I',raw.read_bytes()))
    assert a[-2][1]==44100 and a[-2][2]+1==a[-1][2] and a[-3][2]+1==a[-2][2]
    report=d/'comparison-v1.csv'
    def run(ok=True):
        assert (sp.run(['./build/声桥.app/Contents/Resources/timing-replay',d],timeout=8).returncode==0)==ok
    raw.write_bytes(b'invalid');run(False)
    raw.write_bytes(struct.pack('<4I',0,48000,1,999999));run(False)
    raw.write_bytes(b''.join(struct.pack('<4I',i*10000,rate,k,rate//100)
        for k,rate in enumerate([44100,48000],1) for i in range(9001)))
    start=time.monotonic();run();print('180 s simulation, 9 passes wall seconds',round(time.monotonic()-start,3))
    rows=list(csv.DictReader(report.open()))
    assert len(rows)==18 and {r['rate'] for r in rows}=={'44100','48000'}
    assert {r['target_ms'] for r in rows}=={'32','30','35'}
    assert all(r['target_ms']=='32' and r['eligible']=='0' for r in rows[::3])
    assert all(r['underruns']=='0' and r['drops']=='0' for r in rows)
    assert report.stat().st_mode&0o777==0o600
    raw.write_bytes(b''.join(struct.pack('<4I',i*10000,48000,1,480) for i in range(3000) if i%400>10))
    run()
    assert all(int(r['underruns'])>0 for r in csv.DictReader(report.open()))
    print('PASS timing isolation, rotation, malformed input, steady and interrupted streams')
