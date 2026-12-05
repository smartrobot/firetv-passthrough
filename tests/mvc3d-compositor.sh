#!/bin/sh
set -eu
. ./scripts/mvc3d-compositor.sh
test_dir=$(mktemp -d)
trap 'rm -rf "$test_dir"' EXIT
MVC_COMPOSITOR_WAS="$test_dir/saved"
service() {
    case "$3" in
        1010)
            [ ! -e "$test_dir/bad-query" ] || { echo malformed; return; }
            printf '  0x00000010: 0000000%s\n' "$(cat "$test_dir/current")"
            ;;
        1008)
            [ ! -e "$test_dir/bad-set" ] || return 1
            printf '%s\n' "$5" > "$test_dir/current"
            ;;
        *) return 1 ;;
    esac
}
for original in 0 1; do
    echo "$original" > "$test_dir/current"
    mvc_compositor_take
    [ "$(cat "$test_dir/current")" = 1 ]
    [ "$(cat "$MVC_COMPOSITOR_WAS")" = "$original" ]
    mvc_compositor_take
    [ "$(cat "$MVC_COMPOSITOR_WAS")" = "$original" ]
    mvc_compositor_restore
    [ "$(cat "$test_dir/current")" = "$original" ]
    [ ! -e "$MVC_COMPOSITOR_WAS" ]
done
touch "$test_dir/bad-query"
if mvc_compositor_take; then exit 1; fi
[ ! -e "$MVC_COMPOSITOR_WAS" ]
rm "$test_dir/bad-query"
echo 0 > "$test_dir/current"
touch "$test_dir/bad-set"
if mvc_compositor_take; then exit 1; fi
[ "$(cat "$MVC_COMPOSITOR_WAS")" = 0 ]
if mvc_compositor_restore; then exit 1; fi
[ -e "$MVC_COMPOSITOR_WAS" ]
rm "$test_dir/bad-set"
mvc_compositor_restore
[ "$(cat "$test_dir/current")" = 0 ]
echo 'Compositor save, apply, restore, and failure tests passed'
