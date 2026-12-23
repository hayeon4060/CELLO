package com.varion.cello.mes.common;

import org.springframework.messaging.simp.SimpMessagingTemplate;
import org.springframework.stereotype.Component;
import org.springframework.transaction.support.TransactionSynchronization;
import org.springframework.transaction.support.TransactionSynchronizationManager;

/** Send websocket notifications only after the database transaction has committed. */
@Component
public class AfterCommitNotifications {
	private final SimpMessagingTemplate messaging;

	public AfterCommitNotifications(SimpMessagingTemplate messaging) {
		this.messaging = messaging;
	}

	public void send(String destination, Object payload) {
		if (!TransactionSynchronizationManager.isActualTransactionActive()
				|| !TransactionSynchronizationManager.isSynchronizationActive()) {
			throw new IllegalStateException("A transaction is required for run notifications");
		}
		TransactionSynchronizationManager.registerSynchronization(new TransactionSynchronization() {
			@Override
			public void afterCommit() {
				messaging.convertAndSend(destination, payload);
			}
		});
	}
}
