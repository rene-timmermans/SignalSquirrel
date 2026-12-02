#!/usr/bin/env python3
"""Regression tests for the publication gate (no containers or network needed)."""
from pathlib import Path
import tempfile
import unittest

import release


class ReleaseGateTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.dist = self.root / 'dist'
        self.evidence = self.root / 'evidence'
        self.matrix = release.read_json(release.MATRIX)
        xml = '<testsuite>' + ''.join(f'<testcase name="{name}"/>' for name in release.REQUIRED_TESTS) + '</testsuite>'
        for target in self.matrix['targets']:
            folder = self.dist / target
            folder.mkdir(parents=True)
            candidate = target + '.pkg'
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
        for desktop, target in self.matrix['desktops'].items():
            folder = self.evidence / desktop
            folder.mkdir(parents=True)
            files = ('installation.log', 'wifi.log', 'upgrade.log', 'versions.log')
            for name in files:
                (folder / name).write_text(name)
            config = self.matrix['targets'].get(desktop, {'os_id': desktop, 'version_prefix': ''})
            acceptance = dict(schema=1, desktop=desktop, target=target,
                              package_sha256=release.digest(self.dist / target / (target + '.pkg')),
                              installed_version='signalsquirrel 0.4.0-2', previous_version='signalsquirrel 0.3.1-1',
                              binary_sha256='binaryhash', architecture='x86_64', operator='tester', timestamp='now',
                              update_channel='stable', hardware='Jupiter',
                              os_release={'ID': config['os_id'], 'VERSION_ID': config.get('min_version', config['version_prefix'] + '1')},
                              checks={key: True for key in release.DESKTOP_CHECKS},
                              files={name: release.digest(folder / name) for name in files})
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
        (self.dist / 'arch/arch.pkg').write_text('Qt 6.12 candidate swapped after testing')
        with self.assertRaisesRegex(ValueError, 'checksum'):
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

    def test_container_does_not_replace_desktop_acceptance(self):
        (self.evidence / 'endeavouros/acceptance.json').unlink()
        with self.assertRaises(OSError):
            self.verify()

    def test_missing_wifi_check_is_blocked(self):
        checks = {key: True for key in release.DESKTOP_CHECKS if key != 'wifi_scan'}
        self.edit_acceptance('arch', 'checks', checks)
        with self.assertRaisesRegex(ValueError, 'incomplete'):
            self.verify()

    def test_wrong_distro_is_blocked(self):
        self.edit_acceptance('manjaro', 'os_release', {'ID': 'arch'})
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

    def test_wrong_update_channel_is_blocked(self):
        self.edit_acceptance('manjaro', 'update_channel', 'unstable')
        with self.assertRaisesRegex(ValueError, 'update channel'):
            self.verify()

    def test_upgrade_must_change_package_version(self):
        self.edit_acceptance('debian', 'previous_version', 'signalsquirrel 0.4.0-2')
        with self.assertRaisesRegex(ValueError, 'upgrade'):
            self.verify()

    def test_missing_evidence_is_blocked(self):
        (self.evidence / 'ubuntu/wifi.log').unlink()
        with self.assertRaises(OSError):
            self.verify()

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

    def test_release_bundle_contains_only_verified_candidates(self):
        import argparse
        output = self.root / 'ready'
        # Candidates must have distinct upload names in a real build.
        for target in self.matrix['targets']:
            folder = self.dist / target
            report = release.read_json(folder / 'report.json')
            old = report['package']
            new = target + '-renamed.pkg'
            (folder / old).rename(folder / new)
            report['files'][new] = report['files'].pop(old)
            report['package'] = new
            release.write_json(folder / 'report.json', report)
        release.prepare(argparse.Namespace(dist=str(self.dist), evidence=str(self.evidence), output=str(output)))
        self.assertEqual(len(list(output.glob('*.pkg'))), 6)
        self.assertTrue((output / 'SHA256SUMS').exists())


if __name__ == '__main__':
    unittest.main()
