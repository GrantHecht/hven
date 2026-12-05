import glob,os,collections
def fields(p):
    d={}
    for l in open(p):
        if "=" in l and not l.startswith("hven_pin_sha"):
            k,v=l.rstrip("\n").split("=",1); d[k]=v
    return d
c=collections.Counter(); nrows=0; clean=0
for ref,vs in (("r6R","H0 P"),("r6S","X1 X2")):
    for v in vs.split():
        for f in sorted(glob.glob(f"{ref}/*__{v}.row")):
            a=fields(f); b=fields("r6/"+os.path.basename(f)); nrows+=1
            ks={k for k in set(a)|set(b) if a.get(k)!=b.get(k)}
            for k in ks:c[k]+=1
            if not ks: clean+=1
print(nrows,clean); 
for k,n in c.most_common(): print(n,k)
