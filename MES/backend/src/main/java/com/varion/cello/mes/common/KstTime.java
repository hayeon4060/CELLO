package com.varion.cello.mes.common;

import java.sql.ResultSet;
import java.sql.SQLException;
import java.time.OffsetDateTime;
import java.time.ZoneOffset;

/** DB 시각을 한국 시간으로 읽는다. PostgreSQL 드라이버는 저장한 오프셋과 상관없이 UTC로 돌려준다. */
public final class KstTime {
	private KstTime() {}

	public static OffsetDateTime read(ResultSet rs, String column) throws SQLException {
		OffsetDateTime value = rs.getObject(column, OffsetDateTime.class);
		return value == null ? null : value.withOffsetSameInstant(ZoneOffset.ofHours(9));
	}
}
