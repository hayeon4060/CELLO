-- 납기에 늦는 안을 사람이 승인하고 배포했을 때의 예상 지연 대수. 승인한 사람과 시각은 deployed_by, deployed_at이다. 승인이 필요 없던 배포는 NULL이다.
ALTER TABLE deployment ADD COLUMN approved_late_count INTEGER;
