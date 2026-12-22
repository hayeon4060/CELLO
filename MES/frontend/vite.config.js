import react from '@vitejs/plugin-react'
import { defineConfig } from 'vite'

export default defineConfig({
  plugins: [react()],
  // 백엔드(Spring Boot)는 8080. VITE_USE_MOCK=false 일 때만 실제로 탄다. /ws = STOMP
  server: { proxy: { '/api': 'http://localhost:8080', '/ws': { target: 'ws://localhost:8080', ws: true } } },
})
