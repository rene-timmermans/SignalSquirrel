#!/usr/bin/env python3
"""Bind automatic X11/upgrade observations to the exact installed candidate."""
import argparse
import hashlib
import json
from pathlib import Path

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--target',required=True)
p.add_argument('--root',type=Path,required=True)
p.add_argument('--work',type=Path,required=True)
a=p.parse_args()
checks=('mime_registration','desktop_entry_launch','survey_save','file_association_launch','survey_reopen','unprivileged')
phases={name:json.loads((a.root/name/'gui-result.json').read_text()) for name in ('clean','previous','upgrade')}
current=(a.work/'installed-binary.sha256').read_text().split()[0]
for name,data in phases.items():
 assert data['mode']=='container-x11' and data['uid']>0
 assert all(data['checks'].get(c) is True for c in checks),name
 if name!='previous': assert data['binary_sha256']==current,name
 assert data['windows'],name
previous=json.loads((a.work/'previous-installer.json').read_text())
with (a.work/previous['asset']).open('rb') as f:
 assert hashlib.file_digest(f,'sha256').hexdigest()==previous['sha256']
languages={}
for language in ('en_US','nl'):
 text=(a.root/f'language-{language}.log').read_text()
 assert 'Installation check passed:' in text
 languages[language]=True
# The candidate read every setting the previous version kept (container-package.sh seed_settings).
EXPECTED_SETTINGS='Settings: language=en_US interface=wlseed0 server=1 url=http://speedtest.lan:8080/ history=2'
settings_lines=(a.root/'settings.log').read_text().splitlines()
assert EXPECTED_SETTINGS in settings_lines, settings_lines[-5:]
with (a.work/'previous-version.txt').open('w') as f:
 f.write((a.root/'previous-version.txt').read_text())
report=dict(schema=1,target=a.target,mode='podman-x11-upgrade',status='passed',
            previous_installer=previous,previous_version=(a.root/'previous-version.txt').read_text().strip(),
            installed_version=(a.work/'installed-version.txt').read_text().strip(),binary_sha256=current,
            phases=phases,languages=languages,settings_survive_upgrade=True,
            coverage_limits=['Virtual X11, desktop entry and MIME integration; no full desktop-shell menu test.',
                             'No physical Wi-Fi adapter tested inside these containers.'])
assert report['previous_version']!=report['installed_version']
(a.work/'gui-acceptance.json').write_text(json.dumps(report,indent=2)+'\n')
print('Automatic GUI and upgrade acceptance passed:',a.target)
