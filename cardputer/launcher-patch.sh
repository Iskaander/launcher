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

ui_user() {
    # The launcher runs as UID 1000 (see the applaunch postinst).
    if [ -n "${SUDO_USER:-}" ] && [ "$SUDO_USER" != root ]; then echo "$SUDO_USER"
    else getent passwd 1000 | cut -d: -f1; fi
}

user_systemctl() {
    systemctl --user --machine="$(ui_user)@" "$@"
}

unit_prop() {
    user_systemctl show "$UNIT" -p "$1" --value 2>/dev/null || true
}

restart_launcher() {
    user_systemctl restart "$UNIT" 2>/dev/null || log "could not restart $UNIT, restart it by hand"
}

# Restart the launcher and report whether it stays up for ~10 s.
restart_and_watch() {
    restart_launcher
    sleep 2
    pid=$(unit_prop MainPID)
    restarts=$(unit_prop NRestarts)
    sleep 8
    [ "$(unit_prop ActiveState)" = active ] && [ "$(unit_prop NRestarts)" = "$restarts" ] &&
        [ -n "$pid" ] && [ "$pid" != 0 ] && [ "$(unit_prop MainPID)" = "$pid" ]
}

put_stock_back() {
    # Also called from the dpkg hook: no dpkg-divert here (dpkg may still hold
    # its lock), just copy the stock binary over ours. The diversion stays.
    [ -f "$STOCK" ] || return 0
    cp "$STOCK" "$BIN.new" && chmod 0755 "$BIN.new" && mv -f "$BIN.new" "$BIN"
    echo stock > "$STATE_DIR/active"
}

cmd_install() {
    version=$(launcher_version)
    [ -n "$version" ] || { log "applaunch is not installed"; return 1; }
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

    mkdir -p "$STATE_DIR"
    if ! is_diverted; then
        dpkg-divert --local --rename --divert "$STOCK" --add "$BIN" || return 1
    fi
    install -m 0755 "$tmp/M5CardputerZero-APPLaunch" "$BIN.new" || return 1
    mv -f "$BIN.new" "$BIN" || return 1
    echo "$version" > "$STATE_DIR/launcher"
    echo patched > "$STATE_DIR/active"

    if [ "$(readlink -f "$0")" != "$SELF" ]; then
        install -D -m 0755 "$0" "$SELF"
    fi
    mkdir -p "$(dirname "$HOOK")"
    echo "post-invoke=\"if [ -x $SELF ]; then $SELF check || true; fi\"" > "$HOOK"
    # Let the user run just this script as root without a password, so going
    # back to stock or updating needs no password. Nothing else changes in sudo.
    user=$(ui_user)
    if [ "$user" != root ]; then
        echo "$user ALL=(root) NOPASSWD: $SELF" > "$tmp/sudoers"
        if visudo -cf "$tmp/sudoers" >/dev/null; then
            install -m 0440 "$tmp/sudoers" "$SUDOERS"
        fi
    fi

    log "restarting the launcher and checking it stays up"
    if restart_and_watch; then
        log "done, the grid launcher is running (go back: sudo launcher-patch remove)"
    else
        log "the new launcher did not stay up, putting the stock one back"
        put_stock_back
        restart_launcher
        return 1
    fi
}

cmd_check() {
    [ -f "$STATE_DIR/launcher" ] || return 0
    [ "$(cat "$STATE_DIR/active" 2>/dev/null)" = patched ] || return 0
    version=$(launcher_version)
    if [ "$version" != "$(cat "$STATE_DIR/launcher")" ]; then
        put_stock_back
        # The applaunch postinst already restarted the launcher, but that was
        # still our old binary. Restart once more so the new stock one runs.
        user_systemctl --no-block restart "$UNIT" 2>/dev/null || true
        logger -t launcher-patch "applaunch is now $version, stock launcher restored" 2>/dev/null || true
        log "applaunch changed to $version, stock launcher restored (run: sudo launcher-patch install)"
    fi
}

cmd_remove() {
    if is_diverted; then
        rm -f "$BIN"
        dpkg-divert --local --rename --divert "$STOCK" --remove "$BIN"
    fi
    rm -f "$HOOK" "$SUDOERS"
    rm -rf "$STATE_DIR"
    restart_launcher
    rm -f "$SELF"
    log "stock launcher restored"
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
    check)   cmd_check; exit 0 ;;
    status)  cmd_status; exit 0 ;;
    *) echo "usage: $0 install|remove|status"; exit 2 ;;
esac
