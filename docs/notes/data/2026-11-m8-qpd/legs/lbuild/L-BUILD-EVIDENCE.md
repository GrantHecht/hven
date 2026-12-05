# L-BUILD evidence (QPD, F1/F3 steps) -- run 2026-12-03

Scope of this run: F1 (Debug full ctest at H) and F3 (Release full ctest at H), run through `legs/l_build.sh F1|F3` and
recorded by `hvb precondition record`. The `arms` step (`hvb build` of every arm) and the reported Release ctest at each
band arm's defaults commit were NOT run here; L-BUILD's arm-build half is still to do.

- H = qpd-amend-m8 6399124ff35fb456c0e72d5f6e9cc7177d100bab (detached worktree, submodules at the pinned shas).
- Presets `linux-clang-debug` (build-debug) and `linux-clang-release` (build); ninja -j4, `ctest -j4`, one box lane each
  (`box-lane -- setsid -w`, lane 0), not exclusive; wall-clock not asserted.
- Kit: export kit-p3-qpd-8d91377, KIT-TREE 1773dabce5943d62288f8206ba77ffe3775b4215 (dirty=0 in both records).
- hvcheck: hvcheck-m8 2a54e2c34 (HVCHECK_ROOT), blobs verified against INSTRUMENTS.txt. Preflight: all shim blobs, the four
  hvcheck blobs and KIT-TREE match; `hvb check round.toml` rc 0.

| step | build | ctest | JUnit sha256 | hvcheck result (this dir) | precondition record (this dir; sha256 of the file) |
|---|---|---|---|---|---|
| L-F1 Debug | rc 0 | rc 0; 100% passed, 0 failed of 4330 run (4332 listed; 2 disabled, 7 skipped) | 6b25071566e35de7835217030925dce592d26040184e45056e947cf18b1f2812 | L-F1.hvcheck.json c38d4415c7b87a6767afe7e557a16c414738380a4460016bdcb7ddaf924dd43f | L-F1.record.json b623cbc3bff45535202f4a84a975a76c22dead6613a702811cde23c94f612693 |
| L-F3 Release | rc 0 | rc 0; 100% passed, 0 failed of 4330 run (4332 listed; 2 disabled, 1 skipped) | ba700fb612fcc650d8d7dab700b10444e9a879699e12fc50fd55a4111fb975ca | L-F3.hvcheck.json 353cbc083a723442935817249322913f1810ee9b3fb5f88ec0b23c0004d9556c | L-F3.record.json 4e40ec5b6476d5ba6cca22bd78119623ca8abc5a9eafe81b1838cf755c9d12e9 |

Both records: `PRECONDITION L-F<n> kind=pass-set rc=0 passed=1 counts=failed=0,required=26,required_passed=26,tests_total=4332`.
Live records: `$HVB_DATA/stores/2026-12-qpd/preconditions/L-F1.json`, `.../L-F3.json`. The 4 MB JUnit XMLs and ctest logs are
archived (not committed) at `$HVB_DATA/archive/qpd-lbuild/`; the digests above identify them.

Note: the first Release attempt died at the build step on a driver-script bug of mine (it passed `build-debug` as the
build dir of the Release preset); no source or ctest was involved, and the rerun used the same configured tree.
