# independent reference reader (TunerPro XDF semantics) -> same JSON shape as dump.js
import sys,re,json,struct,xml.etree.ElementTree as ET
binf,xdff=sys.argv[1],sys.argv[2]
b=open(binf,'rb').read(); raw=open(xdff,'rb').read()
txt=raw.decode('latin1')
txt=re.sub(r'<\?xml[^>]*\?>','',txt)
root=ET.fromstring(txt.encode('utf-8')) if txt.lstrip().startswith('<XDFFORMAT') else ET.fromstring(('<r>'+txt+'</r>').encode()).find('XDFFORMAT')
def num(v,d=None):
    if v is None or str(v).strip()=='': return d
    v=str(v).strip()
    try: return int(v,16) if v.lower().startswith('0x') or v.lower().startswith('-0x') else float(v)
    except: return d
hd=root.find('XDFHEADER'); bo=hd.find('BASEOFFSET'); base=0
if bo is not None: base=int(num(bo.get('offset'),0))*(-1 if num(bo.get('subtract'),0) else 1)
df=hd.find('DEFAULTS'); D=dict(bits=int(num(df.get('datasizeinbits'),8)),signed=int(num(df.get('signed'),0)),lsb=int(num(df.get('lsbfirst'),0)))
def mk(eq):
    e=eq.strip() or 'X'
    return lambda X: eval(e,{'__builtins__':{}},{'X':X})
def spec(nd):
    em=nd.find('EMBEDDEDDATA'); s=dict(addr=None,bits=D['bits'],signed=D['signed'],lsb=D['lsb'],cm=0,ms=0,ns=0,rc=None,cc=None)
    if em is not None:
        a=em.get('mmedaddress'); s['addr']=None if a is None else int(num(a))
        s['bits']=int(num(em.get('mmedelementsizebits'),D['bits']))
        tf=em.get('mmedtypeflags')
        if tf is not None: f=int(num(tf)); s['signed']=f&1; s['lsb']=1 if f&2 else 0; s['cm']=1 if f&4 else 0
        s['ms']=int(num(em.get('mmedmajorstridebits'),0)); s['ns']=int(num(em.get('mmedminorstridebits'),0))
        s['rc']=num(em.get('mmedrowcount')); s['cc']=num(em.get('mmedcolcount'))
    m=nd.find('MATH'); s['f']=mk(m.get('equation','X') if m is not None else 'X')
    s['n']=s['bits']//8
    return s
def rd(s,off):
    n=s['n']
    if off is None or off<0 or off+n>len(b): return None
    v=int.from_bytes(b[off:off+n],'little' if s['lsb'] else 'big')
    if s['signed'] and v>=1<<(8*n-1): v-=1<<(8*n)
    return v
def val(s,off):
    r=rd(s,off); return None if r is None else round(s['f'](r)*1e6)/1e6
def cell(s,r,c,rows,cols):
    n=s['n']; ms=s['ms']//8 if s['ms']>0 else 0; ns=s['ns']//8 if s['ns']>0 else 0
    if s['cm']:
        rs=ms or n; cs=ns or ((rows-1)*rs+n if rows>1 else rs)
    else:
        cs=ms or n; rs=ns or ((cols-1)*cs+n if cols>1 else cs)
    return s['addr']+base+r*rs+c*cs
objs=[c for c in root if c.tag in('XDFTABLE','XDFCONSTANT','XDFFLAG')]
byid={}
for c in objs:
    if c.tag in('XDFTABLE','XDFCONSTANT') and c.get('uniqueid'): byid[int(num(c.get('uniqueid')))]=c
def tval(t):  # returns list of values of a 1D table/const (for links)
    if t.tag=='XDFCONSTANT': s=spec(t); return [val(s,s['addr']+base)]
    ax={a.get('id'):a for a in t.findall('XDFAXIS')}; z=spec(ax['z'])
    rows=int(z['rc'] or 1); cols=int(z['cc'] or 1)
    return [val(z,cell(z,r,c,rows,cols)) for r in range(rows) for c in range(cols)]
out=[]
for c in objs:
    title=(c.findtext('title') or '')
    if c.tag=='XDFCONSTANT':
        s=spec(c)
        if s['addr'] is None: continue
        out.append(dict(kind='const',addr=s['addr'],v=val(s,s['addr']+base)))
    elif c.tag=='XDFFLAG':
        s=spec(c)
        if s['addr'] is None: continue
        mask=int(num(c.findtext('mask'),1)); r=rd(s,s['addr']+base)
        out.append(dict(kind='flag',addr=s['addr'],v=None if r is None else (r&mask)==mask))
    else:
        ax={a.get('id'):a for a in c.findall('XDFAXIS')}
        if 'z' not in ax: continue
        z=spec(ax['z'])
        if z['addr'] is None: continue
        rows=int(z['rc'] or (num(ax['y'].findtext('indexcount'),1) if 'y' in ax else 1)); cols=int(z['cc'] or (num(ax['x'].findtext('indexcount'),1) if 'x' in ax else 1))
        Z=[[val(z,cell(z,r,cc,rows,cols)) for cc in range(cols)] for r in range(rows)]
        def axis(a,n):
            if a is None: return []
            s=spec(a); ei=a.find('embedinfo')
            if s['addr'] is not None and s['addr']!=z['addr']:
                st=(s['ms']//8 if s['ms']>0 else 0) or s['n']
                return [val(s,s['addr']+base+i*st) for i in range(n)]
            if ei is not None and ei.get('type')=='3' and ei.get('linkobjid'):
                L=byid.get(int(num(ei.get('linkobjid'))))
                if L is not None: return tval(L)[:n]
            labs=sorted(a.findall('LABEL'),key=lambda l:num(l.get('index'),0))
            labs=[l.get('value') for l in labs]
            if labs and all(re.fullmatch(r'0(\.0+)?',x.strip() or 'x') for x in labs): return []
            return labs
        out.append(dict(kind='table',addr=z['addr'],rows=rows,cols=cols,z=Z,x=axis(ax.get('x'),cols),y=axis(ax.get('y'),rows)))
print(json.dumps(dict(items=out)))
