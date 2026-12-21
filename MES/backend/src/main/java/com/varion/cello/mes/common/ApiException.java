package com.varion.cello.mes.common;

import org.springframework.http.HttpStatus;

/** 서비스에서 던지면 {@link GlobalExceptionHandler}가 {@link ApiError}로 바꿔 응답한다. */
public class ApiException extends RuntimeException {

	private final HttpStatus status;
	private final String code;

	public ApiException(HttpStatus status, String code, String message) {
		super(message);
		this.status = status;
		this.code = code;
	}

	public static ApiException notFound(String what, String id) {
		return new ApiException(HttpStatus.NOT_FOUND, what.toUpperCase() + "_NOT_FOUND", what + " 없음: " + id);
	}

	public static ApiException invalidState(String message) {
		return new ApiException(HttpStatus.CONFLICT, "INVALID_STATE", message);
	}

	public static ApiException busy(String message) {
		return new ApiException(HttpStatus.CONFLICT, "BUSY", message);
	}

	public HttpStatus status() {
		return status;
	}

	public String code() {
		return code;
	}
}
