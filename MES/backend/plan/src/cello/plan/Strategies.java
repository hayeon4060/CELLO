package cello.plan;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * 전략 레지스트리와 전략 5종. 전략마다 "왜 이 방식인가"가 다르다. 새 전략은 클래스 하나와 create()의 한 줄이다.
 * 설계 근거와 흐름은 docs/09.
 */
public final class Strategies {
    private Strategies() {}

    public static final List<String> IDS = List.of("FIFO", "MAKESPAN", "SLACK", "SETUP", "BALANCE");

    static Strategy create(StrategySpec spec) {
        switch (spec.strategyId) {
            case "FIFO": return new Fifo(spec);
            case "MAKESPAN": return new Makespan(spec);
            case "SLACK": return new Slack(spec);
            case "SETUP": return new SetupMin(spec);
            case "BALANCE": return new Balance(spec);
            default: throw new IllegalArgumentException("알 수 없는 전략: " + spec.strategyId);
        }
    }

    /**
     * 비교 기준안. 계획 줄 순서 그대로, 즉시 투입, 셀은 공통 동점 규칙(대기 → 셋업 → 거리), 먼저 온 차를 먼저 받는다.
     * 최적화하지 않는다. 필수 주문·납기 위험 우선도 적용하지 않는다.
     */
    static final class Fifo extends Strategy {
        Fifo(StrategySpec s) { super(s); }
        @Override boolean strictOrder() { return true; }
        @Override boolean urgentFirst() { return false; }
    }

    /**
     * 생산성(완료시간). 완료시간은 병목 공정을 쉬지 않고 돌리는 것과 긴 작업을 늦게 시작하지 않는 것이 정한다고 보고,
     *  - 투입 시점: 병목 공정 셀 앞이 이미 목표 재고만큼 차 있으면 더 넣지 않는다(병목 재고 상한, drum-buffer-rope).
     *  - 차량: 남은 총 작업이 긴 차를 먼저(LRPT). 꼬리가 길어지는 것을 막는다. 후보 창 window로 계획 순서 이탈 폭을 제한한다.
     *  - 셀: 지금 가장 빨리 끝나는 셀(f 최소).
     *  - 셀 수락: 기본은 먼저 온 차. acceptLongest=1이면 작업이 긴 차를 먼저.
     * 파라미터: bnSetup(1=병목 셋업 적은 차 먼저, 기본 1), priority(0 계획순/1 LRPT, 기본 1), window(0=전체, 기본 0), bnTarget(0=끔, 기본 0), acceptLongest(기본 0).
     */
    static final class Makespan extends Strategy {
        private View view;
        private String lastModel = "";

        Makespan(StrategySpec s) { super(s); }

        @Override boolean mayRelease(View v) {
            view = v;
            double target = spec.param("bnTarget", 0);
            if (target <= 0) return true;
            String bn = v.bottleneckType();
            return v.inFlowAt(bn) < target * v.capacityAt(bn);
        }

        @Override List<Integer> releasePool(List<Integer> pending, View v) {
            int k = (int) spec.param("window", 0);
            return k > 0 && pending.size() > k ? pending.subList(0, k) : pending;
        }

        /** 병목 셀에서 셋업이 적게 드는 차를 먼저, 같으면 남은 총 작업이 긴 차를 먼저. */
        @Override int vehiclePrimary(Candidate a, Candidate b) {
            if (spec.param("bnSetup", 1) == 1 && view != null) {
                int c = cmp(view.bottleneckSetup(lastModel, a.model), view.bottleneckSetup(lastModel, b.model));
                if (c != 0) return c;
            }
            return spec.param("priority", 1) == 1 ? cmp(b.totalWork, a.totalWork) : 0;
        }

        @Override void onRelease(String model) { lastModel = model; }

        @Override int cellPrimary(Candidate a, Candidate b) { return cmp(a.f, b.f); }

        @Override int pickQueued(String lastModel, List<Queued> q) {
            if (spec.param("acceptLongest", 0) == 0) return earliest(q, -1);
            int best = 0;
            for (int i = 1; i < q.size(); i++) {
                int c = cmp(q.get(best).work, q.get(i).work);
                if (c > 0 || (c == 0 && cmp(q.get(i).arrivedAt, q.get(best).arrivedAt) < 0)) best = i;
            }
            return best;
        }
    }

    /**
     * 납기 안정성. 납기는 "누구를 먼저 처리하는가"가 정한다고 보고 순서를 납기로 정한다(EDD·최소 여유 계열).
     *  - 차량: 납기 여유가 가장 작은 차(priority=0) 또는 임계비율(남은 시간 ÷ 남은 작업)이 가장 작은 차(priority=1).
     *  - 셀: 가장 빨리 끝나는 셀.
     *  - 셀 수락: 대기열에서도 여유가 가장 작은 차를 먼저(accept=1, 기본).
     *  - 투입 시점: 즉시. maxWip으로 진행 중 차량 수를 제한할 수 있다(공통 파라미터).
     * 납기가 없는 입력에서는 여유가 모두 같아 계획 순서로 돌아간다.
     * 파라미터: priority(기본 0), accept(0 먼저 온 차/1 여유 최소, 기본 1).
     */
    static final class Slack extends Strategy {
        Slack(StrategySpec s) { super(s); }

