#!/usr/bin/env bash
# Build distribution packages in clean podman containers and smoke test them.
#
#   scripts/package.sh [arch] [debian] [ubuntu] [fedora]   (default: all)
#
# Packages land in dist/. Each package is built in a fresh container of the
# target distribution, then installed in a second fresh container where
# `signalsquirrel --version` and a short offscreen start must succeed.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
DIST=${DIST:-"$ROOT/dist"} # override for test builds that must not replace release files
VERSION=$(sed -n 's/^project(signalsquirrel VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

TARGETS=("$@")
[ ${#TARGETS[@]} -eq 0 ] && TARGETS=(arch debian ubuntu fedora)

image_for() {
    case "$1" in
    arch) echo docker.io/library/archlinux:latest ;;
    debian) echo docker.io/library/debian:trixie ;;
    ubuntu) echo docker.io/library/ubuntu:26.04 ;;
    fedora) echo docker.io/library/fedora:45 ;;
    *) echo "unknown target: $1" >&2; exit 2 ;;
    esac
}

# Source tarball from the working tree: tracked and new files, minus ignored ones.
make_tarball() {
    local prefix="signalsquirrel-$VERSION"
    (cd "$ROOT" && git ls-files -co --exclude-standard -z | grep -zv '^packaging/' |
        tar --null -T - --transform "s,^,$prefix/," -czf "$WORK/$prefix.tar.gz")
    echo "source: $prefix.tar.gz ($(du -h "$WORK/$prefix.tar.gz" | cut -f1))"
}

build_arch() {
    podman run --rm -v "$WORK:/work:Z" -v "$ROOT/packaging/arch:/pkg:ro,Z" "$(image_for arch)" bash -euc '
        pacman -Syu --noconfirm --needed base-devel git >/dev/null
        useradd -m builder
        echo "builder ALL=(ALL) NOPASSWD: ALL" > /etc/sudoers.d/builder
        install -d -o builder /build
        cp /pkg/PKGBUILD /work/*.tar.gz /build/ && chown builder /build/*
        cd /build
        sudo -u builder makepkg -s --noconfirm --cleanbuild 2>&1 | tail -n 40
        cp /build/*.pkg.tar.zst /work/out/'
}

build_deb() {
    local target=$1 suffix=$2
    podman run --rm -e SUFFIX="$suffix" -e VERSION="$VERSION" -e DEBIAN_FRONTEND=noninteractive \
        -v "$WORK:/work:Z" -v "$ROOT/packaging/debian:/pkg:ro,Z" "$(image_for "$target")" bash -euc '
        apt-get update -qq
        apt-get install -y -qq --no-install-recommends build-essential devscripts equivs >/dev/null
        mkdir /build && cd /build
        cp /work/signalsquirrel-$VERSION.tar.gz signalsquirrel_$VERSION.orig.tar.gz
        tar xf signalsquirrel_$VERSION.orig.tar.gz
        cp -r /pkg signalsquirrel-$VERSION/debian
        cd signalsquirrel-$VERSION
        sed -i "1s/(\(.*\))/(\1~$SUFFIX)/" debian/changelog
        mk-build-deps -i -r -t "apt-get -y -qq --no-install-recommends" debian/control >/dev/null
        dpkg-buildpackage -b -us -uc 2>&1 | tail -n 40
        cp ../signalsquirrel_*.deb /work/out/'
}

build_fedora() {
    podman run --rm -e VERSION="$VERSION" -v "$WORK:/work:Z" -v "$ROOT/packaging/fedora:/pkg:ro,Z" \
        "$(image_for fedora)" bash -euc '
        dnf -y -q install rpm-build rpmdevtools "dnf-command(builddep)" >/dev/null
        mkdir -p ~/rpmbuild/SOURCES ~/rpmbuild/SPECS
        cp /work/signalsquirrel-$VERSION.tar.gz ~/rpmbuild/SOURCES/
        cp /pkg/signalsquirrel.spec ~/rpmbuild/SPECS/
        dnf -y -q builddep ~/rpmbuild/SPECS/signalsquirrel.spec >/dev/null
        rpmbuild -bb ~/rpmbuild/SPECS/signalsquirrel.spec 2>&1 | tail -n 40
        cp ~/rpmbuild/RPMS/*/signalsquirrel-*.rpm /work/out/'
}

