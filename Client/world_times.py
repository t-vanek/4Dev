"""Summarize one complete TCLIENT_WORLD_AB capture. Ignore login and warmup."""
import argparse
import csv
import math
from statistics import median
import sys


def read_periods(stream):
    periods = [[] for _ in range(6)]
    uploads = None
    for row in csv.DictReader(stream):
        if not all(row.values()):  # last row can still be buffered
            continue
        if row['world'] != '1':
            if periods[0]:
                break
            continue
        period = int(row['period'])
        if period == 7:
            break
        if not period:
            continue
        if not 1 <= period <= 6 or int(row['optimized']) != int(period % 2 == 0):
            raise ValueError('Unexpected A/B phase')
        mode = row.get('upload_mode') == '1'
        if uploads is not None and uploads != mode:
            raise ValueError('Mixed capture modes')
        uploads = mode
        periods[period - 1].append({k: int(v) for k, v in row.items()})
    for i, rows in enumerate(periods, 1):
        duration = sum(row['frame_us'] for row in rows)
        expected = 8_000_000 if uploads else 4_000_000
        if abs(duration - expected) > 100_000:
            raise ValueError(f'Incomplete or stalled period {i} ({duration / 1e6:.3f}s)')
    return periods


def summarize(rows):
    def typical(key):
        return median(r[key] for r in rows)

    times = sorted(r['frame_us'] for r in rows)
    result = [len(rows), round(1e6 * len(rows) / sum(times), 2), median(times) / 1000,
              times[math.ceil(0.99 * len(times)) - 1] / 1000, sum(t > 1e6 / 60 for t in times),
              typical('objects_us') / 1000, typical('submit_us') / 1000, typical('draws'),
              typical('static_objects'), typical('dynamic_objects'), typical('skinned_draws'),
              typical('packed_matrices'), typical('static_camera_hits'), typical('sampler_hits'),
              sum(r['texture_uploads'] for r in rows), sum(r['direct_levels'] for r in rows),
              sum(r['skipped'] for r in rows), max(r['texture_failures'] for r in rows)]
    if rows[0].get('upload_mode'):
        upload_times = sorted(r['frame_us'] for r in rows if r['staging_bytes'])
        result.extend([len(upload_times), sum(t > 1e6 / 60 for t in upload_times),
                       median(upload_times) / 1000 if upload_times else '',
                       upload_times[math.ceil(0.95 * len(upload_times)) - 1] / 1000 if upload_times else ''])
        result.extend(sum(r[key] for r in rows) for key in UPLOAD_TOTALS)
        if 'terrain_rects' in rows[0]:
            result.append(sum(r['terrain_rects'] for r in rows))
    return result


UPLOAD_TOTALS = ['staging_bytes', 'pooled_copies', 'dedicated_copies', 'new_pages', 'reused_textures']


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture', type=argparse.FileType('r'))
    args = parser.parse_args()
    try:
        periods = read_periods(args.capture)
    except ValueError as exc:
        parser.error(str(exc))
    writer = csv.writer(sys.stdout, lineterminator='\n')
    headers = ['mode', 'period', 'frames', 'mean_fps', 'median_ms', 'p99_ms',
               'over_16.67ms', 'objects_ms', 'submit_ms', 'draws', 'static', 'dynamic',
               'skinned', 'matrices', 'static_camera_hits', 'sampler_hits',
               'total_uploads', 'total_direct_levels', 'total_skips', 'peak_failures']
    if periods[0][0].get('upload_mode'):
        headers.extend(['upload_frames', 'slow_upload_frames', 'upload_median_ms', 'upload_p95_ms', *UPLOAD_TOTALS])
        if 'terrain_rects' in periods[0][0]:
            headers.append('terrain_rects')
    writer.writerow(headers)
    for i, rows in enumerate(periods):
        writer.writerow(['optimized' if i % 2 else 'reference', i + 1, *summarize(rows)])
    for offset, label in enumerate(('reference', 'optimized')):
        rows = [row for group in periods[offset::2] for row in group]
        writer.writerow([label, 'all', *summarize(rows)])


if __name__ == '__main__':
    main()
