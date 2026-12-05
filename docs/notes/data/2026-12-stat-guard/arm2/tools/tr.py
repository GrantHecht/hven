import json,sys
import re
def load(p): return [json.loads(re.sub(r"(?<![\w.])-?inf(?![\w])", lambda m: ("-1e999" if m.group(0).startswith("-") else "1e999"), re.sub(r"-?nan", "null", l))) for l in open(p)]
ref=[e for e in load(sys.argv[2]) if e['acc'] and e['conv']][-1]
xr=ref['x']; ler=ref['le']; lir=ref['li']
ev=load(sys.argv[1])
print('n',len(xr),'me',len(ler),'mi',len(lir),'ref f',ref['f'])
for e in ev:
    dx=max(abs(a-b)/max(1,abs(b)) for a,b in zip(e['x'],xr))
    w=e['worst'][0]
    rows=';'.join('%s%d:c=%.4g,lam=%.6g(ref %.6g)'%(r[0],r[1],r[2],r[3],(ler if r[0]=='e' else lir)[r[1]]) for r in w['rows'])
    if e['iter']%int(sys.argv[3] if len(sys.argv)>3 else 1)==0 or e['conv']:
        print(e['iter'],'conv',e['conv'],'acc',e['acc'],'nfs',e['nfs'],'tested %.2g'%e['tested'],'f %.15g'%e['f'],'dx %.2g'%dx,'| j',w['j'],'ratio %.3g'%w['ratio'],'d %.3g'%w['d'],'x %.10g'%w['x'],'xref %.10g'%xr[w['j']],'r %.4g'%w['r'],'g %.6g'%w['g'],'S %.3g'%w['S'],'|',rows)
