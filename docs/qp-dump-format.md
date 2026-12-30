# QP dump format

Two versions exist. The library's writer, and the Python producer (`qpio.write_dump`, used by
`mm_convert.py`), write **version 2** (`D4QP 2`) since 0.2.0: it records the solve's complete
QP-layer experimental configuration by name. **Version 1** (`D4QP 1`) is what the writer wrote
before; it is never written again, and the readers (`tests/qp/support/qp_dump.h`,
`tests/qp/oracle_harness/qpio.py`) keep reading it under a frozen grammar (the checked-in fixtures
under `tests/qp/fixtures/` are version 1 and stay so). A reader of an old dump gets what version 1
recorded: the problem, options, seed and point exactly, and every live QP-layer experimental key
at its registry `absent` value (the value that reproduces the solver from before the key existed;
the `cr=1` / `src=1` switch tokens map to `qp.converged_refinement` / `qp.strict_row_certificate`,
and the removed arms' tokens refuse). A reader selects the version's parser by the header line and
refuses any other header.

`SqpAdvancedOptions::qp_dump_directory` with `qp_dump_policy = QpDumpPolicy::kFailed` or `kAll` writes one text
file per qualifying QP solve of an SQP solve: the major's QP, its SOC re-solve, its cap retry, the
certified fallback's walks and each elastic-ladder rung, the restoration phase's included. `kFailed`
writes the solves that end in any status but optimal. kSsn and kIpqp solves are not walk solves and
are not written.

With `experimental.sqp.active_set_kernel` the subproblems of the active-set kernel are written in the
same format: the major's QP, its SOC re-solve, each elastic-ladder rung, the check of an optimal end
and the restoration phase's. A subproblem whose quasi-Newton Hessian has a low-rank part is not
written: the format has no place for that part. `opts`, `experimental` and `threads` are the walk's,
except that `tr_radius` in `opts` is the radius the kernel got; `max_iter` is the cap the walk would
have. `hkc` is what the kernel was told, and `status`, `minors`, `facts` and `x_final` are the
kernel's (without an answer, its last point or 0). Nor are the kernel's labels, its row limit (in
place of `feas_tol`), a correction's start point, a rung's start from a failed end, the price caps or
the other switches of the call recorded, so a replay can end with another status.

## File names

```
qp_p<pid>_s<solver>_<seq>_d<depth>_m<major>_<site>.txt
```

- `pid`: the writing process's id.
- `solver`: a process-unique id of the `SqpSolver` (a restoration phase carries its parent's).
- `seq`: a process-wide sequence number, five digits zero-padded, in solve order.
- `depth`: 0 the primary driver, 1 the restoration sub-driver.
- `major`: the driver's major iteration (`-1` for a solve no site tagged).
- `site`: `main`, `soc`, `retry`, `fallback` (the certified fallback's cold walks), `rung<k>`
  (elastic-ladder rung `k`, 0 the first), `end` (the kernel's check of an optimal end), or `qp`
  (untagged).

Each file is written under a temporary name (`<name>.tmp`) and hard-linked into place, so a reader
never sees a partial file. A file of the final name that already exists is never replaced: the
solve throws `std::runtime_error`. So does a directory that cannot be created or a file that cannot
be written.

## Contents

Text, one item per line, in this order (version 2 as written today; version 1 differs as
described under "Version 2" below):

```
D4QP 2
dims n me mi
infinite_bound v
opts primal_delta dual_mu feas_tol opt_tol max_iter schur_cap schur_cond_max ws_algebra tr_radius independent threads
overrides tr_radius primal_delta dual_mu [row_accuracy_cap row_accuracy_eq_rows]
warm W seed S hot H k0_reused K
result status=S minors=M facts=F hkc=C maxiter=I [tcr=R]
experimental <name>=<value> ...   (every live QP-layer key, sorted by name)
H rows cols nnz        then nnz lines "i j v"
g n                    then n lines
Ae rows cols nnz       then nnz lines "i j v"
be me                  then me lines
Ai rows cols nnz       then nnz lines "i j v"
bi mi                  then mi lines
lower n                then n lines
upper n                then n lines
seed_x n               then n lines        (only when S = 1)
seed_bound_state n     then n integers     (only when S = 1)
seed_ineq_active mi    then mi integers    (only when S = 1)
x_final n              then n lines
```

- Real numbers are written `%.17g` (`inf`, `-inf` and `nan` as such).
- `infinite_bound`: the QP's `infinite_bound`, at or beyond which a bound is absent.
- `opts`: the engine's `QpOptions` as constructed; `max_iter` is the cap the solve ran at;
  `ws_algebra` 0 = kRefactorize, 1 = kSchurBorder; `independent` 0/1.
- `overrides`: the solve's `QpSolveOverrides` (+inf or negative = use the options). Two more tokens
  follow only when the solve carried a finite row-accuracy cap: `row_accuracy_cap row_accuracy_eq_rows`
  (row-accuracy; absent = no cap, so every dump written before the field reads as uncapped).
- `warm`/`seed`/`hot`: 0/1 flags for a warm solve, a seed given, a hot start offered; `k0_reused` the
  solve's counter.
- `result`: QpStatus `status` (0 optimal, 1 iteration limit, 2 infeasible, 3 numerical error),
  `minors` and `facts` (the solve's minor iterations and factorizations), `hkc`
  (`QpOptions::hessian_known_convex`, 0/1) and `maxiter` (the cap again). The degeneracy-arm switches `rk`,
  `db`, `rb`, `eb` and `pt` (the five degeneracy arms) followed until step 9b of the final API round
  removed the arms: the writer no longer writes them, and a reader REFUSES a dump that carries one
  (`rk=1` and the others), naming the removal, since it recorded a solve under an arm that no longer
  exists. Walk-degen's two experimental switches follow, each present only when set (an absent
  token reads as false): `cr`
  `converged_refinement`, `src` `strict_row_certificate`. A dump written before they existed
  carries neither token and replays under neither, as it was solved. `tcr=R` (qp-terminal-cert) is
  an OUTCOME token, not a switch: present only when the solve's last would-be `kOptimal` exit read a
  failed terminal certificate (since stage B such a solve ends `kNumericalError`, or returned to the
  walk and ended otherwise), `R` the first failed condition
  (`detail::QpCertificateRefusal`: 1 row past the structural margin, 2 gray row, 3 bound, 4
  row-accuracy cap, 5 sign, 6 stationarity, 7 complementarity, 8 second order unverified). A dump
  whose solve held its reading, or reached no such exit, carries no `tcr` and is byte-identical to
  one written before the token existed. Readers ignore it.
- `H` is the stored upper triangle; `Ae`, `Ai` are row-major.
- `seed_bound_state`: 0 free, 1 at lower, 2 at upper, 3 fixed. `seed_ineq_active`: 0/1 per row.

The QP: minimize `g'x + x'Hx/2` subject to `Ae x = be`, `Ai x <= bi`, `lower <= x <= upper`, and,
when the effective trust-region radius is finite, `|x - x0|_inf <= tr` about
`x0 = clamp(seed_x or 0, lower, upper)`.

## Not recorded

Tokens of the scratch dumps in `tests/qp/fixtures/e2-d4/` that this writer does not write: the
`result` line's `blk_term`, `cert`, `cert_rej`, `zmcap`, `zmexh`, `retreats`, `exch`, `deferred`,
`undec`, `site` and `solve`, and the `final_bound_state` / `final_active_ineq` integer vectors. The
hot-start cache a hot solve read is not recorded, so a replay of an `H = 1` solve starts warm, not
hot. Older dumps have no `infinite_bound` line; a reader then uses the library default (1e20).

## Reading version 1 (frozen)

Version 1 is never written again once the writer moves to version 2, so its grammar is frozen. It
covers every dump the version-1 writer wrote and the checked-in fixtures under
`tests/qp/fixtures/` (88 files; their `result` lines inventoried at `2e26c032b`). The reader
refuses anything outside it, so nothing in a dump is skipped unread:

- The lines up to `result` in the order above, each with exactly its tokens (`overrides` 3 or 5,
  `warm` exactly `warm W seed S hot H k0_reused K`); `infinite_bound` may be absent.
- A `result` line is one of:
  1. `result` followed by `key=value` tokens, no key twice, each key in this closed set: the
     writer's `status`, `minors`, `facts`, `hkc` (0 or 1), `maxiter`, `tcr` and the switches
     `rk`, `db`, `rb`, `eb`, `pt`, `cr`, `src` (each `=1`); the producer notes `src=external` and
     `mm=<name>` (`mm_convert.py`); the e2-d4 scratch keys `blk_term`, `cert`, `cert_rej`,
     `zmcap`, `zmexh`, `retreats`, `exch`, `deferred`, `undec`, `site`, `solve`; and the
     platform-retake keys `scaled`, `matched`, `retake_refusals` (`e2-d4/SEQ4_LAKES_qp0.txt`).
     Every value other than `mm`'s and `src`'s is a decimal integer. 85 fixtures use this form.
  2. `result entry solve=<integer>` (`e2-d4/BPS_ACOPP57_entry1.txt`, `BPS_ACOPR118_entry9.txt`).
  3. The one prose line of `e2-d4/YRK_YORKNET_qp26_m42.txt`, matched exactly:
     `result derived from YRK_YORKNET_qp26.txt: warm seed = the walk state at the top of pass 42 under the sparse-equil-v2 matched arm M (trust region baked into the bounds)`.

  A switch token absent reads as false. The scratch keys are read and not used.
- The data sections are those listed above plus the scratch `final_bound_state` /
  `final_active_ineq` integer vectors, each once, each followed by exactly its data lines; the
  `seed_*` sections are present exactly when `S = 1`.
- A version-1 dump predates the `experimental` line: every live QP-layer experimental key takes
  its registry `absent` value (the value that reproduces the solver from before the key existed),
  and a key without one makes the dump refuse.

## Version 2 (`D4QP 2`)

Version 2, the version the writer writes, is version 1 with three changes:

1. The header line is `D4QP 2`.
2. The `result` line carries no switch token (`rk`, `db`, `rb`, `eb`, `pt`, `cr`, `src=1`). Its
   keys are `status`, `minors`, `facts`, `hkc`, `maxiter`, `tcr` and the producer notes
   `src=external` and `mm=<name>`; any other token refuses. Forms 2 and 3 above are version 1's
   only.
3. A line follows `result`:

   ```
   experimental qp.converged_refinement=false qp.stationarity_witness_reading=false qp.strict_row_certificate=false
   ```

   It lists the complete effective configuration of every live QP-layer key (`qp.`, `ipqp.`,
   `ssn.`), by registry name, sorted by name, each value in the options dump's spelling. A value
   equal to the default is written like any other, so a later default change does not change what
   the dump replays.

`infinite_bound` is required, and the scratch sections are not part of version 2.

**Reading the `experimental` line.** Every name must be a live QP-layer key of the reading
library: a removed key refuses with its tombstone (what replaced it, or the behaviour that remains),
and an unknown name refuses. No name appears twice, and each value parses as its key's type within
its range. A live QP-layer key the line does not name (the dump predates the key) takes the key's
`absent` value, or the dump refuses when the key has none. A recorded solve without the line
refuses.

**External dumps.** A dump whose `result` line carries `src=external` (written by
`qpio.write_dump` and `mm_convert.py`) is a problem, not a recorded solve: it replays on the
library's default `QpOptions` and default experimental configuration, and in version 2 it carries
no `experimental` line (one present refuses). A new QP-layer key needs no format change: it appears
on the `experimental` line by name.

