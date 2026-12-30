# Source this file. It sets LEGION and TABLET to the Wi-Fi addresses in the table "Machines" of private.local.md,
# which is only in the main checkout. A value from the environment counts first.
_p=$(cd "$(dirname "${BASH_SOURCE[0]}")" && git rev-parse --git-common-dir | sed "s|^\.\.|$PWD/..|") && _p=$(cd "$(dirname "$_p")" && pwd)/private.local.md
_a() { grep "^| $1 " "$_p" 2>/dev/null | grep -oE '@[0-9]+(\.[0-9]+){3}' | head -1 | tr -d @; }
LEGION=${LEGION:-$(_a Legion)}; TABLET=${TABLET:-$(_a Tablet)}
[ -n "$LEGION" ] && [ -n "$TABLET" ] || { echo "no address of the Legion or the tablet in $_p" >&2; exit 1; }
