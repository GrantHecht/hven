import json,sys,re
def load(p): return [json.loads(re.sub(r"(?<![\w.])-?inf(?![\w])", lambda m: ("-1e999" if m.group(0).startswith("-") else "1e999"), re.sub(r"-?nan","null",l))) for l in open(p)]
ev=[e for e in load(sys.argv[1]) if e['conv']]
for e in ev[-3:]:
    es,eS,dd=e['es'],e['eS'],e['dd']; obj=e['obj']
    n=len(es)
    jmaxS=max(range(n),key=lambda j:eS[j]); jmaxs=max(range(n),key=lambda j:es[j])
    print('iter',e['iter'],'engine stat max %.3g at j=%d (eS %.3g, d %.3g)'%(es[jmaxs],jmaxs,eS[jmaxs],dd[jmaxs]),'| max engine summand %.3g at j=%d (es %.3g, rel %.2g, d %.3g)'%(eS[jmaxS],jmaxS,es[jmaxS],es[jmaxS]/eS[jmaxS],dd[jmaxS]))
    print('  u*maxS = %.3g'%(2**-53*eS[jmaxS]), ' max |lam~_e| %.3g'%max(abs(v) for v in e['ele']))
    # components by engine summand size bins
    import math
    top=sorted(range(n),key=lambda j:-eS[j])[:8]
    for j in top: print('   j %d eS %.3g es %.3g rel %.2g d %.3g'%(j,eS[j],es[j],es[j]/eS[j] if eS[j] else 0,dd[j]))
    for j in (8,11): print('   p-col j %d eS %.3g es %.3g rel %.2g d %.3g caller r %.3g'%(j,eS[j],es[j],es[j]/eS[j],dd[j],es[j]/(obj*dd[j])))
