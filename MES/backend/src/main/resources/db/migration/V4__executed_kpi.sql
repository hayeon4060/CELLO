-- 예상 KPI와 실행 KPI를 같은 필드로 비교하기 위한 칸 (docs/11 §5). V3 이전에 만든 행은 값이 없으므로 모두 NULL을 허용한다.

-- 예상 KPI를 계산한 시각과 그때 입력(주문·기준정보)의 지문
ALTER TABLE deployment ADD COLUMN calculated_at TIMESTAMP WITH TIME ZONE;
ALTER TABLE deployment ADD COLUMN input_hash VARCHAR(64);

ALTER TABLE sim_run ADD COLUMN calculated_at TIMESTAMP WITH TIME ZONE;
ALTER TABLE sim_run ADD COLUMN input_hash VARCHAR(64);
-- 실적 사건으로 계산한 KPI. 필드 이름은 expected_kpi_json과 같다. 실행이 끝날 때 채운다
ALTER TABLE sim_run ADD COLUMN executed_kpi_json TEXT;
