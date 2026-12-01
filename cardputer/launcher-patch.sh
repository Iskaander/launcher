#!/bin/sh
# Swap the Cardputer Zero launcher (APPLaunch) for the build with the home grid.
#
#   launcher-patch install   download the grid build for the installed applaunch and use it
#   launcher-patch remove    go back to the stock launcher and remove everything this added
#   launcher-patch status    show what is installed
#
# Same approach as store-patch: the stock binary is moved aside with dpkg-divert,
# so applaunch updates land next to ours instead of overwriting it, and a dpkg
# hook puts the stock launcher back when applaunch changes version.
#
# The launcher is the running UI, so install restarts it and watches it for a few
# seconds. If the new binary does not stay up, the stock one goes back by itself.
# The restart and the watch run in their own systemd unit: apps started from the
# launcher (its terminal included) live in the launcher's cgroup and die with it.

set -eu

REPO="Iskaander/launcher"
BIN="/usr/share/APPLaunch/bin/M5CardputerZero-APPLaunch"
STOCK="$BIN.stock"
STATE_DIR="/var/lib/launcher-patch"
SELF="/usr/local/sbin/launcher-patch"
HOOK="/etc/dpkg/dpkg.cfg.d/launcher-patch"
SUDOERS="/etc/sudoers.d/launcher-patch"
UNIT="APPLaunch.service"

log() { echo "launcher-patch: $*"; }

launcher_version() {
    dpkg-query -W -f='${Version}' applaunch 2>/dev/null | sed 's/-.*//'
}

is_diverted() {
    [ -n "$(dpkg-divert --listpackage "$BIN" 2>/dev/null)" ]
}

need_root() {
    if [ "$(id -u)" -ne 0 ]; then
        exec sudo "$0" "$@"
    fi
}

# The launcher always runs as UID 1000 (see the applaunch postinst).
ui_user() {
    getent passwd 1000 | cut -d: -f1
}

# Same way the applaunch postinst talks to the user's systemd (needs root).
user_systemctl() {
    runuser -u "$(ui_user)" -- env XDG_RUNTIME_DIR=/run/user/1000 \
        DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus systemctl --user "$@"
}

unit_prop() {
    user_systemctl show "$UNIT" -p "$1" --value 2>/dev/null || true
}

restart_launcher() {
    user_systemctl restart "$UNIT"
}

# Restart the launcher and check that the new process runs $BIN and stays up.
restart_and_watch() {
    restart_launcher || { log "could not restart $UNIT"; return 1; }
    sleep 2
    pid=$(unit_prop MainPID)
    restarts=$(unit_prop NRestarts)
    [ -n "$pid" ] && [ "$pid" != 0 ] || return 1
    # A process started before the swap shows "$BIN (deleted)" here.
    [ "$(readlink "/proc/$pid/exe" 2>/dev/null)" = "$BIN" ] || return 1
    sleep 8
    [ "$(unit_prop ActiveState)" = active ] && [ "$(unit_prop NRestarts)" = "$restarts" ] &&
        [ "$(unit_prop MainPID)" = "$pid" ]
}

put_stock_back() {
    # Also called from the dpkg hook: no dpkg-divert here (dpkg may still hold
    # its lock), just copy the stock binary over ours. The diversion stays.
    [ -f "$STOCK" ] || return 1
    cp "$STOCK" "$BIN.new" || return 1
    chmod 0755 "$BIN.new" || return 1
    mv -f "$BIN.new" "$BIN" || return 1
    echo stock > "$STATE_DIR/active"
}

cmd_watch() {
    if restart_and_watch; then
        log "done, the grid launcher is running (go back: sudo launcher-patch remove)"
        return 0
    fi
    log "the new launcher did not stay up, putting the stock one back"
    logger -t launcher-patch "grid launcher did not stay up, stock restored" 2>/dev/null || true
    put_stock_back || log "could not copy the stock launcher back"
    restart_launcher || true
    return 1
}

