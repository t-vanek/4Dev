import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from aa_report import collect, compare


def frame(submitted, us, run=1, **overrides):
    row = dict(submitted=submitted, orbit_us=us, run=run, attempt=run, valid="1",
               gpu_sample_frame=submitted - 1, gpu_sample_us=2500, frame_us=10000,
               aa=1 if run % 2 else 2, draws=15, player_draws=1, texture_failures=0,
               skipped=0, map="1", x="0", z="0", yaw="90", pitch="20", zoom="5",
               width="3440", height="1440", profile="3", exposure="100",
               pace_limit="144", world="1", foreground="1")
    row.update(overrides)
    return row


class OrbitCaptureTests(unittest.TestCase):
    def test_delayed_gpu_warmup_and_restarts(self):
        rows = [frame(1, -10000, attempt=0), frame(2, 0, attempt=0),
                frame(3, 10000, valid="0", foreground="0"),
                frame(4, -10000), frame(5, 0, gpu_sample_us=90000),
                frame(6, 10000, frame_us=110000), frame(7, 120000, gpu_sample_frame=5),
                frame(8, 60000000, gpu_sample_frame=6, gpu_sample_us=3600),
                frame(9, -5000000, run=2, gpu_sample_frame=7)]
        result, = collect(rows)
        self.assertEqual((result["samples"], result["frames"]), (3, 3))
        self.assertEqual(result["gpu"], 3.6)
        self.assertEqual((result["above16"], result["above100"]), (1, 1))

    def test_reject_fallback_or_foreground_loss(self):
        for bad in (dict(aa=1), dict(foreground="0"), dict(width="1920")):
            with self.assertRaises(ValueError):
                collect([frame(1, -10000, 2), frame(2, 0, 2, **bad), frame(3, 60000000, 2)])

    def test_compare_run_medians_and_reject_moved_camera(self):
        rows = []
        for run in range(1, 7):
            rows.extend([frame(run*3, -10000, run), frame(run*3+1, 0, run),
                         frame(run*3+2, 60000000, run, gpu_sample_us=run*1000)])
        results = collect(rows)
        self.assertEqual(list(compare(results))[0][2:], (3, 4, 1))
        results[-1]["anchor"] = ("moved",)
        with self.assertRaises(ValueError):
            list(compare(results))


if __name__ == "__main__":
    unittest.main()
