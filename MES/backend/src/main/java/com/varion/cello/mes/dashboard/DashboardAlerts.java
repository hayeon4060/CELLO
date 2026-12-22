package com.varion.cello.mes.dashboard;

import java.time.ZoneId;
import java.time.ZonedDateTime;
import java.time.format.DateTimeFormatter;
import java.util.ArrayDeque;
import java.util.Deque;
import java.util.List;

import org.springframework.messaging.simp.SimpMessagingTemplate;
import org.springframework.stereotype.Component;

/**
 * ERP 자동 수신 알림 목록. 새 알림은 /topic/alerts로도 보낸다. 운영 알림은 RunService가 실적에서 만든다.
 * shortcut: 서버 메모리에만 두어 재시작하면 사라진다. 운영 실행 실적(Unreal)이 들어와 알림이 많아지면 DB 테이블로 옮긴다.
 */
@Component
public class DashboardAlerts {

	public record Alert(String id, String kind, String at, String text, String lineId) {}

	static final int MAX = 100;
	private static final ZoneId KOREA = ZoneId.of("Asia/Seoul");
	private static final DateTimeFormatter HH_MM = DateTimeFormatter.ofPattern("HH:mm");

	private final SimpMessagingTemplate messaging;
	private final Deque<Alert> recent = new ArrayDeque<>();
	private long seq;

	public DashboardAlerts(SimpMessagingTemplate messaging) {
		this.messaging = messaging;
	}

	public Alert add(String kind, String text, String lineId) {
		Alert alert;
		synchronized (this) {
			alert = new Alert("ERP-" + ++seq, kind, ZonedDateTime.now(KOREA).format(HH_MM), text, lineId);
			recent.addFirst(alert);
			while (recent.size() > MAX) recent.removeLast();
		}
		messaging.convertAndSend("/topic/alerts", (Object) alert);
		return alert;
	}

	/** 최근 것부터 limit개. */
	public synchronized List<Alert> recent(int limit) {
		return recent.stream().limit(limit).toList();
	}
}
