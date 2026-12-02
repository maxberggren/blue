#!/bin/sh
# Installs (or updates) Blue and sets up Bluetooth for your iPhone, on any Linux.
#
#   curl -fsSL https://raw.githubusercontent.com/maxberggren/blue/master/install.sh | sh
#
# What it does:
#   1. Installs BlueZ and its OBEX service (Messages + Contacts) with your package manager.
#   2. Sets Class = 0x240408 and Experimental = true in /etc/bluetooth/main.conf
#      (iOS needs these for Messages, notifications and group names) and restarts Bluetooth.
#   3. Installs Blue: the native package on Arch-based systems, the Flatpak everywhere else.
#   4. Runs `blue-messages doctor` to confirm everything is ready.
#
# Options (after `sh -s --` when piping):
#   --dry-run          print the commands instead of running them
#   --flatpak          use the Flatpak even on Arch
#   --bluetooth-only   only do steps 1 and 2
set -eu

# Everything runs inside main(), so a partially downloaded script never executes.
main() {
    REPO="maxberggren/blue"
    APP_ID="io.github.maxberggren.Blue"
    DRY_RUN=0
    FORCE_FLATPAK=0
    BLUETOOTH_ONLY=0
    for arg in "$@"; do
        case "$arg" in
            --dry-run) DRY_RUN=1 ;;
            --flatpak) FORCE_FLATPAK=1 ;;
            --bluetooth-only) BLUETOOTH_ONLY=1 ;;
            -h|--help) sed -n '2,20p' "$0" 2>/dev/null || true; exit 0 ;;
            *) echo "Unknown option: $arg" >&2; exit 2 ;;
        esac
    done

    say()  { printf '\n\033[1;34m==>\033[0m \033[1m%s\033[0m\n' "$*"; }
    warn() { printf '\033[1;33mwarning:\033[0m %s\n' "$*" >&2; }
    die()  { printf '\033[1;31merror:\033[0m %s\n' "$*" >&2; exit 1; }
    run() {
        if [ "$DRY_RUN" = 1 ]; then
            printf '  + %s\n' "$*"
        else
            "$@"
        fi
    }

    # ---------------------------------------------------------------- detect system
    [ "$(uname -s)" = Linux ] || die "Blue runs on Linux only."
    ARCH="$(uname -m)"
    case "$ARCH" in
        x86_64|aarch64) ;;
        *) die "No Blue build for $ARCH yet (x86_64 and aarch64 are supported)." ;;
    esac

    OS_RELEASE="${BLUE_OS_RELEASE:-/etc/os-release}"   # override is for testing
    ID=""; ID_LIKE=""; PRETTY_NAME=""
    # shellcheck disable=SC1090
    [ -r "$OS_RELEASE" ] && . "$OS_RELEASE"
    FAMILY=unknown
    for id in $ID $ID_LIKE; do
        case "$id" in
            arch|manjaro|endeavouros|cachyos|garuda) FAMILY=arch; break ;;
            debian|ubuntu|linuxmint|pop|elementary|zorin|raspbian) FAMILY=debian; break ;;
            fedora|rhel|centos|rocky|almalinux|nobara) FAMILY=fedora; break ;;
            opensuse*|suse|sles) FAMILY=suse; break ;;
        esac
    done

    SUDO=""
    if [ "$(id -u)" != 0 ]; then
        command -v sudo >/dev/null 2>&1 || die "Please install sudo or run this as root."
        SUDO=sudo
    fi

    pkg_install() {
        case "$FAMILY" in
            arch)   run $SUDO pacman -S --needed --noconfirm "$@" ;;
            debian) run $SUDO apt-get update -qq; run $SUDO env DEBIAN_FRONTEND=noninteractive apt-get install -y "$@" ;;
            fedora) run $SUDO dnf install -y "$@" ;;
            suse)   run $SUDO zypper --non-interactive install "$@" ;;
            *)      return 1 ;;
        esac
    }

    fetch() { # url dest
        if command -v curl >/dev/null 2>&1; then run curl -fL --progress-bar "$1" -o "$2"
        else run wget -q --show-progress "$1" -O "$2"; fi
    }

    METHOD=flatpak
    [ "$FAMILY" = arch ] && [ "$FORCE_FLATPAK" = 0 ] && METHOD=native

    echo "Installing Blue on ${PRETTY_NAME:-Linux} ($ARCH)$( [ "$BLUETOOTH_ONLY" = 0 ] && echo ", using $( [ "$METHOD" = native ] && echo "the native package" || echo "the Flatpak" )" )"
    [ "$DRY_RUN" = 1 ] && echo "(dry run: nothing will be changed)"

    # ------------------------------------------------------------- 1. BlueZ + OBEX
    say "1/4 Installing Bluetooth (BlueZ and its OBEX service)"
    case "$FAMILY" in
        arch)   pkg_install bluez bluez-utils bluez-obex ;;
        debian) pkg_install bluez bluez-obexd ;;
        fedora) pkg_install bluez bluez-obexd ;;
        suse)   pkg_install bluez bluez-obexd ;;
        *) warn "Unknown distribution: install BlueZ and its OBEX daemon (bluez-obex / bluez-obexd) yourself." ;;
    esac

    # ------------------------------------------------------ 2. BlueZ settings for iOS
    say "2/4 Configuring Bluetooth for iPhone"
    CONF=/etc/bluetooth/main.conf
    if [ -f "$CONF" ] && grep -Eq '^Class[[:space:]]*=[[:space:]]*0x240408' "$CONF" \
                     && grep -Eq '^Experimental[[:space:]]*=[[:space:]]*true' "$CONF"; then
        echo "  $CONF is already set up."
    else
        [ -f "$CONF" ] || { run $SUDO mkdir -p /etc/bluetooth; run $SUDO sh -c "printf '[General]\n' > $CONF"; }
        [ "$DRY_RUN" = 1 ] || grep -q '^\[General\]' "$CONF" || run $SUDO sed -i '1i [General]' "$CONF"
        for kv in 'Class = 0x240408' 'Experimental = true'; do
            key=${kv%% *}
            if [ -f "$CONF" ] && grep -Eq "^[#[:space:]]*$key[[:space:]]*=" "$CONF"; then
                run $SUDO sed -i -E "s|^[#[:space:]]*$key[[:space:]]*=.*|$kv|" "$CONF"
            else
                run $SUDO sed -i "/^\[General\]/a $kv" "$CONF"
            fi
        done
        echo "  Set Class = 0x240408 and Experimental = true in $CONF"
    fi
    run $SUDO systemctl enable --now bluetooth >/dev/null 2>&1 || true
    run $SUDO systemctl restart bluetooth || warn "Could not restart Bluetooth; reboot if pairing fails."
    run systemctl --user start obex.service >/dev/null 2>&1 || true

    if [ "$BLUETOOTH_ONLY" = 1 ]; then
        say "Bluetooth is ready."
        exit 0
    fi

    # ---------------------------------------------------------------- 3. Install Blue
    say "3/4 Installing Blue"
    TMP="$(mktemp -d)"
    trap 'rm -rf "$TMP"' EXIT

    if [ "$METHOD" = native ]; then
        URL="$(curl -fsSL "https://api.github.com/repos/$REPO/releases/latest" \
            | grep -oE "https://[^\"]+blue-messages-[^\"]+-$ARCH\.pkg\.tar\.zst" | head -n1)"
        [ -n "$URL" ] || die "Could not find the latest Blue package for $ARCH."
        fetch "$URL" "$TMP/blue-messages.pkg.tar.zst"
        # Blue's package used to be called `blue`, which is also the name of an
        # unrelated AUR package. Replace ours (your messages are kept).
        if pacman -Qi blue 2>/dev/null | grep -q 'iPhone over Bluetooth'; then
            run $SUDO pacman -R --noconfirm blue
        fi
        # pacman -U also pulls Qt and the other dependencies from your repos.
        run $SUDO pacman -U --needed --noconfirm "$TMP/blue-messages.pkg.tar.zst"
        BLUE_CMD=blue-messages
    else
        if ! command -v flatpak >/dev/null 2>&1; then
            echo "  Installing Flatpak first"
            pkg_install flatpak || die "Install Flatpak (https://flatpak.org/setup/) and run this again."
            FRESH_FLATPAK=1
        fi
        run flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
        fetch "https://github.com/$REPO/releases/latest/download/blue-messages-$ARCH.flatpak" "$TMP/blue-messages.flatpak"
        # Bundles can't be upgraded in place on every Flatpak version, so replace
        # the app. Uninstalling without --delete-data keeps your messages
        # (they live in ~/.var/app/$APP_ID).
        if flatpak info --user "$APP_ID" >/dev/null 2>&1; then
            run flatpak uninstall --user --noninteractive "$APP_ID"
        fi
        run flatpak install --user --noninteractive "$TMP/blue-messages.flatpak"

        # A `blue-messages` command for the terminal (doctor, send, mcp …).
        BIN="$HOME/.local/bin"
        # Earlier versions called it `blue`; remove that if it's ours.
        if grep -q "flatpak run $APP_ID" "$BIN/blue" 2>/dev/null; then
            run rm -f "$BIN/blue"
        fi
        if [ ! -e "$BIN/blue-messages" ] || grep -q "flatpak run $APP_ID" "$BIN/blue-messages" 2>/dev/null; then
            run mkdir -p "$BIN"
            if [ "$DRY_RUN" = 1 ]; then
                printf '  + write %s (runs: flatpak run %s)\n' "$BIN/blue-messages" "$APP_ID"
            else
                printf '#!/bin/sh\nexec flatpak run %s "$@"\n' "$APP_ID" > "$BIN/blue-messages"
                chmod +x "$BIN/blue-messages"
            fi
            case ":$PATH:" in *":$BIN:"*) ;; *) warn "Add $BIN to your PATH to use the blue-messages command." ;; esac
        fi
        BLUE_CMD="flatpak run $APP_ID"
    fi

    # ----------------------------------------------------------------- 4. Verify
    say "4/4 Checking the setup"
    if [ "$DRY_RUN" = 1 ]; then
        printf '  + %s doctor\n' "$BLUE_CMD"
    else
        $BLUE_CMD doctor || true
    fi

    printf '\n\033[1;32mBlue is installed.\033[0m \033[1mTo pair your iPhone:\033[0m\n'
    cat <<EOF
  1. Open Blue from your app launcher, press S, click Scan and pick your iPhone.
  2. On the iPhone: Settings > Bluetooth > (i) next to this computer >
     turn on Show Notifications and Sync Contacts.
EOF
    [ "${FRESH_FLATPAK:-0}" = 1 ] && warn "Flatpak was just installed: log out and back in if Blue isn't in your launcher yet."
    printf '\033[2mRun this command again any time to update.\033[0m\n'
}

main "$@"
