-- 배포·실행이 계산 때의 작업지시와 레이아웃을 그대로 쓰게 한다. 나중에 기준정보를 바꿔도 달라지지 않는다. 예전 행은 NULL이고 지금 값을 쓴다.
ALTER TABLE deployment ADD COLUMN workorder_json TEXT;
ALTER TABLE deployment ADD COLUMN layout_json TEXT;
ALTER TABLE sim_run ADD COLUMN workorder_json TEXT;
ALTER TABLE sim_run ADD COLUMN layout_json TEXT;
