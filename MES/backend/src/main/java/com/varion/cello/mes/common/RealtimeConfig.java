package com.varion.cello.mes.common;

import org.springframework.beans.factory.annotation.Qualifier;
import org.springframework.beans.factory.annotation.Value;
import org.springframework.context.annotation.Configuration;
import org.springframework.context.annotation.Lazy;
import org.springframework.messaging.simp.config.MessageBrokerRegistry;
import org.springframework.scheduling.TaskScheduler;
import org.springframework.web.socket.config.annotation.EnableWebSocketMessageBroker;
import org.springframework.web.socket.config.annotation.StompEndpointRegistry;
import org.springframework.web.socket.config.annotation.WebSocketMessageBrokerConfigurer;

@Configuration
@EnableWebSocketMessageBroker
public class RealtimeConfig implements WebSocketMessageBrokerConfigurer {

	private static final long HEARTBEAT_MS = 3000;

	private final String[] allowedOriginPatterns;
	private final TaskScheduler scheduler;

	public RealtimeConfig(@Value("${cello.cors.allowed-origin-patterns}") String[] allowedOriginPatterns,
			@Lazy @Qualifier("messageBrokerTaskScheduler") TaskScheduler scheduler) {
		this.allowedOriginPatterns = allowedOriginPatterns;
		this.scheduler = scheduler;
	}

	@Override
	public void registerStompEndpoints(StompEndpointRegistry registry) {
		registry.addEndpoint("/ws").setAllowedOriginPatterns(allowedOriginPatterns);
	}

	@Override
	public void configureMessageBroker(MessageBrokerRegistry registry) {
		// 신호를 주고받아야 다른 PC의 Unreal이 소리 없이 끊긴 연결을 알아챈다
		registry.enableSimpleBroker("/topic").setHeartbeatValue(new long[] { HEARTBEAT_MS, HEARTBEAT_MS }).setTaskScheduler(scheduler);
		registry.setApplicationDestinationPrefixes("/app");
	}
}
