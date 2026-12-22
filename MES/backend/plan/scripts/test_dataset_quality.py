"""검사기가 불량 주문서를 잡는지 본다. python -I scripts/test_dataset_quality.py"""
import copy
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_dataset_quality as check  # noqa: E402
import make_dataset_general as gen  # noqa: E402

LAYOUT = check.load(gen.LAYOUT)
WORK = check.load(os.path.join(gen.OUT, 'development', 'g17_n60', 'workorder.json'))


class InputErrors(unittest.TestCase):
    def broken(self, i, **change):
        work = copy.deepcopy(WORK)
        work['vehicles'][i].update(change)
        return check.input_errors(work, LAYOUT)

    def test_good(self):
        self.assertEqual([], check.input_errors(WORK, LAYOUT))

    def test_bad(self):
        cases = {'차량 번호 중복': dict(vehicleId=WORK['vehicles'][0]['vehicleId']), '투입 순서': dict(releaseSeq=9),
                 '주문 묶음': dict(orderId='O-0099'), '작업시간보다 이른 납기': dict(dueAt='2026-12-22T06:30:00+09:00')}
        for name, change in cases.items():
            with self.subTest(name):
                self.assertIn(name, self.broken(1, **change))
        for change in (dict(model='Z'), dict(options=['X'])):
            self.assertEqual(['차종이나 옵션'], self.broken(1, **change))


class Measures(unittest.TestCase):
    def test_overlap(self):
        s = check.shares(WORK)
        self.assertAlmostEqual(1, check.overlap(s, s))
        self.assertEqual(0, check.overlap(s, {('Z', ()): 1}))

    def test_rank_correlation(self):
        self.assertAlmostEqual(1, gen.rank_corr(list(range(8))))
        self.assertAlmostEqual(-1, gen.rank_corr(list(range(8))[::-1]))

    def test_missing_pair_is_seen(self):
        rows = [s for _, split, s, _ in gen.fixed_sets() if split == 'development']
        self.assertEqual(gen.feasible_pairs(), gen.covered(rows))
        self.assertLess(gen.covered(rows[1:]), gen.feasible_pairs())


if __name__ == '__main__':
    unittest.main()
