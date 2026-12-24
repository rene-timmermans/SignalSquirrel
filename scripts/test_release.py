#!/usr/bin/env python3
"""Regression tests for the publication gate (no containers or network needed)."""
import argparse
from pathlib import Path
import hashlib
import json
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
import zipfile

import release


class ReleaseGateTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.dist = self.root / 'dist'
        self.evidence = self.root / 'evidence'
        self.matrix = release.read_json(release.MATRIX)
        # Pin the fake previous installers written below, in a private copy of the matrix.
        fake_previous = hashlib.sha256(b'actual previous installer').hexdigest()
        self.matrix['acceptance']['previous_sha256'] = {
            target: fake_previous for target in self.matrix['acceptance']['automated_gui_targets']}
        self.addCleanup(setattr, release, 'MATRIX', release.MATRIX)
        release.MATRIX = self.root / 'platforms.json'
        release.write_json(release.MATRIX, self.matrix)
        xml = '<testsuite>' + ''.join(f'<testcase name="{name}"/>' for name in release.REQUIRED_TESTS) + '</testsuite>'
        for target in self.matrix['targets']:
            folder = self.dist / target
            folder.mkdir(parents=True)
            candidate = f'signalsquirrel-{target}-0.4.0.pkg'
            files = {'source.tar.gz': 'same source snapshot', candidate: f'candidate for {target}',
                     'prepare.log': 'baseline', 'build.log': 'build passed', 'smoke.log': 'install passed',
                     'tests.xml': xml, 'tests.log': 'tests passed', 'build-versions.txt': 'Qt',
                     'runtime-versions.txt': 'Qt', 'ldd.txt': 'resolved', 'startup.log': 'running',
                     'installed-version.txt': 'signalsquirrel 0.4.0-2', 'installed-binary.sha256': 'binaryhash'}
            for name, content in files.items():
                (folder / name).write_text(content)
            report = dict(schema=1, target=target, status='passed', dirty=False, version='0.4.0',
                          commit='a' * 40, matrix_sha256=release.digest(release.MATRIX),
                          source_sha256=release.digest(folder / 'source.tar.gz'), package=candidate,
                          package_sha256=release.digest(folder / candidate),
                          installed_version='signalsquirrel 0.4.0-2', binary_sha256='binaryhash',
                          files={name: release.digest(folder / name) for name in files})
            release.write_json(folder / 'report.json', report)
        quality_folder = self.dist / 'quality'
        quality_folder.mkdir()
        for name in release.REQUIRED_QUALITY:
            (quality_folder / (name + '.log')).write_text('passed')
        for kind in ('gcc', 'asan'):
            (quality_folder / f'{kind}-tests.xml').write_text(xml)
            (quality_folder / f'{kind}-tests.log').write_text('all tests passed')
        quality = dict(schema=1, version=report['version'], commit=report['commit'],
                       source_sha256=report['source_sha256'], dirty=False, status='passed',
                       steps={name: 'passed' for name in release.REQUIRED_QUALITY},
                       files={p.name: release.digest(p) for p in quality_folder.iterdir()})
        release.write_json(quality_folder / 'quality.json', quality)
        windows = self.dist / 'windows'
        windows.mkdir()
        self.windows_packages = release.windows_packages('0.4.0')
        for name in self.windows_packages:
            (windows / name).write_text('windows ' + name)
        (windows / 'tests.xml').write_text('<testsuite>' + ''.join(
            f'<testcase name="{name}"/>' for name in release.WINDOWS_TESTS) + '</testsuite>')
        for name in ('tests.log', 'build-versions.txt', 'setup.log'):
            (windows / name).write_text('windows evidence')
        files = {p.name: release.digest(p) for p in windows.iterdir()}
        release.write_json(windows / 'report.json', dict(
            schema=1, target='windows', status='passed', version='0.4.0', commit='a' * 40, dirty=False,
            packages={name: files[name] for name in self.windows_packages}, files=files))
        for target in self.matrix['acceptance']['automated_gui_targets']:
            folder = self.dist / target
            asset = self.matrix['acceptance']['previous_assets'][target]
            previous = dict(tag=self.matrix['acceptance']['previous_release_tag'], asset=asset, sha256='')
            (folder / asset).write_text('actual previous installer')
            previous['sha256'] = release.digest(folder / asset)
            release.write_json(folder / 'previous-installer.json', previous)
            (folder / 'previous-version.txt').write_text('signalsquirrel 0.3.1-1')
            (folder / 'gui-evidence.tar.gz').write_text('GUI evidence')
            gui = dict(schema=1, status='passed', target=target, mode='podman-x11-upgrade',
                       binary_sha256='binaryhash', installed_version='signalsquirrel 0.4.0-2',
                       previous_version='signalsquirrel 0.3.1-1', previous_installer=previous,
                       phases={phase: dict(mode='container-x11', uid=12345, binary_sha256='binaryhash',
                                           checks={key: True for key in release.GUI_CHECKS})
                               for phase in ('clean', 'previous', 'upgrade')},
                       languages={'en_US': True, 'nl': True}, settings_survive_upgrade=True)
            release.write_json(folder / 'gui-acceptance.json', gui)
            report = release.read_json(folder / 'report.json')
            for name in (asset, 'previous-installer.json', 'previous-version.txt',
                         'gui-evidence.tar.gz', 'gui-acceptance.json'):
                report['files'][name] = release.digest(folder / name)
            release.write_json(folder / 'report.json', report)
        for desktop in ('arch', 'steamos'):
            folder = self.evidence / desktop
            folder.mkdir(parents=True)
            config = self.matrix['targets'][desktop]
            acceptance = dict(schema=2, desktop=desktop, confirmed=True, for_release='0.4.0',
                              statement='User reports successful test', operator='tester', timestamp='now',
                              mode='user-functional-baseline' if desktop == 'arch' else 'user-exact-installer',
                              exact_installer_tested=desktop == 'steamos',
                              package_sha256=release.digest(self.dist / desktop / f'signalsquirrel-{desktop}-0.4.0.pkg'),
                              installed_version='signalsquirrel 0.4.0-2', binary_sha256='binaryhash',
                              architecture='x86_64', hardware='Jupiter',
                              os_release={'ID': config['os_id'], 'VERSION_ID': config.get('min_version', 'rolling')},
                              checks={key: True for key in release.USER_STEAMOS_CHECKS})
            release.write_json(folder / 'acceptance.json', acceptance)

    def verify(self):
        return release.verify(self.dist, self.evidence)

    def edit_report(self, target, key, value):
        path = self.dist / target / 'report.json'
        data = release.read_json(path)
        data[key] = value
        release.write_json(path, data)

    def edit_acceptance(self, desktop, key, value):
        path = self.evidence / desktop / 'acceptance.json'
        data = release.read_json(path)
        data[key] = value
        release.write_json(path, data)

    def test_complete_release_passes(self):
        self.assertEqual(len(self.verify()), 6)

    def test_windows_build_is_part_of_the_gate(self):
        path = self.dist / 'windows/report.json'
        good = release.read_json(path)
        for key, value, message in (('dirty', True, 'clean tree'), ('commit', 'b' * 40, 'another version or commit'),
                                    ('version', '0.3.0', 'another version or commit'), ('status', 'failed', 'passing'),
                                    ('packages', {}, 'release files')):
            release.write_json(path, {**good, key: value})
            with self.assertRaisesRegex(ValueError, message):
                release.verify_ci(self.dist)
        release.write_json(path, good)
        setup = self.dist / 'windows' / self.windows_packages[0]
        original = setup.read_text()
        setup.write_text('replaced after the tests')
        with self.assertRaisesRegex(ValueError, 'checksum'):
            release.verify_ci(self.dist)
        setup.write_text(original)
        release.verify_ci(self.dist)
        path.unlink()
        with self.assertRaises(OSError):
            release.verify_ci(self.dist)

    def test_windows_report_binds_the_files(self):
        import shutil
        from unittest.mock import patch
        version = re.search(r'VERSION ([0-9.]+)', (release.ROOT / 'CMakeLists.txt').read_text().split('project(signalsquirrel')[1])[1]
        shutil.rmtree(self.dist / 'windows')
        folder = self.dist / 'windows'
        folder.mkdir()
        for name in (*release.windows_packages(version), 'tests.log', 'build-versions.txt', 'setup.log'):
            (folder / name).write_text(name)
        (folder / 'tests.xml').write_text('<testsuite>' + ''.join(
            f'<testcase name="{name}"/>' for name in release.WINDOWS_TESTS) + '</testsuite>')
        with patch.object(release, 'capture', side_effect=['a' * 40, '']):
            release.windows_report(argparse.Namespace(dist=str(self.dist)))
        release.verify_windows(self.dist, version, 'a' * 40)

    def test_attested_files_are_the_release_files(self):
        import contextlib
        import io
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            release.subjects(argparse.Namespace(dist=str(self.dist)))
        names = [line.split('  ')[1] for line in out.getvalue().splitlines()]
        self.assertEqual(len(names), 9)  # six packages, two Windows files, the source
        self.assertTrue(set(self.windows_packages) < set(names))
        # The previous release in the evidence is not ours to attest again.
        self.assertNotIn(self.matrix['acceptance']['previous_assets']['debian'], names)

    def test_uncommitted_source_is_blocked(self):
        self.edit_report('arch', 'dirty', True)
        with self.assertRaisesRegex(ValueError, 'clean tree'):
            self.verify()

    def test_missing_platform_is_blocked(self):
        (self.dist / 'manjaro/report.json').unlink()
        with self.assertRaises(OSError):
            self.verify()

    def test_missing_static_analysis_report_is_blocked(self):
        (self.dist / 'quality/quality.json').unlink()
        with self.assertRaises(OSError):
            self.verify()

    def test_skipped_clazy_is_blocked(self):
        path = self.dist / 'quality/quality.json'
        data = release.read_json(path)
        data['steps']['clazy'] = 'skipped'
        release.write_json(path, data)
        with self.assertRaisesRegex(ValueError, 'static analysis'):
            self.verify()

    def test_static_analysis_from_old_commit_is_blocked(self):
        path = self.dist / 'quality/quality.json'
        data = release.read_json(path)
        data['commit'] = 'b' * 40
        release.write_json(path, data)
        with self.assertRaisesRegex(ValueError, 'different source'):
            self.verify()

    def test_failed_installation_is_blocked(self):
        self.edit_report('steamos', 'status', 'failed')
        with self.assertRaisesRegex(ValueError, 'passing'):
            self.verify()

    def test_replaced_binary_package_is_blocked(self):
        (self.dist / 'arch/signalsquirrel-arch-0.4.0.pkg').write_text('Qt 6.12 candidate swapped after testing')
        with self.assertRaisesRegex(ValueError, 'checksum'):
            self.verify()

    def test_pacman_packages_name_their_distribution(self):
        built = 'signalsquirrel-1.4.0-1-x86_64.pkg.tar.zst'
        for target in ('arch', 'manjaro', 'steamos'):
            self.assertEqual(release.platform_filename(built, target), f'signalsquirrel-{target}-1.4.0-1-x86_64.pkg.tar.zst')
        for name in ('signalsquirrel-1.4.0-1.fc45.x86_64.rpm', 'signalsquirrel_1.4.0-1.debian13_amd64.deb'):
            self.assertEqual(release.platform_filename(name, 'fedora'), name)

    def test_package_without_its_distribution_is_blocked(self):
        folder = self.dist / 'arch'
        report = release.read_json(folder / 'report.json')
        old = report['package']
        new = 'signalsquirrel-0.4.0.pkg'
        (folder / old).rename(folder / new)
        report['files'][new] = report['files'].pop(old)
        report['package'] = new
        release.write_json(folder / 'report.json', report)
        with self.assertRaisesRegex(ValueError, 'identify its distribution'):
            self.verify()

    def test_mixed_source_commits_are_blocked(self):
        self.edit_report('fedora', 'commit', 'b' * 40)
        with self.assertRaisesRegex(ValueError, 'same source'):
            self.verify()

    def test_old_desktop_acceptance_is_blocked(self):
        self.edit_acceptance('steamos', 'package_sha256', 'old build')
        with self.assertRaisesRegex(ValueError, 'different package'):
            self.verify()

    def test_wrong_installed_executable_is_blocked(self):
        self.edit_acceptance('steamos', 'binary_sha256', 'old executable')
        with self.assertRaisesRegex(ValueError, 'executable'):
            self.verify()

    def edit_gui(self, target, key, value):
        folder = self.dist / target
        path = folder / 'gui-acceptance.json'
        data = release.read_json(path)
        data[key] = value
        release.write_json(path, data)
        report = release.read_json(folder / 'report.json')
        report['files'][path.name] = release.digest(path)
        release.write_json(folder / 'report.json', report)

    def test_steam_deck_confirmation_is_optional(self):
        shutil.rmtree(self.evidence / 'steamos')
        self.verify()
        output = self.root / 'without-deck'
        release.prepare(argparse.Namespace(dist=str(self.dist), evidence=str(self.evidence), output=str(output)))
        with zipfile.ZipFile(output / 'release-evidence.zip') as archive:
            desktop = [name for name in archive.namelist() if name.startswith('desktop/')]
        self.assertEqual(desktop, ['desktop/arch/acceptance.json'])

    def test_empty_steam_deck_receipt_is_blocked(self):
        (self.evidence / 'steamos/acceptance.json').unlink()
        with self.assertRaises(OSError):
            self.verify()

    def test_release_without_receipts_passes(self):
        # The maintainer approves a release before the push to main.
        shutil.rmtree(self.evidence)
        self.verify()
        output = self.root / 'without-receipts'
        release.prepare(argparse.Namespace(dist=str(self.dist), evidence=str(self.evidence), output=str(output)))
        with zipfile.ZipFile(output / 'release-evidence.zip') as archive:
            self.assertFalse([name for name in archive.namelist() if name.startswith('desktop/')])

    def test_empty_arch_receipt_is_blocked(self):
        (self.evidence / 'arch/acceptance.json').unlink()
        with self.assertRaises(OSError):
            self.verify()

    def test_arch_receipt_of_another_release_is_blocked(self):
        self.edit_acceptance('arch', 'for_release', '0.3.0')
        with self.assertRaisesRegex(ValueError, 'another release'):
            self.verify()

    def test_arch_confirmation_cannot_claim_exact_installer(self):
        self.edit_acceptance('arch', 'exact_installer_tested', True)
        with self.assertRaisesRegex(ValueError, 'actual functional scope'):
            self.verify()

    def test_missing_wifi_check_is_blocked(self):
        self.edit_acceptance('steamos', 'checks', {'menu_launch': True, 'survey_roundtrip': True})
        with self.assertRaisesRegex(ValueError, 'incomplete'):
            self.verify()

    def test_wrong_distro_is_blocked(self):
        self.edit_acceptance('steamos', 'os_release', {'ID': 'arch'})
        with self.assertRaisesRegex(ValueError, 'operating system'):
            self.verify()

    def test_wrong_steamos_branch_is_blocked(self):
        self.edit_acceptance('steamos', 'os_release', {'ID': 'steamos', 'VERSION_ID': '3.10.1'})
        with self.assertRaisesRegex(ValueError, 'unsupported OS'):
            self.verify()

    def test_older_than_steamos_baseline_is_blocked(self):
        self.edit_acceptance('steamos', 'os_release', {'ID': 'steamos', 'VERSION_ID': '3.9.4'})
        with self.assertRaisesRegex(ValueError, 'older than'):
            self.verify()

    def test_upgrade_must_change_package_version(self):
        self.edit_gui('debian', 'previous_version', 'signalsquirrel 0.4.0-2')
        with self.assertRaisesRegex(ValueError, 'upgrade'):
            self.verify()

    def test_previous_installer_must_be_the_configured_asset(self):
        folder = self.dist / 'debian'
        (folder / 'other.deb').write_text('another installer')
        other = dict(tag=self.matrix['acceptance']['previous_release_tag'], asset='other.deb', sha256=release.digest(folder / 'other.deb'))
        release.write_json(folder / 'previous-installer.json', other)
        report = release.read_json(folder / 'report.json')
        for name in ('other.deb', 'previous-installer.json'):
            report['files'][name] = release.digest(folder / name)
        release.write_json(folder / 'report.json', report)
        self.edit_gui('debian', 'previous_installer', other)
        with self.assertRaisesRegex(ValueError, 'wrong previous installer asset'):
            self.verify()

    def test_previous_installer_must_match_pinned_checksum(self):
        # GitHub serves a different file under the configured name: its own digest
        # agrees, the checksum pinned in the repository does not.
        folder = self.dist / 'debian'
        asset = self.matrix['acceptance']['previous_assets']['debian']
        (folder / asset).write_text('replaced previous installer')
        previous = dict(tag=self.matrix['acceptance']['previous_release_tag'], asset=asset,
                        sha256=release.digest(folder / asset))
        release.write_json(folder / 'previous-installer.json', previous)
        report = release.read_json(folder / 'report.json')
        for name in (asset, 'previous-installer.json'):
            report['files'][name] = release.digest(folder / name)
        release.write_json(folder / 'report.json', report)
        self.edit_gui('debian', 'previous_installer', previous)
        with self.assertRaisesRegex(ValueError, 'does not match the pinned checksum'):
            self.verify()

    def test_missing_gui_evidence_is_blocked(self):
        (self.dist / 'ubuntu/gui-evidence.tar.gz').unlink()
        with self.assertRaises(OSError):
            self.verify()

    def test_missing_language_probe_is_blocked(self):
        self.edit_gui('fedora', 'languages', {'en_US': True})
        with self.assertRaisesRegex(ValueError, 'language probe'):
            self.verify()

    def test_soak_summary_judges_memory_growth(self):
        # Soak test: flat memory after the first hour passes, steady growth fails.
        script = release.ROOT / 'scripts/soak/summarize.py'
        binary = self.dist / 'signalsquirrel-asan'
        binary.write_bytes(b'binary')
        for name, growth_kb_per_min, expect in (('flat', 0, True), ('leak', 64, False)):
            out = self.dist / name
            out.mkdir()
            lines = ['elapsed_s,rss_kb,hwm_kb,threads,fds']
            for minute in range(0, 8 * 60 + 1):
                rss = 200000 + min(minute, 60) * 1000 + max(0, minute - 60) * growth_kb_per_min
                lines.append(f'{minute * 60},{rss},{rss},12,40')
            (out / 'memory.csv').write_text('\n'.join(lines) + '\n')
            (out / 'end.txt').write_text('completed 143\n')
            subprocess.run([sys.executable, str(script), str(out), '--hours', '8', '--binary', str(binary)],
                           check=True, stdout=subprocess.DEVNULL)
            result = json.loads((out / 'result.json').read_text())
            self.assertEqual(result['passed'], expect, result)
            self.assertEqual(result['checks']['memory_flat_after_first_hour'], expect)
        (self.dist / 'flat' / 'asan.123').write_text('==123==ERROR: AddressSanitizer: heap-use-after-free\n')
        subprocess.run([sys.executable, str(script), str(self.dist / 'flat'), '--hours', '8', '--binary', str(binary)],
                       check=True, stdout=subprocess.DEVNULL)
        result = json.loads((self.dist / 'flat' / 'result.json').read_text())
        self.assertFalse(result['passed'])
        self.assertEqual(result['asan_errors'], 1)

    def test_metainfo_screenshots_exist(self):
        # The software centres load them from main; scripts/screenshots.sh makes them.
        import struct
        import xml.etree.ElementTree as ET
        root = ET.parse(release.ROOT / 'com.infodatek.signalsquirrel.metainfo.xml').getroot()
        images = root.findall('./screenshots/screenshot/image')
        self.assertGreaterEqual(len(images), 3)
        prefix = 'https://raw.githubusercontent.com/rene-timmermans/SignalSquirrel/main/'
        for image in images:
            self.assertTrue(image.text.startswith(prefix), image.text)
            data = (release.ROOT / image.text[len(prefix):]).read_bytes()
            self.assertEqual(data[:8], b'\x89PNG\r\n\x1a\n')
            self.assertEqual(struct.unpack('>II', data[16:24]), (int(image.get('width')), int(image.get('height'))))

    def test_settings_must_survive_the_upgrade(self):
        # 1.x keeps language, interface, speed test server and history across updates.
        self.edit_gui('ubuntu', 'settings_survive_upgrade', False)
        with self.assertRaisesRegex(ValueError, 'settings were not checked'):
            self.verify()
        script = (release.ROOT / 'scripts/container-package.sh').read_text()
        summary = (release.ROOT / 'scripts/acceptance/summarize.py').read_text()
        self.assertIn('seed_settings', script)
        self.assertIn('SSQ_CHECK_SETTINGS=1', script)
        self.assertIn('history=2', summary)

    def test_gui_must_run_unprivileged(self):
        data = release.read_json(self.dist / 'debian/gui-acceptance.json')['phases']
        data['upgrade']['uid'] = 0
        self.edit_gui('debian', 'phases', data)
        with self.assertRaisesRegex(ValueError, 'normal user'):
            self.verify()

    def test_partial_gui_observations_are_blocked(self):
        data = release.read_json(self.dist / 'ubuntu/gui-acceptance.json')['phases']
        data['upgrade']['checks']['survey_reopen'] = False
        self.edit_gui('ubuntu', 'phases', data)
        with self.assertRaisesRegex(ValueError, 'incomplete automated GUI'):
            self.verify()

    def test_ci_verification_does_not_require_user_receipts(self):
        import shutil
        shutil.rmtree(self.evidence)
        self.assertEqual(len(release.verify_ci(self.dist)), 6)

    def test_no_tests_and_skipped_tests_are_blocked(self):
        path = self.root / 'tests.xml'
        for content in ('<testsuite/>', '<testsuite>' + ''.join(
                f'<testcase name="{name}"><skipped/></testcase>' for name in release.REQUIRED_TESTS) + '</testsuite>'):
            path.write_text(content)
            with self.assertRaises(ValueError):
                release.check_tests(path)

    def test_failed_command_cannot_be_reported_as_success(self):
        with self.assertRaises(RuntimeError):
            release.run(['bash', '-euo', 'pipefail', '-c', 'false | tail -n 40'], self.root / 'failure.log')

    def test_only_optional_lan_probe_may_be_skipped(self):
        path = self.root / 'qt.log'
        path.write_text('SKIP   : DeviceDiscoveryTest::liveScan() explicit opt-in needed\n')
        release.check_test_log(path)
        path.write_text('SKIP   : LanguageTest::frameworksStrings() missing catalogs\n')
        with self.assertRaisesRegex(ValueError, 'required QtTest'):
            release.check_test_log(path)

    def run_draft(self, *, public=False, tagged=None, stale=False):
        import json
        import runpy
        import subprocess
        from unittest.mock import patch
        run = dict(head_sha='a' * 40, head_branch='main', event='push',
                   conclusion='success', path='.github/workflows/packages.yml')
        responses = [json.dumps(run).encode(), ('b' if stale else 'a') * 40]
        commands = [subprocess.CompletedProcess([], 1 if tagged is None else 0,
                                                stdout=(tagged or ''), stderr=''),
                    subprocess.CompletedProcess([], 0, stdout=json.dumps({'isDraft': not public}), stderr='')]
        with patch('sys.argv', ['draft.py', '--dist', str(self.dist), '--run-id', '123']), \
                patch.object(release, 'capture', return_value='a' * 40), \
                patch('subprocess.check_output', side_effect=responses), \
                patch('subprocess.run', side_effect=commands) as calls:
            with self.assertRaises(SystemExit) as stopped:
                runpy.run_path(str(release.ROOT / 'scripts/acceptance/draft.py'), run_name='__main__')
            # No failed safety check may create, upload or publish anything.
            for call in calls.call_args_list:
                command = call.args[0]
                self.assertFalse(any(action in command for action in ('create', 'upload', 'edit')))
            return str(stopped.exception)

    def test_draft_never_overwrites_public_release(self):
        self.assertIn('already public', self.run_draft(public=True))

    def test_draft_never_reuses_wrong_version_tag(self):
        self.assertIn('another commit', self.run_draft(tagged='b' * 40))

    def test_draft_never_tags_stale_main_build(self):
        self.assertIn('Main advanced', self.run_draft(stale=True))

    def test_draft_creates_real_tag_without_publishing(self):
        import io
        import json
        import runpy
        import subprocess
        from unittest.mock import patch
        run = dict(head_sha='a' * 40, head_branch='main', event='push',
                   conclusion='success', path='.github/workflows/packages.yml')
        responses = [json.dumps(run).encode(), 'a' * 40, b'[]']
        def command_result(command, **kwargs):
            missing = command[:3] in (['git', 'rev-parse', '--verify'], ['gh', 'release', 'view'])
            return subprocess.CompletedProcess(command, 1 if missing else 0, stdout='', stderr='')
        with patch('sys.argv', ['draft.py', '--dist', str(self.dist), '--run-id', '123']), \
                patch.object(release, 'capture', return_value='a' * 40), \
                patch('subprocess.check_output', side_effect=responses), \
                patch('subprocess.run', side_effect=command_result) as calls, \
                patch('sys.stdout', new=io.StringIO()):
            runpy.run_path(str(release.ROOT / 'scripts/acceptance/draft.py'), run_name='__main__')
        commands = [call.args[0] for call in calls.call_args_list]
        tag_creation = next(command for command in commands if 'repos/{owner}/{repo}/git/refs' in command)
        self.assertIn('ref=refs/tags/v0.4.0', tag_creation)
        self.assertIn('sha=' + 'a' * 40, tag_creation)
        creation = next(command for command in commands if command[:3] == ['gh', 'release', 'create'])
        self.assertIn('--draft', creation)
        # The draft says what changed, not that it is a candidate.
        notes = creation[creation.index('--notes') + 1]
        self.assertEqual(notes, release.release_notes('0.4.0'))
        self.assertNotIn('Candidate', notes)
        self.assertFalse(any('--draft=false' in command for command in commands))
        self.assertTrue((self.dist / 'draft-assets/candidate.json').exists())

    def test_steam_confirmation_requires_actual_installer_checksum(self):
        import runpy
        from unittest.mock import patch
        package = self.dist / 'steamos/signalsquirrel-steamos-0.4.0.pkg'
        package.write_text('different installer with an unrelated executable')
        output = self.root / 'user-receipt'
        args = ['record-user.py', '--desktop', 'steamos', '--for-release', '0.4.0',
                '--candidate-report', str(self.dist / 'steamos/report.json'),
                '--candidate-package', str(package), '--statement', 'Actual user statement',
                '--output', str(output)]
        with patch('sys.argv', args), patch('subprocess.check_output') as commands:
            with self.assertRaisesRegex(SystemExit, 'Installer file checksum differs'):
                runpy.run_path(str(release.ROOT / 'scripts/acceptance/record-user.py'), run_name='__main__')
            commands.assert_not_called()
        self.assertFalse(output.exists())

    def test_release_bundle_contains_only_verified_candidates(self):
        output = self.root / 'ready'
        # Something the tester left next to the receipts stays private.
        (self.evidence / 'arch/notes.txt').write_text('private')
        (self.evidence / 'photo.jpg').write_text('private')
        release.prepare(argparse.Namespace(dist=str(self.dist), evidence=str(self.evidence), output=str(output)))
        self.assertEqual(len(list(output.glob('*.pkg'))), 6)
        sums = (output / 'SHA256SUMS').read_text()
        for name in self.windows_packages:
            self.assertTrue((output / name).exists())
            self.assertIn(name, sums)
        with zipfile.ZipFile(output / 'release-evidence.zip') as archive:
            desktop = sorted(name for name in archive.namelist() if name.startswith('desktop/'))
            self.assertIn('build/windows/tests.xml', archive.namelist())
        self.assertEqual(desktop, ['desktop/arch/acceptance.json', 'desktop/steamos/acceptance.json'])


