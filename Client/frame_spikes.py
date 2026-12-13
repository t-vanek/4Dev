"""Rank measured wall-time intervals for the longest frames of a stalls capture."""
import argparse
import csv
import sys
from world_times import read_periods


SUBMIT = ('fence_us', 'present_us', 'latency_us', 'release_us', 'tex_create_us',
          'tex_update_us', 'buffer_create_us', 'buffer_us', 'pipeline_us', 'queue_us')
GAME = ('ui_us', 'objects_us', 'check_us', 'selection_us', 'indices_us', 'terrain_tex_us')


def breakdown(row):
    # upload_cpu_us can fall within another game pass. Do not count it twice.
    times = {key: row[key] for key in SUBMIT + GAME}
    times['submit_other_us'] = row['submit_us'] - sum(times[k] for k in SUBMIT)
    times['game_other_us'] = row['game_us'] - sum(times[k] for k in GAME)
    times['outside_game_us'] = row['frame_us'] - row['game_us'] - row['submit_us']
    return sorted(times.items(), key=lambda item: -item[1])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture', type=argparse.FileType('r'))
    parser.add_argument('--count', type=int, default=10, help='frames per mode')
    args = parser.parse_args()
    if args.count < 1:
        parser.error('count must be positive')
    try:
        periods = read_periods(args.capture)
    except ValueError as exc:
        parser.error(str(exc))
    if any(not p[0].get('stalls_mode') or 'buffer_create_us' not in p[0] for p in periods):
        parser.error('Expected a complete TCLIENT_WORLD_AB=stalls capture')
    frames = [row for group in periods for row in group]
    writer = csv.writer(sys.stdout, lineterminator='\n')
    writer.writerow(['mode', 'frame', 'period', 'frame_ms', 'largest', 'largest_ms',
                     'second', 'second_ms', 'third', 'third_ms', 'texture_uploads',
                     'buffer_copies', 'pooled_buffers', 'max_buffer_bytes', 'terrain_blocks'])
    for mode in (0, 1):
        timed = [(i, r) for i, r in enumerate(frames, 1) if r['optimized'] == mode]
        timed.sort(key=lambda pair: -pair[1]['frame_us'])
        for index, row in timed[:args.count]:
            parts = [v for k, us in breakdown(row)[:3] for v in (k.removesuffix('_us'), us / 1000)]
            writer.writerow(['optimized' if mode else 'reference', index, row['period'],
                             row['frame_us'] / 1000, *parts, row['texture_uploads'],
                             row['buffer_copies'], row['pooled_buffers'], row['max_buffer_bytes'],
                             row['terrain_blocks']])


if __name__ == '__main__':
    main()
