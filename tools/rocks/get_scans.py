import json,os,sys,subprocess,concurrent.futures as cf
base=os.environ.get('OUT','scans')
def curl(u,o): subprocess.run(['curl','-sSf','-m','80','-o',o,u],check=True)
def one(n):
    d=f'{base}/{n}'; os.makedirs(d,exist_ok=True); curl(f'https://api.polyhaven.com/files/{n}',d+'/files.json')
    g=json.load(open(d+'/files.json'))['gltf']['1k']['gltf']; jobs=[(g['url'],d+'/m.gltf')]
    for p,i in g['include'].items():
        q=os.path.normpath(os.path.join(d,p)); assert q.startswith(d+'/'); os.makedirs(os.path.dirname(q),exist_ok=True); jobs.append((i['url'],q))
    for j in jobs: curl(*j)
    return n,sum(os.path.getsize(j[1]) for j in jobs)//1024
with cf.ThreadPoolExecutor(4) as ex:
    for f in [ex.submit(one,n) for n in sys.argv[1:]]:
        try: print(*f.result(),'KB')
        except Exception as e: print('ERR',str(e)[:120])
