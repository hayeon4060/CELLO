package com.varion.cello.mes.run;

import static org.assertj.core.api.Assertions.assertThat;

import java.util.List;
import java.util.Map;
import java.util.concurrent.BlockingQueue;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;

import org.junit.jupiter.api.Test;
import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.boot.test.web.server.LocalServerPort;
import org.springframework.test.annotation.DirtiesContext;
import org.springframework.web.client.RestClient;
import org.springframework.web.socket.TextMessage;
import org.springframework.web.socket.WebSocketHttpHeaders;
import org.springframework.web.socket.WebSocketSession;
import org.springframework.web.socket.client.standard.StandardWebSocketClient;
import org.springframework.web.socket.handler.TextWebSocketHandler;

/** Unreal이 받는 실행 변경 알림. Unreal과 같이 STOMP 프레임을 직접 주고받는다. */
@SpringBootTest(webEnvironment = SpringBootTest.WebEnvironment.RANDOM_PORT)
@DirtiesContext(classMode = DirtiesContext.ClassMode.AFTER_CLASS)
class RunFeedTests {
	@LocalServerPort int port;

	@Test
	void tellsUnrealAfterTheRunIsSaved() throws Exception {
		RestClient api = RestClient.create("http://localhost:" + port);
		api.post().uri("/api/production-plans/import").body(Map.of("planDate", "2026-12-22")).retrieve().toBodilessEntity();
		String calcId = (String) api.post().uri("/api/production-plans/2026-12-22/calculations").body(Map.of()).retrieve()
				.body(Map.class).get("calcId");

		BlockingQueue<String> frames = new LinkedBlockingQueue<>();
		WebSocketHttpHeaders headers = new WebSocketHttpHeaders();
		headers.setSecWebSocketProtocol(List.of("v12.stomp"));
		try (WebSocketSession unreal = new StandardWebSocketClient().execute(new TextWebSocketHandler() {
			@Override
			protected void handleTextMessage(WebSocketSession session, TextMessage message) {
				if (!message.getPayload().isBlank()) frames.add(message.getPayload());
			}
		}, headers, java.net.URI.create("ws://localhost:" + port + "/ws")).get(5, TimeUnit.SECONDS)) {
			unreal.sendMessage(new TextMessage("CONNECT\naccept-version:1.2\nhost:cello\nheart-beat:3000,3000\n\n\0"));
			assertThat(frames.poll(5, TimeUnit.SECONDS)).startsWith("CONNECTED").contains("heart-beat:3000,3000");
			unreal.sendMessage(new TextMessage("SUBSCRIBE\nid:0\ndestination:/topic/runs/active\n\n\0"));
			Thread.sleep(300); // 구독에는 응답이 없다

			String first = preview(api, calcId, "FIFO");
			assertThat(next(frames)).contains(first, "READY");
			// 알림을 받았을 때는 이미 저장돼 있어야 한다
			assertThat(api.get().uri("/api/runs/active").retrieve().body(Map.class).get("runId")).isEqualTo(first);

			String second = preview(api, calcId, "MAKESPAN");
			assertThat(next(frames)).contains(second, "READY");
			assertThat(api.get().uri("/api/runs/active").retrieve().body(Map.class).get("runId")).isEqualTo(second);

			api.post().uri("/api/runs/" + second + "/complete").body(Map.of("status", "aborted")).retrieve().toBodilessEntity();
			assertThat(next(frames)).contains(second, "STOPPED");
			assertThat(api.get().uri("/api/runs/active").retrieve().toBodilessEntity().getStatusCode().value()).isEqualTo(204);
		}
	}

	private static String next(BlockingQueue<String> frames) throws InterruptedException {
		String frame = frames.poll(5, TimeUnit.SECONDS);
		assertThat(frame).startsWith("MESSAGE").contains("/topic/runs/active");
		return frame;
	}

	private static String preview(RestClient api, String calcId, String strategyId) {
		return (String) api.post().uri("/api/previews").body(Map.of("calcId", calcId, "strategyId", strategyId,
				"ruleSetVersion", "0.5.0-draft", "params", Map.of(), "requiredOrderIds", List.of())).retrieve().body(Map.class).get("runId");
	}
}
