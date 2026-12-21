package com.varion.cello.mes;

import org.springframework.boot.SpringApplication;
import org.springframework.boot.autoconfigure.SpringBootApplication;
import org.springframework.scheduling.annotation.EnableScheduling;

@SpringBootApplication
@EnableScheduling
public class CelloMesApplication {

	public static void main(String[] args) {
		SpringApplication.run(CelloMesApplication.class, args);
	}
}
