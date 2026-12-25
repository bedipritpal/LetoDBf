import os,sys,signal,time,socket,shutil,subprocess,tempfile,random,statistics,json
from pathlib import Path
cert=Path(os.environ['LETO_BENCH_CERT_DIR'])
env=os.environ.copy()
env.update(LETO_TLS_CERT=str(cert/'server.pem'),LETO_TLS_KEY=str(cert/'server-key.pem'),LETO_TLS_CA=str(cert/'ca.pem'))
bench=os.environ['LETO_BENCH_CLIENT']
results=[]
def stop(root):
    for entry in Path('/proc').iterdir():
        if entry.name.isdigit():
            try:
                if os.readlink(entry/'exe')==str(root/'letodb'):
                    os.kill(int(entry.name),signal.SIGTERM)
            except OSError: pass
    time.sleep(.2)
def run(root,port,mode,n,delay=None):
    args=[bench,str(port),mode,str(n)]
    if delay is not None: args.append(str(delay))
    return subprocess.Popen(args,env=env,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
def finish(p):
    out,err=p.communicate(timeout=180)
    if p.returncode: raise RuntimeError((p.returncode,out,err))
    return out.strip()
with tempfile.TemporaryDirectory(prefix='leto-traffic-bench-') as tmp:
    root=Path(tmp)
    servers={}
    try:
        for label,binary in [('baseline',os.environ['LETO_BENCH_BASELINE']),('updated',os.environ['LETO_BENCH_UPDATED'])]:
            d=root/label
            d.mkdir()
            shutil.copy(binary,d/'letodb')
            with socket.socket() as s:
                s.bind(('127.0.0.1',0)); port=s.getsockname()[1]
            (d/'letodb.ini').write_text(f'[MAIN]\nPort={port}\nIP=127.0.0.1\nDataPath={d}\nDefault_Driver=CDX\nDebug=0\n')
            subprocess.run([str(d/'letodb')],cwd=d,env=env,check=True,timeout=10)
            servers[label]=(d,port)
            time.sleep(.4)
            print(label,finish(run(d,port,'seed',0)),flush=True)
            print(label,'warmup',finish(run(d,port,'run',10)),flush=True)
        cases=[(label,workers,mode) for label in servers for workers in (1,12) for mode in ('off','10s','10ms')]
        for repeat in range(int(sys.argv[1]) if len(sys.argv)>1 else 3):
            random.Random(repeat).shuffle(cases)
            for label,workers,mode in cases:
                d,port=servers[label]
                poll=run(d,port,'poll',1000000,10000 if mode=='10s' else 10) if mode!='off' else None
                t=time.perf_counter()
                ps=[run(d,port,'run',5000) for _ in range(workers)]
                outputs=[finish(p) for p in ps]
                elapsed=time.perf_counter()-t
                if poll:
                    if poll.poll() is not None:
                        raise RuntimeError(('Monitor exited early', poll.communicate()))
                    poll.terminate()
                    poll.communicate(timeout=5)
                checks=[int(x.split()[2]) for x in outputs]
                if len(set(checks))!=1: raise RuntimeError(('checksum mismatch',outputs))
                row=dict(repeat=repeat,label=label,workers=workers,mode=mode,seconds=round(elapsed,4),ops_per_sec=round(workers*5000/elapsed),checksum=checks[0])
                results.append(row)
                print(json.dumps(row),flush=True)
        Path(os.environ.get('LETO_BENCH_RESULTS','/tmp/leto-traffic-bench-results.json')).write_text(json.dumps(results,indent=2))
    finally:
        for d,port in servers.values(): stop(d)
