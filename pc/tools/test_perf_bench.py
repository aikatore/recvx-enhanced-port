"""perf_bench.py's compare and aggregation on synthetic run folders (no disc, no GPU): an unchanged run passes, a
slower one fails with the right metric, noisy samples are not counted, repeat noise raises the threshold."""
import csv, json, os, tempfile, unittest

import perf_bench as pb

def fake_run(d, scale=1.0, gpu_add=0.0, noisy=(), reps=1, jitter=0.0):
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, 'meta.json'), 'w') as f: json.dump({'label': os.path.basename(d), 'gl_line': 'test'}, f)
    rows = []
    for room in ('RM_1020', 'RM_6090'):
        for mode, segs in (('fixed', range(-1, 3)), ('ots', range(16))):
            for rep in range(reps):
                for s in segs:
                    j = 1 + jitter * (1 if (rep + s) % 2 else -1)
                    r = {'config': 'default', 'mode': mode, 'room': room, 'rep': rep, 'seg': s, 'noisy': int(room in noisy)}
                    for m in pb.METRICS:
                        r[m] = 2.0 * j
                    r.update(frame_p50=33.4, frame_p95=33.6, frame_p99=34.0, r_draws=300, r_tris=8000, texup_mb=0.1,
                             switch_texup_mb=3.0, shown_fps=350 / (scale * j))
                    for m in ('game', 'game_p95', 'game_p99', 'render', 'render_p95'): r[m] = 1.0 * scale * j
                    r['gpu'] = r['gpu_img'] = 2.5 * j + gpu_add
                    rows.append(r)
    with open(os.path.join(d, 'segments.csv'), 'w', newline='') as f:
        w = csv.DictWriter(f, list(rows[0])); w.writeheader(); w.writerows(rows)

