# Kernel patches for the next rebase of `source/`

Upstream now has its own kernel patch `0277`. These are our three kernel commits with new
numbers, for branch `tablet` after a rebase on upstream `aa0831c` or later.

| File here | Kernel patch, old → new | Replaces |
|---|---|---|
| `0001` | 0277 → 0278, cgroup crash | `patches/0001` |
| `0002` | 0277 → 0279, voter votes | `patches/to-apply/0003` |
| `0003` | 0278 → 0280, test switch for the power domains | `patches/to-apply/0008` |

- Only the numbers and the place in `series` are different.
- Checked: `git am` works on `aa0831c`, and the kernel patches apply to 7.2.12 after 0277.
- Without the rebase, use the old files. Delete this folder after the rebase.
