-- 배포·운영/미리보기 실행·Unreal 실적 사건 (CELLO-27, CELLO-43)
-- 계산 결과는 아직 메모리(CalculationService)라서, 실행을 만들 때 필요한 값(예상 KPI·예상 사건·차량 목록)을 여기로 복사해 둔다.

CREATE TABLE deployment (
    deployment_id VARCHAR(40) PRIMARY KEY,
    plan_date DATE NOT NULL,
    calc_id VARCHAR(80) NOT NULL,
    strategy_id VARCHAR(20) NOT NULL,
    rule_set_version VARCHAR(30) NOT NULL,
    params_json TEXT NOT NULL,
    required_order_ids_json TEXT NOT NULL,
    expected_kpi_json TEXT NOT NULL,
    plan_events_json TEXT NOT NULL,
    vehicles_json TEXT NOT NULL,
    master_version BIGINT NOT NULL,
    plan_revision INTEGER NOT NULL,
    deployed_at TIMESTAMP WITH TIME ZONE NOT NULL,
    deployed_by VARCHAR(100) NOT NULL,
    method VARCHAR(10) NOT NULL CHECK (method IN ('MANUAL', 'AUTO'))
);
CREATE INDEX idx_deployment_plan_date ON deployment(plan_date, deployed_at);

CREATE TABLE sim_run (
    run_id VARCHAR(40) PRIMARY KEY,
    kind VARCHAR(10) NOT NULL CHECK (kind IN ('OPERATION', 'PREVIEW')),
    operation_id VARCHAR(40) UNIQUE,
    deployment_id VARCHAR(40) REFERENCES deployment(deployment_id),
    calc_id VARCHAR(80) NOT NULL,
    plan_date DATE NOT NULL,
    strategy_id VARCHAR(20) NOT NULL,
    rule_set_version VARCHAR(30) NOT NULL,
    params_json TEXT NOT NULL,
    required_order_ids_json TEXT NOT NULL,
    expected_kpi_json TEXT NOT NULL,
    plan_events_json TEXT NOT NULL,
    vehicles_json TEXT NOT NULL,
    status VARCHAR(20) NOT NULL CHECK (status IN ('READY', 'RUNNING', 'PAUSED', 'COMPLETED', 'STOPPED', 'FAILED')),
    stop_reason VARCHAR(40),
    created_at TIMESTAMP WITH TIME ZONE NOT NULL,
    started_at TIMESTAMP WITH TIME ZONE,
    ended_at TIMESTAMP WITH TIME ZONE,
    speed DOUBLE PRECISION NOT NULL DEFAULT 1,
    last_t DOUBLE PRECISION NOT NULL DEFAULT 0,
    last_seq INTEGER NOT NULL DEFAULT 0,
    last_report_at TIMESTAMP WITH TIME ZONE
);
CREATE INDEX idx_sim_run_plan_date ON sim_run(plan_date, kind);

-- Unreal이 보낸 실적 묶음. 같은 seq를 두 번 받으면 무시한다(docs/06 §5).
CREATE TABLE run_batch (
    run_id VARCHAR(40) NOT NULL REFERENCES sim_run(run_id) ON DELETE CASCADE,
    seq INTEGER NOT NULL CHECK (seq > 0),
    received_at TIMESTAMP WITH TIME ZONE NOT NULL,
    events_json TEXT NOT NULL,
    PRIMARY KEY (run_id, seq)
);
