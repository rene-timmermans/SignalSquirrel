#!/usr/bin/env python3
"""Download the configured previous installer and verify it against the checksum pinned in
platforms.json (independent of GitHub) and against its GitHub asset digest."""
import argparse
import hashlib
import json
import re
from pathlib import Path
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[2]
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--target',required=True)
p.add_argument('--output',type=Path,required=True)
a=p.parse_args()
policy=json.loads((ROOT/'packaging/platforms.json').read_text())['acceptance']
asset_name=policy['previous_assets'][a.target]
pinned=policy.get('previous_sha256',{}).get(a.target,'')
if not re.fullmatch('[0-9a-f]{64}',pinned):
 raise SystemExit(f'No pinned SHA256 for the previous {a.target} installer in packaging/platforms.json')
repo='rene-timmermans/SignalSquirrel'
tag=policy['previous_release_tag']
a.output.mkdir(parents=True,exist_ok=True)
release=json.loads(subprocess.check_output(['gh','release','view',tag,'--repo',repo,'--json','assets'],text=True))
asset=next(x for x in release['assets'] if x['name']==asset_name)
expected=asset.get('digest','')
if not expected.startswith('sha256:'):
 raise SystemExit('Previous installer has no GitHub SHA256 digest')
subprocess.run(['gh','release','download',tag,'--repo',repo,'--pattern',asset_name,'--dir',str(a.output)],check=True)
path=a.output/asset_name
with path.open('rb') as f:
 actual=hashlib.file_digest(f,'sha256').hexdigest()
if actual!=pinned:
 raise SystemExit('Previous installer does not match the SHA256 pinned in packaging/platforms.json')
if actual!=expected.removeprefix('sha256:'):
 raise SystemExit('Previous installer checksum mismatch')
metadata=dict(schema=1,target=a.target,repository=repo,tag=tag,asset=asset_name,sha256=actual,
              github_asset_id=asset['id'])
(a.output/'previous-installer.json').write_text(json.dumps(metadata,indent=2)+'\n')
print('Verified previous installer:',asset_name,actual)
