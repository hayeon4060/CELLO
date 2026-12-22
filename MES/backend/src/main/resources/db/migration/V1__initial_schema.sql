CREATE TABLE master_version (
    singleton_id SMALLINT PRIMARY KEY,
    master_version BIGINT NOT NULL,
    saved_at TIMESTAMP WITH TIME ZONE NOT NULL,
    saved_by VARCHAR(100) NOT NULL,
    CONSTRAINT master_version_singleton CHECK (singleton_id = 1)
);

CREATE TABLE vehicle_model (
    model VARCHAR(10) PRIMARY KEY,
    name VARCHAR(100) NOT NULL,
    powertrain VARCHAR(10) NOT NULL CHECK (powertrain IN ('EV', 'HEV'))
);

CREATE TABLE model_process_flow (
    model VARCHAR(10) NOT NULL REFERENCES vehicle_model(model) ON DELETE CASCADE,
    position SMALLINT NOT NULL,
    cell_type VARCHAR(10) NOT NULL,
    PRIMARY KEY (model, position),
    UNIQUE (model, cell_type)
);

CREATE TABLE model_option (
    model VARCHAR(10) NOT NULL REFERENCES vehicle_model(model) ON DELETE CASCADE,
    option_code VARCHAR(20) NOT NULL,
    PRIMARY KEY (model, option_code)
);

CREATE TABLE standard_base_time (
    model VARCHAR(10) NOT NULL REFERENCES vehicle_model(model) ON DELETE CASCADE,
    cell_type VARCHAR(10) NOT NULL,
    seconds INTEGER NOT NULL CHECK (seconds > 0),
    PRIMARY KEY (model, cell_type)
);

CREATE TABLE standard_option_time (
    option_code VARCHAR(20) NOT NULL,
    cell_type VARCHAR(10) NOT NULL,
    model VARCHAR(10) NOT NULL DEFAULT '*',
    seconds INTEGER NOT NULL,
    PRIMARY KEY (option_code, cell_type, model)
);

CREATE TABLE cell_type_config (
    cell_type VARCHAR(10) PRIMARY KEY,
    name VARCHAR(100) NOT NULL,
    cell_count INTEGER NOT NULL CHECK (cell_count > 0),
    column_no INTEGER NOT NULL CHECK (column_no > 0),
    default_buffer INTEGER NOT NULL CHECK (default_buffer >= 0),
    same_powertrain_seconds INTEGER NOT NULL CHECK (same_powertrain_seconds >= 0),
    diff_powertrain_seconds INTEGER NOT NULL CHECK (diff_powertrain_seconds >= 0)
);

CREATE TABLE operation_config (
    singleton_id SMALLINT PRIMARY KEY,
    agv_count INTEGER NOT NULL CHECK (agv_count > 0),
    agv_speed_mps DOUBLE PRECISION NOT NULL CHECK (agv_speed_mps > 0),
    work_time_variation_pct INTEGER NOT NULL,
    random_seed BIGINT NOT NULL,
    buffer_size INTEGER NOT NULL,
    select_deadline VARCHAR(5) NOT NULL,
    default_objective VARCHAR(20) NOT NULL,
    balance_beta DOUBLE PRECISION NOT NULL,
    setup_weight DOUBLE PRECISION NOT NULL,
    CONSTRAINT operation_config_singleton CHECK (singleton_id = 1)
);

CREATE TABLE operation_shift (
    position SMALLINT PRIMARY KEY,
    start_time VARCHAR(5) NOT NULL,
    end_time VARCHAR(5) NOT NULL
);

CREATE TABLE production_plan (
    plan_date DATE PRIMARY KEY,
    revision INTEGER NOT NULL CHECK (revision > 0),
    received_at TIMESTAMP WITH TIME ZONE NOT NULL
);

CREATE TABLE production_plan_line (
    plan_date DATE NOT NULL REFERENCES production_plan(plan_date) ON DELETE CASCADE,
    line_id VARCHAR(100) NOT NULL,
    model VARCHAR(10) NOT NULL REFERENCES vehicle_model(model),
    qty INTEGER NOT NULL CHECK (qty > 0),
    due_date DATE NOT NULL,
    due_at TIMESTAMP WITH TIME ZONE,
    status VARCHAR(30) NOT NULL,
    completed INTEGER NOT NULL DEFAULT 0 CHECK (completed >= 0),
    needs_replan BOOLEAN NOT NULL DEFAULT FALSE,
    PRIMARY KEY (plan_date, line_id)
);

CREATE TABLE production_plan_line_option (
    plan_date DATE NOT NULL,
    line_id VARCHAR(100) NOT NULL,
    position SMALLINT NOT NULL,
    option_code VARCHAR(20) NOT NULL,
    PRIMARY KEY (plan_date, line_id, position),
    FOREIGN KEY (plan_date, line_id) REFERENCES production_plan_line(plan_date, line_id) ON DELETE CASCADE
);

CREATE TABLE production_vehicle (
    plan_date DATE NOT NULL,
    line_id VARCHAR(100) NOT NULL,
    position INTEGER NOT NULL,
    vehicle_id VARCHAR(120) NOT NULL,
    PRIMARY KEY (plan_date, line_id, position),
    UNIQUE (plan_date, vehicle_id),
    FOREIGN KEY (plan_date, line_id) REFERENCES production_plan_line(plan_date, line_id) ON DELETE CASCADE
);

CREATE INDEX idx_production_plan_line_model ON production_plan_line(model);
CREATE INDEX idx_production_plan_line_due_date ON production_plan_line(due_date);
