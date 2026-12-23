-- 로그인 계정과 무관하게 공장 전체가 공유하는 스케줄 계산 조건 한 건.
CREATE TABLE schedule_rules (
    id SMALLINT PRIMARY KEY CHECK (id = 1),
    value_json TEXT NOT NULL,
    updated_at TIMESTAMP WITH TIME ZONE NOT NULL
);
