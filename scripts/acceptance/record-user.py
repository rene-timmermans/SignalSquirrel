#!/usr/bin/env python3
"""Record an explicit user confirmation; SteamOS verifies the installed candidate."""
import argparse
import datetime as dt
import hashlib
import json
from pathlib import Path
import platform
import subprocess

ROOT=Path(__file__).resolve().parents[2]
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--desktop',choices=('arch','steamos'),required=True)
p.add_argument('--for-release',required=True)
p.add_argument('--statement',required=True,help='Actual test-result statement from the user; never general permission')
# Published with the release: a role, not the login name of the tester.
p.add_argument('--operator',default='maintainer')
p.add_argument('--candidate-report',type=Path)
p.add_argument('--candidate-package',type=Path)
p.add_argument('--check',action='append',default=[],choices=('menu_launch','wifi_scan','survey_roundtrip'))
p.add_argument('--output',type=Path,required=True)
a=p.parse_args()
if a.output.exists(): raise SystemExit('Use a new confirmation directory')
if not a.statement.strip(): raise SystemExit('A real user statement is required')
receipt=dict(schema=2,desktop=a.desktop,for_release=a.for_release,confirmed=True,
             statement=a.statement,operator=a.operator,timestamp=dt.datetime.now(dt.timezone.utc).isoformat())
if a.desktop=='arch':
 receipt.update(mode='user-functional-baseline',exact_installer_tested=False,
                scope='Existing Arch functional test confirmed by the user; exact installer is covered by native CI.')
else:
 if not a.candidate_report or not a.candidate_package:
  raise SystemExit('SteamOS requires the exact CI candidate metadata and installer file')
 report=json.loads(a.candidate_report.read_text())
 if report['target']!='steamos' or report['version']!=a.for_release:
  raise SystemExit('Wrong candidate platform or release')
 with a.candidate_package.open('rb') as f:
  package=hashlib.file_digest(f,'sha256').hexdigest()
 if package!=report['package_sha256']:
  raise SystemExit('Installer file checksum differs from the tested CI candidate')
 installed=subprocess.check_output(['pacman','-Q','signalsquirrel'],text=True).strip()
 with Path('/usr/bin/signalsquirrel').open('rb') as f:
  binary=hashlib.file_digest(f,'sha256').hexdigest()
 if installed!=report['installed_version'] or binary!=report['binary_sha256']:
  raise SystemExit('The exact candidate executable/version is not installed')
 if set(a.check)!={'menu_launch','wifi_scan','survey_roundtrip'}:
  raise SystemExit('Explicit confirmation of startup, real Wi-Fi scan and survey save/reopen is required')
 system={k:v.strip('"') for k,v in (line.split('=',1) for line in Path('/etc/os-release').read_text().splitlines() if '=' in line and not line.startswith('#'))}
 hardware=Path('/sys/devices/virtual/dmi/id/product_name').read_text().strip()
 if system.get('ID')!='steamos' or hardware not in ('Jupiter','Galileo'):
  raise SystemExit('This receipt must be recorded on the tested Steam Deck')
 receipt.update(mode='user-exact-installer',exact_installer_tested=True,
                package_sha256=package,binary_sha256=binary,installed_version=installed,
                architecture=platform.machine(),hardware=hardware,os_release=system,
                checks={name:True for name in a.check})
a.output.mkdir(parents=True)
(a.output/'acceptance.json').write_text(json.dumps(receipt,indent=2)+'\n')
print('Recorded user test confirmation:',a.output/'acceptance.json')
