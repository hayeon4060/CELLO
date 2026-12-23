package com.varion.cello.mes.common;

import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.atomic.AtomicLong;

import org.springframework.messaging.Message;
import org.springframework.messaging.MessageChannel;
import org.springframework.messaging.simp.SimpMessageType;
import org.springframework.messaging.simp.stomp.StompHeaderAccessor;
import org.springframework.messaging.support.ChannelInterceptor;
import org.springframework.stereotype.Component;

/** Only STOMP sessions identified as Unreal can update Unreal's connection age. */
@Component
public class UnrealHeartbeatTracker implements ChannelInterceptor {
	private final Set<String> unrealSessions = ConcurrentHashMap.newKeySet();
	private final AtomicLong lastHeartbeatNanos = new AtomicLong();

	@Override
	public Message<?> preSend(Message<?> message, MessageChannel channel) {
		StompHeaderAccessor headers = StompHeaderAccessor.wrap(message);
		String sessionId = headers.getSessionId();
		if (sessionId == null) return message;
		SimpMessageType type = headers.getMessageType();
		if (type == SimpMessageType.CONNECT
				&& "unreal".equalsIgnoreCase(headers.getFirstNativeHeader("x-cello-client"))) {
			unrealSessions.add(sessionId);
		} else if (type == SimpMessageType.HEARTBEAT && unrealSessions.contains(sessionId)) {
			lastHeartbeatNanos.set(System.nanoTime());
		} else if (type == SimpMessageType.DISCONNECT) {
			unrealSessions.remove(sessionId);
		}
		return message;
	}

	public Long silentSec() {
		long seen = lastHeartbeatNanos.get();
		return seen == 0 ? null : (System.nanoTime() - seen) / 1_000_000_000L;
	}
}
