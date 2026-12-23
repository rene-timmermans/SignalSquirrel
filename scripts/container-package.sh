#!/usr/bin/env bash
# Internal release worker. Always fail on errors, including errors in pipelines.
set -euo pipefail
phase=$1
family=$2
target=$3
export CMAKE_BUILD_PARALLEL_LEVEL=${CMAKE_BUILD_PARALLEL_LEVEL:-2}
export QT_QPA_PLATFORM=offscreen SSQ_DEVICE_SCAN=manual
export LANG=en_US.UTF-8
unset LC_ALL

versions() {
    cat /etc/os-release
    case "$family" in
        arch) pacman -Q ;;
        deb) dpkg-query -W ;;
        rpm) rpm -qa | sort ;;
    esac
}

app_version() {
    case "$family" in
    deb) dpkg-query -W -f='${Package} ${Version}\n' signalsquirrel ;;
    rpm) rpm -q --qf '%{NAME} %{VERSION}-%{RELEASE}\n' signalsquirrel ;;
    esac
}

install_candidate() {
    case "$family" in
    deb) DEBIAN_FRONTEND=noninteractive apt-get install -y --allow-downgrades --no-install-recommends "$1" ;;
    rpm) dnf -y install "$1" ;;
    esac
}

gui_acceptance() {
    local previous expected installed server language
    previous=$(python3 -c 'import json; print(json.load(open("/work/previous-installer.json"))["asset"])')
    expected=$(app_version)
    id -u ssq-test >/dev/null 2>&1 || useradd -m -u 12345 ssq-test
    install -d -o ssq-test -g ssq-test /tmp/ssq-gui
    Xvfb :91 -screen 0 1280x800x24 -nolisten tcp -ac > /tmp/ssq-gui/xvfb.log 2>&1 &
    server=$!
    trap 'kill "$server" 2>/dev/null || true' RETURN
    for i in {1..100}; do
        [[ -S /tmp/.X11-unix/X91 ]] && break
        kill -0 "$server"
        sleep .1
    done
    [[ -S /tmp/.X11-unix/X91 ]]
    bash /release/scripts/acceptance/run-x11.sh clean /release/fuzz/seeds/fuzz_survey/full.ssq
    # Establish the real published previous application with a native downgrade,
    # keeping its dependencies and desktop registration installed. Erase followed
    # by immediate reinstall adds an unrelated MIME-cache timestamp race on RPM.
    # No previous package is rebuilt, relabelled or manually repaired here.
    case "$family" in
    deb) install_candidate "/work/$previous" ;;
    rpm) dnf -y downgrade "/work/$previous" ;;
    esac
    app_version > /tmp/ssq-gui/previous-version.txt
    [[ $(app_version) != "$expected" ]]
    # Settings the previous version keeps; the candidate must read them all.
    seed_settings
    bash /release/scripts/acceptance/run-x11.sh previous /release/fuzz/seeds/fuzz_survey/full.ssq
    install_candidate "/work/$PACKAGE"
    installed=$(app_version)
    [[ $installed == "$expected" ]]
    sha256sum --check /work/installed-binary.sha256
    bash /release/scripts/acceptance/run-x11.sh upgrade '/tmp/ssq-gui/previous/SSQ previous saved.ssq'
    runuser -u ssq-test -- env DISPLAY=:91 QT_QPA_PLATFORM=xcb XDG_RUNTIME_DIR=/tmp/ssq-gui/runtime \
        XDG_CONFIG_HOME=/tmp/ssq-gui/profile/config XDG_STATE_HOME=/tmp/ssq-gui/profile/state \
        XDG_DATA_HOME=/tmp/ssq-gui/profile/data XDG_CACHE_HOME=/tmp/ssq-gui/profile/cache \
        SSQ_CHECK_SETTINGS=1 SSQ_DEVICE_SCAN=manual dbus-run-session -- timeout 30 /usr/bin/signalsquirrel \
        --check-installation > /tmp/ssq-gui/settings.log 2>&1
    for language in en_US nl; do
        runuser -u ssq-test -- env DISPLAY=:91 QT_QPA_PLATFORM=xcb \
            XDG_RUNTIME_DIR=/tmp/ssq-gui/runtime SSQ_CHECK_LANGUAGE="$language" \
            SSQ_DEVICE_SCAN=manual dbus-run-session -- timeout 30 /usr/bin/signalsquirrel \
            --check-installation > "/tmp/ssq-gui/language-$language.log" 2>&1
        grep -Fq 'Installation check passed:' "/tmp/ssq-gui/language-$language.log"
    done
    python3 /release/scripts/acceptance/summarize.py --target "$target" --root /tmp/ssq-gui --work /work
    tar -C /tmp/ssq-gui --exclude=./runtime -czf /work/gui-evidence.tar.gz .
    kill "$server"
    trap - RETURN
}

