#!/bin/bash
# try-slices.sh <worktree of source/> [slice...]: put each slice of slices.txt alone on upstream main.
# It says "ok", "ok, list files" (only files such as `series` need their lines added), or where it stops.
# A slice that applies stays as branch try/<slice>. The worktree loses all its changes: use one made for this:
#   git -C source worktree add --detach ../slice-try origin/main
H=$(cd "$(dirname "$0")" && pwd); W=${1:?worktree}; shift
cd "$W" || exit 1
[ "$(git rev-parse --git-dir)" != "$(git rev-parse --git-common-dir)" ] || { echo "$W is not an extra worktree" >&2; exit 1; }
A=$(mktemp); trap 'rm -f "$A"' EXIT
printf '%s merge=union\n' series '*.ftl' third_party/README.md 'docs/**/*.md' files.list >"$A"
while read -r n commits; do
	[ $# = 0 ] || [[ " $* " = *" $n "* ]] || continue
	for how in "ok" "ok, list files"; do
		git checkout -q --detach -f origin/main; git clean -fdq -e target
		stop=
		for c in $commits; do
			if [ "$how" = ok ]; then git cherry-pick --allow-empty --keep-redundant-commits "$c"
			else git -c core.attributesFile="$A" cherry-pick --allow-empty --keep-redundant-commits "$c"; fi >/dev/null 2>&1 && continue
			stop="stops at $c: $(git diff --name-only --diff-filter=U | tr '\n' ' ')"; git cherry-pick --abort; break
		done
		[ -n "$stop" ] || { git branch -qf "try/$n"; echo "$n: $how"; break; }
	done
	[ -z "$stop" ] || echo "$n: $stop"
done <"$H/slices.txt"
