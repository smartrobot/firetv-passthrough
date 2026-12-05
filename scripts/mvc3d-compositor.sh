#!/system/bin/sh
# Reuse SurfaceFlinger's UI composition control and the helper's existing session status.
mvc_compositor_get() {
    service call SurfaceFlinger 1010 2>/dev/null |
        awk '/0x00000010:/ { if ($2 == "00000000") print 0; else if ($2 == "00000001") print 1; }'
}
mvc_compositor_set() {
    service call SurfaceFlinger 1008 i32 "$1" >/dev/null 2>&1 || return 1
    [ "$(mvc_compositor_get)" = "$1" ]
}
mvc_compositor_restore() {
    [ -f "$MVC_COMPOSITOR_WAS" ] || return 0
    saved=$(cat "$MVC_COMPOSITOR_WAS")
    case "$saved" in 0|1) ;; *) return 1 ;; esac
    mvc_compositor_set "$saved" || return 1
    rm -f "$MVC_COMPOSITOR_WAS"
}
mvc_compositor_take() {
    [ ! -e "$MVC_COMPOSITOR_WAS" ] || return 0
    saved=$(mvc_compositor_get)
    case "$saved" in 0|1) ;; *) return 1 ;; esac
    printf '%s\n' "$saved" > "$MVC_COMPOSITOR_WAS" || return 1
    mvc_compositor_set 1
}
mvc_compositor_run() {
    MVC_COMPOSITOR_WAS=/dev/firetv_mvc3d_compositor.was
    MVC_COMPOSITOR_STATUS="$1/mvc3d-compositor-status.txt"
    umask 077
    mvc_compositor_restore || { echo RESTORE_FAILED > "$MVC_COMPOSITOR_STATUS"; return 1; }
    trap 'mvc_compositor_restore || echo RESTORE_FAILED > "$MVC_COMPOSITOR_STATUS"' EXIT
    trap 'exit 0' HUP INT TERM
    echo IDLE > "$MVC_COMPOSITOR_STATUS"
    while [ -d /sys/module/mvc3d ]; do
        mode=$(cat /sys/module/mvc3d/parameters/output_mode) || return 1
        session=$(dd if=/dev/mvc3dhw bs=64 count=1 2>/dev/null) || return 1
        case "$mode:$session" in
            void3d:armed=1*|tab:armed=1*|sbs:armed=1*)
                if [ ! -e "$MVC_COMPOSITOR_WAS" ]; then
                    mvc_compositor_take || { echo APPLY_FAILED > "$MVC_COMPOSITOR_STATUS"; return 1; }
                    echo ACTIVE > "$MVC_COMPOSITOR_STATUS"
                fi
                ;;
            *)
                if [ -f "$MVC_COMPOSITOR_WAS" ]; then
                    mvc_compositor_restore || { echo RESTORE_FAILED > "$MVC_COMPOSITOR_STATUS"; return 1; }
                    echo IDLE > "$MVC_COMPOSITOR_STATUS"
                fi
                ;;
        esac
        sleep 0.1
    done
}
if [ "${1-}" = --run ]; then
    exec /data/adb/magisk/busybox flock -n /dev/firetv_mvc3d_compositor.lock /system/bin/sh "$0" --locked "$2"
fi
if [ "${1-}" = --locked ]; then
    mvc_compositor_run "$2"
fi
