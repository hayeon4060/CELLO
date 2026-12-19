import { useContext } from 'react'
import { createPortal } from 'react-dom'
import { TopbarContext } from '../topbarContext.js'

// 화면의 주요 버튼·상태를 공통 상단 바 오른쪽에 그린다(화면 설계서 §2-4)
export default function TopbarSlot({ children }) {
  const slot = useContext(TopbarContext)
  return slot ? createPortal(children, slot) : null
}
