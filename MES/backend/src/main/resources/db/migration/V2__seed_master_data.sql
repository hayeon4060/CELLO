INSERT INTO master_version VALUES (1, 1, CURRENT_TIMESTAMP, 'SYSTEM');

INSERT INTO vehicle_model (model, name, powertrain) VALUES
('A', '중형 SUV', 'HEV'), ('B', '중형 전기 SUV', 'EV'), ('C', '소형 EV', 'EV'),
('D', '준중형 세단', 'HEV'), ('E', '중형 SUV 7인승', 'HEV'), ('F', '고성능 전기 SUV', 'EV'),
('G', '소형 하이브리드 SUV', 'HEV'), ('H', '준중형 전기 세단', 'EV');

INSERT INTO model_process_flow (model, position, cell_type)
SELECT m.model, f.position, f.cell_type
FROM vehicle_model m
CROSS JOIN (VALUES (1, 'TR'), (2, 'CM'), (3, 'FX'), (4, 'FN'), (5, 'IN')) f(position, cell_type);

INSERT INTO model_option (model, option_code)
SELECT m.model, o.option_code
FROM vehicle_model m
CROSS JOIN (VALUES ('ADAS'), ('SUNROOF'), ('SEAT')) o(option_code);

INSERT INTO standard_base_time (model, cell_type, seconds) VALUES
('A','TR',1800),('A','CM',1680),('A','FX',900),('A','FN',1440),('A','IN',1080),
('B','TR',1920),('B','CM',1920),('B','FX',960),('B','FN',1320),('B','IN',1080),
('C','TR',1560),('C','CM',1560),('C','FX',840),('C','FN',1200),('C','IN',960),
('D','TR',1980),('D','CM',1740),('D','FX',1020),('D','FN',1560),('D','IN',1140),
('E','TR',2040),('E','CM',1800),('E','FX',960),('E','FN',1680),('E','IN',1080),
('F','TR',2040),('F','CM',2160),('F','FX',1080),('F','FN',1440),('F','IN',1200),
('G','TR',1620),('G','CM',1500),('G','FX',780),('G','FN',1260),('G','IN',1020),
('H','TR',2100),('H','CM',1860),('H','FX',1200),('H','FN',1500),('H','IN',1200);

INSERT INTO standard_option_time (option_code, cell_type, model, seconds) VALUES
('ADAS','FX','*',600), ('ADAS','IN','*',240), ('SUNROOF','TR','*',360), ('SEAT','FN','*',240);

INSERT INTO cell_type_config VALUES
('TR','트림',3,1,3,0,0), ('CM','샤시 메리지',2,2,3,300,600),
('FX','유연',3,3,3,360,360), ('FN','파이널',2,4,3,0,0), ('IN','검차',2,5,3,0,0);

INSERT INTO operation_config VALUES (1, 12, 0.4, 0, 42, 3, '05:50', 'MAKESPAN', 1.0, 1000.0);
INSERT INTO operation_shift VALUES (1, '06:00', '14:00'), (2, '14:00', '22:00');
