package com.varion.cello.mes.common;

import java.util.Map;

/** 오류 응답 본문 (05 API 명세서 §1.2). */
public record ApiError(String code, String message, Map<String, Object> details) {

	public static ApiError of(String code, String message) {
		return new ApiError(code, message, Map.of());
	}
}
