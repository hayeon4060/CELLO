package com.varion.cello.mes.common;

import static org.assertj.core.api.Assertions.assertThatThrownBy;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;

import org.junit.jupiter.api.Test;
import org.springframework.messaging.simp.SimpMessagingTemplate;
import org.springframework.transaction.support.TransactionSynchronization;
import org.springframework.transaction.support.TransactionSynchronizationManager;

class AfterCommitNotificationsTests {
	@Test
	void sendsOnlyAfterCommitAndNotAfterRollback() {
		SimpMessagingTemplate messaging = mock(SimpMessagingTemplate.class);
		AfterCommitNotifications notifications = new AfterCommitNotifications(messaging);
		Object committed = new Object();
		Object rolledBack = new Object();

		assertThatThrownBy(() -> notifications.send("/topic/runs/active", committed))
				.isInstanceOf(IllegalStateException.class);

		TransactionSynchronizationManager.setActualTransactionActive(true);
		TransactionSynchronizationManager.initSynchronization();
		try {
			notifications.send("/topic/runs/active", committed);
			verify(messaging, never()).convertAndSend("/topic/runs/active", committed);
			for (TransactionSynchronization callback : TransactionSynchronizationManager.getSynchronizations()) {
				callback.afterCommit();
			}
			verify(messaging).convertAndSend("/topic/runs/active", committed);
		} finally {
			TransactionSynchronizationManager.clear();
		}

		TransactionSynchronizationManager.setActualTransactionActive(true);
		TransactionSynchronizationManager.initSynchronization();
		try {
			notifications.send("/topic/runs/active", rolledBack);
			verify(messaging, never()).convertAndSend("/topic/runs/active", rolledBack);
		} finally {
			TransactionSynchronizationManager.clear();
		}
	}
}
