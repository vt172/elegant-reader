#!/bin/sh
# Starts Elegant Reader and puts the Kindle's own screen back afterwards.
APP=/mnt/us/extensions/elegant-reader
DATA=/mnt/us/elegant-reader
BOOKS=/mnt/us/documents
mkdir -p "$DATA"

restore() {
    killall -CONT awesome 2>/dev/null
    [ -f /etc/upstart/statusbar.conf ] && start statusbar >/dev/null 2>&1
    lipc-set-prop com.lab126.pillow disableEnablePillow enable 2>/dev/null
    lipc-set-prop com.lab126.appmgrd start app://com.lab126.booklet.home 2>/dev/null
}
trap restore EXIT
trap 'exit 1' HUP INT TERM

# Keep the stock software from drawing over the page while we run.
lipc-set-prop com.lab126.pillow disableEnablePillow disable 2>/dev/null
[ -f /etc/upstart/statusbar.conf ] && stop statusbar >/dev/null 2>&1
sleep 1
killall -STOP awesome 2>/dev/null

while :; do
    "$APP/elegant-reader" "$APP/assets" "$DATA" "$BOOKS" >"$DATA/log.txt" 2>&1
    code=$?
    [ $code -eq 75 ] && continue                 # it has just updated itself: start the new one
    if [ -f "$APP/trial" ] && [ -f "$APP/elegant-reader.old" ]; then     # the new one never showed a page
        mv -f "$APP/elegant-reader.old" "$APP/elegant-reader"
        rm -f "$APP/trial" "$APP/VERSION"
        continue
    fi
    break
done