        @Override int vehiclePrimary(Candidate a, Candidate b) {
            return spec.param("priority", 0) == 1 ? cmp(a.criticalRatio, b.criticalRatio) : cmp(a.vehicleSlack, b.vehicleSlack);
        }

        @Override int cellPrimary(Candidate a, Candidate b) { return cmp(a.f, b.f); }

        @Override int pickQueued(String lastModel, List<Queued> q) {
            if (spec.param("accept", 1) == 0) return earliest(q, -1);
            int best = 0;
            for (int i = 1; i < q.size(); i++) {
                int c = cmp(q.get(i).slack, q.get(best).slack);
                if (c < 0 || (c == 0 && cmp(q.get(i).arrivedAt, q.get(best).arrivedAt) < 0)) best = i;
            }
            return best;
        }
    }

    /**
     * 공정 전환(셋업) 감소. 셋업은 "바로 앞에 무엇을 했는가"에 따라 생기는 순서 의존 비용이라 가중치로 눌러서는 줄지 않고,
     * 같은 차종을 이어서 만들어야 줄어든다고 보고 캠페인(묶음 생산) 방식으로 정한다.
     *  - 차량: 지금 캠페인 차종의 차를 계속 투입한다. campaignMax대를 채우거나 그 차종이 없으면 다음 차종으로 바꾼다
     *    (switchBy=0 계획 순서 맨 앞 차의 차종 / 1 대기 차량이 가장 많은 차종).
     *    납기 여유가 guardSlackSec보다 작아진 차는 캠페인과 상관없이 후보에 넣는다(기아 방지).
     *  - 셀: 셋업이 필요 없는 셀을 먼저, 그다음 가장 빨리 끝나는 셀.
     *  - 셀 수락: 셀에 마지막으로 한 차종과 같은 차를 먼저(acceptSame=1, 기본).
     * 파라미터: campaignMax(기본 12), switchBy(기본 0), acceptSame(기본 1), guardSlackSec(기본 0), cellTolSec(기본 1200: 셋업 없는 셀을 고르되 완료가 이 값보다 늦어지면 포기).
     */
    static final class SetupMin extends Strategy {
        private String campaign = "";
        private int count;

        SetupMin(StrategySpec s) { super(s); }

        @Override List<Integer> releasePool(List<Integer> pending, View v) {
            int max = (int) spec.param("campaignMax", 12);
            boolean has = false;
            for (int k : pending) if (v.modelOf(k).equals(campaign)) { has = true; break; }
            if (campaign.isEmpty() || count >= max || !has) {
                campaign = spec.param("switchBy", 0) == 1 ? largestGroup(pending, v) : v.modelOf(pending.get(0));
                count = 0;
            }
            double guard = spec.param("guardSlackSec", 0);
            List<Integer> pool = new ArrayList<>();
            for (int k : pending) if (v.modelOf(k).equals(campaign) || v.slackNow(k) < guard) pool.add(k);
            return pool;
        }

        private static String largestGroup(List<Integer> pending, View v) {
            Map<String, Integer> n = new LinkedHashMap<>();
            for (int k : pending) n.merge(v.modelOf(k), 1, Integer::sum);
            String best = null;
            for (Map.Entry<String, Integer> e : n.entrySet()) if (best == null || e.getValue() > n.get(best)) best = e.getKey();
            return best;
        }

        /** 셋업 없는 셀을 먼저 고르되, 그 셀 때문에 완료가 cellTolSec보다 더 늦어지면 가장 빨리 끝나는 셀로 간다. */
        @Override int cellPrimary(Candidate a, Candidate b) {
            double tol = spec.param("cellTolSec", 1200);
            if (Math.abs(a.f - b.f) <= tol) {
                int c = Integer.compare(a.setup > 0 ? 1 : 0, b.setup > 0 ? 1 : 0);
                if (c != 0) return c;
            }
            return cmp(a.f, b.f);
        }

        @Override int pickQueued(String lastModel, List<Queued> q) {
            if (spec.param("acceptSame", 1) == 0) return earliest(q, -1);
            int best = -1;
            for (int i = 0; i < q.size(); i++) {
                if (!q.get(i).model.equals(lastModel)) continue;
                if (best < 0 || cmp(q.get(i).arrivedAt, q.get(best).arrivedAt) < 0) best = i;
            }
            return best >= 0 ? best : earliest(q, -1);
        }

        @Override void onRelease(String model) {
            if (model.equals(campaign)) count++;
        }
    }

    /**
     * 보조 전략(자원 부하 균형). 균형은 투입 순서가 아니라 "어느 셀에 일을 주는가"의 문제라고 보고
     * 같은 종류 셀 중 지금까지 배정받은 작업이 가장 적은 셀을 먼저 고른다(동률이면 가장 빨리 끝나는 셀).
     * 투입 순서는 계획 순서, 셀 수락은 먼저 온 차. 파라미터 없음.
     */
    static final class Balance extends Strategy {
        Balance(StrategySpec s) { super(s); }

        @Override int cellPrimary(Candidate a, Candidate b) {
            int c = cmp(a.cellAssigned, b.cellAssigned);
            return c != 0 ? c : cmp(a.f, b.f);
        }
    }
}
