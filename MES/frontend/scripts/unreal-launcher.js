// 이 PC의 vite 개발 서버가 Unreal을 켠다. 웹은 실행 번호(runId)와 배속만 보내고, 실행 파일과 나머지 인자는 여기 고정돼 있다.
// KEEP이면 이 서버가 켜져 있는 동안 Unreal도 계속 켜 둔다(VITE_PS_URL이 있을 때). 스스로 꺼지면 다시 켜고, 창을 닫으면 ▶를 누를 때까지 둔다.
// 한 안이 끝나면 끄지 않고 맵만 새로 연다(웹이 RESET_KEY를 보낸다). Unreal은 WAIT라는 실행의 작업지시를 여기(/local/mes)에 계속 묻고, 웹에서 안을 고르면 그 실행의 작업지시를 준다.
// shortcut: Unreal이 새 실행을 스스로 받아 가면(/runs/active) 이 파일을 지운다.
import { execFile, spawn } from 'node:child_process'
import { readFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { promisify } from 'node:util'

const run = promisify(execFile)
const RUN_ID = /^R-\d{8}-\d{3,6}$/
const LOCAL_HOST = /^(localhost|127\.0\.0\.1|\[::1\]):\d+$/
const PROJECT = resolve(import.meta.dirname, '../../../UNREAL/CELLO.uproject')
// .env나 설정이 바뀌면 vite가 이 파일을 다시 읽는다. 켜 둔 Unreal을 잊지 않게 프로세스에 둔다
const state = (globalThis.celloUnreal ??= { child: null, runId: null })
const WAIT = 'WAIT'
const HOLD_MS = 4000 // Unreal은 5초 안에 답이 없으면 실패로 본다
// shortcut: 영상을 보는 동안 Unreal 메모리가 1분에 수 GB씩 늘어 PC가 멈출 수 있어서 계속 켜 두지 않는다. 그 문제가 풀리면 true로 바꾼다.
const KEEP = false
const KEEP_MS = 5000
const RESET_MS = 30_000 // 맵이 이 안에 다시 안 뜨면 Unreal을 새로 켠다
export const MAX_SPEED = 2400 // ACELLOFactoryRun의 MaxTimeScale

export const validRunId = (id) => typeof id === 'string' && RUN_ID.test(id)
/** 이 PC에서 연 이 웹만 켜고 끌 수 있다. 다른 사이트가 보낸 요청은 Origin이 다르다. */
export const sameOrigin = ({ host, origin }) => LOCAL_HOST.test(host ?? '') && origin === `http://${host}`

export const speedArg = (speed) => (Number.isFinite(speed) ? Math.min(MAX_SPEED, Math.max(1, speed)) : 60)

const alive = () => state.child != null && state.child.exitCode === null && state.child.signalCode === null

// 우리가 안 켠 Unreal(에디터 포함)이 있는지
async function otherUnreal() {
  const { stdout } = await run('tasklist', ['/FI', 'IMAGENAME eq UnrealEditor.exe', '/FO', 'CSV', '/NH'], { windowsHide: true })
  return [...stdout.matchAll(/^"UnrealEditor\.exe","(\d+)"/gim)].some(([, pid]) => !alive() || Number(pid) !== state.child.pid)
}

function engineDir() {
  const { InstallationList } = JSON.parse(readFileSync(join(process.env.ProgramData, 'Epic/UnrealEngineLauncher/LauncherInstalled.dat'), 'utf8'))
  const found = InstallationList.find((i) => i.AppName === 'UE_5.8')
  if (!found) throw new Error('Unreal Engine 5.8 없음')
  return found.InstallLocation
}

async function stop() {
  if (!alive()) return void (state.child = null)
  const closed = new Promise((done) => state.child.once('exit', done))
  state.child.kill()
  await closed
  state.child = null // 일부러 끈 것은 오류로 보지 않는다
}

async function open(speed) {
  const exe = join(engineDir(), 'Engine/Binaries/Win64/UnrealEditor.exe')
  await stop() // 끝난 실행의 창을 닫는다. 그래픽 메모리 때문에 하나만 켠다
  const child = spawn(exe, [PROJECT, '/Game/Maps/Dev/hong/L_Dev_hong_FactoryRun', '-game', '-RenderOffScreen', '-ForceRes', '-ResX=1920', '-ResY=1080', // 창을 띄우면 화면 배율 때문에 1280×720으로 떨어진다. 창 없이 그려야 1080p로 나간다
    `-CELLOMesUrl=http://localhost:${state.port}/local/mes`, `-CELLORunId=${WAIT}`, `-CELLOTimeScale=${speedArg(speed)}`,
    '-ini:Game:[/Script/CELLO.CELLOFactoryRun]:MesLoadAttempts=1000000', // 안을 고를 때까지 계속 묻게
    // 기본값 H264는 UE 5.8이 NVIDIA 인코더(D3D12)를 쓰는데, 영상을 보는 동안 메모리가 1분에 2GB쯤 늘고 돌아오지 않는다. VP8은 CPU로 압축해 늘지 않는다
    '-PixelStreamingEncoderCodec=VP8',
    '-PixelStreamingEncoderMaxQuality=70', // 없으면 1080p가 30 Mbps를 넘어 웹이 초당 20장쯤만 받는다. 70이면 3.5 Mbps쯤으로 55장 넘게 받는다(RTX 4050 노트북에서 잰 값)
    '-PixelStreamingDecoupleFramerate=true', // 없으면 그린 장면을 전부 보내서 웹이 정한 프레임(src/stream.js fpsFor)을 무시한다
    ...(process.env.CELLO_UNREAL_TEXT ? [] : ['-ExecCmds=DisableAllScreenMessages']), // Unreal 왼쪽 위 글자는 웹에 나오니 숨긴다. 보려면 CELLO_UNREAL_TEXT=1로 웹을 켠다
    '-PixelStreamingConnectionURL=ws://127.0.0.1:8888'], { detached: true, stdio: 'ignore' })
  await new Promise((ok, fail) => { child.once('spawn', ok); child.once('error', fail) })
  child.unref()
  Object.assign(state, { child, runId: null, openedAt: Date.now(), up: false, ready: false, resetAt: null, error: null, keep: KEEP })
}

// 5초마다: 꺼져 있으면 켜고, 하연이 연 편집기가 있으면 비켜 준다(그래픽 메모리 때문에 하나만 켠다)
async function keepOpen() {
  if (busy || !state.keep) return
  busy = true
  try {
    if (await otherUnreal()) {
      if (!state.runId) { await stop(); state.child = null }
    } else if (!alive()) {
      if (state.child?.exitCode === 0) state.keep = false // 사람이 창을 닫았다
      else if (state.child && (state.fails = (state.fails ?? 0) + 1) >= 3) {
        state.keep = false
        state.error = 'Unreal 3회 연속 꺼짐 · PC 메모리 확인'
      } else await open(MAX_SPEED)
    } else if (state.resetAt && !state.ready && Date.now() - state.resetAt > RESET_MS) await open(MAX_SPEED)
  } catch (e) {
    state.keep = false
    state.error = `Unreal을 켜지 못했어요: ${e.message}`
  } finally {
    busy = false
  }
}

const status = async () => ({
  runId: state.runId, keep: KEEP, alive: alive(), other: await otherUnreal(),
  up: alive() && Boolean(state.up), // 켜져서 영상을 볼 수 있다
  ready: alive() && Boolean(state.ready), // 맵까지 떠서 안을 받을 수 있다
  openingSec: alive() && !state.up ? Math.round((Date.now() - state.openedAt) / 1000) : null,
  error: state.error ?? (state.child && !alive() && state.child.exitCode !== 0 ? 'Unreal 꺼짐 · PC 메모리 부족 의심' : null),
})

/** Unreal이 부르는 서버 주소. WAIT를 고른 실행 번호로 바꿔 백엔드에 넘긴다. 고른 안이 없으면 null. */
export const mesPath = (url, runId) => {
  const m = /^\/runs\/WAIT\/(work-orders|layout|start|actuals|complete)$/.exec(url)
  return m && validRunId(runId) ? `/runs/${runId}/${m[1]}` : null
}

async function relay(req, res, mesUrl) {
  const send = (code, body) => res.writeHead(code, { 'Content-Type': 'application/json; charset=utf-8' }).end(body)
  // 브라우저는 Origin을 보낸다. 여기는 이 PC의 Unreal만 쓴다
  if (!LOCAL_HOST.test(req.headers.host ?? '') || req.headers.origin) return send(403, '{}')
  // 맵을 새로 여는 동안 끝난 안의 남은 보고가 다음 안에 섞이지 않게 한다
  if (req.url === `/runs/${WAIT}/work-orders`) Object.assign(state, { up: true, ready: true, fails: 0 })
  else if (!state.ready) return send(404, '{}')
  for (const until = Date.now() + HOLD_MS; !state.runId && Date.now() < until;) await new Promise((ok) => setTimeout(ok, 50))
  const path = mesPath(req.url, state.runId)
  if (!path) return send(404, '{}')
  const chunks = []
  for await (const c of req) chunks.push(c)
  const answer = await fetch(mesUrl + path, { method: req.method, headers: { 'Content-Type': 'application/json' }, body: req.method === 'GET' ? undefined : Buffer.concat(chunks) })
  const text = await answer.text()
  if (req.method === 'GET') state.error = answer.ok ? null : `작업지시를 받지 못했어요 (${answer.status})`
  return send(answer.status, path.endsWith('/work-orders') ? text.replace(`"runId":"${state.runId}"`, `"runId":"${WAIT}"`) : text)
}

async function readJson(req) {
  let text = ''
  for await (const chunk of req) {
    text += chunk
    if (text.length > 1000) return null
  }
  try { return JSON.parse(text) } catch { return null }
}

let busy = false // 두 번 눌러도 하나만 켜지게
async function handle(req) {
  if (!LOCAL_HOST.test(req.headers.host ?? '')) return [403, { message: '이 PC에서만 가능' }]
  if (req.method === 'GET') return [200, await status()]
  if (!sameOrigin(req.headers)) return [403, { message: '이 웹에서만 가능' }]
  if (!['PUT', 'POST', 'DELETE'].includes(req.method)) return [405, { message: '지원하지 않는 요청' }]
  if (busy) return [409, { message: 'Unreal 켜기·끄기 진행 중' }]
  busy = true
  try {
    if (req.method === 'DELETE') {
      state.keep = false
      await stop()
      return [200, { alive: false }]
    }
    const body = req.method === 'POST' ? await readJson(req) : null // PUT = 맵 새로 열기, POST = 이 안을 돌리기
    if (req.method === 'POST' && !validRunId(body?.runId)) return [400, { message: '실행 번호 오류' }]
    if (req.method === 'PUT') {
      if (alive()) Object.assign(state, { runId: null, ready: false, resetAt: Date.now() })
      return [200, await status()]
    }
    if (await otherUnreal()) return [409, { message: 'Unreal 이미 실행 중 · 닫고 재시도' }]
    // 맵을 새로 열지 못한 채 다른 안을 받으면 Unreal을 새로 켠다
    if (!alive() || state.runId) await open(body.speed)
    state.error = null
    state.runId = body.runId
    return [200, await status()]
  } finally {
    busy = false
  }
}

export function unrealLauncher(mesUrl) {
  return {
    name: 'cello-unreal-launcher',
    configureServer(server) {
      server.httpServer?.once('listening', () => { state.port = server.httpServer.address().port })
      if (server.config.env.VITE_PS_URL) {
        state.keep ??= KEEP
        clearInterval(state.timer) // 설정이 바뀌어 다시 불려도 하나만
        state.timer = setInterval(() => { if (state.port) keepOpen() }, KEEP_MS)
        state.timer.unref()
        if (!state.onExit) process.once('exit', state.onExit = () => alive() && state.child.kill())
      }
      server.middlewares.use('/local/mes', (req, res) => relay(req, res, mesUrl).catch((e) => {
        state.error = `백엔드에 연결하지 못했어요: ${e.message}`
        res.writeHead(502).end('{}')
      }))
      server.middlewares.use('/local/unreal', async (req, res) => {
        const [status, body] = await handle(req).catch((e) => [500, { message: `Unreal을 켜거나 끄지 못했어요: ${e.message}` }])
        res.writeHead(status, { 'Content-Type': 'application/json; charset=utf-8' }).end(JSON.stringify(body))
      })
    },
  }
}