# Settings as the previous version stores them: language, Wi-Fi interface,
# speed test server and speed test history (1.x keeps them across updates).
seed_settings() {
    local profile=/tmp/ssq-gui/profile
    install -d -o ssq-test -g ssq-test "$profile/config" "$profile/state"
    runuser -u ssq-test -- tee "$profile/config/signalsquirrelrc" > /dev/null <<'RC'
[General]
Interface=wlseed0

[SpeedTest]
LibreSpeedUrl=http://speedtest.lan:8080/
Server=1
RC
    runuser -u ssq-test -- tee "$profile/config/klanguageoverridesrc" > /dev/null <<'RC'
[Language]
signalsquirrel=en_US
RC
    runuser -u ssq-test -- tee "$profile/state/signalsquirrelstaterc" > /dev/null <<'RC'
[SpeedTest]
History=[{"time":1765280000000,"server":"speedtest.lan","down":512.5,"up":256.25,"ping":3,"jitter":0.4,"iface":"wlseed0","ssid":"Seed","bssid":"02:00:00:00:00:09","channel":36,"signal":-52,"route":"wlseed0"},{"time":1765279000000,"server":"Cloudflare","down":300,"up":120,"ping":12,"jitter":1.5,"iface":"wlseed0","ssid":"Seed","bssid":"02:00:00:00:00:09","channel":36,"signal":-55,"route":"wlseed0"}]
RC
}

