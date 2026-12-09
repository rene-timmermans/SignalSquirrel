#!/usr/bin/env python3
"""Summarise a soak test run of run.sh into result.json (1.0 criterion A6)."""
import argparse
import csv
import hashlib
import json
from pathlib import Path

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('result', type=Path)
p.add_argument('--hours', type=int, required=True)
p.add_argument('--binary', type=Path, required=True)
a = p.parse_args()

rows = [{k: int(v) for k, v in row.items()} for row in csv.DictReader((a.result / 'memory.csv').open())]
status, exit_code = (a.result / 'end.txt').read_text().split()
asan_logs = sorted(a.result.glob('asan*'))
asan_text = '\n'.join(path.read_text(errors='replace') for path in asan_logs)
asan_errors = asan_text.count('ERROR: AddressSanitizer')
leaks = 'ERROR: LeakSanitizer' in asan_text

after_first_hour = [r for r in rows if r['elapsed_s'] >= 3600]


def slope(points):
    """Least squares growth of rss_kb, in MB per hour."""
    if len(points) < 2:
        return None
    xs = [r['elapsed_s'] / 3600 for r in points]
    ys = [r['rss_kb'] / 1024 for r in points]
    mx, my = sum(xs) / len(xs), sum(ys) / len(ys)
    den = sum((x - mx) ** 2 for x in xs)
    return round(sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / den, 3) if den else None


hour1 = after_first_hour[0] if after_first_hour else None
last = rows[-1] if rows else None
growth_mb = round((last['rss_kb'] - hour1['rss_kb']) / 1024, 1) if hour1 and last else None
growth_rate = slope(after_first_hour)
ran_s = last['elapsed_s'] if last else 0
checks = {
    'ran_full_duration': status == 'completed' and ran_s >= a.hours * 3600,
    'no_asan_errors': asan_errors == 0,
    # The AddressSanitizer quarantine fills in the first hour; after that the
    # memory must be flat: under 1 MB per hour, and at most 5 % or 5 MB above hour one.
    'memory_flat_after_first_hour': growth_rate is not None and growth_rate < 1.0
    and growth_mb <= max(5.0, hour1['rss_kb'] / 1024 * 0.05),
    'no_fd_growth_after_first_hour': bool(hour1) and last['fds'] <= hour1['fds'] + 2,
}
with a.binary.open('rb') as f:
    binary = hashlib.file_digest(f, 'sha256').hexdigest()
result = {
    'schema': 1,
    'test': 'soak-asan',
    'hours': a.hours,
    'status': status,
    'exit_code': int(exit_code),
    'binary_sha256': binary,
    'samples': len(rows),
    'ran_hours': round(ran_s / 3600, 2),
    'rss_mb_at_start': round(rows[0]['rss_kb'] / 1024, 1) if rows else None,
    'rss_mb_after_first_hour': round(hour1['rss_kb'] / 1024, 1) if hour1 else None,
    'rss_mb_at_end': round(last['rss_kb'] / 1024, 1) if last else None,
    'rss_mb_peak': round(max(r['hwm_kb'] for r in rows) / 1024, 1) if rows else None,
    'growth_mb_after_first_hour': growth_mb,
    'growth_mb_per_hour_after_first_hour': growth_rate,
    'threads_after_first_hour_and_end': [hour1['threads'], last['threads']] if hour1 else None,
    'fds_after_first_hour_and_end': [hour1['fds'], last['fds']] if hour1 else None,
    'asan_errors': asan_errors,
    'asan_first_error': next((line for line in asan_text.splitlines() if 'ERROR:' in line), None),
    'leak_report': leaks,
    'checks': checks,
    'passed': all(checks.values()),
    'coverage_limits': ['Leaks at exit are not checked: the run ends with SIGTERM; memory growth covers leaks while running.'],
}
(a.result / 'result.json').write_text(json.dumps(result, indent=1) + '\n')
print(json.dumps(result, indent=1))
