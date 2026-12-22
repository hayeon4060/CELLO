"""verify_schedule 자체 시험: 바른 일정은 통과하고, 시간·셋업·버퍼·AGV를 하나씩 어기면 잡아야 한다.
실행: python3 -m unittest discover -s opt/exact"""
import copy
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from verify_schedule import verify  # noqa: E402

INST = {"agvCount": 2, "models": ["A", "B"],
        "cells": [{"id": "M1", "type": "M", "capacity": 2, "setup": [[0, 5], [5, 0]]}],
        "move": [[0, 3], [2, 0]],
        "vehicles": [{"id": "V1", "model": "A", "due": 13, "flow": ["M"], "work": [10]},
                     {"id": "V2", "model": "B", "due": 20, "flow": ["M"], "work": [10]}]}


def ev(t, kind, v="", **k):
    return dict(t=t, kind=kind, vehicleId=v, **k)


def schedule():
    return [ev(0, "vehicle.released", "V1", agvId="AGV-01"), ev(0, "agv.depart", "V1", **{"from": "IN", "to": "M1"}),
            ev(0, "vehicle.released", "V2", agvId="AGV-02"), ev(0, "agv.depart", "V2", **{"from": "IN", "to": "M1"}),
            ev(3, "agv.arrive", "V1"), ev(3, "agv.arrive", "V2"), ev(3, "vehicle.cellIn", "V1"),
            ev(13, "vehicle.cellOut", "V1"), ev(13, "vehicle.completed", "V1"),
            ev(13, "vehicle.setup", "V2", durationSec=5), ev(18, "vehicle.cellIn", "V2"),
            ev(28, "vehicle.cellOut", "V2"), ev(28, "vehicle.completed", "V2")]


class VerifyTest(unittest.TestCase):
    def check(self, change=None, inst=None):
        e = copy.deepcopy(schedule())
        if change:
            change(e)
        return verify({**INST, **(inst or {})}, e)

    def test_valid(self):
        r = self.check()
        self.assertEqual(r["errors"], [])
        self.assertEqual((r["makespan"], r["lateCount"], r["totalTardiness"], r["setupTotal"]), (28, 1, 8, 5))
        self.assertEqual((r["deliberateCellIdle"], r["deliberateHold"]), (0, 0))

    def test_all_times_halved(self):
        self.assertTrue(self.check(lambda e: [x.update(t=x["t"] / 2) for x in e])["errors"])

    def test_wrong_setup(self):
        self.assertTrue(self.check(lambda e: e[9].update(durationSec=1))["errors"])

    def test_short_work(self):
        self.assertTrue(self.check(lambda e: [x.update(t=27) for x in e[11:]])["errors"])

    def test_capacity(self):
        self.assertTrue(self.check(inst={"cells": [{**INST["cells"][0], "capacity": 1}]})["errors"])

    def test_agv(self):
        self.assertTrue(self.check(inst={"agvCount": 1})["errors"])

    def test_deliberate_idle_counted(self):
        r = self.check(lambda e: [x.update(t=x["t"] + 4) for x in e[9:]])
        self.assertEqual(r["errors"], [])
        self.assertEqual(r["deliberateCellIdle"], 1)


if __name__ == "__main__":
    unittest.main()
