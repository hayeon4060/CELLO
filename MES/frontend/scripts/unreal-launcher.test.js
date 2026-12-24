import assert from 'node:assert/strict'
import { test } from 'node:test'
import { MAX_SPEED, mesPath, sameOrigin, speedArg, validRunId } from './unreal-launcher.js'

test('실행 번호 모양만 통과한다', () => {
  assert.equal(validRunId('R-20261215-058'), true)
  for (const bad of ['', null, 'R-20261215-058 -ExecCmds=quit', 'R-20261215-058\n', '../R-20261215-058', ['R-20261215-058']]) assert.equal(validRunId(bad), false)
})

test('이 PC에서 연 같은 웹만 켤 수 있다', () => {
  assert.equal(sameOrigin({ host: 'localhost:5190', origin: 'http://localhost:5190' }), true)
  for (const h of [{ host: 'localhost:5190' }, { host: 'localhost:5190', origin: 'https://evil.example' }, { host: 'evil.example:5190', origin: 'http://evil.example:5190' }]) assert.equal(sameOrigin(h), false)
})

test('Unreal이 묻는 WAIT 주소만 고른 실행으로 바꾼다', () => {
  assert.equal(mesPath('/runs/WAIT/work-orders', 'R-20261222-040'), '/runs/R-20261222-040/work-orders')
  assert.equal(mesPath('/runs/WAIT/work-orders', null), null)
  for (const bad of ['/runs/R-20261222-040/complete', '/runs/WAIT/../../operations', '/deployments', '/runs/WAIT/layout?x=1']) assert.equal(mesPath(bad, 'R-20261222-040'), null)
})

test('배속은 1배와 최고 배속 사이 숫자만 쓴다', () => {
  assert.equal(speedArg(240), 240)
  assert.equal(speedArg(2400), 2400)
  assert.equal(speedArg(99999), MAX_SPEED)
  assert.equal(speedArg(0), 1)
  for (const bad of [undefined, '60 -ExecCmds=quit', NaN]) assert.equal(speedArg(bad), 60)
})
