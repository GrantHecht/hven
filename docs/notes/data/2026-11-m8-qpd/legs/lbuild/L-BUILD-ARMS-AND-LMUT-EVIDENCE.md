# L-BUILD arms half and L-MUT evidence (QPD) -- run 2026-12-03

Instruments: kit export kit-p3-qpd-8d91377 (KIT-TREE 1773dabce5943d62288f8206ba77ffe3775b4215) for every kit call except
`hvb build`, which ran from a detached checkout of hven-bench at exactly 8d91377edd18732c5e4b7a0ce6b3df3af975113a
(owner-authorized; `hvb check` there reports the same KIT-TREE, dirty=0; INSTRUMENTS.txt: builds run from the checkout).
HVCHECK_ROOT = detached hven at d3d0aef75f5fc913f9fb75ee2245bdd61f355739 (four blobs verified). Shim blobs verified.
All box work under `box-lane -- setsid -w` in lane 0, not exclusive; ctest -j4.

## Arms (`legs/l_build.sh arms` = `hvb build round.toml`, lanes from lanes_tree 4319ab15): RESULT build rc=0
Raw: lbuild/arms/arms.build.log (sha256 ce8ef5e7...). BINARIES.json (store): sha256 271785d5d6372c38db098e094621e0e57dc12b09fae18a0d2178f19ab3bd393d.

| arm | hven_sha | build_id | lane_sha256 |
|---|---|---|---|
| QB  | f02e11035d11 | 3eabb21723212e26 | 0fd3d30daec8e09ace6ab1af05d26e0e8d71f944ad32c66f3de9bfc8f08bb2d4 |
| QBN | f02e11035d11 | 3eabb21723212e26 | (same binary as QB) |
| Q0  | 6399124ff35f | fc4defa86710f110 | dfc4cf70f23c4403218011a4df8f07224c2480c16d597f5dab5d1ae3a038b762 |
| QP  | 8eb8bb2c0efc | fccef8dc7de0088a | 819dd6622fb644231658b1ac1a81c801514c025ca1d0329d3d69699510078d31 |
| QmA | 0eca6700300f | 90a6fe9a605497cb | 1adf356e6674ddf934eee761265e5eedd2ae55d1998b22a2bcaf788e5f936251 |
| QmB | a67c6d2bad84 | 98decf17441a3a38 | d521af1fe969258a83e67bcc5638522f77bcc488cfecafb4466701a2a85fcb32 |
| QmC | bc7c77ca11c4 | 56cdcd25608451f7 | fecafd9a437bb65e872545f00893db3fa0b129df15419ad17f468164a37ad3a9 |
| QmD | b0694e3b49a1 | da2a2b15d17b20c9 | 059b1b0b5c03fb9e5f587508b26a8b01fd93f8b1e04dc6ea3d863d43604ba109 |

All lib closures equal 7fee999ef0f9072659ffb73643676369c89e52d32886cc5d0254bdafb75267a1.
The five qpd-arm-h6399124-* branch tips equal round.toml's arm shas.

## Release full ctest at each band arm's defaults commit (REPORTED, D-7: tests that pin a default may fail here)
Method: the F3 Release tree (preset linux-clang-release, `build`) re-used incrementally, source checked out at each arm
commit, `cmake --build -j4`, `ctest -j4`. Build rc 0 and ctest rc 8 (failures) at every arm; none is a gate.
Failed-test name lists: lbuild/arms/fail-<arm>.txt. JUnit XML + logs archived at $HVB_DATA/archive/qpd-lbuild-arms/ (not committed).

| arm | failed of 4330 run | JUnit sha256 | fail list sha256 |
|---|---|---|---|
| QP  | 50 | 14d1ed84e9863a4aa708bf75dffdff2c0dc1fdd25a9451577f0fa92a7c875f98 | 58e69131... |
| QmA | 21 | 420fbe7f864f88536a4988ffe98fb9bd1e461a7289d38c491a18a1cb8dd0ff5a | efe9c9e1... |
| QmB | 51 | 5d9c1fb0d37468c3ceddf7ffd08b0158c0af427d34d51421936f35abe19dadcd | fbe4a9d4... |
| QmC | 46 | 0f1a2b612debc0be78e38fc6c22efc999845e94f2ae074a2ae850fc883df151f | d59b6da9... |
| QmD | 49 | 78069908a908d8a3ffd885e20fadde1db8eeb47d88199356cab5bc234e6ac5c3 | 03aa09a2... |

## L-MUT (`legs/l_mut.sh`): RESULT rc=0 PASS
Runner tests/qp/qpd_mutations.py at H 6399124ff (blob b8e6df66f51e5dd01324b07d0fcf2e869e1de36e), Release `build` tree,
`--root . --build build`, runner rc 0. Baseline: all 53 named killers run and pass clean; restored tree rebuilt and clean.
Record: `PRECONDITION L-MUT kind=mutations rc=0 passed=1 counts=equivalent=1,killed=61,mutants=61,survivors=0`
(A0 re-add listed EQUIVALENT per D-6.2 I-7). No survivors, no INVALID, no BUILD-FAIL.
Files (legs/lmut/): mut-output.txt fdeed12b...; L-MUT.hvcheck.json 09b3d53f84eec37e276cf3d32e42bb5f8833f32ddedec154f21c6396461f8016;
L-MUT.record.json (copy of $HVB_DATA/stores/2026-12-qpd/preconditions/L-MUT.json) 2d38e591914d2bca35f4fe4f6f9dda19bf331e1f013a8b8f5b52e93c2d3dfd36.
Build tree choice (Release) is mine: the declaration names no build type for I-7; Release kills are the stricter reading
(Debug-only asserts cannot add kills).
