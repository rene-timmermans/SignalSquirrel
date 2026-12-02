# Platform compatibility and publication

A successful compile is not a release. Every advertised platform needs both an
installed-package check and desktop acceptance for the exact candidate checksum.
The executable includes an internal `--check-installation` probe that checks the
installed resources, renders the real pages and handbook, and saves and reopens a
synthetic survey. It uses temporary settings. It does not certify Wi-Fi hardware.

## Platform contract

The executable matrix is [packaging/platforms.json](../packaging/platforms.json).
All entries are x86_64. This is the intended support matrix; a release qualifies
only after all its reports pass. No other versions or update channels are implied.

| Desktop | Package | Build/runtime baseline | Additional acceptance |
|---|---|---|---|
| Arch Linux | Arch | fully updated Arch | Arch desktop |
| Manjaro | Manjaro | fully updated stable branch | Manjaro stable desktop |
| EndeavourOS | Arch | fully updated Arch package base | actual EndeavourOS desktop |
| SteamOS | SteamOS | Valve 3.9 repositories, Qt 6.11.1 baseline | SteamOS 3.9.5+ (3.9) on Steam Deck, desktop mode |
| Debian | Debian | 13 / trixie | Debian 13 desktop |
| Ubuntu | Ubuntu | 26.04 LTS | Ubuntu 26.04 desktop |
| Fedora | Fedora | 45 | Fedora 45 desktop |

Arch-derived distributions do not share an unconditional binary compatibility
promise. Manjaro and SteamOS get their own packages. Arch/Manjaro/EndeavourOS support
requires an updated supported branch; SteamOS is built against the explicitly
listed Valve release branch. Never fix an application install by updating a Deck
from Arch repositories. SteamOS package installs also require a writable system;
SteamOS updates can remove locally installed packages. Persistent installation
across OS updates is outside this native-package contract.

Fixed releases use their native library baseline. All build and runtime image IDs
and exact package versions are saved. A runtime snapshot is prepared once **before**
installing development tools, then used for both build and install tests. The
install test does not run a full OS upgrade to make an incompatible binary pass.
Changing a baseline requires changing the matrix and repeating acceptance.
The SteamOS library ceiling is committed in `packaging/steamos/baseline-versions.txt`,
taken from SteamOS 3.9.5. If Valve repositories advance beyond it, builds fail rather
than silently drop compatibility with the oldest supported Deck installation.

## Build candidates

On an x86_64 Linux machine with Python >= 3.12 and rootless Podman:

```sh
python3 scripts/test_release.py
DIST="$PWD/dist/candidate-001" scripts/package.sh
# An individual build is useful during development, but cannot pass the full gate:
DIST="$PWD/dist/steamos-only" scripts/package.sh steamos
```

Use a new output directory for each attempt. Builds never reuse old success
reports or packages. Build commands run with strict pipeline error handling; full
logs remain on failure. The source tarball is deterministic and includes the
packaging scripts and signing key inputs. All platforms must share its checksum,
Git commit and matrix checksum. Dirty development builds are permitted for tests
but rejected for publication. Commit the reviewed changes before a release build.

The GitHub `Package compatibility` workflow runs the six builds separately.
A separate mandatory quality job runs GCC and Clang with warnings as errors,
plain and ASan/UBSan tests, clang-format, clang-tidy, clazy and cppcheck. Missing
tools, skipped analyses and nonzero tool exit codes fail the gate. Full logs,
source checksum and commit must match the package builds. Keep its
`candidate-quality` artifact as `dist/<candidate>/quality/` alongside the six builds. Each
build installs the resulting package via the distribution's package manager,
checks dynamic libraries, exercises the installed executable in English and
Dutch, and verifies a normal startup. Required tests cannot be absent or skipped.
Only the explicitly optional `DeviceDiscoveryTest::liveScan()` LAN-discovery probe
is exempt; actual application Wi-Fi operation remains mandatory on each desktop.
Arch package dependencies record the library package versions used at build time;
Debian and RPM use their generated shared-library dependencies. A package that
needs newer libraries must be rejected during dependency resolution.

## Desktop, upgrade and Wi-Fi acceptance

Download the six candidate artifacts without rebuilding or repacking them. On each
of the seven listed desktops, use a clean test machine/VM and a Wi-Fi adapter with
a visible test AP. SteamOS acceptance must run on a Steam Deck. Keep ordinary user
settings and measurements out of these disposable tests.

```sh
python3 scripts/desktop-check.py \
  --desktop steamos \
  --candidate-dir dist/candidate-001/steamos \
  --previous /path/to/previous-working-steamos-package.pkg.tar.zst \
  --interface wlan0 \
  --output desktop-evidence/steamos
```

The script explicitly asks before installing the previous package and upgrading to
the candidate. It checks the OS, package version and executable checksum, exercises
the installed candidate on the visible desktop, scans Wi-Fi as a normal user, and
records package versions and upgrade logs. The operator must also confirm launch
from the menu, file association, all pages, both languages, an application Wi-Fi
scan, unprivileged use and a real measurement save/reopen. Answering no leaves the
release blocked. Previous release packages must themselves support that platform;
for the first SteamOS acceptance, the locally verified 0.4.0-1.1 package is suitable.
Desktop reports include operator identity, OS/build identification and checksums.
Wi-Fi logs may include test SSIDs; use a test network before sharing evidence.

The acceptance script checks Manjaro stable with `pacman-mirrors --get-branch`
and SteamOS stable with `atomupd-manager tracked-branch`; SteamOS also requires
Valve Jupiter/Galileo hardware identification. Keep supported desktops on their
stated update channel and review the recorded OS build before accepting a release. Containers only reproduce its package
ABI, not SteamOS desktop or hardware behaviour.

Existing hwsim integration tests (`itests/run.sh`) remain useful for roaming and
kernel paths. They complement these checks; they do not replace platform tests.
No finite test matrix guarantees every adapter, driver or network configuration.

## Publication gate

```sh
python3 scripts/release.py verify \
  --dist dist/candidate-001 --evidence desktop-evidence
python3 scripts/release.py prepare \
  --dist dist/candidate-001 --evidence desktop-evidence --output dist/ready-001
```

Missing/failed builds, missing tests, swapped packages, mixed source snapshots,
wrong OS versions, missing desktop/Wi-Fi/upgrade reports, old executable hashes or
uncommitted source all block publication. `prepare` copies only checked candidates
into a fresh directory, together with the source, complete evidence archive,
release manifest and SHA256SUMS. Never publish `dist/*` using a wildcard over old
builds. Operator reports are reviewed acceptance evidence, not cryptographic proof
of arbitrary statements by the operator.

For GitHub publication:

1. Tag the exact clean commit used by the successful compatibility workflow.
2. Create a **draft** release for that version tag. Zip `desktop-evidence/` with the
   seven desktop directories at the ZIP root and attach it as `desktop-acceptance.zip`.
3. Run `Publish accepted release` with that tag and the successful compatibility
   workflow run ID. It downloads the original build artifacts, validates their
   source and checksums against the tag and all desktop reports, and promotes the
   draft only after the gate succeeds. Earlier draft assets are removed first, so
   untested files cannot accidentally remain in the public release.
4. Configure the GitHub `release` environment with required reviewers and restrict
   repository write/release permissions. Repository administrators can bypass
   workflow conventions; branch/environment protection must be configured in GitHub.

The workflows are definitions until committed and pushed. This change does not
publish a release or configure remote repository protections automatically.
