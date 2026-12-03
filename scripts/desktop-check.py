#!/usr/bin/env python3
"""Acceptance on a real desktop/VM; explicitly installs previous and new packages."""
import argparse
import datetime as dt
import getpass
import json
import os
from pathlib import Path
import platform
import subprocess
import sys
import tempfile

from release import ROOT, MATRIX, DESKTOP_CHECKS, digest, read_json, write_json


def os_release():
    return {k: v.strip('"') for k, v in (line.split('=', 1) for line in
            Path('/etc/os-release').read_text().splitlines() if '=' in line and not line.startswith('#'))}


def installed_version(family):
    cmd = {'arch': ['pacman', '-Q', 'signalsquirrel'],
           'deb': ['dpkg-query', '-W', '-f=${Package} ${Version}\n', 'signalsquirrel'],
           'rpm': ['rpm', '-q', '--qf', '%{NAME} %{VERSION}-%{RELEASE}\n', 'signalsquirrel']}[family]
    return subprocess.check_output(cmd, text=True).strip()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--desktop', required=True)
    p.add_argument('--candidate-dir', type=Path, required=True)
    p.add_argument('--previous', type=Path, required=True, help='previous compatible release package for this platform')
    p.add_argument('--interface', required=True, help='Wi-Fi interface on the test network')
    p.add_argument('--output', type=Path, required=True)
    args = p.parse_args()
    matrix = read_json(MATRIX)
    target = matrix['desktops'][args.desktop]
    config = matrix['targets'][target]
    report = read_json(args.candidate_dir / 'report.json')
    package = (args.candidate_dir / report['package']).resolve()
    system = os_release()
    expected = matrix['targets'].get(args.desktop, {'os_id': args.desktop, 'version_prefix': ''})
    if system.get('ID') != expected['os_id'] or (expected['version_prefix'] and not system.get('VERSION_ID', '').startswith(expected['version_prefix'])):
        raise ValueError('wrong OS or OS version for this desktop acceptance')
    minimum = expected.get('min_version')
    if minimum and tuple(map(int, system['VERSION_ID'].split('.'))) < tuple(map(int, minimum.split('.'))):
        raise ValueError('OS is older than the supported baseline')
    if os.geteuid() == 0 or platform.machine() != matrix['architecture']:
        raise ValueError('run as a normal user on x86_64')
    if Path('/run/.containerenv').exists() or Path('/.dockerenv').exists():
        raise ValueError('desktop acceptance requires a desktop VM or physical machine, not a container')
    if not (os.environ.get('DISPLAY') or os.environ.get('WAYLAND_DISPLAY')) or os.environ.get('QT_QPA_PLATFORM') in ('offscreen', 'minimal'):
        raise ValueError('a visible desktop is required')
    if report['status'] != 'passed' or report['target'] != target or digest(package) != report['package_sha256']:
        raise ValueError('candidate has no matching passing build report')
    previous = args.previous.resolve(strict=True)
    channel = ''
    hardware = ''
    if args.desktop == 'manjaro':
        channel = subprocess.check_output(['pacman-mirrors', '--get-branch'], text=True).strip()
        if channel != 'stable':
            raise ValueError('only the Manjaro stable branch is in the support matrix')
    if args.desktop == 'steamos':
        channel = subprocess.check_output(['atomupd-manager', 'tracked-branch'], text=True).strip()
        hardware = Path('/sys/devices/virtual/dmi/id/product_name').read_text().strip()
        vendor = Path('/sys/devices/virtual/dmi/id/sys_vendor').read_text().strip()
        if channel != 'stable' or vendor != 'Valve' or hardware not in ('Jupiter', 'Galileo'):
            raise ValueError('SteamOS acceptance requires a Steam Deck on the stable branch')
    if digest(previous) == digest(package):
        raise ValueError('previous and candidate packages are identical')
    if args.output.exists():
        raise ValueError('use a fresh evidence directory')
    print('This test installs the PREVIOUS package, then upgrades to the CANDIDATE.')
    print('Use a disposable test desktop. Your distribution may require sudo for installation.')
    if input('Proceed with these two installations? [yes/no] ') != 'yes':
        raise ValueError('acceptance cancelled')
    args.output.mkdir(parents=True)
    family = config['family']
    install = {'arch': ['sudo', 'pacman', '-U', '--noconfirm'],
               'deb': ['sudo', 'apt-get', 'install', '-y', '--allow-downgrades'],
               'rpm': ['sudo', 'dnf', 'install', '-y', '--allowerasing']}[family]
    env = os.environ.copy()
    with tempfile.TemporaryDirectory(prefix='ssq-acceptance-') as tmp:
        env.update(XDG_CONFIG_HOME=tmp, SSQ_DEVICE_SCAN='manual')
        with (args.output / 'upgrade.log').open('w') as log:
            if family == 'rpm' and subprocess.run(['rpm', '-q', 'signalsquirrel'], stdout=subprocess.DEVNULL).returncode == 0:
                # Set up the previous-release state on an already-used test VM.
                subprocess.run(['sudo', 'dnf', 'remove', '-y', '--setopt=clean_requirements_on_remove=False',
                                'signalsquirrel'], check=True, stdout=log, stderr=subprocess.STDOUT)
            subprocess.run(install + [str(previous)], check=True, stdout=log, stderr=subprocess.STDOUT)
            before = installed_version(family)
            subprocess.run(['/usr/bin/signalsquirrel', '--version'], env=env, check=True, stdout=log, stderr=subprocess.STDOUT, timeout=30)
            subprocess.run(install + [str(package)], check=True, stdout=log, stderr=subprocess.STDOUT)
            after = installed_version(family)
            log.write(f'\nPrevious: {before}\nCandidate: {after}\n')
        if before == after or after != report['installed_version'] or digest('/usr/bin/signalsquirrel') != report['binary_sha256']:
            raise ValueError('upgrade did not install the exact candidate executable and version')
        with (args.output / 'installation.log').open('w') as log:
            subprocess.run(['/usr/bin/signalsquirrel', '--check-installation'], env=env, check=True,
                           stdout=log, stderr=subprocess.STDOUT, timeout=40)
        device_type = subprocess.check_output(['nmcli', '-g', 'GENERAL.TYPE', 'device', 'show', args.interface], text=True).strip()
        if device_type not in ('wifi', '802-11-wireless'):
            raise ValueError('selected interface is not Wi-Fi')
        wifi = subprocess.check_output(['nmcli', '-t', '-f', 'SSID,SIGNAL', 'device', 'wifi', 'list',
                                        'ifname', args.interface, '--rescan', 'yes'], text=True, timeout=60)
        (args.output / 'wifi.log').write_text(wifi)
        if not wifi.strip():
            raise ValueError('no APs found; use a test network with a visible access point')
    prompts = {
        'menu_launch': 'Launch SignalSquirrel from the application menu. Does its window open with the correct icon?',
        'file_association': 'Save a survey, close it and double-click its .ssq file. Does SignalSquirrel open that survey?',
        'visible_pages': 'Visit every page and the handbook. Are the windows usable and rendered correctly?',
        'languages': 'Switch Dutch/English and restart. Are application, menus and handbook in the chosen language?',
        'wifi_scan': 'In SignalSquirrel, choose the Wi-Fi interface and scan. Do fresh access points appear?',
        'unprivileged': 'Did the application and its Wi-Fi scan work as a normal user, without starting it as root?',
        'survey_roundtrip': 'Add a measurement, save, close and reopen. Are floor plan and measurement preserved?'
    }
    checks = {'upgrade': True}
    for key, question in prompts.items():
        checks[key] = input(question + ' [yes/no] ') == 'yes'
    if not all(checks.get(c) is True for c in DESKTOP_CHECKS):
        raise ValueError('desktop acceptance failed; no passing report written')
    commands = {'arch': ['pacman', '-Q'], 'deb': ['dpkg-query', '-W'], 'rpm': ['rpm', '-qa']}[family]
    (args.output / 'versions.log').write_text(subprocess.check_output(commands, text=True))
    evidence = dict(schema=1, desktop=args.desktop, target=target, package_sha256=digest(package),
                    binary_sha256=digest('/usr/bin/signalsquirrel'), installed_version=after,
                    previous_version=before, previous_package_sha256=digest(previous), checks=checks,
                    architecture=platform.machine(), os_release=system, operator=getpass.getuser(),
                    update_channel=channel, hardware=hardware,
                    timestamp=dt.datetime.now(dt.timezone.utc).isoformat())
    evidence['files'] = {p.name: digest(p) for p in args.output.iterdir() if p.is_file()}
    write_json(args.output / 'acceptance.json', evidence)
    print('Desktop acceptance recorded:', args.output)


if __name__ == '__main__':
    try:
        main()
    except (ValueError, KeyError, OSError, subprocess.SubprocessError) as exc:
        print('ACCEPTANCE FAILED:', exc, file=sys.stderr)
        sys.exit(1)
