"""integrated_results.py 시험. 사용: python3 scripts/test_integrated_results.py"""
import unittest

from integrated_results import table

INFO = {"s": {"scenario_id": "s", "input_hash": "h", "vehicles": 10}}


def run(method, makespan, late=0, tardiness=0, strategy="MAKESPAN", **extra):
    return {"scenario_id": "s", "input_hash": "h", "method": method, "strategy": strategy, "makespan_sec": makespan, "completed": 10, "vehicles": 10,
            "late_count": late, "total_tardiness_sec": tardiness, "violations": 0, "source": "시험", **extra}


def solve(*runs):
    return table(INFO, [run("FIFO", 200, strategy="FIFO"), run("v0.5", 110, 1, 50), *runs])[0]


class Integrated(unittest.TestCase):
    def test_optimal_gives_exact_gap(self):
        row = solve(run("v0.6", 105, 1, 50), run("CP-SAT", 100, problem="M", solver_status="OPTIMAL", lower_bound_sec=100))
        self.assertEqual(("OPTIMAL", 5.0), (row["M"]["proof"], round(row["M"]["exact"], 9)))
        self.assertEqual(47.5, row["gain"])

    def test_due_bound_is_not_used_for_makespan_problem(self):
        row = solve(run("v0.6", 105, 1, 50), run("CP-SAT", 102, problem="D", solver_status="FEASIBLE", lower_bound_sec=102),
                    {"scenario_id": "s", "input_hash": "h", "method": "LB", "problem": "M", "lower_bound_sec": 90, "source": "시험"})
        self.assertEqual(("하한 일치", 102), (row["D"]["proof"], row["D"]["optimum"]))
        self.assertEqual((90, None), (row["M"]["lower"], row["M"]["optimum"]))

    def test_solution_that_breaks_due_rule_has_no_due_gap(self):
        row = solve(run("v0.6", 105, 2, 50), run("CP-SAT", 104, problem="D", solver_status="FEASIBLE", lower_bound_sec=100))
        self.assertFalse(row["D"]["cello_fits"])
        self.assertIsNone(row["D"]["bound"])

    def test_cello_better_than_solver_is_negative(self):
        row = solve(run("v0.6", 105, 1, 50), run("CP-SAT", 108, problem="D", solver_status="FEASIBLE", lower_bound_sec=100))
        self.assertLess(row["D"]["best_gap"], 0)
        self.assertEqual(105, row["D"]["best"])

    def test_invalid_schedule_is_not_a_solution(self):
        row = solve(run("v0.6", 105, 1, 50), run("CP-SAT", 100, problem="M", solver_status="FEASIBLE", lower_bound_sec=100, verifier_errors=1))
        self.assertEqual("미증명", row["M"]["proof"])

    def test_contradicting_bound_stops(self):
        with self.assertRaises(SystemExit):
            solve(run("v0.6", 105, 1, 50), run("CP-SAT", 108, problem="M", solver_status="FEASIBLE", lower_bound_sec=107))


if __name__ == "__main__":
    unittest.main()
