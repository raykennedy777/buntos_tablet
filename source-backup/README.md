# Copy of the branches of `source/`

`source/` is a clone of a public repository and is never pushed, so our branches exist only on the Mac. `source-branches.bundle` holds all of them (2026-12-30), on top of the public
commit `9fc7615` (upstream 1.0.5).

| Branch | Content |
|---|---|
| `up105b` | The installed desktop: upstream 1.0.5 with our patches |
| `tablet` | The same work on the older base `aa0831c`. `patches/` is its export |
| `job/*`, `next*` | Work of the threads, merged into both |

Get them back in a new clone of upstream:

```bash
git clone https://github.com/blackmallangcow/buntos-TB375FC source
git -C source fetch ../source-backup/source-branches.bundle 'refs/heads/*:refs/heads/ours/*'
git -C source switch -c tablet ours/tablet
```

Make it again after a commit on `up105b` or `tablet`:

```bash
git -C source bundle create ../source-backup/source-branches.bundle --branches --not origin/main
```

## Branch for upstream

`upstream-prep.bundle` has one branch, `slices`: the installed desktop with the newest work and the cleanup for upstream ([docs/upstream.md](../docs/upstream.md)). It needs `up105b` from the first bundle:

```bash
git -C source fetch ../source-backup/upstream-prep.bundle slices:slices
```
