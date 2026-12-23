# Platform compatibility and publication

A successful compile is not a release. Every advertised platform needs a native installed-package check for the exact
candidate checksum. Additional acceptance follows the explicit coverage policy below.
The executable includes an internal `--check-installation` probe that checks the
installed resources, renders the real pages and handbook, and saves and reopens a
synthetic survey. It uses temporary settings. It does not certify Wi-Fi hardware.

## Platform contract

The executable matrix is [packaging/platforms.json](../packaging/platforms.json).
All entries are x86_64. This is the intended support matrix; a release qualifies
only after all its reports pass. No other versions or update channels are implied.

| Desktop | Package | Build/runtime baseline | Additional acceptance |
|---|---|---|---|
| Arch Linux | Arch | fully updated Arch | native container validation; functional confirmation optional |
| Manjaro | Manjaro | fully updated stable branch | native container validation |
| EndeavourOS | Arch | fully updated Arch package base | shared Arch package compatibility |
| SteamOS | SteamOS | Valve 3.9 repositories, Qt 6.11.1 baseline | native container validation; Steam Deck confirmation optional |
| Debian | Debian | 13 / trixie | automated X11 and previous-release upgrade |
| Ubuntu | Ubuntu | 26.04 LTS | automated X11 and previous-release upgrade |
| Fedora | Fedora | 45 | automated X11 and previous-release upgrade |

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

On an x86_64 Linux machine with Python >= 3.12 and rootless Podman (also GitHub CLI authentication for downloading previous installers):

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

The GitHub `Package compatibility` workflow runs the six builds separately, and the Windows
build through `.github/workflows/windows.yml`. The Windows installer and zip are candidates like
the others: `report.json` binds them to the commit, and the gate refuses a release without them.
A separate mandatory quality job runs GCC and Clang with warnings as errors,
plain and ASan/UBSan tests, clang-format, clang-tidy, clazy and cppcheck. Missing
tools, skipped analyses and nonzero tool exit codes fail the gate. Full logs,
source checksum and commit must match the package builds. Keep its
`candidate-quality` artifact as `dist/<candidate>/quality/` alongside the six builds. Each
build installs the resulting package via the distribution's package manager,
checks dynamic libraries, exercises the installed executable in English and
Dutch, and verifies a normal startup. Required tests cannot be absent or skipped.
Only two explicitly optional tests are exempt, because they reach real networks:
`DeviceDiscoveryTest::liveScan()`, the LAN-discovery probe (physical Wi-Fi remains part of the
Steam Deck confirmation), and `SpeedTestTest::cloudflareStillAnswers()`, which runs weekly in
`.github/workflows/cloudflare.yml`.

What a build downloads is pinned: the base images by digest in `packaging/platforms.json`
(`image_tag` says which tag that was), Inno Setup in `.github/workflows/windows.yml` and the OUI list in
`scripts/windows-package.sh` by SHA256. Refresh the images before a release with
`python3 scripts/release.py pin-images`, and review and commit the difference. The packages that
are installed on top come from the distributions, and on Windows from MSYS2; `build-versions.txt`
of each candidate lists them.
Arch package dependencies record the library package versions used at build time;
Debian and RPM use their generated shared-library dependencies. A package that
needs newer libraries must be rejected during dependency resolution.

## GUI, upgrade and user acceptance

The agreed additional automated targets are Debian, Ubuntu and Fedora. Their native
smoke containers also start Xvfb and run the actual installed application as a
normal user. They verify the desktop entry, MIME type and file association, open a
survey with a space in its filename, use Save As through real keyboard events,
and reopen the result through GIO. They check that the floor plan and measurement
samples survive. The application exits normally between phases.

Each test first checks the clean candidate, installs the actual published previous release (`previous_release_tag`)
package (verified against the SHA256 pinned in `previous_sha256` and against its
GitHub asset digest), saves a measurement, then
upgrades using the native package manager. The upgraded candidate must reopen the
old measurement with the same profile, match the candidate executable checksum,
and pass installed-resource probes in English and Dutch. Before the previous release
runs, the test gives it a language, a Wi-Fi interface, a speed test server and two speed
test results; after the upgrade the candidate must report all of them
(`settings_survive_upgrade`, see [compatibility.md](compatibility.md)). Evidence includes window identities, saved files, package metadata and observations
are retained in `gui-evidence.tar.gz` and checksum-bound `gui-acceptance.json`.

Add the survey of the release that is now public to `autotests/data/surveys`
(see its README) and to `surveytest::everyPublishedFormatOpens`.

