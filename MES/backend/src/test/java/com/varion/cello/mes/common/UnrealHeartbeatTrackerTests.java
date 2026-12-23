package com.varion.cello.mes.common;

import static org.assertj.core.api.Assertions.assertThat;
import static org.mockito.Mockito.mock;

import org.junit.jupiter.api.Test;
import org.springframework.messaging.Message;
import org.springframework.messaging.MessageChannel;
import org.springframework.messaging.simp.SimpMessageHeaderAccessor;
import org.springframework.messaging.simp.SimpMessageType;
import org.springframework.messaging.simp.stomp.StompCommand;
import org.springframework.messaging.simp.stomp.StompHeaderAccessor;
import org.springframework.messaging.support.MessageBuilder;

class UnrealHeartbeatTrackerTests {
	private final MessageChannel channel = mock(MessageChannel.class);

	@Test
	void countsOnlyHeartbeatsFromIdentifiedUnrealSessions() {
		UnrealHeartbeatTracker tracker = new UnrealHeartbeatTracker();
		tracker.preSend(connect("web", null), channel);
		tracker.preSend(heartbeat("web"), channel);
		tracker.preSend(connect("unreal", "unreal"), channel);
		assertThat(tracker.silentSec()).isNull();
		tracker.preSend(heartbeat("unreal"), channel);
		assertThat(tracker.silentSec()).isEqualTo(0L);
	}

	private static Message<byte[]> connect(String sessionId, String client) {
		StompHeaderAccessor headers = StompHeaderAccessor.create(StompCommand.CONNECT);
		headers.setSessionId(sessionId);
		if (client != null) headers.setNativeHeader("x-cello-client", client);
		return MessageBuilder.createMessage(new byte[0], headers.getMessageHeaders());
	}

	private static Message<byte[]> heartbeat(String sessionId) {
		SimpMessageHeaderAccessor headers = SimpMessageHeaderAccessor.create(SimpMessageType.HEARTBEAT);
		headers.setSessionId(sessionId);
		return MessageBuilder.createMessage(new byte[0], headers.getMessageHeaders());
	}
}
