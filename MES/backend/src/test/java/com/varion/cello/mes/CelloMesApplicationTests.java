package com.varion.cello.mes;

import static org.assertj.core.api.Assertions.assertThat;

import java.util.Map;

import org.junit.jupiter.api.Test;
import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.boot.test.context.SpringBootTest;
import org.springframework.boot.test.web.server.LocalServerPort;
import org.springframework.http.HttpHeaders;
import org.springframework.http.ResponseEntity;
import org.springframework.web.client.RestClient;

@SpringBootTest(webEnvironment = SpringBootTest.WebEnvironment.RANDOM_PORT)
class CelloMesApplicationTests {

	@LocalServerPort
	int port;

	@Test
	void healthEndpointResponds() {
		Map<?, ?> body = RestClient.create("http://localhost:" + port)
			.get().uri("/api/health").retrieve().body(Map.class);
		assertThat(body.get("status")).isEqualTo("UP");
		assertThat(body.get("database")).isEqualTo("UP");
	}

	@Test
	void localFrontendOriginIsAllowed() {
		ResponseEntity<Map> response = RestClient.create("http://localhost:" + port)
			.get().uri("/api/health")
			.header(HttpHeaders.ORIGIN, "http://localhost:5173")
			.retrieve().toEntity(Map.class);
		assertThat(response.getHeaders().getFirst(HttpHeaders.ACCESS_CONTROL_ALLOW_ORIGIN))
			.isEqualTo("http://localhost:5173");
	}
}