# Install into a clean container and start the app.
smoke_test() {
    local target=$1 file=$2 install
    case "$target" in
    arch) install="pacman -Syu --noconfirm >/dev/null && pacman -U --noconfirm /work/out/$file >/dev/null" ;;
    debian | ubuntu) install="apt-get update -qq && DEBIAN_FRONTEND=noninteractive apt-get install -y -qq /work/out/$file >/dev/null" ;;
    fedora) install="dnf -y -q install /work/out/$file >/dev/null" ;;
    esac
    podman run --rm -v "$WORK:/work:Z" "$(image_for "$target")" bash -euc "
        $install
        if ldd /usr/bin/signalsquirrel | grep -q 'not found'; then ldd /usr/bin/signalsquirrel | grep 'not found'; exit 1; fi
        test -f /usr/share/applications/com.infodatek.signalsquirrel.desktop
        test -f /usr/share/mime/packages/com.infodatek.signalsquirrel.xml
        test -f /usr/share/icons/hicolor/256x256/apps/com.infodatek.signalsquirrel.png
        export QT_QPA_PLATFORM=offscreen
        signalsquirrel --version
        rc=0; timeout 5 signalsquirrel >/tmp/run.log 2>&1 || rc=\$?
        if [ \$rc -ne 124 ]; then echo \"app exited early with \$rc\"; tail -n 20 /tmp/run.log; exit 1; fi
        echo 'started and kept running for 5 s'"
}

mkdir -p "$DIST" "$WORK/out"
make_tarball
cp "$WORK/signalsquirrel-$VERSION.tar.gz" "$DIST/"

declare -A RESULT
for t in "${TARGETS[@]}"; do
    echo "=== $t: build"
    rm -f "$WORK/out/"*
    # A failed build must not stop the other targets (set -e).
    rc=0
    case "$t" in
    arch) build_arch || rc=$? ;;
    debian) build_deb debian debian13 || rc=$? ;;
    ubuntu) build_deb ubuntu ubuntu26.04 || rc=$? ;;
    fedora) build_fedora || rc=$? ;;
    *) image_for "$t" ;;
    esac
    if [ $rc -ne 0 ]; then
        RESULT[$t]="BUILD FAILED"
        continue
    fi
    # Debug symbol packages are kept in dist/ but not smoke tested.
    main=$(cd "$WORK/out" && ls | grep -Ev 'debug(info|source)?|dbgsym' | head -n 1)
    if [ -z "$main" ]; then
        RESULT[$t]="BUILD FAILED"
        continue
    fi
    echo "=== $t: install test of $main"
    if smoke_test "$t" "$main"; then
        RESULT[$t]="ok   $main"
    else
        RESULT[$t]="INSTALL TEST FAILED   $main"
    fi
    cp "$WORK/out/"* "$DIST/"
done

echo
echo "=== summary"
failed=0
for t in "${TARGETS[@]}"; do
    echo "$t: ${RESULT[$t]}"
    [[ ${RESULT[$t]} == ok* ]] || failed=1
done
# Debug packages are not published. GitHub replaces "~" in asset names with
# ".", so the checksum file uses the names as they appear on the release page.
# Only the files of this version, so older builds in dist/ do not end up in it.
(cd "$DIST" && sha256sum -- *"$VERSION"*.tar.gz *"$VERSION"*.pkg.tar.zst *"$VERSION"*.deb *"$VERSION"*.rpm 2>/dev/null |
    grep -Ev 'debug(info|source)?-|dbgsym' | sed 's/~/./' > SHA256SUMS) || true
exit $failed
