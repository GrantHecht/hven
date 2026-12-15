# Evidence manifest

Until 2026-12 the measurement evidence behind hven's notes, gates and baselines lived in the
tree under `docs/notes/data/` (176 directories, 299,917 files, 11.49 GB). It was taken out of
the tree before the v0.2.0 tag so that a clone, a checkout of the tag, a submodule and the
release archive stay small. Nothing at build or test time read it; the two A4 gate CSVs that
`IpqpAcceptanceA4` reads were moved, byte for byte, to `tests/qp/fixtures/a4-gate/`.

[`MANIFEST.tsv`](MANIFEST.tsv) has one row per former directory. New evidence is not
committed to the tree: it goes to the evidence archive and gets a row here.

## Columns

| Column | Meaning |
|---|---|
| `path` | the directory as it was in the tree |
| `tree_id_at_359a7d744` | its git tree id at commit `359a7d744` (`git rev-parse 359a7d744:<path>`) |
| `files`, `bytes` | tracked files and their total size at that commit |
| `archive` | archive file name (`<dir>.tar.zst`) |
| `archive_sha256` | sha256 of that archive file |
| `class` | `private`: contains closed-source or licensed solver results (SNOPT and the like: outputs, timings, statuses, counters) or tables and text derived from them; these are internal only and never published (owner rule, 2026-12-12). `public`: everything else, including results of open-source solvers we ran (IPOPT, PIQP, Clarabel, HiGHS). Rows whose closed-source content is limited to `SnoptBridgeGate` pass lines in test logs are `private` by owner decision (2026-12-12) |
| `on_origin_main` | `yes-identical` if `origin/main` (`fc5c0349c`) has the same tree at the same path, so its history stays reachable there; `no` if the directory only ever existed on the M8 branch |
| `notes` | why a row is `private`, and what would need splitting to publish the rest |

## Citations and new evidence

Paths of the form `docs/notes/data/<dir>/...` cited in code comments, notes, docs and
baseline headers refer to manifest rows: `<dir>` is the row, and the rest of the path is a
file inside that row's archive. They are historical citations and are left as written.

New evidence (gate outputs, transcripts, CSVs, reports) is not committed to the tree. It goes to
the evidence archive as one deterministic archive per directory, made with the command below,
and gets a row in `MANIFEST.tsv` (the tree id is then that of the directory as archived). A file
a test reads is a test fixture and lives under `tests/`.

## Verifying a row

Each archive is a deterministic tar of the directory, compressed with zstd:

```sh
LC_ALL=C TZ=UTC tar --sort=name --format=posix \
    --pax-option=exthdr.name=%d/PaxHeaders/%f,delete=atime,delete=ctime \
    --mtime='1970-01-01 00:00:00Z' --owner=0 --group=0 --numeric-owner \
    -C docs/notes/data -cf - <dir> | zstd -12 -T2 -o <dir>.tar.zst
```

(GNU tar 1.35, zstd 1.5.7.) To verify an archive against its row, check its sha256, then
rebuild the tree id from its contents and compare it with `tree_id_at_359a7d744`:

```sh
sha256sum <dir>.tar.zst
mkdir x && zstd -dc <dir>.tar.zst | tar -C x -xf -
git init -q --bare s.git
cd x/<dir> && GIT_DIR=../../s.git GIT_WORK_TREE=. GIT_INDEX_FILE=../../idx \
    git -c core.autocrlf=false -c core.excludesFile=/dev/null add -f -A . && \
    GIT_DIR=../../s.git GIT_INDEX_FILE=../../idx git write-tree
```

All 176 archives were verified this way when the directory was removed (176/176 tree ids
reproduced). While commit `359a7d744` stays reachable (branch `m8` and its history), a row can
also be read straight from git: `git archive 359a7d744 docs/notes/data/<dir>`.

## Obtaining archives

The archives are held by the project. Public-class archives are available on request; the
location they will be published at is to be announced. Private-class archives are not
published.
