import assert from 'node:assert/strict'
import { test } from 'node:test'
import { setStreamPlayer } from './stream.js'
import { isUnrealLinked, noteUnrealReport } from './unrealLink.js'

test('서버 신호가 없거나 10초를 넘으면 연결 안 됨', () => {
  assert.equal(isUnrealLinked(null), false)
  assert.equal(isUnrealLinked(11), false)
  assert.equal(isUnrealLinked(10), true)
})

test('서버 신호가 없어도 영상이 나오면 연결됨', () => {
  setStreamPlayer({ emitUIInteraction: () => true })
  assert.equal(isUnrealLinked(null), true)
  setStreamPlayer(null)
  assert.equal(isUnrealLinked(null), false)
})

test('서버 신호가 없어도 실행 보고가 10초 안에 왔으면 연결됨', () => {
  noteUnrealReport(1000)
  assert.equal(isUnrealLinked(null, 11000), true)
  assert.equal(isUnrealLinked(null, 11001), false)
})