Before the release build runs on main, point the acceptance at the release that is
now public: set `previous_release_tag`, `previous_assets` and `previous_sha256` in
`packaging/platforms.json`. Take the checksums from a source other than the release
asset itself, so a replaced asset is noticed: hash the installers from the original
build run of that release (`gh run download <run> --name candidate-<target>`) and
compare them with the GitHub digests (`gh release view <tag> --json assets`). Only
pin when both agree.

These tests exercise X11, desktop files and file associations. They do not claim
to test the GNOME/Plasma application menu or a physical Wi-Fi adapter inside a
container. Manjaro retains its separate native build/runtime baseline; EndeavourOS
shares Arch package compatibility. Neither requires another physical test machine.

Confirmations by a user are **optional**: the maintainer approves a release before the push to main.
When a receipt is there, the gate checks it in full. To record practical operation on Arch, use `scripts/acceptance/record-user.py --desktop arch`,
`--for-release`, `--statement`, and `--output`. This is a functional baseline
confirmation, explicitly **not** a claim that the exact new Arch binary was tested.

The SteamOS package is built, installed and started in a container of the Valve baseline. A
test on a Steam Deck is **optional**: without one the release says nothing about the device. When
`desktop-evidence/steamos` is there, the gate checks it in full, and a confirmation of an earlier
release or another package blocks the release. After installing the draft's SteamOS candidate and
checking menu startup, a real Wi-Fi scan and measurement save/reopen, record the actual result:

```sh
python3 scripts/acceptance/record-user.py --desktop steamos \
  --for-release 1.2.0 --candidate-report dist/candidate-001/steamos/report.json \
  --candidate-package /path/to/signalsquirrel-steamos-1.2.0-1-x86_64.pkg.tar.zst \
  --statement 'Actual result reported by the tester' \
  --check menu_launch --check wifi_scan --check survey_roundtrip \
  --output desktop-evidence/steamos
```

This verifies the actual downloaded installer checksum and records the real local
package version, executable checksum, OS and hardware,
and rejects a different installed candidate. General permission to work
independently is never a substitute for a test result. The optional comprehensive
`scripts/desktop-check.py` remains available for additional field testing; its
`acceptance.json` (schema 1) is a field report, not release evidence, and the
publication gate rejects it. Record user acceptance with `record-user.py`.
No finite test matrix guarantees every adapter, driver or network configuration.

## Publication gate

```sh
python3 scripts/release.py verify \
  --dist dist/candidate-001 --evidence desktop-evidence
python3 scripts/release.py prepare \
  --dist dist/candidate-001 --evidence desktop-evidence --output dist/ready-001
```

Missing/failed builds, missing tests, swapped packages, mixed source snapshots,
wrong OS versions, missing automated GUI/upgrade evidence, invalid user confirmations, old executable hashes or
uncommitted source all block publication. `prepare` copies only checked candidates
into a fresh directory, together with the source, complete evidence archive,
release manifest and SHA256SUMS. Never publish `dist/*` using a wildcard over old
builds. Operator reports are reviewed acceptance evidence, not cryptographic proof
of arbitrary statements by the operator.

The text of a GitHub release is `docs/releases/<version>.md`: a Dutch summary sentence with
bullets, then a `### English` section with the same content, like the other Infodatek apps.
Only what changed; installation stays in the README. The draft fails without this file.

For GitHub publication:

1. Ask the maintainer whether the release may go out **before** merging a new version into main.
   The merge is the approval: everything after it is automatic.
2. A successful main-branch compatibility run prepares a draft for its exact commit. The workflow
   verifies all automated evidence first and uploads the original six Linux installers, the Windows
   installer and zip, source, CI evidence and candidate metadata. When the version is already
   public, it stops there; a public release is never overwritten.
3. The same workflow then calls `Publish accepted release`. It downloads the original build
   artifacts, validates their source and checksums against the tag, and promotes the draft only
   after the gate succeeds. Earlier draft assets are removed first, so untested files cannot
   accidentally remain in the public release. To retry a failed publication, start this workflow
   by hand with the tag and the compatibility workflow run ID. Receipts can be added to the draft
   before such a run: zip `desktop-evidence/` with only the `arch/` and/or `steamos/` receipt
   directory at the ZIP root and attach it as `desktop-acceptance.zip`.
4. Main requires all eight compatibility/quality checks and an up-to-date PR.
   Keep repository and release permissions limited; administrators with control of
   protection settings can change these rules.

## Where a file came from

On main, the workflow has GitHub attest the verified installers and source archive: a signed statement
that they were built by this workflow from that commit. Anyone can check a download with

```sh
gh attestation verify signalsquirrel-<version>-windows-x64-setup.exe --repo rene-timmermans/SignalSquirrel
```

`SHA256SUMS` only shows that a download is complete; it comes from the same place as the files. The
Windows installer has no Authenticode signature, so Windows shows an unknown publisher.
