#!/usr/bin/env python3
"""Build immutable candidates and verify complete, checksum-bound release evidence."""
import argparse
import datetime as dt
import gzip
import hashlib
import io
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
import urllib.request
import uuid
import xml.etree.ElementTree as ET
import zipfile

ROOT = Path(__file__).resolve().parents[1]
MATRIX = ROOT / 'packaging/platforms.json'
DESKTOP_CHECKS = ('menu_launch', 'file_association', 'visible_pages', 'languages',
                  'wifi_scan', 'unprivileged', 'survey_roundtrip', 'upgrade')
REQUIRED_TESTS = ('ieparsertest', 'nl80211parsetest', 'surveytest', 'roamingtest',
                  'diagnosticstest', 'heatmaptest', 'channelplantest', 'connectionanalysistest',
                  'devicediscoverytest', 'scannertest', 'signalhistorytest', 'speedtesttest', 'guismoketest', 'languagetest_nl_en_US',
                  'languagetest_en_US_nl_NL', 'languagetest_system_nl_NL',
                  'languagetest_system_en_US', 'languagetest_nl_C', 'translationstest', 'handbooktest')
# The Windows build runs the same tests, without those that need Linux.
WINDOWS_TESTS = tuple(name for name in REQUIRED_TESTS if name not in (
    'nl80211parsetest', 'languagetest_system_nl_NL', 'languagetest_system_en_US',
    'languagetest_nl_C', 'translationstest'))
WINDOWS_EVIDENCE = ('tests.xml', 'tests.log', 'build-versions.txt', 'setup.log')
GUI_CHECKS = ('mime_registration', 'desktop_entry_launch', 'survey_save',
              'file_association_launch', 'survey_reopen', 'unprivileged')
USER_STEAMOS_CHECKS = ('menu_launch', 'wifi_scan', 'survey_roundtrip')
REQUIRED_QUALITY = ('toolcheck', 'gcc-werror', 'clang-werror', 'unittests', 'asan-build',
                    'asan-unittests', 'clang-format', 'clang-tidy', 'clazy', 'cppcheck')