case "$phase" in
prepare)
    case "$family" in
    arch)
        # Official minimal images deliberately omit translations and locale
        # sources. Desktop compatibility checks must exercise those resources.
        sed -i '/^[[:space:]]*NoExtract[[:space:]]*=/d' /etc/pacman.conf
        if [[ $target == steamos ]]; then
            cp /release/packaging/steamos/pacman.conf /etc/pacman.conf
            cp /release/packaging/steamos/keyrings/holo{.gpg,-trusted,-revoked} /usr/share/pacman/keyrings/
            pacman-key --init
            pacman-key --populate archlinux holo
            # Bootstrap current signing keys before verifying newer packages.
            pacman -Sy --noconfirm --needed archlinux-keyring
            pacman -Suu --noconfirm
        else
            pacman -Syu --noconfirm
        fi
        pacman -S --noconfirm glibc
        # A clean snapshot with current metadata, before adding development tools.
        pacman -Scc --noconfirm
        printf 'en_US.UTF-8 UTF-8\nnl_NL.UTF-8 UTF-8\n' > /etc/locale.gen
        locale-gen
        locale -a | grep -qi '^nl_NL\.utf8$'
        pacman -S --noconfirm --needed ttf-dejavu
        ;;
    deb)
        for config in /etc/dpkg/dpkg.cfg.d/*; do
            [[ -f $config ]] || continue
            sed -i '\|^[[:space:]]*path-exclude.*\/locale|d' "$config"
        done
        apt-get update -qq
        DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends locales fonts-dejavu-core
        printf 'en_US.UTF-8 UTF-8\nnl_NL.UTF-8 UTF-8\n' > /etc/locale.gen
        locale-gen
        if [[ $target == ubuntu ]]; then
            DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends language-pack-kde-nl
        fi
        DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
            xvfb xdotool dbus-daemon dbus-x11 python3 libglib2.0-bin util-linux
        ;;
    rpm)
        # Fedora's container image limits installed language payloads to English.
        # Use the desktop language set before installing Qt/KDE translations.
        printf '%%_install_langs all\n' > /etc/rpm/macros.zz-signalsquirrel-languages
        sed -i '/^[[:space:]]*override_install_langs[[:space:]]*=/d' /etc/dnf/dnf.conf
        dnf -y makecache
        dnf -y install glibc-langpack-en glibc-langpack-nl dejavu-sans-fonts
        dnf -y install xorg-x11-server-Xvfb xdotool dbus-daemon dbus-tools python3 glib2 util-linux shadow-utils
        ;;
    esac
    versions
    ;;
build)
    mkdir -p /build /work/out /work/probes
    case "$family" in
    arch)
        pacman -S --noconfirm --needed base-devel cmake extra-cmake-modules ninja gettext \
            qt6-base kcoreaddons ki18n kxmlgui kconfigwidgets kwidgetsaddons kiconthemes \
            kcrash networkmanager-qt libnl poppler-qt6 networkmanager hwdata desktop-file-utils
        if [[ $target == steamos ]]; then
            while read -r name baseline; do
                installed=$(pacman -Q "$name")
                if [[ $(vercmp "${installed#* }" "$baseline") -gt 0 ]]; then
                    echo "SteamOS baseline drift: $installed exceeds $baseline. Review support before rebuilding." >&2
                    exit 1
                fi
            done < /release/packaging/steamos/baseline-versions.txt
        fi
        # Exercise gettext in the language tests rather than skipping it.
        printf 'en_US.UTF-8 UTF-8\nnl_NL.UTF-8 UTF-8\n' > /etc/locale.gen
        locale-gen
        id -u builder >/dev/null 2>&1 || useradd -m builder
        cp /release/packaging/arch/PKGBUILD /work/source.tar.gz /build/
        mv /build/source.tar.gz "/build/signalsquirrel-$VERSION.tar.gz"
        sum=$(sha256sum "/build/signalsquirrel-$VERSION.tar.gz" | cut -d' ' -f1)
        sed -i "s/sha256sums=('SKIP')/sha256sums=('$sum')/" /build/PKGBUILD
        # A PKGBUILD laid out differently would silently keep SKIP.
        grep -qx "sha256sums=('$sum')" /build/PKGBUILD
        chown -R builder:builder /build
        cd /build
        sudo -u builder --preserve-env=CMAKE_BUILD_PARALLEL_LEVEL makepkg --noconfirm --cleanbuild
        cp ./*.pkg.tar.zst /work/out/
        cp PKGBUILD /work/effective-PKGBUILD
        builddir=/build/src/build
        ;;
    deb)
        export DEBIAN_FRONTEND=noninteractive
        apt-get install -y --no-install-recommends build-essential devscripts equivs locales qt6-translations-l10n
        printf 'en_US.UTF-8 UTF-8\nnl_NL.UTF-8 UTF-8\n' > /etc/locale.gen
        locale-gen
        cd /build
        cp /work/source.tar.gz "signalsquirrel_$VERSION.orig.tar.gz"
        tar xf /work/source.tar.gz
        cp -r /release/packaging/debian "signalsquirrel-$VERSION/debian"
        cd "signalsquirrel-$VERSION"
        suffix=debian13
        [[ $target != ubuntu ]] || suffix=ubuntu26.04
        sed -i "1s/(\(.*\))/(\1~$suffix)/" debian/changelog
        mk-build-deps -i -r -t 'apt-get -y --no-install-recommends' debian/control
        dpkg-buildpackage -b -us -uc
        cp ../signalsquirrel_*.deb /work/out/
        builddir=$(find . -maxdepth 1 -type d -name 'obj-*' -print -quit)
        test -n "$builddir"
        ;;
    rpm)
        dnf -y install rpm-build rpmdevtools 'dnf-command(builddep)' glibc-langpack-en glibc-langpack-nl qt6-qttranslations
        mkdir -p ~/rpmbuild/{SOURCES,SPECS}
        cp /work/source.tar.gz ~/rpmbuild/SOURCES/"signalsquirrel-$VERSION.tar.gz"
        cp /release/packaging/fedora/signalsquirrel.spec ~/rpmbuild/SPECS/
        dnf -y builddep ~/rpmbuild/SPECS/signalsquirrel.spec
        mkdir -p /build/evidence
        rpmbuild -bb --define 'test_evidence_dir /build/evidence' ~/rpmbuild/SPECS/signalsquirrel.spec
        cp ~/rpmbuild/RPMS/*/signalsquirrel-*.rpm /work/out/
        # Modern RPM removes the build tree after %check. The spec exports the
        # test evidence before that cleanup, rather than rerunning deleted tests.
        cp /build/evidence/tests.xml /build/evidence/tests.log /work/
        ;;
    esac
    # The package check already runs ctest. Preserve its machine-readable result
    # and fail if it ran no tests or silently skipped a required test.
    if [[ $family != rpm ]]; then
        ctest --test-dir "$builddir" --no-tests=error --output-on-failure --output-junit /work/tests.xml
        cp "$builddir/Testing/Temporary/LastTest.log" /work/tests.log
    fi
    versions > /work/build-versions.txt
    ;;
