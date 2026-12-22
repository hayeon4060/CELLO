// 시험용: Unreal의 -CELLOStompProbe 연결을 받아 STOMP 연결·신호·Origin·레벨 전환 중 유지 여부를 판정한다.
// MES 서버와 DB 없이 혼자 돈다. 실행: node stomp-probe-server.mjs [포트, 기본 8099]
// 첫 연결부터 95초 동안 2초마다 알림을 보내고, 95초에 연결을 끊고, 110초에 연결은 둔 채 침묵한다. 150초에 결과를 낸다.
import { createHash } from 'node:crypto'
import { createServer } from 'node:http'

const port = Number(process.argv[2] ?? 8099)
const speed = Number(process.env.PROBE_SPEED ?? 1) // 이 도구를 시험할 때만 빨리 돌린다
const CUT = 95_000 / speed
const SILENT = 110_000 / speed
const END = 150_000 / speed
const BEAT = 3000 / speed

let started = 0
let current = null
let alertNo = 0
const alerts = new Map() // 번호 → { sentAt, count, delay }
const connections = []
const loads = []
let loading = null
let cutAt = 0
let silentAt = 0

const seconds = () => ((Date.now() - started) / 1000).toFixed(1).padStart(6)
const log = (text) => console.log(`${started ? seconds() : '   0.0'}초  ${text}`)

function textFrame(text) {
  const body = Buffer.from(text)
  const head = body.length < 126 ? Buffer.from([0x81, body.length]) : Buffer.from([0x81, 126, body.length >> 8, body.length & 255])
  return Buffer.concat([head, body])
}

// 받은 바이트에서 완성된 WebSocket 프레임을 떼어 낸다. 클라이언트 프레임은 항상 마스크되어 있다.
function takeFrame(connection) {
  const data = connection.buffer
  if (data.length < 2) return null
  let length = data[1] & 127
  let at = 2
  if (length === 126) {
    if (data.length < 4) return null
    length = data.readUInt16BE(2)
    at = 4
  } else if (length === 127) {
    if (data.length < 10) return null
    length = Number(data.readBigUInt64BE(2))
    at = 10
  }
  const masked = (data[1] & 128) !== 0
  const start = at + (masked ? 4 : 0)
  if (data.length < start + length) return null
  const body = Buffer.from(data.subarray(start, start + length))
  if (masked) for (let i = 0; i < length; i += 1) body[i] ^= data[at + (i % 4)]
  connection.buffer = data.subarray(start + length)
  return { fin: (data[0] & 128) !== 0, opcode: data[0] & 15, body }
}

function onStomp(connection, frame) {
  const [head, ...rest] = frame.replace(/^\n+/, '').split('\n\n')
  const command = head.split('\n')[0]
  const body = rest.join('\n\n')
  if (command === 'CONNECT' || command === 'STOMP') {
    connection.stomp = true
    connection.heartBeat = /heart-beat:(.*)/.exec(head)?.[1] ?? '없음'
    log(`STOMP CONNECT, 신호 간격 ${connection.heartBeat}`)
    connection.socket.write(textFrame(`CONNECTED\nversion:1.2\nheart-beat:${BEAT},${BEAT}\n\n\0`))
  } else if (command === 'SUBSCRIBE') {
    connection.subscribed = true
    log(`구독 ${/destination:(.*)/.exec(head)?.[1]}`)
  } else if (command === 'SEND') {
    const alert = alerts.get(Number(/"runId":"PROBE-(\d+)"/.exec(body)?.[1]))
    if (alert) {
      alert.count += 1
      alert.delay ??= Date.now() - alert.sentAt
      return
    }
    log(`Unreal: ${body}`)
    if (body.startsWith('레벨 열기 시작')) {
      loading = { connection }
    } else if (body.startsWith('레벨 열기 끝') && loading) {
      loads.push({ kept: loading.connection === connection, text: body })
      loading = null
    }
  }
}

function onData(connection, chunk) {
  const time = Date.now()
  connection.maxGap = Math.max(connection.maxGap, time - connection.lastAt)
  connection.lastAt = time
  connection.buffer = Buffer.concat([connection.buffer, chunk])
  for (let frame = takeFrame(connection); frame; frame = takeFrame(connection)) {
    if (frame.opcode === 8) return connection.socket.end()
    if (frame.opcode === 9) connection.socket.write(Buffer.concat([Buffer.from([0x8a, frame.body.length]), frame.body]))
    if (frame.opcode > 2) continue
    connection.message = Buffer.concat([connection.message, frame.body])
    if (!frame.fin) continue
    const text = connection.message.toString('utf8')
    connection.message = Buffer.alloc(0)
    if (text === '\n' || text === '\r\n') connection.beats += 1
    else if (text.endsWith('\0')) onStomp(connection, text.slice(0, -1))
    else {
      connection.broken = true
      log(`0 바이트로 끝나지 않은 프레임을 받았습니다: ${JSON.stringify(text.slice(0, 60))}`)
    }
  }
}

