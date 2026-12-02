# Shared distro detection for bin/install and bin/setup-bluetooth (POSIX sh).

if [ -r /etc/os-release ]; then
    # shellcheck disable=SC1091
    . /etc/os-release
fi
DISTRO_NAME="${PRETTY_NAME:-${NAME:-Linux}}"
DISTRO_FAMILY=unknown
for id in ${ID:-} ${ID_LIKE:-}; do
    case "$id" in
        arch|manjaro|endeavouros|cachyos|garuda) DISTRO_FAMILY=arch; break ;;
        debian|ubuntu|linuxmint|pop|elementary|zorin|raspbian) DISTRO_FAMILY=debian; break ;;
        fedora|rhel|centos|rocky|almalinux|nobara) DISTRO_FAMILY=fedora; break ;;
        opensuse*|suse|sles) DISTRO_FAMILY=suse; break ;;
    esac
done

# Runtime packages: BlueZ, its OBEX daemon (Messages + Contacts) and SQLite.
install_runtime_deps() {
    case "$DISTRO_FAMILY" in
        arch)   sudo pacman -S --needed --noconfirm bluez bluez-utils bluez-obex ;;
        debian) sudo apt-get install -y bluez bluez-obexd ;;
        fedora) sudo dnf install -y bluez bluez-obexd ;;
        suse)   sudo zypper install -y bluez bluez-obexd ;;
        *) echo "Unknown distribution: install BlueZ and its OBEX daemon (bluez-obex / bluez-obexd) yourself." ;;
    esac
}

install_build_deps() {
    case "$DISTRO_FAMILY" in
        arch)
            sudo pacman -S --needed --noconfirm base-devel pkgconf sqlite \
                qt6-base qt6-declarative qt6-svg qt6-wayland ;;
        debian)
            sudo apt-get update
            sudo apt-get install -y build-essential pkg-config libsqlite3-dev \
                qmake6 qt6-base-dev qt6-base-dev-tools qt6-declarative-dev libqt6svg6-dev qt6-wayland \
                qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-layouts \
                qml6-module-qtquick-templates qml6-module-qtquick-window qml6-module-qtqml-workerscript ;;
        fedora)
            sudo dnf install -y gcc-c++ make pkgconf-pkg-config sqlite-devel \
                qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtsvg-devel qt6-qtwayland ;;
        suse)
            sudo zypper install -y gcc-c++ make pkgconf sqlite3-devel \
                qt6-base-devel qt6-declarative-devel qt6-svg-devel qt6-wayland ;;
        *) echo "Unknown distribution: install a C++20 compiler, make, pkg-config, SQLite and Qt 6 (Base, Declarative, SVG) yourself." ;;
    esac
}
