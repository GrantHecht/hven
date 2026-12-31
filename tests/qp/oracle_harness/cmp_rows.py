import sys,os,re
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
import reserved_names
a,b=sys.argv[1],sys.argv[2]
skip=re.compile(r'(wall|time|seconds|_s$|_ms$|digest|pin_sha|path|host|date|pid)',re.I)
def load(p):
    d={}
    for l in open(p):
        if '=' in l:
            k,v=l.rstrip('\n').split('=',1); d[k]=v
    return d
for d in (a,b):
    for lab in reserved_names.names_in(d):
        if os.path.isdir(os.path.join(d,lab)): reserved_names.names_in(os.path.join(d,lab))
same=diff=0
for lab in sorted(os.listdir(a)):
    if not os.path.isdir(os.path.join(a,lab)) or lab=='dumps': continue
    for f in sorted(os.listdir(os.path.join(a,lab))):
        if not f.endswith('.out'): continue
        pb=os.path.join(b,lab,f)
        if not os.path.exists(pb): print('NOBASE',lab,f); continue
        x,y=load(os.path.join(a,lab,f)),load(pb)
        ks=[k for k in set(x)|set(y) if not skip.search(k) and x.get(k)!=y.get(k)]
        if ks: diff+=1; print('DIFF',lab,f,[(k,x.get(k),y.get(k)) for k in sorted(ks)][:8])
        else: same+=1
print('identical',same,'differing',diff)