smoke)
    case "$family" in
    # No system upgrade here: test the candidate against the frozen baseline.
    arch) pacman -U --noconfirm "/work/$PACKAGE" ;;
    deb) DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends "/work/$PACKAGE" ;;
    rpm) dnf -y install "/work/$PACKAGE" ;;
    esac
    case "$family" in
    arch) pacman -Q signalsquirrel > /work/installed-version.txt ;;
    deb) dpkg-query -W -f='${Package} ${Version}\n' signalsquirrel > /work/installed-version.txt ;;
    rpm) rpm -q --qf '%{NAME} %{VERSION}-%{RELEASE}\n' signalsquirrel > /work/installed-version.txt ;;
    esac
    sha256sum /usr/bin/signalsquirrel > /work/installed-binary.sha256
    versions > /work/runtime-versions.txt
    ldd /usr/bin/signalsquirrel > /work/ldd.txt 2>&1
    if grep -E 'not found|version .* not found' /work/ldd.txt; then exit 1; fi
    export XDG_CONFIG_HOME=/tmp/ssq-config XDG_CACHE_HOME=/tmp/ssq-cache XDG_DATA_HOME=/tmp/ssq-data
    export XDG_STATE_HOME=/tmp/ssq-state
    /usr/bin/signalsquirrel --version
    for language in en_US nl; do
        SSQ_CHECK_LANGUAGE=$language timeout 30 /usr/bin/signalsquirrel --check-installation
    done
    # The check works on settings of its own and leaves those of the user alone.
    if [[ -e $XDG_CONFIG_HOME/signalsquirrelrc || -e $XDG_STATE_HOME/signalsquirrelstaterc ]]; then
        echo 'the installation check wrote to the settings of the user' >&2
        exit 1
    fi
    # Confirm the normal entry point stays alive too.
    rc=0
    timeout 5 /usr/bin/signalsquirrel > /work/startup.log 2>&1 || rc=$?
    cat /work/startup.log
    [[ $rc == 124 ]]
    case "$target" in
    debian|ubuntu|fedora) gui_acceptance ;;
    esac
    ;;
*) echo "unknown phase: $phase" >&2; exit 2 ;;
esac
