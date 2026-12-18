import json,sys,subprocess,os
H=os.path.dirname(os.path.abspath(__file__))
def run(binf,xdff):
    a=json.loads(subprocess.check_output(['node',os.path.join(H,'xdf_dump.js'),binf,xdff]))
    r=json.loads(subprocess.check_output(['python3','-I',os.path.join(H,'xdf_ref.py'),binf,xdff]))
    A=[i for i in a['items']]; R=r['items']; probs=[]
    if len(A)!=len(R): probs.append(f"count app={len(A)} ref={len(R)}")
    for i,(p,q) in enumerate(zip(A,R)):
        t=p['title'][:30]
        if p['kind']!=q['kind'] or p['addr']!=q['addr']: probs.append(f"{i} {t}: kind/addr {p['kind']} {p['addr']} vs {q['kind']} {q['addr']}");continue
        if not p['in']: probs.append(f"{i} {t}: OUT OF RANGE")
        if p['kind']=='table':
            if (p['rows'],p['cols'])!=(q['rows'],q['cols']): probs.append(f"{i} {t}: shape {p['rows']}x{p['cols']} vs {q['rows']}x{q['cols']}")
            elif any(abs((u or 0)-(v or 0))>1e-4 or (u is None)!=(v is None) for ru,rv in zip(p['z'],q['z']) for u,v in zip(ru,rv)): probs.append(f"{i} {t}: Z differs")
            for k in 'xy':
                pa=[str(v) if not isinstance(v,(int,float)) else round(float(v),4) for v in p[k]]; qa=[str(v) if not isinstance(v,(int,float)) else round(float(v),4) for v in q[k]]
                if pa!=qa: probs.append(f"{i} {t}: {k}-axis app({p[k+'how']})={p[k][:5]}.. ref={q[k][:5]}..")
        elif p['v']!=q['v']: probs.append(f"{i} {t}: {p['v']} vs {q['v']}")
    return probs,a
if __name__=='__main__':
    p,a=run(sys.argv[1],sys.argv[2]); print("adj",a['adj'],"items",len(a['items'])); print("\n".join(p) or "ALL MATCH")
