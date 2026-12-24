"""orders-v1 생성기와 검사 함수가 잘못된 주문서를 잡는지 본다. python -I scripts/test_orders_v1.py"""
import copy
import json
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_orders_v1 as check  # noqa: E402
import make_orders_v1 as gen  # noqa: E402

with open(gen.base.LAYOUT, encoding='utf-8') as f:
    LAYOUT = json.load(f)


def orders(name, split='development'):
    with open(os.path.join(gen.OUT, split, name, 'workorder.json'), encoding='utf-8') as f:
        return check.orders_of(json.load(f))


def linked(n, strong):
    """n건 중 앞 절반은 A, 뒤 절반은 B. strong이면 옵션이 차종을 따라간다."""
    return [{'model': 'AB'[2 * i // n], 'options': ['SEAT'] if (2 * i // n if strong else i % 2) else [], 'qty': 1} for i in range(n)]


class Association(unittest.TestCase):
    def test_real_link_is_seen(self):
        gap, p = gen.association(linked(40, True), 1000, 1)
        self.assertGreater(gap, .3)
        self.assertLess(p, .01)

    def test_no_link_is_not_seen(self):
        self.assertGreater(gen.association(linked(40, False), 1000, 1)[1], .2)


class DueDates(unittest.TestCase):
    def test_impossible_due_is_proved(self):
        tight = copy.deepcopy(orders('dev29_n60'))
        self.assertFalse(check.due_impossible(tight, LAYOUT))
        for o in tight:
            o['dueSec'] = 4 * 3600   # 60대를 4시간 안에 끝낼 수는 없다
        self.assertTrue(check.due_impossible(tight, LAYOUT))


class Design(unittest.TestCase):
    def test_every_pair_is_covered(self):
        for split, cover in (('development', 2), ('validation', 1)):
            rows = gen.read_design(split)
            self.assertTrue(all(map(gen.allowed, rows)))
            count = gen.pair_counts(rows)
            self.assertTrue(all(count[p] >= cover for p in gen.feasible_pairs()))

    def test_missing_pair_is_seen(self):
        rows = gen.read_design('validation')[1:]
        count = gen.pair_counts(rows)
        self.assertTrue(any(count[p] < 1 for p in gen.feasible_pairs()))


if __name__ == '__main__':
    unittest.main()