class WorkflowConfigurationTest(unittest.TestCase):
    """Review findings C1-C4: the CI and release workflows keep their safeguards."""

    WORKFLOWS = release.ROOT / '.github' / 'workflows'

    def workflow(self, name):
        return (self.WORKFLOWS / name).read_text()

    def test_push_run_on_main_is_never_cancelled_by_a_pull_request(self):
        # C1: a fork PR from a branch called main must not share the push run's group.
        text = self.workflow('packages.yml')
        group = re.search(r'^concurrency:\n(?:\s+#.*\n)*\s+group:\s*(.+)$', text, re.MULTILINE)
        self.assertIsNotNone(group, 'packages.yml has no concurrency group')
        self.assertIn('github.event_name', group.group(1))

    def test_every_action_is_pinned_to_a_commit(self):
        # C2: a moved tag of a third party action must not change what runs.
        uses = []
        for path in sorted(self.WORKFLOWS.glob('*.yml')):
            uses += [(path.name, m.group(1)) for m in re.finditer(r'uses:\s*(\S+)', path.read_text())]
        self.assertTrue(uses)
        for name, ref in uses:
            if ref.startswith('./'):
                continue
            self.assertRegex(ref, r'@[0-9a-f]{40}$', f'{name}: {ref} is not pinned to a commit')

    def test_everything_a_build_downloads_is_pinned(self):
        for target, config in release.read_json(release.ROOT / 'packaging/platforms.json')['targets'].items():
            self.assertRegex(config['image'], r'^docker\.io/[^@:]+@sha256:[0-9a-f]{64}$', target)
            self.assertTrue(config['image_tag'], target)
        for path in [*self.WORKFLOWS.glob('*.yml'), *(release.ROOT / 'scripts').rglob('*.sh')]:
            self.assertNotRegex(path.read_text(), r'docker\.io/\S+:(latest|\d)', f'{path}: image by tag')
        windows = self.workflow('windows.yml')
        self.assertNotIn('choco', windows)
        self.assertRegex(windows, r'INNO_SHA256: [0-9a-f]{64}\n')
        script = (release.ROOT / 'scripts/windows-package.sh').read_text()
        self.assertRegex(script, r'hwdata/[0-9a-f]{40}/oui\.txt')
        self.assertIn('sha256sum --check', script)

    def test_windows_goes_through_the_release_gate(self):
        windows = self.workflow('windows.yml')
        self.assertIn('workflow_call:', windows)
        self.assertNotIn('contents: write', windows)
        self.assertNotIn('gh release', windows)
        self.assertIn('uses: ./.github/workflows/windows.yml', self.workflow('packages.yml'))
        for name in ('packages.yml', 'draft.yml', 'publish.yml'):
            self.assertIn('ubuntu fedora windows quality; do', self.workflow(name))

    def test_candidates_of_main_are_attested(self):
        job = self.workflow('packages.yml').split('\n  attest:\n')[1]
        self.assertIn("if: github.event_name == 'push' && github.ref == 'refs/heads/main'", job)
        self.assertIn('needs: [package, windows, source-quality]', job)
        self.assertIn('scripts/release.py subjects', job)
        self.assertIn('actions/attest-build-provenance@', job)

    def test_installer_leaves_other_files_alone(self):
        text = (release.ROOT / 'packaging/windows/signalsquirrel.iss').read_text()
        section = text.split('[InstallDelete]')[1].split('[Files]')[0]
        names = re.findall(r'^Type: \w+; Name: "\{app\}\\([^"]*)"', section, re.MULTILINE)
        self.assertNotIn('*', names)
        # Every folder deploy.py fills is replaced on an update.
        deploy = (release.ROOT / 'packaging/windows/deploy.py').read_text()
        plugins = re.findall(r'^    "([a-z0-9]+)/', deploy, re.MULTILINE)
        self.assertGreater(len(plugins), 8)
        self.assertEqual(set(plugins) - set(names), set())
        code = text.split('[Code]')[1]
        self.assertRegex(code, r"function PrepareToInstall[\s\S]*?IsForeignFolder\(ExpandConstant\('\{app\}'\)\)")
        self.assertIn('Check: SurveyTypeIsFree', text)
        self.assertNotRegex(text, r'Subkey: "Software\\Classes\\\.ssq";.*uninsdeletevalue')
        script = (release.ROOT / 'scripts/windows-package.sh').read_text()
        self.assertIn('the installer accepted a folder with other files', script)
        self.assertIn('the update removed a file of the user', script)

    def test_build_helpers_stay_in_their_own_place(self):
        read = lambda name: (release.ROOT / name).read_text()
        # RPM test results do not go to fixed names in /tmp.
        self.assertNotIn('/tmp/', read('packaging/fedora/signalsquirrel.spec'))
        # The checksum really is in the PKGBUILD that is built.
        self.assertIn('grep -qx "sha256sums=(\'$sum\')" /build/PKGBUILD', read('scripts/container-package.sh'))
        # A published receipt does not name the login of the tester.
        self.assertNotIn('getuser', read('scripts/acceptance/record-user.py'))
        # The integration tests reconfigure the network: only inside their VM.
        self.assertIn('ssq_itest_guest=1', read('itests/run.sh'))
        result = subprocess.run(['bash', str(release.ROOT / 'itests/guest.sh'), '/nonexistent', '/nonexistent'],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 2)
        self.assertIn('inside the test VM', result.stderr)

    def test_every_shell_script_is_syntax_checked(self):
        # C3: `bash -n a b` only checks a; the workflow checks each script on its own.
        text = self.workflow('packages.yml')
        self.assertNotRegex(text, r'bash -n (?!"\$f")\S+ \S+', 'bash -n with several files checks only the first')
        self.assertIn('for f in scripts/*.sh scripts/acceptance/*.sh; do bash -n "$f"; done', text)
        for script in sorted(release.ROOT.glob('scripts/**/*.sh')):
            result = subprocess.run(['bash', '-n', str(script)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, f'{script}: {result.stderr}')

    def test_release_notes_come_from_docs_releases(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        notes = Path(folder.name)
        (notes / '1.2.3.md').write_text('Nieuw.\n\n### English\n\nNew.\n', encoding='utf-8')
        (notes / '1.2.2.md').write_text('Alleen Nederlands.\n', encoding='utf-8')
        self.assertEqual(release.release_notes('1.2.3', notes), 'Nieuw.\n\n### English\n\nNew.')
        for missing in ('1.2.2', '1.2.4'):
            with self.assertRaises(SystemExit):
                release.release_notes(missing, notes)
        # Every version in the changelog has release notes, and publishing uses them.
        versions = re.findall(r'^## \[(\d+\.\d+\.\d+)\]\(', (release.ROOT / 'CHANGELOG.md').read_text(encoding='utf-8'), re.M)
        current = re.search(r'^project\(signalsquirrel VERSION ([0-9.]+) ', (release.ROOT / 'CMakeLists.txt').read_text(), re.M)[1]
        self.assertEqual(versions[0], current)
        for version in versions:
            self.assertTrue(release.release_notes(version))
        publish = (release.ROOT / '.github/workflows/publish.yml').read_text()
        self.assertIn('release_notes(', publish)
        self.assertNotIn('Candidate installers', (release.ROOT / 'scripts/acceptance/draft.py').read_text())

    def test_cloudflare_endpoints_are_checked_weekly(self):
        # Decision B2: Cloudflare stays the default server, watched by a weekly run.
        text = self.workflow('cloudflare.yml')
        self.assertRegex(text, r"schedule:\n(?:\s+#.*\n)*\s+- cron: '[^']+'")
        self.assertIn('SIGNALSQUIRREL_LIVE_CLOUDFLARE=1', text)
        self.assertIn('speedtesttest cloudflareStillAnswers', text)
        test = (release.ROOT / 'autotests' / 'speedtesttest.cpp').read_text()
        self.assertIn('void cloudflareStillAnswers()', test)
        self.assertIn('SIGNALSQUIRREL_LIVE_CLOUDFLARE', test)

    def test_publication_requires_a_tag_on_main(self):
        # C4: the publish gate checks out the tag itself and refuses commits off main.
        text = self.workflow('publish.yml')
        self.assertIn('ref: refs/tags/${{ inputs.tag }}', text)
        self.assertIn("run['head_branch'] != 'main'", text)
        self.assertIn("'merge-base', '--is-ancestor', commit, 'origin/main'", text)
        self.assertIn("run['event'] not in ('push', 'workflow_dispatch')", text)

    def test_new_version_on_main_is_published_through_the_gate(self):
        text = self.workflow('draft.yml')
        self.assertIn("github.event.workflow_run.event == 'push'", text)
        self.assertIn("github.event.workflow_run.head_branch == 'main'", text)
        self.assertIn('uses: ./.github/workflows/publish.yml', text)
        self.assertIn("needs.draft.outputs.publish == 'true'", text)
        self.assertIn('scripts/release.py prepare', self.workflow('publish.yml'))


if __name__ == '__main__':
    unittest.main()
