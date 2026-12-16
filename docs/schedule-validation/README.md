# CELLO schedule validation

From the repository root, run:

    python docs/schedule-validation/validate-schedules.py
    python docs/schedule-validation/validate-schedules.py --extra
    python docs/schedule-validation/export-schedule-replays.py
    python docs/schedule-validation/render-schedule-report.py
    python docs/schedule-validation/summarize-schedules.py

Requires Python 3 and Java 17 or later. The validator compiles the existing Java calculator and writes artifacts to UNREAL/Saved/ScheduleValidation. Input snapshots, candidate orders and KPIs, representative events and the nondominated set are kept there. The current workorder.json and events.json in each scenario directory are scratch files from the last evaluation. HTML Gantt charts use the same horizontal time scale across the plans within each scenario.

Production uses the existing continuous simulation clock, zero work-time variation and fixed release slots. S2 uses the original HEV sample orders. Each order receives the median-ranked due date from its corresponding block of sorted S1 vehicle deadlines. This preserves common deadlines within each order but can change the number of vehicles per deadline. S3 uses existing due70 deadlines. S5 changes only the AGV count to 12.

The candidate pool uses four starting strategies and seeded swaps. The first 12 sequences are also tested with alternative cell rules. Feasibility requires full completion and all vehicle due dates met. The balance representative minimizes the larger of the maximum within-process cell CV and AGV CV. This is an experimental scoring choice. The Pareto comparison retains the two CVs and peak loads separately. A zero-mean resource group is scored as zero CV. Cell occupancy includes work, setup and blocking. AGV utilization is assignment time clipped at final shipment. Gantt charts include subsequent returns. Queue time captures recorded cell queue intervals. Labor and temporary outages are outside this run.

S4 increases HEV/EV setup to 15 minutes. S6 combines S3 deadlines with 12 AGVs. S5-cell excludes MRG-02 for the full run. Candidate results do not establish global optimality. Exported replay cases are consumed by CELLO.Sim.ScheduleValidationReplay with -CELLOReplayRoot pointing to the replay directory.


The checked-in [summary](summary.json) and [HTML report](report.html) record 361 candidate evaluations over seven scenarios and include KPI tables and Gantt charts. The Unreal replay test compared 29 distinct representative runs with the Java reference events. Open report.html in a browser.
