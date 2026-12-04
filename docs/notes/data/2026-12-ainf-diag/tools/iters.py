import json
import sys


def g(v, f=".4g"):
    return "-" if v is None else (format(v, f) if isinstance(v, (int, float)) and not isinstance(v, bool) else str(v))


for line in open(sys.argv[1]):
    e = json.loads(line)
    if e["ev"] == "iter":
        s = e.get("sqp") or {}
        print(f'd{e["depth"]} it{e["iter"]:>3} f={g(e["f"]):<11} fr={g(e.get("f_recovery")):<10} h={g(s.get("violation_l1")):<10} st={g(e["stationarity"]):<9} '
              f'feas={g(e["feasibility"]):<9} step={g(e["step"]):<9} tr={g(s.get("trust_radius")):<8} v={g(s.get("verdict")):<10} qp={g(s.get("qp_status")):<9} '
              f'el={g(s.get("elastic")):<5} pred={g(s.get("pred_df"))} htr={g(s.get("h_trial"))} hlin={g(s.get("h_lin"))}')
    elif e["ev"] == "message":
        print(f'   msg d{e["depth"]} it{e.get("iter")} {e["kind"]} a={e.get("a")} b={e.get("b")} s={e.get("s")} k={e.get("k")}')
    elif e["ev"] == "solve.end":
        print(f'   END d{e["depth"]} {e["status"]} {e.get("stop_reason")} cert={e.get("infeasibility_certified")} iters={e["iterations"]}')
