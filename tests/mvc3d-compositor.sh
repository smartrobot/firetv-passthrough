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
MVC_OUTPUT_FILE="$test_dir/mvc3d-output-mode"
MVC_OUTPUT_STATUS="$test_dir/output-status"
MVC_OUTPUT_SAVED=frame_packing
mvc_output_keep frame_packing
[ ! -e "$MVC_OUTPUT_FILE" ] && [ ! -e "$MVC_OUTPUT_STATUS" ]
for mode in tab sbs void3d frame_packing; do
    mvc_output_keep "$mode"
    [ "$(cat "$MVC_OUTPUT_FILE")" = "$mode" ]
    [ "$(cat "$MVC_OUTPUT_STATUS")" = SAVED ]
    [ ! -e "$MVC_OUTPUT_FILE.tmp" ]
done
if mvc_output_save 'tab; rm -rf /'; then exit 1; fi
[ "$(cat "$MVC_OUTPUT_FILE")" = frame_packing ]
mkdir "$test_dir/readonly"
MVC_OUTPUT_FILE="$test_dir/readonly/mvc3d-output-mode"
chmod 500 "$test_dir/readonly"
if [ "$(id -u)" != 0 ]; then
    mvc_output_keep tab
    [ "$(cat "$MVC_OUTPUT_STATUS")" = SAVE_FAILED ]
    [ "$MVC_OUTPUT_SAVED" = tab ]
    [ ! -e "$MVC_OUTPUT_FILE" ]
fi
chmod 700 "$test_dir/readonly"
echo 'Compositor save, apply, restore, failure, and output persistence tests passed'