cmd_install() {
    version=$(launcher_version)
    [ -n "$version" ] || { log "applaunch is not installed"; return 1; }
    [ -f "$0" ] || { log "run this from a file, not from a pipe"; return 1; }
    url="https://github.com/$REPO/releases/download/grid-for-launcher-v$version"
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT

    log "applaunch $version, downloading the grid launcher"
    if ! curl -fsSL -o "$tmp/M5CardputerZero-APPLaunch" "$url/M5CardputerZero-APPLaunch" ||
       ! curl -fsSL -o "$tmp/M5CardputerZero-APPLaunch.sha256" "$url/M5CardputerZero-APPLaunch.sha256"; then
        log "no build for applaunch $version yet, keeping the current launcher"
        return 1
    fi
    (cd "$tmp" && sha256sum -c --quiet M5CardputerZero-APPLaunch.sha256) ||
        { log "checksum mismatch, not installing"; return 1; }
    [ "$(head -c 4 "$tmp/M5CardputerZero-APPLaunch" | od -An -c | tr -d ' ')" = '177ELF' ] ||
        { log "download is not a binary, not installing"; return 1; }

    # Script copy, dpkg hook and sudo rule first, so a vendor update can always
    # find the hook once our binary is in place.
    if [ "$(readlink -f "$0")" != "$SELF" ]; then
        install -D -m 0755 "$0" "$SELF"
    fi
    mkdir -p "$STATE_DIR" "$(dirname "$HOOK")"
    echo "post-invoke=\"if [ -x $SELF ]; then $SELF check || true; fi\"" > "$HOOK"
    # Let the launcher user run just this script as root without a password, so
    # going back to stock or updating needs no password. Nothing else changes.
    user=$(ui_user)
    if [ -n "$user" ] && [ "$user" != root ]; then
        echo "$user ALL=(root) NOPASSWD: $SELF" > "$tmp/sudoers"
        if visudo -cf "$tmp/sudoers" >/dev/null; then
            install -m 0440 "$tmp/sudoers" "$SUDOERS"
        fi
    fi

    if ! is_diverted; then
        dpkg-divert --local --rename --divert "$STOCK" --add "$BIN"
    fi
    install -m 0755 "$tmp/M5CardputerZero-APPLaunch" "$BIN.new"
    mv -f "$BIN.new" "$BIN"
    echo "$version" > "$STATE_DIR/launcher"
    echo patched > "$STATE_DIR/active"

    log "restarting the launcher and checking it stays up"
    if command -v systemd-run >/dev/null 2>&1; then
        systemd-run --quiet --collect --wait --pipe "$SELF" watch
    else
        cmd_watch
    fi
}

# dpkg post-invoke hook. Keeps $BIN in step with the stock binary that dpkg
# writes to $STOCK, unless our build for this exact version is active.
cmd_check() {
    [ -f "$STATE_DIR/active" ] || return 0
    active=$(cat "$STATE_DIR/active")
    if [ "$active" = patched ]; then
        [ "$(launcher_version)" != "$(cat "$STATE_DIR/launcher" 2>/dev/null)" ] || return 0
        log "applaunch changed to $(launcher_version), going back to the stock launcher (run: sudo launcher-patch install)"
    else
        # Stock is active: follow every update and rollback of the package.
        ! cmp -s "$STOCK" "$BIN" || return 0
    fi
    put_stock_back || { log "could not copy the stock launcher into place"; return 1; }
    logger -t launcher-patch "applaunch $(launcher_version): stock launcher in place" 2>/dev/null || true
    # The applaunch postinst already restarted the launcher, but with the old
    # binary. Restart once more so the one now in place runs.
    user_systemctl --no-block restart "$UNIT" 2>/dev/null || true
}

cmd_remove() {
    if is_diverted; then
        # Put the stock binary in place before touching the diversion, so the
        # launcher binary never goes missing even if dpkg-divert fails.
        put_stock_back || { log "stock launcher missing, nothing changed"; return 1; }
        dpkg-divert --local --no-rename --remove "$BIN" ||
            { log "dpkg is busy, the stock launcher is in place; run remove again later to finish"; return 1; }
        rm -f "$STOCK"
    fi
    rm -f "$HOOK" "$SUDOERS" "$SELF"
    rm -rf "$STATE_DIR"
    log "stock launcher restored, restarting it"
    user_systemctl --no-block restart "$UNIT" 2>/dev/null || true
}

cmd_status() {
    echo "applaunch:        $(launcher_version)"
    echo "built for:        $(cat "$STATE_DIR/launcher" 2>/dev/null || echo -)"
    echo "active launcher:  $(cat "$STATE_DIR/active" 2>/dev/null || echo stock)"
    echo "diversion:        $(is_diverted && echo yes || echo no)"
}

action="${1:-install}"
case "$action" in
    install) need_root "$@"; cmd_install ;;
    remove)  need_root "$@"; cmd_remove ;;
    watch)   need_root "$@"; cmd_watch ;;
    check)   cmd_check || true; exit 0 ;;
    status)  cmd_status; exit 0 ;;
    *) echo "usage: $0 install|remove|status"; exit 2 ;;
esac