const server = createServer((request, response) => response.end('CELLO STOMP probe\n'))
server.on('upgrade', (request, socket) => {
  const first = started === 0
  if (first) started = Date.now()
  const origin = request.headers.origin ?? null
  const protocol = request.headers['sec-websocket-protocol'] ?? null
  log(`연결 ${connections.length + 1}번째: ${socket.remoteAddress}, 경로 ${request.url}, Origin ${origin ?? '없음'}, 프로토콜 ${protocol ?? '없음'}`)
  const accept = createHash('sha1').update(`${request.headers['sec-websocket-key']}258EAFA5-E914-47DA-95CA-C5AB0DC85B11`).digest('base64')
  socket.write(`HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ${accept}\r\n${protocol ? `Sec-WebSocket-Protocol: ${protocol.split(',')[0].trim()}\r\n` : ''}\r\n`)
  const connection = { socket, origin, buffer: Buffer.alloc(0), message: Buffer.alloc(0), at: Date.now(), lastAt: Date.now(), maxGap: 0, beats: 0, silent: false }
  connections.push(connection)
  current = connection
  socket.on('data', (chunk) => onData(connection, chunk))
  socket.on('error', () => {})
  socket.on('close', () => {
    connection.closedAt = Date.now()
    log('연결이 닫혔습니다')
  })
  if (first) schedule()
})

function schedule() {
  setInterval(() => {
    if (current.subscribed && !current.closedAt && !current.silent) current.socket.write(textFrame('\n'))
  }, BEAT)
  setInterval(() => {
    if (!current.subscribed || current.closedAt || current.silent) return
    alertNo += 1
    alerts.set(alertNo, { sentAt: Date.now(), count: 0 })
    current.socket.write(textFrame(`MESSAGE\ndestination:/topic/runs/active\nsubscription:0\nmessage-id:${alertNo}\n\n{"runId":"PROBE-${alertNo}","status":"READY"}\0`))
  }, 2000 / speed)
  setTimeout(() => {
    log('시험: 연결을 끊습니다')
    cutAt = Date.now()
    current.socket.destroy()
  }, CUT)
  setTimeout(() => {
    log('시험: 연결은 두고 아무것도 보내지 않습니다')
    silentAt = Date.now()
    current.silent = true
  }, SILENT)
  setTimeout(finish, END)
}

function recovered(since) {
  const next = connections.find((connection) => connection.at >= since && connection.subscribed)
  return next ? (next.at - since) / 1000 : null
}

function finish() {
  const main = connections.find((connection) => connection.subscribed)
  // 끊기 직전에 보낸 알림은 연결과 함께 사라질 수 있어 뺀다
  const counted = [...alerts.values()].filter((alert) => alert.sentAt < cutAt - 5000 / speed)
  const missed = counted.filter((alert) => alert.count === 0).length
  const doubled = counted.filter((alert) => alert.count > 1).length
  const delays = counted.flatMap((alert) => alert.delay ?? []).sort((a, b) => a - b)
  const pick = (ratio) => delays[Math.min(delays.length - 1, Math.ceil(delays.length * ratio) - 1)]
  const cut = recovered(cutAt)
  const silent = recovered(silentAt)
  const origin = connections[0].origin
  const rows = [
    ['STOMP 연결과 구독', Boolean(main) && !connections.some((connection) => connection.broken), main ? '' : '구독까지 오지 못함'],
    ['연결 확인 신호', Boolean(main?.beats) && main.maxGap < 9000 / speed, `받은 신호 ${main?.beats ?? 0}번, 가장 긴 침묵 ${((main?.maxGap ?? 0) / 1000).toFixed(1)}초(9초 미만이어야 함)`],
    ['레벨 전환 중 연결 유지', loads.length >= 5 && loads.every((load) => load.kept), `${loads.filter((load) => load.kept).length}/${loads.length}번 유지(5번 이상 필요)`],
    ['알림 누락·중복 없음', counted.length > 0 && missed === 0 && doubled === 0, `보낸 ${counted.length}개, 누락 ${missed}, 중복 ${doubled}`],
    ['끊긴 뒤 재연결', cut !== null && cut <= 5, cut === null ? '재연결 없음' : `${cut.toFixed(1)}초(5초 이하)`],
    ['침묵 뒤 재연결', silent !== null && silent <= 15, silent === null ? '재연결 없음' : `${silent.toFixed(1)}초(15초 이하)`],
  ]
  console.log('\n===== 결과 =====')
  for (const [name, ok, note] of rows) console.log(`${ok ? '통과' : '실패'}  ${name}${note ? `: ${note}` : ''}`)
  const local = origin === null || /^http:\/\/(localhost|127\.0\.0\.1)(:\d+)?$/.test(origin)
  console.log(`확인  Origin: ${origin ?? '없음'} → 기본 설정의 MES 서버는 ${local ? '받습니다' : '403으로 거절하므로 CELLO_ALLOWED_ORIGIN_PATTERNS에 추가해야 합니다'}`)
  if (delays.length) console.log(`참고  알림 왕복(감지 지연 아님): 중앙 ${pick(0.5)}ms, p95 ${pick(0.95)}ms, 최대 ${delays.at(-1)}ms`)
  process.exit(rows.every(([, ok]) => ok) ? 0 : 1)
}

server.listen(port, () => console.log(`ws://<이 PC의 주소>:${port}/ws 에서 Unreal을 기다립니다`))
