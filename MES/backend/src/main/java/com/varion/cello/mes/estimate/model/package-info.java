/**
 * 빠른 추정 엔진의 입력 모델.
 *
 * <p>DB·Spring에 묶이지 않은 순수 자바 레코드다. 기준정보(차종, 셀, 표준시간, 운영 설정)와
 * 주문의 차량, 최적화로 바꿔 보는 값(레버)을 묶어 {@link com.varion.cello.mes.estimate.model.EstimateInput}
 * 하나로 엔진에 넘긴다. 규칙은 docs/01 §4 "시뮬레이션 공통 규칙"을 따른다.
 */
package com.varion.cello.mes.estimate.model;
