#!/usr/bin/env python3
"""Prepare a private draft from the exact successful main-branch CI candidates."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import release

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--dist', type=Path, required=True)
p.add_argument('--run-id', required=True)
a = p.parse_args()
if not a.run_id.isdigit():
    raise SystemExit('Invalid workflow run ID')
reports = release.verify_ci(a.dist)
first = next(iter(reports.values()))
commit = release.capture('git', 'rev-parse', 'HEAD')
if first['commit'] != commit:
    raise SystemExit('Candidate source differs from the checked-out trusted commit')
tag = 'v' + first['version']
run = json.loads(subprocess.check_output(['gh', 'api',
                 f'repos/{{owner}}/{{repo}}/actions/runs/{a.run_id}']))
if (run['head_sha'] != commit or run['head_branch'] != 'main' or run['event'] != 'push'
        or run['conclusion'] != 'success' or run['path'] != '.github/workflows/packages.yml'):
    raise SystemExit('Not a successful trusted main-branch compatibility run')
latest = subprocess.check_output(['gh', 'api', 'repos/{owner}/{repo}/commits/main', '--jq', '.sha'],
                                 text=True).strip()
if latest != commit:
    raise SystemExit('Main advanced since this build; wait for its current candidates')
tagged = subprocess.run(['git', 'rev-parse', '--verify', tag + '^{commit}'],
                        capture_output=True, text=True)
if tagged.returncode == 0 and tagged.stdout.strip() != commit:
    raise SystemExit('Existing version tag points at another commit; review before replacing it')
# Query before creating or modifying anything. An existing public release is final.
existing = subprocess.run(['gh', 'release', 'view', tag, '--json', 'isDraft,targetCommitish'],
                          capture_output=True, text=True)
if existing.returncode == 0:
    data = json.loads(existing.stdout)
    if not data['isDraft']:
        raise SystemExit('Refusing to overwrite an already public release')
    # The target is a commit or a branch name; branches only exist as
    # origin/<name> in this detached checkout.
    name = data['targetCommitish']
    resolved = subprocess.run(['git', 'rev-parse', '--verify', name + '^{commit}'], capture_output=True, text=True)
    if resolved.returncode != 0:
        resolved = subprocess.run(['git', 'rev-parse', '--verify', 'origin/' + name + '^{commit}'],
                                  capture_output=True, text=True)
    if resolved.returncode != 0:
        raise SystemExit('Cannot resolve the target of the existing draft: ' + name)
    target = resolved.stdout.strip()
    if target != commit:
        raise SystemExit('Existing draft points at another candidate; review before replacing it')
else:
    # Distinguish a missing release from authentication/network failures.
    # --jq prints one tag per line; plain --paginate output is one JSON array
    # per page, which json.loads cannot read once there are several pages.
    tags = subprocess.check_output(['gh', 'api', '--paginate', 'repos/{owner}/{repo}/releases',
                                    '--jq', '.[].tag_name'], text=True).split()
    if tag in tags:
        raise SystemExit('Release lookup failed for an existing release')
# A draft may have a pending tag only. Create the actual immutable candidate
# reference explicitly so the accepted-release workflow can check it out.
if tagged.returncode != 0:
    subprocess.run(['gh', 'api', 'repos/{owner}/{repo}/git/refs', '--method', 'POST',
                    '-f', 'ref=refs/tags/' + tag, '-f', 'sha=' + commit], check=True)
if existing.returncode != 0:
    subprocess.run(['gh', 'release', 'create', tag, '--target', commit, '--draft',
                    '--title', 'SignalSquirrel ' + first['version'], '--notes',
                    'Candidate installers: automated checks passed. Awaiting final Steam Deck confirmation. '
                    'Do not publish without the accepted-release workflow.'], check=True)
output = a.dist / 'draft-assets'
output.mkdir()
manifest = dict(schema=1, tag=tag, version=first['version'], commit=commit,
                build_run_id=a.run_id, source_sha256=first['source_sha256'], candidates=reports,
                pending=['exact Steam Deck installer confirmation'])
release.write_json(output / 'candidate.json', manifest)
with zipfile.ZipFile(output / 'ci-evidence.zip', 'w', compression=zipfile.ZIP_DEFLATED) as z:
    for folder in [*(a.dist / target for target in reports), a.dist / 'quality']:
        for path in folder.iterdir():
            if path.is_file() and path.name != 'source.tar.gz' and path.name not in {r['package'] for r in reports.values()}:
                z.write(path, str(path.relative_to(a.dist)))
source = a.dist / next(iter(reports)) / 'source.tar.gz'
source_copy = output / f'signalsquirrel-{first["version"]}.tar.gz'
source_copy.write_bytes(source.read_bytes())
assets = [a.dist / target / report['package'] for target, report in reports.items()]
assets += list(output.iterdir())
(output / 'SHA256SUMS').write_text(''.join(f'{release.digest(path)}  {path.name}\n' for path in assets))
assets.append(output / 'SHA256SUMS')
subprocess.run(['gh', 'release', 'upload', tag, *(str(path) for path in assets), '--clobber'], check=True)
print('Draft ready:', tag, 'trusted build run:', a.run_id, 'commit:', commit)
print('STEAMOS_CANDIDATE ' + json.dumps(reports['steamos']))