def digest(path):
    with open(path, 'rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def release_notes(version, folder=None):
    """The text a GitHub release shows: docs/releases/<version>.md, Dutch first
    and an English section, the same layout as the other Infodatek apps.
    Only what changed; installation is in the README."""
    path = (folder or ROOT / 'docs/releases') / f'{version}.md'
    try:
        text = path.read_text(encoding='utf-8').strip()
    except FileNotFoundError:
        raise SystemExit(f'No release notes for {version} in docs/releases') from None
    if not text or '\n### English\n' not in text:
        raise SystemExit(f'docs/releases/{version}.md needs Dutch text and a "### English" section')
    return text


def read_json(path):
    return json.loads(Path(path).read_text())


def write_json(path, data):
    path = Path(path)
    temporary = path.with_suffix('.tmp')
    temporary.write_text(json.dumps(data, indent=2, sort_keys=True) + '\n')
    temporary.replace(path)


def capture(*args):
    return subprocess.check_output(args, text=True, cwd=ROOT).strip()


def run(command, log):
    print(f'  {log.name}', flush=True)
    started = time.monotonic()
    with log.open('w') as stream:
        with subprocess.Popen(command, stdout=stream, stderr=subprocess.STDOUT) as process:
            while True:
                try:
                    code = process.wait(timeout=30)
                    break
                except subprocess.TimeoutExpired:
                    with log.open('rb') as current:
                        current.seek(0, 2)
                        current.seek(max(0, current.tell() - 4096))
                        lines = current.read().decode(errors='replace').splitlines()
                    last = lines[-1][-240:] if lines else '(no output yet)'
                    print(f'  {log.name} [{int(time.monotonic() - started)}s]: {last}', flush=True)
    if code:
        print('\n'.join(log.read_text(errors='replace').splitlines()[-35:]), flush=True)
        raise RuntimeError(f'{log.name}: command failed ({code})')


def archive_sources():
    files = capture('git', 'ls-files', '-co', '--exclude-standard', '-z').split('\0')
    version = re.search(r'project\(signalsquirrel VERSION ([0-9.]+)', (ROOT / 'CMakeLists.txt').read_text())[1]
    versions = {
        'Arch': re.search(r'^pkgver=(\S+)', (ROOT / 'packaging/arch/PKGBUILD').read_text(), re.MULTILINE)[1],
        'RPM': re.search(r'^Version:\s+(\S+)', (ROOT / 'packaging/fedora/signalsquirrel.spec').read_text(), re.MULTILINE)[1],
        'Debian': re.search(r'^signalsquirrel \(([^-]+)-', (ROOT / 'packaging/debian/changelog').read_text())[1],
        'AppStream': ET.parse(ROOT / 'com.infodatek.signalsquirrel.metainfo.xml').find('./releases/release').attrib['version'],
    }
    if any(v != version for v in versions.values()):
        raise ValueError(f'installer versions do not match {version}: {versions}')
    buf = io.BytesIO()
    with gzip.GzipFile(fileobj=buf, mode='wb', mtime=0, filename='') as gz:
        with tarfile.open(fileobj=gz, mode='w') as tar:
            for name in sorted(set(files)):
                if not name:
                    continue
                path = ROOT / name
                info = tar.gettarinfo(str(path), arcname=f'signalsquirrel-{version}/{name}')
                info.uid = info.gid = info.mtime = 0
                info.uname = info.gname = ''
                if info.isfile():
                    with path.open('rb') as f:
                        tar.addfile(info, f)
                else:
                    tar.addfile(info)
    return version, buf.getvalue()


def check_tests(path, required=REQUIRED_TESTS):
    tests = list(ET.parse(path).getroot().iter('testcase'))
    missing = set(required) - {test.attrib.get('name') for test in tests}
    if missing:
        raise ValueError(f'{path}: missing required tests: {sorted(missing)}')
    for test in tests:
        if test.find('failure') is not None or test.find('error') is not None or test.find('skipped') is not None:
            raise ValueError(f'{path}: failed or skipped {test.attrib.get("name")}')


def check_test_log(path):
    # These optional tests reach real networks and are intentionally disabled in
    # containers. liveScan scans the developer's LAN; actual Wi-Fi operation is
    # part of the Steam Deck confirmation. cloudflareStillAnswers measures against
    # Cloudflare and runs weekly in .github/workflows/cloudflare.yml.
    optional = {'DeviceDiscoveryTest::liveScan()', 'SpeedTestTest::cloudflareStillAnswers()'}
    skipped = re.findall(r'^SKIP\s+:\s+(\S+)', path.read_text(), re.MULTILINE)
    unexpected = set(skipped) - optional
    if unexpected:
        raise ValueError(f'{path}: required QtTest cases skipped: {sorted(unexpected)}')


def package_candidates(folder, family):
    pattern = {'arch': '*.pkg.tar.zst', 'deb': '*.deb', 'rpm': '*.rpm'}[family]
    return [p for p in folder.glob(pattern) if not re.search(r'debug(info|source)?|dbgsym', p.name)]


def platform_filename(filename, target):
    # The pacman packages look alike; every one names its distribution, so that
    # none of them seems to be the general one.
    if target in ('arch', 'manjaro', 'steamos'):
        return filename.replace('signalsquirrel-', f'signalsquirrel-{target}-', 1)
    return filename


def build(args):
    matrix = read_json(MATRIX)
    targets = args.targets or list(matrix['targets'])
    if len(set(targets)) != len(targets) or set(targets) - matrix['targets'].keys():
        raise ValueError('unknown or duplicate build targets')
    if platform.machine() != matrix['architecture']:
        raise ValueError('native x86_64 builder required')
    version, source = archive_sources()
    source_hash = hashlib.sha256(source).hexdigest()
    commit = capture('git', 'rev-parse', 'HEAD')
    dirty = bool(capture('git', 'status', '--porcelain'))
    dist = Path(args.dist).resolve()
    dist.mkdir(parents=True, exist_ok=True)
    failures = []
    for target in targets:
        folder = dist / target
        # Never combine a new attempt with stale files or a successful old report.
        if folder.exists():
            raise ValueError(f'{folder} already exists; choose a fresh DIST for each run')
        folder.mkdir()
        report = dict(schema=1, target=target, version=version, commit=commit, dirty=dirty,
                      source_sha256=source_hash, matrix_sha256=digest(MATRIX), status='failed',
                      timestamp=dt.datetime.now(dt.timezone.utc).isoformat())
        snapshot = None
        name = f'ssq-{target}-{uuid.uuid4().hex[:12]}'
        config = matrix['targets'][target]
        (folder / 'source.tar.gz').write_bytes(source)
        (folder / 'out').mkdir()
        # Every command uses the same archived source and packaging inputs.
        with tempfile.TemporaryDirectory(prefix='ssq-source-') as tmp:
            with tarfile.open(fileobj=io.BytesIO(source)) as tar:
                tar.extractall(tmp, filter='data')
            release = Path(tmp) / f'signalsquirrel-{version}'
            worker = '/release/scripts/container-package.sh'
            common = ['-v', f'{release}:/release:ro', '-v', f'{folder}:/work',
                      '-e', f'VERSION={version}', '-e', 'CMAKE_BUILD_PARALLEL_LEVEL=2']
            try:
                print(f'{target}: prepare frozen runtime baseline', flush=True)
                if target in matrix.get('acceptance', {}).get('automated_gui_targets', []):
                    run([sys.executable, str(release / 'scripts/acceptance/fetch-previous.py'),
                         '--target', target, '--output', str(folder)], folder / 'previous-download.log')
                # Pull explicitly; report the immutable image ID actually used.
                run(['podman', 'pull', config['image']], folder / 'pull.log')
                base = json.loads(capture('podman', 'image', 'inspect', config['image']))[0]['Id']
                report['base_image'] = base
                report['image_reference'] = config['image']
                run(['podman', 'run', '--name', name, *common, base, 'bash', worker,
                     'prepare', config['family'], target], folder / 'prepare.log')
                snapshot = capture('podman', 'commit', name)
                report['runtime_image'] = snapshot
                print(f'{target}: build and test', flush=True)
                run(['podman', 'run', '--rm', *common, snapshot, 'bash', worker,
                     'build', config['family'], target], folder / 'build.log')
                check_tests(folder / 'tests.xml')
                check_test_log(folder / 'tests.log')
                candidates = package_candidates(folder / 'out', config['family'])
                if len(candidates) != 1:
                    raise ValueError(f'expected exactly one package, got {candidates}')
                package = candidates[0]
                filename = platform_filename(package.name.replace('~', '.'), target)
                package = package.rename(folder / filename)
                report['package'] = package.name
                report['package_sha256'] = digest(package)
                print(f'{target}: install and exercise exact candidate', flush=True)
                run(['podman', 'run', '--rm', *common, '-e', f'PACKAGE={package.name}',
                     snapshot, 'bash', worker, 'smoke', config['family'], target], folder / 'smoke.log')
                report['installed_version'] = (folder / 'installed-version.txt').read_text().strip()
                report['binary_sha256'] = (folder / 'installed-binary.sha256').read_text().split()[0]
                report['status'] = 'passed'
            except (subprocess.CalledProcessError, RuntimeError, ValueError, OSError) as exc:
                report['error'] = str(exc)
                failures.append(target)
                print(f'{target}: FAILED: {exc}', flush=True)
            finally:
                # Only remove the containers and snapshot made by this attempt.
                subprocess.run(['podman', 'rm', '-f', name], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                if snapshot:
                    subprocess.run(['podman', 'rmi', snapshot], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        report['files'] = {p.name: digest(p) for p in folder.iterdir() if p.is_file() and p.name != 'report.json'}
        write_json(folder / 'report.json', report)
        if report['status'] == 'passed':
            print('CANDIDATE_METADATA ' + json.dumps({k: report[k] for k in ('target', 'version', 'commit', 'package', 'package_sha256', 'installed_version', 'binary_sha256')}), flush=True)
    if failures:
        raise ValueError('release blocked; failed builds: ' + ', '.join(failures))
    print('Candidates built. Release still requires desktop acceptance and verify.', flush=True)


def windows_packages(version):
    return (f'signalsquirrel-{version}-windows-x64-setup.exe', f'signalsquirrel-{version}-windows-x64.zip')


def windows_report(args):
    """Binds what scripts/windows-package.sh made to the commit. Runs after it,
    outside MSYS2, so git is the one that made the checkout."""
    folder = Path(args.dist).resolve() / 'windows'
    version = re.search(r'project\(signalsquirrel VERSION ([0-9.]+)', (ROOT / 'CMakeLists.txt').read_text(encoding='utf-8'))[1]
    check_tests(folder / 'tests.xml', WINDOWS_TESTS)
    files = {p.name: digest(p) for p in folder.iterdir() if p.is_file() and p.name != 'report.json'}
    write_json(folder / 'report.json', dict(
        schema=1, target='windows', status='passed', version=version,
        commit=capture('git', 'rev-parse', 'HEAD'), dirty=bool(capture('git', 'status', '--porcelain')),
        packages={name: files[name] for name in windows_packages(version)}, files=files,
        timestamp=dt.datetime.now(dt.timezone.utc).isoformat()))


def verify_windows(dist, version, commit):
    folder = dist / 'windows'
    report = read_json(folder / 'report.json')
    if report['schema'] != 1 or report['status'] != 'passed' or report['target'] != 'windows':
        raise ValueError('windows: missing passing build and installation test')
    if report['dirty']:
        raise ValueError('windows: release must be built from a committed, clean tree')
    if (report['version'], report['commit']) != (version, commit):
        raise ValueError('windows: built from another version or commit')
    bound_files(folder, report['files'])
    if set(report['packages']) != set(windows_packages(version)):
        raise ValueError('windows: unexpected or missing release files')
    if any(report['files'].get(name) != checksum for name, checksum in report['packages'].items()):
        raise ValueError('windows: package not bound to test evidence')
    for required in WINDOWS_EVIDENCE:
        if required not in report['files']:
            raise ValueError(f'windows: missing {required}')
    check_tests(folder / 'tests.xml', WINDOWS_TESTS)
    check_test_log(folder / 'tests.log')
    return report


def release_packages(dist, reports):
    """Every installer of a release, after verify_ci()."""
    windows = read_json(dist / 'windows/report.json')
    return ([dist / target / report['package'] for target, report in reports.items()]
            + [dist / 'windows' / name for name in sorted(windows['packages'])])


def subjects(args):
    """Checksums of the verified release files, for the build attestation."""
    dist = Path(args.dist).resolve()
    reports = verify_ci(dist)
    first = next(iter(reports.values()))
    for path in release_packages(dist, reports):
        print(f'{digest(path)}  {path.name}')
    print(f'{first["source_sha256"]}  signalsquirrel-{first["version"]}.tar.gz')


def pin_images():
    """Writes the current digest of every base image to the platform matrix."""
    matrix = read_json(MATRIX)
    accept = ', '.join(('application/vnd.oci.image.index.v1+json',
                        'application/vnd.docker.distribution.manifest.list.v2+json'))
    for target, config in matrix['targets'].items():
        name = config['image'].split('@')[0]
        repository = name.removeprefix('docker.io/')
        with urllib.request.urlopen('https://auth.docker.io/token?service=registry.docker.io'
                                    f'&scope=repository:{repository}:pull', timeout=30) as answer:
            token = json.load(answer)['token']
        request = urllib.request.Request(
            f'https://registry-1.docker.io/v2/{repository}/manifests/{config["image_tag"]}', method='HEAD',
            headers={'Authorization': f'Bearer {token}', 'Accept': accept})
        with urllib.request.urlopen(request, timeout=30) as answer:
            pinned = answer.headers['Docker-Content-Digest']
        if not re.fullmatch(r'sha256:[0-9a-f]{64}', pinned or ''):
            raise ValueError(f'{target}: the registry gave no digest')
        print(f'{target}: {config["image_tag"]} is {pinned}'
              + ('' if config['image'].endswith(pinned) else ' (changed)'))
        config['image'] = f'{name}@{pinned}'
    MATRIX.write_text(json.dumps(matrix, indent=2, ensure_ascii=False) + '\n', encoding='utf-8')


def bound_files(folder, mapping):
    if not isinstance(mapping, dict) or not mapping:
        raise ValueError(f'{folder}: no bound evidence files')
    for name, checksum in mapping.items():
        if Path(name).name != name or name in ('.', '..'):
            raise ValueError('unsafe evidence filename')
        if digest(folder / name) != checksum:
            raise ValueError(f'{folder / name}: checksum mismatch')


def verify_ci(dist):
    matrix = read_json(MATRIX)
    reports = {}
    identity = None
    for target in matrix['targets']:
        folder = dist / target
        report = read_json(folder / 'report.json')
        if report['schema'] != 1 or report['status'] != 'passed' or report['target'] != target:
            raise ValueError(f'{target}: missing passing build and installation test')
        if report['dirty']:
            raise ValueError(f'{target}: release must be built from a committed, clean tree')
        if report['matrix_sha256'] != digest(MATRIX):
            raise ValueError('platform matrix changed since build')
        current = (report['version'], report['commit'], report['source_sha256'], report['matrix_sha256'])
        if identity and current != identity:
            raise ValueError('builds do not share the same source, commit and platform matrix')
        identity = current
        bound_files(folder, report['files'])
        if digest(folder / 'source.tar.gz') != report['source_sha256']:
            raise ValueError(f'{target}: source mismatch')
        if report['files'].get(report['package']) != report['package_sha256']:
            raise ValueError(f'{target}: package not bound to test evidence')
        if matrix['targets'][target]['family'] == 'arch' and not report['package'].startswith(f'signalsquirrel-{target}-'):
            raise ValueError(f'{target}: package name must identify its distribution')
        for required in ('prepare.log', 'build.log', 'smoke.log', 'tests.xml', 'tests.log',
                         'build-versions.txt', 'runtime-versions.txt', 'ldd.txt', 'startup.log',
                         'installed-version.txt', 'installed-binary.sha256'):
            if required not in report['files']:
                raise ValueError(f'{target}: missing {required}')
        check_tests(folder / 'tests.xml')
        check_test_log(folder / 'tests.log')
        reports[target] = report
    if len({r['package'] for r in reports.values()}) != len(reports):
        raise ValueError('release assets have duplicate filenames')
    quality_folder = dist / 'quality'
    quality = read_json(quality_folder / 'quality.json')
    if quality['schema'] != 1 or quality['status'] != 'passed' or quality['dirty']:
        raise ValueError('source quality gate did not pass on a clean commit')
    if (quality['version'], quality['commit'], quality['source_sha256']) != identity[:3]:
        raise ValueError('source quality checks tested a different source snapshot')
    if any(quality['steps'].get(name) != 'passed' for name in REQUIRED_QUALITY):
        raise ValueError('missing or failed compiler, sanitizer or static analysis check')
    bound_files(quality_folder, quality['files'])
    for name in REQUIRED_QUALITY:
        if name + '.log' not in quality['files']:
            raise ValueError('missing source quality log: ' + name)
    for kind in ('gcc', 'asan'):
        for extension in ('xml', 'log'):
            if f'{kind}-tests.{extension}' not in quality['files']:
                raise ValueError('missing source quality unit-test evidence')
        check_tests(quality_folder / f'{kind}-tests.xml')
        check_test_log(quality_folder / f'{kind}-tests.log')
    for target in matrix['acceptance']['automated_gui_targets']:
        report = reports[target]
        folder = dist / target
        for name in ('gui-acceptance.json', 'gui-evidence.tar.gz', 'previous-installer.json', 'previous-version.txt'):
            if name not in report['files']:
                raise ValueError(f'{target}: missing automated GUI/upgrade evidence: {name}')
        gui = read_json(folder / 'gui-acceptance.json')
        if gui['schema'] != 1 or gui['status'] != 'passed' or gui['target'] != target or gui['mode'] != 'podman-x11-upgrade':
            raise ValueError(f'{target}: invalid automated GUI evidence')
        if gui['binary_sha256'] != report['binary_sha256'] or gui['installed_version'] != report['installed_version']:
            raise ValueError(f'{target}: GUI tested a different executable or version')
        if not gui['previous_version'] or gui['previous_version'] == gui['installed_version']:
            raise ValueError(f'{target}: missing real upgrade from a previous version')
        if gui['previous_installer'] != read_json(folder / 'previous-installer.json'):
            raise ValueError(f'{target}: previous installer metadata mismatch')
        if gui['previous_installer']['tag'] != matrix['acceptance']['previous_release_tag']:
            raise ValueError(f'{target}: wrong previous release')
        if gui['previous_installer']['asset'] != matrix['acceptance']['previous_assets'][target]:
            raise ValueError(f'{target}: wrong previous installer asset')
        previous = gui['previous_installer']
        if digest(folder / previous['asset']) != previous['sha256']:
            raise ValueError(f'{target}: previous installer checksum mismatch')
        if previous['sha256'] != matrix['acceptance'].get('previous_sha256', {}).get(target):
            raise ValueError(f'{target}: previous installer does not match the pinned checksum')
        for phase in ('clean', 'previous', 'upgrade'):
            observed = gui['phases'][phase]
            if observed['mode'] != 'container-x11' or observed['uid'] <= 0:
                raise ValueError(f'{target}: GUI must run on X11 as a normal user')
            if any(observed['checks'].get(check) is not True for check in GUI_CHECKS):
                raise ValueError(f'{target}: incomplete automated GUI observations')
            if phase != 'previous' and observed['binary_sha256'] != report['binary_sha256']:
                raise ValueError(f'{target}: GUI phase tested a different executable')
        if any(gui['languages'].get(language) is not True for language in ('en_US', 'nl')):
            raise ValueError(f'{target}: missing installed GUI language probe')
        if gui.get('settings_survive_upgrade') is not True:
            raise ValueError(f'{target}: settings were not checked after the upgrade')
    verify_windows(dist, identity[0], identity[1])
    return reports


def confirmed_desktops(evidence):
    """Receipts are optional, but never ignored when they are there."""
    return tuple(desktop for desktop in ('arch', 'steamos') if (evidence / desktop).exists())


def verify(dist, evidence):
    reports = verify_ci(dist)
    matrix = read_json(MATRIX)
    for desktop in confirmed_desktops(evidence):
        receipt = read_json(evidence / desktop / 'acceptance.json')
        if receipt['schema'] != 2 or receipt['desktop'] != desktop or receipt.get('confirmed') is not True:
            raise ValueError(f'{desktop}: missing user confirmation')
        if receipt.get('for_release') != reports['arch']['version']:
            raise ValueError(f'{desktop}: confirmation is for another release')
        if not receipt.get('statement') or not receipt.get('operator') or not receipt.get('timestamp'):
            raise ValueError(f'{desktop}: missing confirmation provenance')
        if desktop == 'arch':
            # The user explicitly accepted their existing Arch functional test.
            # This does not claim that they installed the exact new binary.
            if receipt.get('mode') != 'user-functional-baseline' or receipt.get('exact_installer_tested') is not False:
                raise ValueError('Arch confirmation must describe its actual functional scope')
            continue
        report = reports['steamos']
        if receipt.get('mode') != 'user-exact-installer' or receipt.get('exact_installer_tested') is not True:
            raise ValueError('SteamOS requires confirmation of the exact candidate installer')
        if receipt['package_sha256'] != report['package_sha256']:
            raise ValueError('SteamOS confirmation tested a different package')
        if receipt['binary_sha256'] != report['binary_sha256'] or receipt['installed_version'] != report['installed_version']:
            raise ValueError('SteamOS installed executable or package version differs')
        if any(receipt['checks'].get(check) is not True for check in USER_STEAMOS_CHECKS):
            raise ValueError('SteamOS: incomplete startup, Wi-Fi or survey confirmation')
        config = matrix['targets']['steamos']
        system = receipt['os_release']
        if system.get('ID') != config['os_id']:
            raise ValueError('SteamOS confirmation is for the wrong operating system')
        version = system.get('VERSION_ID', '')
        if not version.startswith(config['version_prefix']):
            raise ValueError('SteamOS: unsupported OS version')
        if tuple(map(int, version.split('.'))) < tuple(map(int, config['min_version'].split('.'))):
            raise ValueError('SteamOS: OS is older than the supported baseline')
        if receipt.get('architecture') != matrix['architecture'] or receipt.get('hardware') not in ('Jupiter', 'Galileo'):
            raise ValueError('SteamOS confirmation requires an x86_64 Steam Deck')
    return reports


def prepare(args):
    dist, evidence = Path(args.dist).resolve(), Path(args.evidence).resolve()
    reports = verify(dist, evidence)
    output = Path(args.output).resolve()
    if output.exists():
        raise ValueError('release output already exists; use a fresh directory')
    output.mkdir(parents=True)
    for path in release_packages(dist, reports):
        shutil.copy2(path, output / path.name)
    first = next(iter(reports.values()))
    shutil.copy2(dist / next(iter(reports)) / 'source.tar.gz', output / f'signalsquirrel-{first["version"]}.tar.gz')
    with zipfile.ZipFile(output / 'release-evidence.zip', 'w', compression=zipfile.ZIP_DEFLATED) as z:
        for path in (dist / 'quality').iterdir():
            if path.is_file():
                z.write(path, 'quality/' + path.name)
        for target, report in reports.items():
            z.write(dist / target / 'report.json', f'build/{target}/report.json')
            for name in report['files']:
                if name != report['package'] and name != 'source.tar.gz':
                    z.write(dist / target / name, f'build/{target}/{name}')
        windows = read_json(dist / 'windows/report.json')
        z.write(dist / 'windows/report.json', 'build/windows/report.json')
        for name in windows['files']:
            if name not in windows['packages']:
                z.write(dist / 'windows' / name, f'build/windows/{name}')
        # This archive is public: only the receipts that were checked, not
        # whatever else is in the evidence directory.
        for desktop in confirmed_desktops(evidence):
            z.write(evidence / desktop / 'acceptance.json', f'desktop/{desktop}/acceptance.json')
    write_json(output / 'release.json', dict(version=first['version'], commit=first['commit'],
               source_sha256=first['source_sha256'], targets=[*reports, 'windows'],
               acceptance_policy=read_json(MATRIX)['acceptance']))
    (output / 'SHA256SUMS').write_text(''.join(f'{digest(p)}  {p.name}\n' for p in sorted(output.iterdir()) if p.is_file()))
    print(f'Verified release bundle: {output}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    b = commands.add_parser('build')
    b.add_argument('--dist', default=str(ROOT / 'dist'))
    b.add_argument('targets', nargs='*')
    for name in ('verify-ci', 'verify', 'prepare'):
        p = commands.add_parser(name)
        p.add_argument('--dist', required=True)
        if name != 'verify-ci':
            p.add_argument('--evidence', required=True)
        if name == 'prepare':
            p.add_argument('--output', required=True)
    w = commands.add_parser('windows-report', help='bind the Windows build in DIST/windows to the commit')
    w.add_argument('--dist', required=True)
    s = commands.add_parser('subjects', help='verify and print the checksums of the release files')
    s.add_argument('--dist', required=True)
    i = commands.add_parser('image', help='print the pinned base image of a target')
    i.add_argument('target')
    commands.add_parser('pin-images', help='refresh the base image digests in the platform matrix')
    args = parser.parse_args()
    try:
        if args.command == 'build':
            build(args)
        elif args.command == 'windows-report':
            windows_report(args)
        elif args.command == 'subjects':
            subjects(args)
        elif args.command == 'image':
            print(read_json(MATRIX)['targets'][args.target]['image'])
        elif args.command == 'pin-images':
            pin_images()
        elif args.command == 'verify-ci':
            reports = verify_ci(Path(args.dist))
            print(f'CI gate passed: {len(reports)} native builds and Windows; 3 automated X11/upgrade acceptances')
        elif args.command == 'prepare':
            prepare(args)
        else:
            reports = verify(Path(args.dist), Path(args.evidence))
            print(f'Release gate passed: {len(reports)} native builds and Windows, 3 automatic GUI checks, user confirmation: '
                  + (', '.join(confirmed_desktops(Path(args.evidence).resolve())) or 'none'))
    except (ValueError, KeyError, OSError, subprocess.CalledProcessError, ET.ParseError) as exc:
        print(f'RELEASE BLOCKED: {exc}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
