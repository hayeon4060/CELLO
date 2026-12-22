import react from '@vitejs/plugin-react'
import { defineConfig } from 'vite'
import { unrealLauncher } from './scripts/unreal-launcher.js'

// 백엔드(Spring Boot)는 8080. 다른 포트로 켰으면 환경 변수 CELLO_BACKEND=localhost:8081
const backend = process.env.CELLO_BACKEND ?? 'localhost:8080'

export default defineConfig({
  plugins: [react(), unrealLauncher(`http://${backend}/api`)],
  // VITE_USE_MOCK=false 일 때만 실제로 탄다. /ws = STOMP
  server: { proxy: { '/api': `http://${backend}`, '/ws': { target: `ws://${backend}`, ws: true } } },
})
