import { createContext } from 'react'

// 상단 바 오른쪽 자리(DOM 노드). 화면마다 TopbarSlot으로 버튼·상태를 넣는다.
export const TopbarContext = createContext(null)