class Compare(unittest.TestCase):
    def setUp(self):
        self.t = tempfile.TemporaryDirectory()
        self.d = lambda n: os.path.join(self.t.name, n)

    def tearDown(self):
        self.t.cleanup()

    def test_same_passes(self):
        fake_run(self.d('a')); fake_run(self.d('b'), scale=1.04)
        rows, _, unmatched = pb.compare(self.d('a'), self.d('b'))
        self.assertFalse([r for r in rows if r['regression']])
        self.assertEqual(unmatched, [])
        self.assertEqual(len({(r['room'], r['seg']) for r in rows if r['mode'] == 'fixed'}), 6)   # seg -1 left out
        self.assertEqual({r['seg'] for r in rows if r['mode'] == 'ots'}, {'all'})                 # OTS per room

    def test_slower_fails(self):
        fake_run(self.d('a')); fake_run(self.d('b'), scale=4.0, gpu_add=1.0)
        rows, _, _ = pb.compare(self.d('a'), self.d('b'))
        bad = {r['metric'] for r in rows if r['regression']}
        self.assertTrue({'game', 'game_p99', 'render', 'gpu', 'gpu_img'} <= bad, bad)
        self.assertFalse(bad & {'r_draws', 'r_tris', 'frame_p50', 'shown_fps'})
        md, n = pb.report_md(self.d('a'), self.d('b'), rows, {m: 0 for m in pb.METRICS}, [], 10, 0.5)
        self.assertGreater(n, 0)
        self.assertIn('## Regressions: %d' % n, md)

    def test_small_absolute_change_passes(self):
        # +40 % of 1 ms is 0.4 ms: under the 0.5 ms step
        fake_run(self.d('a')); fake_run(self.d('b'), scale=1.4)
        rows, _, _ = pb.compare(self.d('a'), self.d('b'))
        self.assertFalse([r for r in rows if r['regression'] and r['metric'].startswith('game')])

    def test_noisy_not_counted(self):
        fake_run(self.d('a')); fake_run(self.d('b'), scale=4.0, noisy=('RM_1020', 'RM_6090'))
        rows, noise, _ = pb.compare(self.d('a'), self.d('b'))
        md, n = pb.report_md(self.d('a'), self.d('b'), rows, noise, [], 10, 0.5)
        self.assertEqual(n, 0)
        self.assertTrue(any(r['regression'] and r['noisy'] for r in rows))

    def test_repeat_noise_raises_threshold(self):
        # A's two repeats differ by +-40 % (noise 80 %; A's best try 0.6 ms): B at 1.0 ms (+67 %) stays under the
        # noise threshold; without the repeats (A = 1.0 ms flat) a 1.5x B is flagged at the same 0.1 ms step
        fake_run(self.d('a'), reps=2, jitter=0.4); fake_run(self.d('b'))
        rows, noise, _ = pb.compare(self.d('a'), self.d('b'), abs_ms=0.1)
        self.assertGreater(noise['game'], 70)
        self.assertEqual({r['b'] for r in rows if r['metric'] == 'game'}, {1.0})
        self.assertEqual({r['a'] for r in rows if r['metric'] == 'game' and r['mode'] == 'fixed'}, {0.6})   # the best repeat
        self.assertFalse([r for r in rows if r['regression'] and r['metric'] == 'game'])
        fake_run(self.d('a1')); fake_run(self.d('b1'), scale=1.5)
        rows, noise, _ = pb.compare(self.d('a1'), self.d('b1'), abs_ms=0.1)
        self.assertTrue([r for r in rows if r['regression'] and r['metric'] == 'game'])

    def test_segments(self):
        # a synthetic profile: 80 frames at the entry, then 3 warps of 105 frames; the position jumps at each warp
        hdr = ['frame', 'total_ms', 'scene_ms', 'r_cpu_ms', 'gpu_ms', 'gpu_img_ms', 'images', 'r_draws', 'r_tris', 'texup', 'texup_mb',
               'enemies', 'effects', 'r_interp_ms', 'cut', 'px', 'pz', 'room'] + [c + '_ms' for c in pb.BUSY if c != 'scene']
        lines, f = [','.join(hdr)], 0
        for seg, n in ((-1, 80), (0, 105), (1, 105), (2, 105)):
            for i in range(n):
                v = dict.fromkeys(hdr, '0.1')
                v.update(frame=str(f), total_ms='33.4', scene_ms='0.5', cut=str(max(seg, 0)), px=str(seg * 100), pz='0', room='1020',
                         images='10', r_draws=str(100 + seg))
                lines.append(','.join(v[h] for h in hdr)); f += 1
        segs = pb.segments('\n'.join(lines), '1020', 'fixed', 3)
        self.assertEqual([k for k, _ in segs], [-1, 0, 1, 2])
        o = pb.summarise(segs[2][1], pb.SETTLE)
        self.assertEqual(o['frames'], pb.MEASURE)
        self.assertEqual(o['r_draws'], 101)
        self.assertEqual(o['shown_fps'], 300)

class Report(unittest.TestCase):
    def test_report(self):   # the in-game benchmark's CSV (bench_glue.c write_report): read, side by side, the change in %
        import contextlib, io
        with tempfile.TemporaryDirectory() as t:
            hdr = 'room,name,mode,frames,frame_p50,frame_p95,frame_p99,game,game_p95,render,gpu,gpu_img,images,shown_fps,draws,tris,gpu_busy\n'
            for n, gpu in (('a', 2.0), ('b', 3.0)):
                with open(os.path.join(t, n + '.csv'), 'w') as f:
                    f.write(hdr + 'RM_6090,"Antarctic Base: Cultivation room",fixed,162,33.4,33.4,33.4,0.6,0.9,0.6,%.3f,0.3,2.00,60.0,112,5876,24.0\n' % gpu)
            self.assertEqual(pb.read_report(os.path.join(t, 'a.csv'))[('RM_6090', 'fixed')]['gpu'], '2.000')
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                self.assertEqual(pb.main(['report', os.path.join(t, 'a.csv'), os.path.join(t, 'b.csv')]), 0)
            self.assertIn('3.00 (+50%)', buf.getvalue())

if __name__ == '__main__':
    unittest.main()
