#!/usr/bin/env python3
"""Rewrite the supplied HWP report structure as matched-content PDF and editable DOCX.
Uses the saved macOS measurements; does not rerun or replace benchmarks.
"""
from __future__ import annotations
import argparse
from collections import Counter
from datetime import datetime
from html import escape
import io,json,hashlib,statistics as st,subprocess,textwrap
from pathlib import Path
import build_project_report as base
ROOT=base.ROOT
ASSET=ROOT/'build/submission_report_assets';ASSET.mkdir(parents=True,exist_ok=True)
ALG=base.ALGS;LABEL=base.LABELS
TEAM=[('2023113564','송하경'),('2023113573','유혜림'),('2021113137','김민준'),('2024110203','이승준')]
TITLE='희망 학습 분야 맞춤형 수강 로드맵 최적화'


class Manuscript:
    def __init__(self):self.blocks=[]
    def p(self,text):self.blocks.append(('p',text))
    def small(self,text):self.blocks.append(('small',text))
    def h(self,text,level=2):self.blocks.append(('h'+str(level),text))
    def chapter(self,text):self.blocks.append(('chapter',text))
    def table(self,caption,headers,rows,widths=None):self.blocks.append(('table',dict(caption=caption,headers=headers,rows=rows,widths=widths)))
    def fig(self,path,caption):self.blocks.append(('fig',dict(path=str(path),caption=caption)))
    def code(self,text):self.blocks.append(('code',textwrap.dedent(text).strip()))
    def note(self,text):self.blocks.append(('note',text))
    def page(self):self.blocks.append(('page',''))


def median(ev,case,a,key='cpu_ms'):return ev.median(case,a,key)
def row0(ev,case,a):return ev.performance[(case,a)][0]
def num(x,n=3):return f'{x:.{n}f}'
def rg(r):return ', '.join(f'{v:g}' for v in r['R'])
def evidence_table(ev,cases):
    out=[]
    for c in cases:
        x=row0(ev,c,'greedy')
        out.append([x['n'] if c.startswith('size_n_') else x['s'] if c.startswith('size_s_') else x['goal']]+[num(median(ev,c,a)) for a in ALG])
    return out


def extra_charts(ev,font):
    import matplotlib
    matplotlib.use('Agg')
    import matplotlib.pyplot as plt
    from matplotlib import font_manager
    font_manager.fontManager.addfont(str(font));plt.rcParams['font.family']=font_manager.FontProperties(fname=str(font)).get_name()
    plt.rcParams['axes.unicode_minus']=False
    cases=[c['id'] for c in ev.scaling if c['id'].startswith('size_n_')]
    xs=[row0(ev,c,'dp')['n'] for c in cases]
    paths={}
    fig,axes=plt.subplots(1,2,figsize=(8.5,3.5))
    dp=[row0(ev,c,'dp')['transitions'] for c in cases]
    bt=[row0(ev,c,'backtracking')['states'] for c in cases]
    axes[0].plot(xs,dp,'o-',color=base.COLORS['dp']);axes[0].set_title('DP 전이 카운터');axes[0].set_ylabel('전이 수 · 로그 축')
    axes[1].plot(xs,bt,'o-',color=base.COLORS['backtracking']);axes[1].set_title('Backtracking 방문 상태');axes[1].set_ylabel('방문 수 · 로그 축')
    for ax in axes:ax.set_yscale('log');ax.set_xticks(xs);ax.set_xlabel('후보 과목 수 n');ax.grid(alpha=.2)
    fig.tight_layout();p=ASSET/'search_growth.png';fig.savefig(p,dpi=230,bbox_inches='tight');plt.close(fig);paths['search_growth']=p
    fig,ax=plt.subplots(figsize=(8,3.5))
    for a in ALG:
        ys=[max(r['process_peak_rss_kib'] for r in ev.performance[(c,a)])/1024 for c in cases]
        ax.plot(xs,ys,'o-',label=LABEL[a],color=base.COLORS[a])
    ax.set_ylim(0,14);ax.set_xticks(xs);ax.set_xlabel('후보 과목 수 n');ax.set_ylabel('프로세스 최대 RSS (MiB)')
    ax.set_title('후보 수 변화에 따른 상주 메모리 · s=4, 목표=6학점');ax.legend(frameon=False,ncol=3);ax.grid(alpha=.2)
    fig.tight_layout();p=ASSET/'memory_growth.png';fig.savefig(p,dpi=230,bbox_inches='tight');plt.close(fig);paths['memory_growth']=p
    return paths


def content(ev,figs):
    m=Manuscript()
    m.chapter('설계과제 요약서')
    m.table('과제 기본 정보',['항목','내용'],[
        ['설계과제명',TITLE],['주요 기술 용어','Greedy, Dynamic Programming, Backtracking, Lexicographic Optimization, Constraint Validation, Curriculum Roadmap'],
        ['실행·평가 환경','macOS arm64 / Apple Clang / C11 / Python 표준 라이브러리'],
        ['평가 목적','한 알고리즘을 선정하지 않고 입력 크기·조건에 따른 품질·시간·메모리·탐색량을 비교']],[1,3.4])
    m.h('1. 과제 목표')
    m.p('학생의 기이수 과목, 남은 전공학점, 희망 분야, 졸업 경로, 남은 학기와 개설 조건을 반영하는 전공 수강 로드맵을 생성한다. 같은 문제에 Greedy·DP·Backtracking을 적용하여 어떤 입력 조건에서 계산 비용과 결과 품질이 달라지는지 비교한다.')
    m.h('2. 수행 내용')
    m.p('2025·2026 일반과정의 43개 논리 과목군과 16개 모듈을 CSV로 구성하고, H1~H9 하드 제약, 초과학점 최소화와 RGTO 사전식 목적함수를 C11로 구현하였다. 공통 검증·점수 함수, 독립 소규모 기준 탐색, macOS 실험 자동화를 결합하였다. 본 보고서는 제공된 종합 PDF의 시스템 RGTO 버전을 기준으로 하며 Windows 사용자 입력 버전의 실행 결과와 혼합하지 않는다.')
    m.h('3. 수행 결과')
    m.p('기존 데모(n=15, s=4, 목표 24학점)에서 세 구현 모두 8과목·24학점의 유효 계획을 반환했다. CPU 시간 중앙값은 Greedy 0.101ms, DP 4.252ms, Backtracking 336.495ms였다. 본 민감도·성능 실험은 총 594회이며, 별도 회귀를 포함한 DP·Backtracking의 독립 기준 대조 504건에서 점수가 일치했다. 이 수치는 유한한 테스트 근거이며 모든 입력의 정확성을 증명하지 않는다.[4–6]')
    m.h('4. 결과 분석')
    m.p('동일 규모 실험군에서 n=3일 때 Backtracking(0.062ms)이 DP(1.098ms)보다 빨랐으나 n=36에서는 DP(3.754ms)가 Backtracking(11.899ms)보다 빨랐다. 고정 상태 준비 비용과 상태 병합·방문량 증가가 이러한 순위 변화와 부합하지만 비용별 프로파일링을 하지 않아 원인을 단정하지 않는다. n=42·8학기·60학점에서는 정확 탐색이 자원·시간 한도에 도달했다. 단일 승자를 정하는 대신 조건별 관측·가능한 원인·한계를 구분한다.')

    m.chapter('1. 서론')
    m.h('1.1 과제개요')
    m.p('수강 로드맵은 남은 학점을 더하는 것만으로 결정되지 않는다. 학생마다 기이수와 관심 분야가 다르고 필수과목·졸업 경로·학기당 학점 상한·개설 학기가 동시에 작용한다. 선호 과목을 먼저 배치한 결정이 종합설계의 순차 배정을 막을 수 있으며, 유효한 계획끼리도 권장 학습 순서·시기·상대 분반 기회가 다르다.')
    m.p('본 과제는 이 문제를 과목의 선택 여부와 학기 배정에 대한 제약 만족·조합 최적화 문제로 표현한다. 학교 이수체계도와 저장된 개설 자료를 사용하되 전체 대학 졸업 사정이나 실제 수강신청 성공을 보장하는 범위로 확대하지 않는다.[1–3]')
    m.p('세 알고리즘은 같은 입력·제약·목적함수를 공유한다. 구현의 목적은 우수 알고리즘 하나를 선언하는 것이 아니라, 탐욕적 확정·집합 상태 병합·분기와 되돌리기의 차이가 입력 규모와 제약에 따라 어떠한 결과를 만드는지 분석하는 것이다.')
    m.h('1.2 목표 설정')
    m.table('표 1. 연구 목표와 확인 방법',['목표','확인 방법'],[
        ['실질적인 입력 모델','기이수·잔여 학점·모듈 선호·학기·경로를 별도 입력'],
        ['유효한 전공 계획','공통 H1~H9 검증과 학기별 과목·학점 출력'],
        ['명확한 입력 크기','전체 N, 후보 n, 학기 s, 선택 수 k와 목표 학점을 구분'],
        ['탐색 정확도 비교','소규모 독립 탐색과 목적함수 점수 대조'],
        ['정량적 성능 비교','후보 수·학기 수·목표 학점별 CPU·wall·RSS·탐색량'],
        ['설명 가능한 결론','관측·원인 가설·한계를 분리하고 실패·한도를 별도로 기록']],[1.2,3.5])

    m.chapter('2. 배경')
    m.h('2.1 관련 기술의 동향')
    m.p('수강 계획은 제약 만족과 조합 최적화의 적용 사례다. 단일 학기의 학점 합계를 맞추는 단순 배낭 모델과 달리, 본 모델은 여러 학기·개설 제한·순차 졸업 경로를 함께 다룬다. 과목 하나의 선택은 다른 과목을 배치할 학기 용량과 권장 순서 점수에 영향을 준다.')
    m.p('Greedy는 현재 부분 계획의 평가가 좋은 과목·학기를 확정한다. DP는 같은 학기와 선택 집합에 도달한 상태를 병합한다. Backtracking은 가능한 배정을 되돌리며 탐색하고 확정적으로 불리한 분기를 제거한다. 이 세 구조를 공통 평가 아래 비교하면 처리 비용과 결과 품질의 차이를 관찰할 수 있다.[4]')
    m.p('평가는 NCS 관련성의 임의 점수 대신 공식 모듈의 신규 학점 R, 권장 그래프 G, 권장 시기 T, 과목별 상대 분반 수 O로 분리하였다. 지표를 가중합으로 합치지 않고 사전식 비교를 적용하여 어떤 기준에서 차이가 발생했는지 설명한다.[1–3]')
    m.h('2.2 관련 기술의 수요 및 전망')
    m.p('학생 조건에 따른 계획 가능성 점검과 근거 설명이 본 프로토타입의 활용 대상이다. 희망 모듈만으로 잔여 학점을 충족하지 못하거나 종합설계 순서를 남은 학기 안에 맞출 수 없는 상황을 미리 드러낼 수 있다. 다만 학생 만족도·실제 졸업률·수강신청 성공률을 측정하지 않았으므로 이를 개선했다고 주장하지 않는다.')
    m.p('향후 학사 시스템과 연결하려면 미래 개설, 분반 시간표·정원, 개인별 인정 학점과 전공 외 졸업 요건을 별도로 검증해야 한다. 현재 연구의 직접 성과는 실제 데이터를 바탕으로 한 세 탐색 구현과 재현 가능한 조건별 알고리즘 비교에 있다.')

    m.chapter('3. 제한요소')
    m.h('3.1 개발환경')
    m.table('표 2. 기록된 macOS 실행·개발 환경',['항목','실제 기록·설계 영향'],[
        ['운영체제·아키텍처',ev.manifest['platform']],['C 컴파일러',ev.manifest['compiler']],
        ['빌드 옵션','-std=c11 -O2 -Wall -Wextra -Werror'],['실험 자동화','Python '+ev.manifest['python'].split(' (')[0]+' 표준 라이브러리'],
        ['시간 함수','clock() CPU 시간, macOS clock_gettime(CLOCK_MONOTONIC) 벽시계'],
        ['메모리','getrusage의 프로세스 최대 RSS; bytes→KiB→MiB 환산'],
        ['미기록 조건','정확한 CPU 칩 모델·배터리·발열·백그라운드 부하 제어 기록 없음']],[1.2,3.6])
    m.p('본 보고서의 정량 수치는 저장된 macOS 측정 자료에서 산출했다. Windows 캡처나 GCC 16.2.0 실행은 이 보고서의 성능 근거로 사용하지 않는다. 플랫폼 차이에 따른 절대 시간 차이도 평가하지 않았다.[5]')
    m.h('3.2 동작환경')
    m.p('핵심 프로그램은 C11 명령행 실행과 CSV 입출력을 사용한다. macOS에서는 셸 스크립트로 빌드·테스트·실험을 실행한다. 그래프 및 이 문서 생성에 사용한 선택적 Python 패키지는 C 알고리즘 실행의 필수 의존성이 아니다. 학점은 반학점 정수 단위로 처리한다.')
    m.h('3.3 데이터·자원·평가 범위의 제한')
    m.table('표 3. 제한과 해석 원칙',['제한','의미'],[
        ['43개 논리 과목군, 2025/26 정책 2개','임의 크기·모든 교육과정을 지원하는 범용 학사 엔진이 아님'],
        ['학기 1~16, 상한 ≤18학점','사용자 기간·상한을 자동으로 확대하지 않음'],
        ['DP 후보 63·상태 524,288·전이 30,000,000','계산 자원 한도이며 해 부재 판정과 분리'],
        ['본 실험 프로세스 제한 3초','timeout은 완료 시간이나 불가능 판정으로 집계하지 않음'],
        ['과거 개설·분반','미래 반복을 가정하며 실제 개설·정원·등록 성공을 보장하지 않음'],
        ['전공 범위','교양·BSM·영어·평점·인정 심사·시간표 충돌 제외']],[1.7,3.1])

    m.chapter('4. 설계')
    m.h('4.1 설계안')
    m.fig(figs['architecture'],'그림 1. 공통 데이터 준비·검증·평가와 세 탐색기의 구조. 탐색 결과는 같은 목적함수로 비교한다.[4]')
    m.h('4.1.1 입력 크기와 결정 변수',3)
    m.note('주 입력 크기 n은 학생 조건을 적용한 뒤 수강 여부와 배정 학기를 결정할 후보 과목 수다. 원본 N=43이나 결과의 과목 수 k를 n으로 대체하지 않는다.')
    m.table('표 4. 변수 정의와 기존 데모',['기호','정의','데모'],[
        ['N','전체 원본 논리 과목군 수',43],['n','미이수 필수 + 선택 모듈의 미이수 후보 수',15],['s','계획 학기 수',4],
        ['k','최종 선택 과목 수',8],['C_remaining','신규 이수 목표 학점',24],['L','학기당 전공학점 상한',18]],[.7,3,.7])
    m.p('n은 in_curriculum && !already_completed && plan_course_allowed 조건을 통과한 수로 집계하고 개설·용량은 탐색 과정에서 추가 적용한다. 선택 과목 하나는 미선택 또는 s개 학기 중 하나에 배정할 수 있어, 제약을 무시한 배정 공간은 (s+1)^n이다. 필수 과목은 미선택이 허용되지 않고 개설·용량·예산이 실제 탐색을 줄인다.')
    m.h('4.1.2 하드 제약과 목적함수',3)
    m.table('표 5. 공통 H1~H9',['조건','검증 내용'],[
        ['H1 / H2','신규 학점 ≥ 잔여 목표 / 기이수+신규로 필수 4과목 충족'],['H3 / H4','선택 경로 충족 / 경로 A 종합설계1이 2보다 앞선 학기'],
        ['H5 / H6','학기별 상한 / 기이수·동일 과목 중복 금지'],['H7 / H8','계획 학기 내 배정 / 선택 모듈·필수·경로만 허용'],['H9','2025/26 개설 자료에 따른 학기 배정']],[1,3.7])
    m.code('''x[i,t] in {0,1}; sum_t x[i,t] <= 1
sum_i,t credit[i] * x[i,t] >= C_remaining
sum_i credit[i] * x[i,t] <= L       for every semester t
E = max(0, total_new_credits - C_remaining)
min_lex (E, -R1, ..., -Rm, -G, T, -O)  after H1..H9 pass''')
    m.table('표 6. RGTO 정의',['지표','계산·방향'],[
        ['R ↑','선호 순서대로 선택 모듈의 신규 이수 학점 벡터. 기이수·개별 필수/경로 제외'],
        ['G ↑','평가 가능한 직·간접 권장 관계의 엄격한 순서 준수 비율. 동시·역순은 미준수'],
        ['T ↓','배정 학기 번호와 권장 학기 번호의 평균 절대 차이'],
        ['O ↑','과목별 해당 학기 평균 분반 수 / 양 학기 최대 평균 분반 수의 평균']],[.7,4.1])
    m.p('일반 권장 화살표는 하드 선수조건이 아니다. G는 기이수→신규 관계를 포함하되 기이수끼리는 제외하고 평가 쌍 0개면 0이다. T는 2×(학년−1)+학기로 시기를 번호화한다. O는 2025/26 같은 학기의 분반 수 평균을 사용한다. SPECIAL_RESEARCH는 계획용 1학점 경로 B 과목군이며 R/T/O에서는 제외한다.[1,4]')
    m.p('본 보고서의 시스템 버전은 학생에게 희망 분야의 선호 순서만 받고 지표 순서는 RGTO로 관리한다. 민감도 분석 도구에서만 R을 앞에 둔 6순열로 바꾼다. 사용자 24순열 입력을 제공하는 별도 v14 확장과 본 실험의 정책·수치를 혼합하지 않는다.')
    m.h('4.2 대안 분석')
    m.p('설계 대안은 하나를 탈락시키기 위해 평가하지 않는다. 같은 공통 입력·검증·목적함수 아래 세 구조를 유지하여 계산 비용과 해 품질의 조건별 차이를 실험한다. 양식의 가중 총점 예시는 적용하지 않고 품질·시간·메모리를 독립적으로 제시한다.')
    m.table('표 7. 비교할 탐색 구조와 예상 손익',['구조','기대 특성','검사할 한계'],[
        ['Greedy','한 번에 하나씩 확정, 작은 탐색 부담','지역 선택으로 비최적 또는 유효해 탐색 실패 가능'],
        ['DP','같은 학기·집합의 미래가 동등한 상태 병합','고정 준비 비용·지수 상태·메모리·전이 한도'],
        ['Backtracking','되돌리기와 학점 상·하한 가지치기','작은 탐색은 빠를 수 있으나 많은 학기 배정에서 분기 증가']],[1,2,2])
    m.p('이 표는 측정 전 코드 구조에서 예상되는 특성이다. 실제로 어느 조건에서 차이가 나타났는지와 그 원인의 불확실성은 6.2절의 수치·탐색량과 연결해 분석한다.')

    m.chapter('5. 구현')
    m.h('5.1 구현 방법')
    m.h('5.1.1 공통 모듈과 상태 처리',3)
    m.table('표 8. 소스와 함수 책임',['파일','주요 기능'],[
        ['src/csv_io.c / dataset.c','CSV·BOM, 정책·코드 정규화·동등 과목·카탈로그'],['src/profile.c','학생·기이수 로딩, 교육과정·기이수 플래그'],
        ['src/lexicographic.c','G 추이 폐쇄, R/G/T/O, 사전식 비교'],['src/plan_validation.c','H1~H9, 사전 검사·실패 원인·임시 계획'],
        ['team_slots/greedy.c / dp.c / backtracking.c','동일 함수 계약의 세 탐색 구현'],['team_slots/team_runner.c','세 결과·학기 배정·공통 검사·쌍별 비교 출력'],
        ['tools/research_runner.c / run_research.py','함수 측정·프로세스 제한·반복·집계'],['tests/exhaustive_oracle.c','독립 소규모 기준 탐색']],[1.7,3.3])
    m.p('DS_Dataset은 원자료 배열, DS_Context는 프로필·기이수·후보 플래그, LexData는 그래프·모듈·분반·권장 시기를 보관한다. DS_Plan은 과목 인덱스와 semester_offset의 배열이다. PlanHardCheck와 LexScore로 유효성과 품질을 따로 기록한다. 학점 3은 credits_half=6으로 저장하여 학점 합산 오차를 피한다.')
    m.p('잔여 0이어도 필수가 미이수면 배정한다. 그리디 탐색 실패, 완료한 정확 탐색의 해 부재, 입력 부족, 실행 오류, 자원 한도를 구분한다. 실패 시 별도의 first-fit 임시 계획에 부족 학점·미충족 필수·경로를 표시하되 최종 유효해로 집계하지 않는다.')
    m.h('5.1.2 Greedy',3)
    m.code('''place required courses with fewest feasible semester slots first
while newly planned credits < goal:
    inspect allowed unselected course-semester pairs
    evaluate each tentative partial plan
    choose smaller immediate excess, then better metric order
    commit one choice without undoing previous choices
validate the final plan''')
    m.p('단순 학점 비율 정렬이 아니라 부분 계획을 반복 평가한다. 필수 배치에 종합설계 순서와 나중 개설 학기 확보를 고려한다. 그러나 이전 배정을 되돌리지 않으므로 부분 최선이 완성 계획의 최선이라는 보장은 없다.')
    m.h('5.1.3 Dynamic Programming',3)
    m.code('''state = (processed_semesters, selected_course_mask)
for increasing reachable total-credit budgets:
    for each semester and each current state:
        enumerate feasible subsets of remaining courses
        update G satisfied-pair count, T sum and O sum
        keep the better plan for each identical next mask
    validate and compare complete plans; stop at feasible min budget''')
    m.p('같은 학기·선택 집합에서 R과 최종 지표 분모, 앞으로 가능한 선택이 같다는 조건을 이용한다. 부분 평균 대신 G 준수 쌍 수·T 거리 합·O 합으로 상태를 비교한다. 이미 선택한 과목과 미래 과목의 순서 기여는 동일한 단계·집합에서 같고, 기이수 기여도 같은 최종 집합에서 고정된다. 층당 상태·전이 한도를 넘으면 RESOURCE_LIMIT를 반환한다.')
    m.h('5.1.4 Backtracking',3)
    m.code('''explore(next_course, current_credits):
    prune if mandatory lower bound exceeds capacity / best total
    prune if remaining upper bound cannot reach the goal
    try each offered semester with enough capacity; recurse; undo
    if optional, recurse without selecting the course
    at each complete decision: validate and compare the plan''')
    m.p('동점 학점의 분기는 RGTO를 개선할 수 있으므로 계속 탐색한다. 첫 유효해에서 종료하지 않는다. 개설·학기 용량·종합설계 순서와 학점 상·하한만으로 안전하게 분기를 줄이며 일반 화살표를 하드 조건으로 쓰지 않는다.')
    m.h('5.1.5 시간·공간복잡도와 가정',3)
    m.p('현재 원본은 N=43이고 학기·비트마스크·상태 제한도 유한하다. 아래는 이 제한을 일반화한 탐색 구조의 설명이며 실험 곡선에서 점근 차수를 증명한 것은 아니다. 추천 레코드 수 q, 외부 관계 e, 기이수 레코드 h, 선호 모듈 수 m을 보조 변수로 둔다.')
    m.code('''C_score = O(N^2 + k*q + e*(N+h) + k*m)
Under N=Theta(n), q=O(N), bounded external data:
    C_score = Theta(n^2)
Shared reachability preparation: O(N^3) worst time, Theta(N^2) space''')
    m.table('표 9. 구현을 반영한 조건부 복잡도',['구현','시간 설명','추가 작업 공간'],[
        ['Greedy','후보·학기가 대부분 가능하고 점수 비용이 지배하면 선택 단계 Θ(N·k² + k·n·s·C). N=Θ(n), k=Θ(n), C=Θ(n²)이면 Θ(s·n⁴). 필수 배치는 별도.','O(N+n+s)'],
        ['DP','한 층 최대 2^n 집합. 모든 집합이 도달하는 무제약 층의 전이 조합 수 Θ(3^n). 전체 시간은 b개 예산, s, 순회·해시·최종 평가를 포함.','일반화한 상태 O(n·2^n) + 공통 작업 공간. 실제 배열 예약 96MiB'],
        ['Backtracking','미선택+s배정의 가지치기 없는 트리 Θ((s+1)^n). 모든 잎에서 C가 지배하면 Θ((s+1)^n·C). 실제는 방문 V·평가 F에 대해 O(P+sV+FC).','O(N+n+s); 원본 N개 후보 예약과 검사·점수 배열 포함']],[.8,3.2,1.6])
    m.p('DP의 count_bits는 명시적 비트 반복이다. 상태 상한을 A, 전처리를 P, 예산 시도를 b라 할 때 기대 상수 해시를 가정한 보수적 시간 상한은 O(P+b·s·A+b·s·n·(n+s)·3^n+b·2^n·C)로 설명할 수 있다. 이 상한을 실제 모든 입력의 Θ로 단정하지 않는다. 후보 63개 제한 안의 단일 워드 구현과 제한을 풀어 일반화한 모델도 구분한다.')
    m.table('표 10. 최선·평균·최악 설명의 범위',['구분','보고서에서의 해석'],[
        ['최선의 조기 판정 예','유효 입력에서 목표>총 학기 용량이면 Backtracking은 후보 구성 전에 Θ(1)로 종료 가능. CSV 로딩 제외'],
        ['빠른 정상 선택 예','Greedy에서 k=Θ(1), s·자료 비율이 앞 가정을 만족하면 선택 단계 Θ(s·n³). 전역 최선이라는 뜻은 아님'],
        ['평균','입력 확률분포를 정의하지 않아 단일 평균 Θ는 미정. 같은 입력 3회 중앙값과 다른 개념'],
        ['느린/최악 탐색 구조','DP의 집합·부분집합 증가, Backtracking의 배정 분기, Greedy의 반복 재평가. 안전한 상한과 무제약 열거 Θ를 구분']],[1,4.5])
    m.h('5.2 구현 도구')
    m.p('Apple Clang의 C11 빌드와 macOS 셸 스크립트를 사용한다. CSV·JSON·HTML로 입력과 원시 결과를 분리 저장하고 Python 표준 라이브러리로 실험을 실행한다. Matplotlib은 저장된 수치의 그래프 제작에, ReportLab과 python-docx는 제출 문서 생성에만 사용한다. 성능 측정에 이 문서 생성 시간은 포함되지 않는다.')
    m.h('5.3 평가 항목과 측정 정의')
    m.table('표 11. 비교 항목·단위·판정',['항목','측정·판정 방법'],[
        ['유효성 / 목적함수 품질','H1~H9 통과 후 E·R/G/T/O를 사전식 비교. 같은 점수의 다른 배정은 동점'],
        ['정확도','소규모 독립 기준 탐색과 유효성·목적함수 점수 대조'],['시간','함수 CPU ms와 monotonic wall ms. 로딩·그래프 준비 제외'],
        ['메모리','새 프로세스 전체 최대 RSS MiB. DP 예약 상한과 별도'],['탐색량','Greedy 점수 평가, DP 전이/보관 상태, BT 방문/평가/가지치기. 단위가 다름'],
        ['민감도','같은 입력·알고리즘에서 R 고정 6순열 재실행. ΔG/ΔT/ΔO·과목·배정 변화'],
        ['완료 여부','정상·불가능·탐색 실패·자료 부족·자원/시간 제한을 구분']],[1.2,4])

    m.chapter('6. 결과')
    m.h('6.1 결과물 설명')
    m.p('결과물은 C11 로드맵 생성·검증기, macOS 실행 스크립트, 교육과정·지표 CSV, 독립 기준 탐색·회귀 테스트, 실험 자동화 도구와 원시 결과다. 학기별 과목·학점, 하드 검증, RGTO 값과 탐색 상태를 확인할 수 있다. 다음은 저장된 macOS 데모이며 기이수 없는 가상 학생을 사용한다.[4,5]')
    m.table('표 12. macOS 데모 입력',['입력','값'],[
        ['교육과정 / 현재 학년','2025 / 3학년'],['시작 / 기간 / 상한','2027년 1학기 / 4학기 / 18학점'],
        ['목표 / 경로','신규 전공 24학점 / A'],['모듈 선호 / 지표','7 인공지능 → 9 시스템소프트웨어 → 10 컴퓨터보안 / RGTO'],
        ['기이수 / 후보 / 선택','기이수 없음 / n=15 / k=8']],[1.2,4])
    demo=ev.performance[('demo','dp')][0]
    schedule=[]
    for t in range(4):
        chosen=[c for c,o in demo['plan'] if o==t]
        schedule.append([f'{2027+t//2}-{t%2+1}', '\n'.join(c+' '+ev.name(c) for c in chosen),sum(ev.credit(c) for c in chosen)])
    m.table('표 13. 세 알고리즘의 데모 학기별 계획',['학기','과목','학점'],schedule,[.7,3.9,.5])
    m.p('세 결과 모두 HARD PASS, 신규 24학점·초과 0, R=(6,0,0), G=1.0000(3/3), T=1.2500, O=0.8509615였다. 이 데모에서는 과목·학기 대응과 목적함수 값이 같았다. 개인 입력에서 기이수 과목이 달라지면 같은 잔여 목표라도 후보·필수·지표가 달라질 수 있으므로 다른 입력의 T=0.375 또는 O=0.9375와 혼합하지 않는다.')

    m.h('6.2 시험 및 평가')
    m.h('6.2.1 프로토콜·시나리오·집계 단위',3)
    m.p('실험은 저장된 동일 macOS 환경에서 알고리즘·조건마다 새 프로세스를 순차 실행했다. 민감도는 19개 사례×6순서×세 알고리즘=342회와 소규모 oracle 108회로 450회다. 확정 RGTO의 성능은 16개 사례×세 알고리즘×3반복=144회다. 총 594회이며 회귀 실행은 별도로 구분한다.[5]')
    m.table('표 14. 실험군과 통제 변수',['실험군','변화','유지한 조건·주의점'],[
        ['후보 수','n=3,5,9,14,24,36','s=4, 목표=6, 필수 기이수. 모듈 추가에 따른 과목·그래프 구성 변화 동반'],
        ['학기 수','s=1,2,4,6','n=9, 목표=12, 동일 모듈·기이수'],['목표 학점','3,9,15,24,30','n=9, s=4. 30은 후보 학점 부족으로 불가능'],
        ['기존 데모','n=15, s=4, 목표=24','필수 미이수, 모듈 7→9→10'],['전체 입학','n=42, s=8, 목표=60','민감도 사례에 포함. 소규모 후보 실험과 목표·학기도 다름'],
        ['민감도','RGTO/RGOT/RTGO/RTOG/ROGT/ROTG','같은 사례·알고리즘의 하드·학점 기준 유지']],[1.1,1.7,3])
    m.p('시간은 함수 CPU·monotonic wall을 따로 기록하고 성능 3회 중앙값과 최소~최대를 제시한다. 그림의 오차선은 관측 범위이지 신뢰구간이 아니다. 프로세스 제한은 3초이고 timeout/resource_limit는 완료 시간 통계에 넣지 않는다. 테스트용 별도 차등 회귀는 5초 제한이다. 유효해율·최적 점수 일치·시간·메모리를 하나의 가중 점수로 합치지 않는다.')
    m.p('사례 A~I는 입학, 일부 필수 이수, 잔여 학점 적음, 학기 부족, 엇복학, 초과학기, 여러 분야, 다른 목표, 인정 과목을 표현한다. 경로 B·잔여 0·2026을 추가했다. X_mandatory_opening은 이름과 달리 실제 자료에서 종합설계2가 양 학기 개설이라 유효하다. 실제 불가능은 D_short_horizon, X_credit_shortage, X_capacity, X_capstone_order 네 사례다. 필수 개설 불일치 진단은 별도 합성 회귀로 확인했다.')

    m.h('6.2.2 유효성·최적 점수·독립 검증',3)
    m.table('표 15. 품질 비교의 분모 구분',['알고리즘','유효해 / 존재 확인 90조건','최적 점수 일치 / 기준 84조건'],[
        ['Greedy','90/90','82/84 (97.62%)'],['DP','84/90, 자원 제한 6','84/84'],['Backtracking','84/90, 시간 초과 6','84/84']],[1,2,2])
    m.p('90은 15개 유효 사례×6순서이며 전체 입학의 6조건도 포함한다. 독립 최적 기준을 확인한 것은 14개 소규모 유효 사례×6=84조건이다. 불가능 4사례×6=24조건은 유효해율에서 분리한다. DP/Backtracking의 84/84를 전체 입력에서 최적성이 증명된 비율로 해석하지 않는다.')
    m.fig(figs['quality'],'그림 2. 동일한 유효 기준 조건 84개에서 목적함수 점수 일치. 같은 학생의 서로 다른 순서를 포함하므로 독립 무작위 표본은 아니다.[5]')
    m.p('독립 탐색은 필수과목도 미선택 분기를 열고 잎에서 누락을 거부한다. DP 병합과 BT 학점 상·하한을 쓰지 않으며 개설·학기 용량만 사전 제외한다. 본 민감도에서 18개 소규모×6순서×두 정확 알고리즘=216건, 고정 시드 24개×6순서×두 알고리즘=288건으로 총 504건이 일치했다. 별도 회귀의 알고리즘·oracle 실행 576회는 위 594회에 더해 세지 않는다.[6]')
    m.p('독립 탐색도 공통 검증·점수를 공유하므로 수식 자체의 독립 증명은 아니다. G 순차·동시·역순과 기이수 관계, O=(5,2)/(2,5), T의 손계산 예제, H6/H7·잔여0·합성 필수 개설·자원 제한을 별도 검사했다. 준비된 유한한 범위의 검증임을 명시한다.')
    m.h('그리디의 비최적 사례: A_small',3)
    m.table('표 16. n=8·4학기·24학점·모듈 4의 RGTO 결과',['알고리즘','E','R','G ↑','T ↓','O ↑'],[
        [LABEL[a],num(ev.get('A_small',a)['excess'],1),rg(ev.get('A_small',a)),num(ev.get('A_small',a)['G'],4),num(ev.get('A_small',a)['T'],4),num(ev.get('A_small',a)['O'],4)] for a in ALG],[1,.5,.7,.8,.8,.8])
    m.p('그리디는 G=0.8333인 대신 T=1.5000·O=1.0000인 계획을 만들었고, 정확 탐색은 G=1.0000·T=1.6250·O≈0.9135였다. 모두 유효하지만 RGTO에서는 G를 먼저 보므로 그리디의 목적함수 값이 낮다. 이는 모든 지표가 동시에 나빠졌다는 뜻이 아니라 최종 우선순위에 비추어 지역 선택의 손실이 드러난 사례다. 해당 RGTO·RGOT 두 조건에서 82/84 차이가 발생했다.')

    m.h('6.2.3 기준 데모의 시간·메모리·탐색량',3)
    m.fig(figs['demo_performance'],'그림 3. 데모의 CPU 중앙값과 전체 프로세스 RSS 최대. CPU는 로그 축이고 RSS는 선형 축이다. 단위와 측정 대상이 다르다.[5]')
    m.table('표 17. 데모 3반복의 정량 결과',['구현','CPU ms 중앙값','CPU 최소~최대','wall ms 중앙값','RSS 최대 MiB'],[
        [LABEL[a],num(median(ev,'demo',a)),f"{min(x['cpu_ms'] for x in ev.performance[('demo',a)]):.3f}~{max(x['cpu_ms'] for x in ev.performance[('demo',a)]):.3f}",num(median(ev,'demo',a,'wall_ms')),num(max(x['process_peak_rss_kib'] for x in ev.performance[('demo',a)])/1024)] for a in ALG],[1.1,.9,1.1,.9,.9])
    m.table('표 18. 데모의 알고리즘별 탐색 지표',['구현','측정한 탐색량','주의점'],[
        ['Greedy','점수 평가 52회','탐색 노드가 아니라 공통 점수 함수 호출'],
        ['DP','전이 51,106; 최대 상태 2,208','전이와 상태는 서로도 다른 지표'],
        ['Backtracking','방문 959,115; 유효 계획 평가 110,600; 가지치기 카운터 517,028','학기 배정 거부와 노드 제거가 혼재하므로 pruned/states를 전체 트리 감소율로 쓰지 않음']],[1,2.1,2.3])
    m.p('이 입력에서 결과 품질은 동점이지만 CPU 중앙값은 크게 달랐다. DP가 Backtracking보다 약 79.1배 빠른 관측은 집합 병합과 잎별 반복 점수 계산의 차이와 부합한다. 그러나 전이와 방문을 같은 연산으로 나누어 축소율을 계산할 수 없고, 다른 입력에도 79.1배가 유지된다고 일반화하지 않는다. 이후 작은 입력에서는 시간 순위가 반대로 나타난다.')

    m.h('6.2.4 후보 수 n에 따른 순위 변화',3)
    nc=[c['id'] for c in ev.scaling if c['id'].startswith('size_n_')]
    m.fig(figs['scale_n'],'그림 4. s=4·목표=6학점·필수 기이수에서 후보 수 변화. 점은 CPU 중앙값, 오차선은 3회 최소~최대다.[5]')
    m.table('표 19. 후보 수별 CPU 중앙값(ms)',['n','Greedy','DP','Backtracking'],evidence_table(ev,nc),[.5,1,1,1.2])
    m.table('표 20. 후보 수별 서로 다른 탐색 지표',['n','Greedy 평가','DP 최대 상태','DP 전이','BT 방문'],[
        [row0(ev,c,'dp')['n'],row0(ev,c,'greedy')['evaluations'],row0(ev,c,'dp')['peak_states'],row0(ev,c,'dp')['transitions'],row0(ev,c,'backtracking')['states']] for c in nc],[.5,1,1.2,1,1.3])
    m.fig(figs['search_growth'],'그림 5. 후보 수 증가에 따른 DP 전이와 BT 방문. 두 패널의 수는 다른 작업 단위여서 직접적인 연산량 비율로 해석하지 않는다.[5]')
    m.p('관측: n=3·5·9에서 Backtracking이 DP보다 빨랐고 n=14·24·36에서는 DP가 더 빨랐다. n=3에서 BT 방문은 37개뿐인데 DP는 최대 상태 7개를 처리하면서 약 1.098ms를 사용했다. n=36에서는 BT 방문 149,759개와 DP 전이 4,182개가 기록됐고 시간은 각각 11.899ms·3.754ms였다.')
    m.p('가능한 설명: DP는 활성 상태가 적어도 고정 크기 상태·해시 층을 준비한다. 작은 탐색에서는 이 준비 비용의 상대 비중이 클 수 있다. 후보가 늘면 BT가 각 배정 경로를 다시 방문하는 비용이 증가하고 DP는 같은 학기·집합을 병합하여 중복 미래 탐색을 줄일 수 있다. 코드 구조와 탐색 지표는 이 해석에 부합한다.')
    m.p('해석 한계: 준비·점수·해시 비용을 분리 측정하지 않았으므로 원인별 기여율은 모른다. n을 모듈 추가로 바꾸어 과목 구성·개설·권장 그래프·R 벡터 차원도 달라졌다. 관측한 순위 전환을 “n=14가 보편적 임계점”으로 주장하지 않는다. 목표가 6학점이라 선택 수가 작으며 후보 대부분을 들어야 하는 전체 입학 문제와 난도가 다르다.')

    m.h('6.2.5 메모리와 고정 준비 비용의 관계',3)
    m.fig(figs['memory_growth'],'그림 6. 후보 수별 전체 프로세스 RSS 최고치. DP 배열 예약 96MiB와는 다른 측정량이다.[5]')
    m.table('표 21. 대표 입력의 RSS 최대(MiB)',['조건','Greedy','DP','Backtracking'],[
        [f"n={row0(ev,c,'dp')['n']}, s=4, 목표=6"]+[num(max(r['process_peak_rss_kib'] for r in ev.performance[(c,a)])/1024) for a in ALG] for c in [nc[0],nc[-1]]]+[
        ['데모 n=15, s=4, 목표=24']+[num(max(r['process_peak_rss_kib'] for r in ev.performance[('demo',a)])/1024) for a in ALG]],[2,1,1,1])
    m.p('DP의 최대 상태 수는 7→667로 증가했지만 이 실험군의 RSS는 대체로 약 11MiB로 비슷했다. 고정 상한의 두 층 배열과 해시 저장을 준비하는 구현 구조가 이 관측과 부합한다. Greedy·BT는 약 3MiB 수준의 전체 RSS를 보였다. 이것이 두 구현의 알고리즘 작업 공간이 정확히 3MiB라는 뜻은 아니다.')
    m.p('96MiB는 DP 상태·해시 배열의 최대 주소 공간 예약량이다. RSS는 실제 상주한 프로세스 페이지의 최고치로 입력·런타임도 포함한다. 두 값을 같은 막대에 섞거나 RSS 전후 차이만으로 순수 알고리즘 메모리를 단정하지 않는다. 작은 입력의 높은 준비 부담과 큰 입력의 상태 병합 이득은 시간·메모리를 함께 볼 때 해석할 수 있다.')

    m.h('6.2.6 계획 학기 수 s의 영향',3)
    sc=[c['id'] for c in ev.scaling if c['id'].startswith('size_s_')]
    m.fig(figs['scale_s'],'그림 7. n=9·목표=12학점에서 s 변화. 후보·모듈·기이수 조건을 유지했다.[5]')
    m.table('표 22. 학기 수별 CPU 중앙값(ms)',['s','Greedy','DP','Backtracking'],evidence_table(ev,sc),[.5,1,1,1.2])
    m.table('표 23. 학기 수와 탐색 지표',['s','DP 최대 상태','DP 전이','BT 방문','BT 유효 계획 평가'],[
        [row0(ev,c,'dp')['s'],row0(ev,c,'dp')['peak_states'],row0(ev,c,'dp')['transitions'],row0(ev,c,'backtracking')['states'],row0(ev,c,'backtracking')['valid_evaluated']] for c in sc],[.5,1,1,1,1.4])
    m.p('관측: s=1에서는 BT 0.020ms, Greedy 0.029ms, DP 0.083ms였고 s=6에서는 각각 BT 28.375ms, Greedy 0.142ms, DP 2.380ms였다. BT 방문은 9→56,965개로 늘었다. DP의 최대 상태는 s=2·4·6에서 256개로 같지만 전이는 272→2,189→4,106회로 증가했다.')
    m.p('가능한 설명: 학기가 늘면 같은 과목을 놓을 수 있는 시점과 조합이 많아진다. BT는 그 배정을 되돌리며 다시 방문하고, DP는 층별 같은 선택 집합을 합친다. 따라서 후보 수가 같아도 s가 실행 부담을 크게 바꿀 수 있다. 제약이 촘촘한 s=1에서는 유효 완성 계획 평가가 1회뿐이어서 작은 BT 탐색이 매우 짧았다.')
    m.p('해석 한계: 한 학기 사례의 수십 마이크로초 차이를 안정적인 일반 순위로 확대하지 않는다. 세 번 반복은 입력분포의 평균이나 통계적 유의성 증명이 아니고 통계 출력·카운터 비용도 포함한다. s 변화에 따라 유효 배정 수와 최적 계획도 달라질 수 있다.')

    m.h('6.2.7 목표 학점과 사전 불가능 판정',3)
    gc=[c['id'] for c in ev.scaling if c['id'].startswith('size_goal_')]
    m.fig(figs['scale_goal'],'그림 8. n=9·s=4에서 목표 학점 변화. 불가능한 30학점은 성공 계획 곡선에서 제외했다.[5]')
    m.table('표 24. 목표별 CPU 중앙값(ms)과 상태',['목표','Greedy','DP','Backtracking','상태'],[
        [row0(ev,c,'dp')['goal']]+[num(median(ev,c,a)) for a in ALG]+['후보 부족: G 탐색 실패, DP/BT 불가능' if c=='size_goal_30' else '세 결과 유효'] for c in gc],[.5,.8,.8,.9,2])
    m.p('관측: BT는 목표 15에서 11.531ms, 목표 24에서 6.982ms로 목표가 더 커졌는데도 빨라졌다. 방문도 16,378→6,913개, 평가한 유효 계획도 4,052→2,306개로 줄었다. DP는 같은 두 목표에서 최대 상태 382→511, 전이 3,998→6,959로 증가했고 시간은 2.154→2.225ms였다.')
    m.p('가능한 설명: 목표가 후보 총량에 가까워지면 필요한 선택 집합이 제한되고 잔여 상한 가지치기가 일찍 작동할 수 있다. 같은 목표 증가라도 DP의 집합·전이와 BT의 생존 경로는 다르게 변한다. 따라서 “목표 학점이 커지면 모든 알고리즘이 단조롭게 느려진다”는 결론은 이 자료와 맞지 않는다.')
    m.p('30학점은 9개 일반 후보의 총량 27학점을 넘어 해가 없다. 정확 탐색은 후보 부족을 사전 판정하여 DP 0.006ms·BT 0.016ms에 종료했다. 이 시간은 성공 계획 생성의 처리 속도와 구분한다. 그리디의 0.159ms 실패도 다른 반환 의미이며 이 사례로 보편적 순위를 정하지 않는다.')

    m.h('6.2.8 큰 전체 입학 입력과 자원 한도',3)
    m.table('표 25. n=42·s=8·목표=60·필수 미이수',['구현','관측','판정 범위'],[
        ['Greedy','유효한 계획 반환','해 존재는 확인했지만 이 계획의 최적성은 미확인'],
        ['DP','RESOURCE_LIMIT','기록된 상태·전이 예산 안에서 정확 탐색 미완료'],
        ['Backtracking','프로세스 3초 제한 초과','완료 시간·최적성·해 부재를 판정하지 않음']],[1,1.6,2.8])
    m.p('후보 36개·목표 6학점 실험이 빠르게 끝났다고 이 전체 입학 입력도 쉽게 풀리는 것은 아니다. 이 사례는 목표·학기·필수 비율까지 다르므로 순수 n 변화 실험과 별도의 난도 사례로 해석한다. 현재 제한에서의 완료 범위 자체를 비교 결과로 남긴다. timeout을 3,000ms의 정상 함수 완료값으로 그리거나 불가능으로 집계하지 않는다.')

    m.h('6.2.9 RGTO 민감도와 지표 사이의 손익',3)
    m.p('R을 첫 지표로 고정하고 G/T/O의 6순서를 비교했다. 하드 제약·초과학점·학생 입력·알고리즘은 유지한다. 목적은 우선순위를 바꾸었을 때 어느 지표·과목·학기 배정이 달라지는지 확인하는 것이다. RGTO 유지는 교육적 순서 우선의 설계 정책과 관측된 손익을 함께 고려한 결정이며, 단일 우선순위의 객관적 우월성을 실험으로 증명한 것은 아니다.')
    m.fig(figs['tradeoff'],'그림 9. A_small의 DP: R·초과학점은 같지만 G와 T/O 사이에 손익이 발생한다.[5]')
    m.table('표 26. 동일 입력의 6순열별 DP 점수',['순서','G ↑','T ↓','O ↑'],[
        [o,num(ev.get('A_small',order=o)['G'],4),num(ev.get('A_small',order=o)['T'],4),num(ev.get('A_small',order=o)['O'],4)] for o in base.ORDERS],[1,1,1,1])
    m.p('RGTO→RTGO에서 G는 1→0.8333으로 낮아지고 T는 1.625→1.500, O는 0.9135→1.000으로 개선됐다. 같은 과목 집합의 학기 배정이 달라진 결과다. T/O가 개선됐다고 RGTO 목적함수에서도 더 좋은 계획이 되는 것은 아니다. 반대로 G 우선이 모든 교육적 상황에 최선이라는 의미도 아니다.')
    m.fig(figs['sensitivity_heatmap'],'그림 10. 유효한 DP 사례 14개의 RGTO 대비 ΔG·ΔT·ΔO. 패널마다 단위·색상 범위가 달라 색 강도를 패널 사이에서 직접 비교하지 않는다.[5]')
    sens=[]
    for a in ALG:
        for o in base.ORDERS[1:]:
            rs=[r for r in ev.analysis['sensitivity'] if r['algorithm']==a and r['order']==o]
            sens.append([LABEL[a],o,f"{sum(r['assignment_changed'] for r in rs)}/{len(rs)}",f"{sum(r['selected_changed'] for r in rs)}/{len(rs)}"])
    m.table('표 27. RGTO 대비 배정·과목 집합 변화',['알고리즘','순서','배정 또는 구성 변화','과목 집합 변화'],sens,[1,.7,1.4,1.2])
    m.p('대부분의 변화는 같은 과목의 학기 배정 변화였으며, 집합 변화와 구분해 기록했다. 다른 배정이 같은 점수를 가질 수도 있어 변화 횟수만으로 품질 악화나 알고리즘 불안정성을 판정하지 않는다. 본 자료는 R 고정 6순열의 분석이며 모든 24순열을 실험했다고 표현하지 않는다.')

    m.h('6.2.10 G·O 편향과 대안 수식의 진단',3)
    au=ev.audit
    m.table('표 28. 지표 진단 결과',['항목','값','집계 단위'],[
        ['G 평가 관계가 0개',au['zero_pair_plans'],'유효 실행 출력 수'],
        ['후속 과목의 선행과목 생략',au['plans_with_omitted_predecessors'],'유효 실행 출력 수'],
        ['단일 학기 개설 과목 포함',au['plans_with_single_term_courses'],'유효 실행 출력 수'],
        ['2025/26 개설 유형 불일치',au['changed_annual_offering_patterns'],'과목 수']],[2.4,.5,1.4])
    m.p('같은 계획이 여러 알고리즘·순서·oracle에서 반복될 수 있어 앞 세 수는 독립 학생 수가 아니다. G는 선행과목을 선택하지 않으면 분모가 줄어드는 편향이 있고, 단일 학기 과목은 허용 학기에 배정하면 O=1이 되는 구조적 특성이 있다.')
    m.p('누락 선행관계를 미준수로 추가한 G, 평가 쌍이 0이면 1로 둔 G, 양 학기 개설 과목만 평균한 O를 기존 계획에 재적용해 진단했다. 대안 수식으로 다시 최적화하지 않았으므로 대안의 최적 계획·실행시간·공정성이 개선됐다고 결론 내리지 않는다. 본 비교에는 검증한 PDF 기본 정의를 유지한다.')

    m.h('6.2.11 비교 결론과 타당성 한계',3)
    m.table('표 29. 관측·가능한 원인·한계의 분리',['조건과 관측','가능한 설명','확정하지 않은 주장'],[
        ['n=3에서 BT가 DP보다 빠름','작은 방문 트리와 DP 고정 상태·해시 준비 부담','준비 비용이 전체 차이의 몇 %인지 미측정'],
        ['n=14/24/36 실험에서 DP가 BT보다 빠름','상태 병합과 BT 배정 경로 증가','n=14라는 일반적 임계점'],
        ['s=1→6에서 BT 시간·방문 급증','배정 가능한 학기 조합 증가','모든 개설 그래프에서 같은 증가율'],
        ['목표 15→24에서 BT 시간 감소','선택 집합 제한과 가지치기 양상 변화','목표 학점과 시간의 단조 관계'],
        ['그리디 일부 비최적, 데모는 동점','부분 선택과 전체 평가의 차이','그리디는 항상 최적 또는 항상 열등'],
        ['42후보에서 정확 탐색 한도','현재 구현의 자원·완료 범위','해 부재 또는 보편적인 알고리즘 순위']],[1.8,1.8,1.8])
    m.p('본 결과는 세 번 반복·단일 macOS 환경·가상 학생·유한 원자료의 관측이다. CPU 모델·부하 제어가 완전히 기록되지 않았고 원인별 프로파일링·통계적 유의성 검정도 하지 않았다. 미세 시간 순위와 큰 시간 차이를 구분한다. 후보 변화에 과목 구성 변화가 동반되므로 그래프를 점근 복잡도의 실증 증명으로 사용하지 않는다.')
    m.p('정확도 기준도 공통 점수·검증을 공유한다. 기준 점수 일치율, 유효해 생성률, 완료율은 서로 다른 분모를 쓴다. 프로세스 RSS에는 로딩·런타임이 포함되고 함수 시간에는 그래프 준비가 제외된다. 로그·카운터 비용을 별도로 제거하지 않았으므로 작은 입력의 초미세 순위는 재측정 시 달라질 수 있다.')

    m.h('6.3 기대성과')
    m.p('학문적으로는 같은 제약 문제에서 세 탐색 구조의 차이를 재현 가능한 조건별 관측으로 연결했다. 구현 측면에서는 실제 교육과정 자료를 후보·검증·지표로 분리하고 오류·탐색 실패·해 부재·자원 한도를 구분했다. 학생에게는 전공 계획의 제약 충돌과 평가 기준을 설명할 수 있는 프로토타입을 제공한다.')
    m.p('학생 만족도·행정 비용 절감·졸업률 개선을 측정한 연구는 아니므로 경제적 효과나 교육 효과를 수치로 주장하지 않는다. 실제 개인 자료를 사용하는 확장에서는 인정 내역과 개인정보를 별도 관리하고 모델의 판정 범위를 명시해야 한다.')

    m.chapter('7. 작업진행 방법')
    m.h('7.1 설계 일정 및 역할 분담')
    m.p('요구사항·공식 자료·공통 평가·탐색 구현·검증·보고서의 순서로 진행하였다. 아래 일정과 역할은 제공된 기존 최종보고서의 기록을 따른다. 기여도 비율이나 작업 시간까지 별도로 측정했다는 뜻은 아니다.[8]')
    m.table('표 30. 프로젝트 일정과 역할',['단계','기간','담당'],[
        ['요구사항 정리','11.08~11.29','송하경'],['공식 자료 수집·정규화','11.10~12.01','이승준'],
        ['공통 제약·평가 개발','11.29~12.01','이승준'],['Greedy·DP·Backtracking 구현','11.26~12.05','송하경·유혜림·김민준'],
        ['실험·검증','12.06~12.07','이승준'],['보고서 작성','12.06~12.07','이승준']],[2,1,1.5])
    m.p('통합 이후에는 공통 계약을 유지하며 H1~H9·점수·독립 탐색을 검증하고, 민감도와 규모 실험의 원시 결과를 보존하였다. 본 전면 개정에서는 macOS 비교 자료를 중심으로 관측·가능한 원인·한계를 재구성하고 단일 알고리즘 추천 표현을 제거하였다.')

    m.chapter('8. 결론')
    m.h('8.1 결론')
    m.p('본 과제는 학교 교육과정과 과거 개설 데이터를 이용한 전공 로드맵을 C11로 구현하고 세 알고리즘을 동일한 제약·목적함수로 비교했다. 입력 크기를 후보 n으로 명시하고 학기 s·목표 학점·원본 N과 분리하였다. 소규모 독립 기준 대조 504건, 손계산 점수·경계·한도 회귀를 통해 준비된 범위의 동작을 검증했다.')
    m.p('단일 승자를 정하지 않는다. 후보 3개에서 Backtracking은 DP보다 빨랐지만, 같은 목표 6학점 실험군의 후보 14·24·36개에서는 DP가 더 빨랐다. 작은 입력에서는 고정 준비 비용, 큰 탐색에서는 중복 상태 병합과 경로 증가가 가능한 설명이다. 다만 원인별 분리 측정을 하지 않아 인과 기여율은 미확인이다.')
    m.p('학기 수는 후보 수가 같아도 탐색을 크게 늘렸고, 목표 학점은 더 커져도 BT의 방문이 줄어드는 사례가 있었다. 그리디는 빠른 결과를 보였으나 유효 기준 84조건 중 두 조건에서 최적 점수와 달랐다. 정확 탐색도 전체 입학 입력에서 자원·시간 제한에 도달했다. 따라서 결과 품질·시간·메모리·완료 범위를 각각 비교하는 것이 본 과제의 결론이다.')
    m.h('8.2 향후 계획')
    m.p('첫째, 더 많은 사례·반복·환경 기록으로 미세 시간 차이의 안정성을 확인한다. 둘째, DP 초기화·해시·점수·전이와 BT 검증·재귀 비용을 분리 프로파일링하여 원인 가설을 검증한다. 셋째, 목표·그래프·개설 유형을 더 정교하게 통제한 크기 실험과 가지치기 제거 대조 실험을 수행한다.')
    m.p('넷째, 메모리·탐색 순서를 개선한 뒤 큰 입력의 완료 범위를 다시 비교한다. 다섯째, G/O 대안 목적함수로 실제 재최적화하여 편향과 품질 변화를 확인한다. 실제 학사 적용은 미래 개설·시간표·정원·개인 인정·전공 외 요건을 검증하는 별도 확장이다. 이러한 후속 항목을 이미 측정하거나 해결한 결과로 표현하지 않는다.')

    m.chapter('9. 참고문헌')
    refs=[
        '[1] 「희망 학습 분야 맞춤형 수강 로드맵 최적화」, 제공 프로젝트 설계기준 24쪽 PDF, 5.2·7·10·11·12절.',
        '[2] 「25학번 이수체계 + 전공교육과정」, 저장소 references/의 제공 학교 자료. 모듈·권장 관계·권장 시기의 저장 근거.',
        '[3] 「2026년도 이수체계도」 및 data/source/, data/metrics/의 제공 CSV. 과거 개설·분반·정규화 자료.',
        f"[4] Course-Roadmap-Optimizer, C11 소스·검증·연구 도구, 문서 작성 기준 Git HEAD {ev.head[:12]}. 보고서 제작 중 변경은 내부 증거 묶음의 파일별 해시로 보존.",
        f"[5] generated/research/results.jsonl, results.csv, analysis.json, metric_audit.json, manifest.json 및 experiments/protocol.json, macOS 측정 594회. 측정 기준 HEAD {ev.manifest['git_head'][:12]}와 당시 수정 상태·SHA-256 포함.",
        '[6] tests/exhaustive_oracle.c, tests/test_research.py, tests/v13_test.c, tests/objective_regression.c, tests/resource_limit_test.c 및 차등 회귀 원시 결과. 고정 시드 20261207.',
        '[7] 「설계보고서_양식.hwp」, 사용자 제공 최종보고서 양식. 장·절 구조와 작성 항목의 기준. 예시 가중 총점에 의한 알고리즘 선정은 적용하지 않음.',
        '[8] 「보고서 모음집.zip」의 「최종보고서_9조.hwp」, 사용자 제공 기존 보고서. 표지·팀원·일정·역할 기록의 출처. 본 보고서의 성능 자료는 기존 보고서의 Windows 실행이 아니라 [5]의 macOS 측정이다.',
        '[9] 「희망 학습 분야 수강 로드맵 프로젝트 종합보고서」, 저장소 docs/의 종합 PDF. 상세 구현·수식·원시 자료 대응을 참고하고 조건별 비교 취지로 개정.'
    ]
    for t in refs:m.p(t)
    m.small('원 설계 PDF SHA-256: '+ev.manifest['design_pdf_sha256'])
    m.p('새로운 산업 통계·시장 동향·교육 효과에 대한 외부 수치를 사용하지 않았다. 코드·제공 자료·저장된 관측 결과의 범위에서 기술하며 재현 명령과 세부 수치는 부록에 수록한다.')

    m.chapter('부록 A. 입력·실행·재현 방법')
    m.code('''# macOS, repository root
cc --version
bash run_tests.sh
bash run_team_demo.sh
bash run_research.sh

# Preserve saved measurements when rerunning:
bash run_research.sh --output generated/research_again

# Editable student input:
bash run_profile_input.sh
bash run_team_user.sh''')
    m.p('C11 컴파일러와 Python 3.9 이상이 필요하다. 사용자 프로필은 남은 학점·모듈 선호·시작·기간·상한·경로를 입력하고, 기이수는 별도 CSV로 기록한다. 제공 데모는 가상 학생이다. 전체 실험 재실행 시 기기 부하와 실행 상태가 달라질 수 있어 기존 원시 측정과 섞지 않는다.')
    m.table('표 A1. 저장 파일과 해석',['파일','용도'],[
        ['results.jsonl / results.csv','상태·n/s/목표·시간·RSS·지표·배정·통계'],['analysis.json','독립 기준 비교와 순서별 변화'],
        ['metric_audit.json','G/O 대안 재평가·개설 변화'],['manifest.json','측정 환경·빌드·수정 상태·파일 해시'],
        ['experiments/final_decisions.json','평가 정책과 조건별 관측·가설·한계'],['build/research_regressions/differential_results.json','고정 시드 차등 회귀의 원시 결과']],[1.6,3.4])
    m.p('이 PDF에는 project_evidence.zip을 내부 첨부한다. 코드·테스트·원자료·설계 PDF·594회 원시 자료와 회귀 기록이 들어 있다. PDF 뷰어의 첨부 목록에서 추출할 수 있다. 본문과 아래 상세 수치는 첨부를 열지 않아도 읽을 수 있다.')

    m.chapter('부록 B. 전체 성능 측정 수치')
    m.p('각 행은 3회 중앙 CPU·wall(ms)와 3회 중 최대 프로세스 RSS(MiB)다. 괄호 안은 CPU 최소~최대다. 상세 입력은 n·s·목표로 함께 표시한다. 상태가 불가능인 경우 성공 계획의 시간과 구분한다.[5]')
    for c in ev.scaling:
        x=row0(ev,c['id'],'dp');m.h(f"{c['id']}: n={x['n']}, s={x['s']}, 목표={x['goal']:g}",3)
        data=[]
        for a in ALG:
            rs=ev.performance[(c['id'],a)]
            data.append([LABEL[a],rs[0]['outcome'],num(median(ev,c['id'],a)),f"{min(r['cpu_ms'] for r in rs):.3f}~{max(r['cpu_ms'] for r in rs):.3f}",num(median(ev,c['id'],a,'wall_ms')),num(max(r['process_peak_rss_kib'] for r in rs)/1024)])
        m.table('',['구현','상태','CPU','최소~최대','wall','RSS'],data,[1.2,1.1,.7,1.1,.7,.7])

    m.chapter('부록 C. 민감도 사례와 상세 점수')
    m.p('공통 기본값은 2025 코호트·현재 3학년·2030년 1학기·학기당 18학점·경로 A다. 사례별 전체 프로필과 기이수 CSV는 내부 증거에 보존한다. 아래는 입력 규모와 실제 상태, R 고정 6순서에서의 DP 점수다. 다른 구현의 모든 원문도 내부 results.jsonl에 있다.[5]')
    m.table('표 C1. 19개 사례의 입력과 실제 RGTO 상태',['사례','n','s','목표','DP 상태'],[
        [c['id'],ev.get(c['id'],'greedy')['n'],c['semesters'],c['goal'],ev.get(c['id'])['outcome']] for c in ev.cases],[2.3,.4,.4,.5,1.3])
    for c in ev.cases:
        m.h(c['id'],3);data=[]
        for o in base.ORDERS:
            r=ev.get(c['id'],order=o)
            data.append([o,num(r['excess'],1),rg(r),num(r['G'],4),num(r['T'],4),num(r['O'],4)] if r.get('valid') else [o,r['outcome'],'—','—','—','—'])
        m.table('',['순서','E/상태','R','G','T','O'],data,[.8,1.3,1.9,.7,.7,.7])
    return m


def render_pdf(m,ev,fonts,destination):
    from reportlab.lib import colors
    from reportlab.lib.pagesizes import A4
    from reportlab.lib.styles import ParagraphStyle
    from reportlab.pdfbase import pdfmetrics
    from reportlab.pdfbase.ttfonts import TTFont
    from reportlab.platypus import BaseDocTemplate,PageTemplate,Frame,Paragraph,Spacer,PageBreak,Table,TableStyle,Image,KeepTogether,Preformatted,CondPageBreak
    from reportlab.platypus.tableofcontents import TableOfContents
    from PIL import Image as PILImage
    for name,f in zip(['SubmitKR','SubmitKR-Bold'],fonts):pdfmetrics.registerFont(TTFont(name,str(f)))
    pdfmetrics.registerFontFamily('SubmitKR',normal='SubmitKR',bold='SubmitKR-Bold',italic='SubmitKR',boldItalic='SubmitKR-Bold')
    PW,PH=A4;LM=48;W=PW-96;navy=colors.HexColor('#17334C');teal=colors.HexColor('#168680');grey=colors.HexColor('#52677B')
    sty={
        'p':ParagraphStyle('P',fontName='SubmitKR',fontSize=10,leading=17,spaceAfter=9,wordWrap='CJK',textColor=navy),
        'small':ParagraphStyle('Small',fontName='SubmitKR',fontSize=8.2,leading=12.6,spaceAfter=7,wordWrap='CJK',textColor=grey),
        'caption':ParagraphStyle('TableCaption',fontName='SubmitKR',fontSize=8.2,leading=12.6,spaceAfter=6,wordWrap='CJK',textColor=grey,keepWithNext=True),
        'h1':ParagraphStyle('H1',fontName='SubmitKR-Bold',fontSize=21,leading=30,spaceAfter=17,wordWrap='CJK',keepWithNext=True,textColor=navy),
        'h2':ParagraphStyle('H2',fontName='SubmitKR-Bold',fontSize=13,leading=20,spaceBefore=15,spaceAfter=8,wordWrap='CJK',keepWithNext=True,textColor=teal),
        'h3':ParagraphStyle('H3',fontName='SubmitKR-Bold',fontSize=11,leading=17,spaceBefore=12,spaceAfter=7,wordWrap='CJK',keepWithNext=True,textColor=teal),
        'cell':ParagraphStyle('Cell',fontName='SubmitKR',fontSize=8.1,leading=12.2,wordWrap='CJK',textColor=navy),
        'head':ParagraphStyle('Head',fontName='SubmitKR-Bold',fontSize=8.3,leading=12.4,wordWrap='CJK',textColor=colors.white),
        'code':ParagraphStyle('Code',fontName='Courier',fontSize=7.4,leading=11,spaceBefore=5,spaceAfter=10,backColor=colors.HexColor('#F1F5F9'),borderPadding=7,textColor=navy),
        'cover':ParagraphStyle('Cover',fontName='SubmitKR-Bold',fontSize=27,leading=40,spaceAfter=17,wordWrap='CJK',textColor=navy),
        'coverSub':ParagraphStyle('CoverSub',fontName='SubmitKR',fontSize=14,leading=24,spaceAfter=24,wordWrap='CJK',textColor=grey),
    }
    class Doc(BaseDocTemplate):
        def afterFlowable(self,f):
            if isinstance(f,Paragraph) and f.style.name in ['H1','H2','H3']:
                title=f.getPlainText()
                if title=='목차':return
                level=0 if f.style.name=='H1' else 1
                if level and not title.startswith('6.2.'):return
                key='s'+hashlib.sha1(title.encode()).hexdigest()[:14]
                self.canv.bookmarkPage(key);self.canv.addOutlineEntry(title,key,level)
                self.notify('TOCEntry',(level,title,self.page,key))
    def page(c,d):
        if d.page==1:return
        c.saveState();c.setFillColor(grey);c.setFont('SubmitKR',7.5)
        c.drawString(LM,PH-26,'설계과제 최종보고서 · 9조 · macOS 알고리즘 성능 비교')
        c.setStrokeColor(colors.HexColor('#CAD5DF'));c.line(LM,PH-34,PW-LM,PH-34)
        c.drawString(LM,25,'희망 학습 분야 맞춤형 수강 로드맵 최적화  |  2026.12.07')
        c.drawRightString(PW-LM,25,str(d.page));c.restoreState()
    doc=Doc(str(destination),pagesize=A4,leftMargin=LM,rightMargin=LM,topMargin=51,bottomMargin=43,
        title='설계과제 최종보고서 — '+TITLE,author='9조',subject='macOS 실행 기반 조건별 알고리즘 성능·정확도 비교',pageCompression=1)
    doc.addPageTemplates([PageTemplate(id='main',frames=[Frame(LM,43,W,PH-94,leftPadding=0,rightPadding=0,topPadding=0,bottomPadding=0)],onPage=page)])
    story=[]
    def para(t,s='p'):return Paragraph(escape(str(t)).replace('\n','<br/>'),sty[s])
    def tbl(headers,rows,widths=None,caption=''):
        cap=para(caption,'caption') if caption else None
        data=[[para(x,'head') for x in headers]]+[[para(x,'cell') for x in row] for row in rows]
        widths=[W*x/sum(widths) for x in widths] if widths else [W/len(headers)]*len(headers)
        t=Table(data,colWidths=widths,repeatRows=1,hAlign='LEFT')
        pad=4
        t.setStyle(TableStyle([('BACKGROUND',(0,0),(-1,0),navy),('VALIGN',(0,0),(-1,-1),'TOP'),
            ('LEFTPADDING',(0,0),(-1,-1),6),('RIGHTPADDING',(0,0),(-1,-1),6),
            ('TOPPADDING',(0,0),(-1,-1),pad),('BOTTOMPADDING',(0,0),(-1,-1),pad),
            ('ROWBACKGROUNDS',(0,1),(-1,-1),[colors.white,colors.HexColor('#F2F6F9')]),
            ('LINEBELOW',(0,1),(-1,-1),.25,colors.HexColor('#D6E0E8'))]))
        if len(rows)<=8:story.append(KeepTogether(([cap] if cap is not None else [])+[t,Spacer(1,9)]))
        else:
            story.append(CondPageBreak(90))
            if cap is not None:story.append(cap)
            story.extend([t,Spacer(1,9)])
    story.extend([Spacer(1,45),para('설계과제 최종보고서','cover'),para('설계과제명: '+TITLE,'coverSub')])
    tbl(['항목','내용'],[['교과목명','알고리즘'],['담당교수','정진우'],['조','9조'],['실행 환경','macOS arm64'],['작성 기준일','2026년 12월 7일']],[1,3])
    tbl(['학번','이름'],TEAM,[1.5,2.5])
    story.extend([Spacer(1,14),para('입력 조건별 결과 품질·실행시간·메모리·탐색량의 비교','h2'),para('단일 승자를 선정하지 않고 관측 결과와 가능한 원인, 측정 범위와 한계를 구분한다. 제공 HWP 양식의 장·절 구조를 따르며 정량 평가를 중심으로 전면 개정하였다.','small')])
    story.append(PageBreak());story.append(para('목차','h1'))
    toc=TableOfContents();toc.levelStyles=[ParagraphStyle('TOC0',fontName='SubmitKR',fontSize=10,leading=15,spaceBefore=0,textColor=navy),ParagraphStyle('TOC1',fontName='SubmitKR',fontSize=8.8,leading=13,spaceBefore=0,leftIndent=13,textColor=grey)]
    story.append(toc)
    for index,(kind,b) in enumerate(m.blocks):
        if kind=='chapter':story.extend([PageBreak(),para(b,'h1')])
        elif kind in ['h2','h3']:
            following=m.blocks[index+1][0] if index+1<len(m.blocks) else ''
            story.append(CondPageBreak(290 if following=='fig' else 260 if following=='table' else 80))
            story.append(para(b,kind))
        elif kind in ['p','small']:story.append(para(b,kind))
        elif kind=='page':story.append(PageBreak())
        elif kind=='code':story.append(Preformatted(b,sty['code'],maxLineLength=90))
        elif kind=='table':
            tbl(b['headers'],b['rows'],b['widths'],b['caption'])
        elif kind=='fig':
            iw,ih=PILImage.open(b['path']).size;height=min(W*ih/iw,370);width=height*iw/ih
            story.append(KeepTogether([Image(b['path'],width=width,height=height),Spacer(1,4),para(b['caption'],'small'),Spacer(1,7)]))
        elif kind=='note':
            t=Table([[para(b)]],colWidths=[W]);t.setStyle(TableStyle([('BACKGROUND',(0,0),(-1,-1),colors.HexColor('#E9F4F1')),('BOX',(0,0),(-1,-1),.4,colors.HexColor('#A8CFC5')),('LEFTPADDING',(0,0),(-1,-1),10),('RIGHTPADDING',(0,0),(-1,-1),10),('TOPPADDING',(0,0),(-1,-1),8),('BOTTOMPADDING',(0,0),(-1,-1),2)]));story.extend([t,Spacer(1,9)])
    doc.multiBuild(story)


def render_docx(m,destination):
    from docx import Document
    from docx.shared import Cm,Pt,RGBColor,Inches
    from docx.oxml import OxmlElement
    from docx.oxml.ns import qn
    from docx.enum.text import WD_ALIGN_PARAGRAPH
    d=Document();sec=d.sections[0];sec.page_height=Cm(29.7);sec.page_width=Cm(21)
    sec.top_margin=Cm(2.0);sec.bottom_margin=Cm(2.0);sec.left_margin=Cm(1.9);sec.right_margin=Cm(1.9)
    for name in ['Normal','Title','Subtitle','Heading 1','Heading 2','Heading 3','Caption']:
        s=d.styles[name];s.font.name='Noto Sans KR';s.element.get_or_add_rPr().rFonts.set(qn('w:eastAsia'),'Noto Sans KR')
    normal=d.styles['Normal'];normal.font.size=Pt(10.5);normal.paragraph_format.line_spacing=1.45;normal.paragraph_format.space_after=Pt(7)
    for name,size in [('Heading 1',19),('Heading 2',13),('Heading 3',11)]:
        s=d.styles[name];s.font.size=Pt(size);s.font.color.rgb=RGBColor.from_string('17334C');s.font.bold=True;s.paragraph_format.keep_with_next=True
    d.styles['Heading 2'].font.color.rgb=RGBColor.from_string('168680')
    cap=d.styles['Caption'];cap.font.size=Pt(8.5);cap.font.color.rgb=RGBColor.from_string('52677B')
    d.core_properties.title='설계과제 최종보고서 — '+TITLE;d.core_properties.author='9조';d.core_properties.subject='macOS 조건별 알고리즘 성능 비교'
    d.core_properties.created=datetime(2026,12,7);d.core_properties.modified=datetime(2026,12,7)
    hp=sec.header.paragraphs[0];hp.text='설계과제 최종보고서 · 9조 · macOS 알고리즘 성능 비교';hp.style=d.styles['Caption']
    footer=sec.footer.paragraphs[0];footer.alignment=WD_ALIGN_PARAGRAPH.CENTER
    run=footer.add_run();field=OxmlElement('w:fldSimple');field.set(qn('w:instr'),'PAGE');run._r.addnext(field)
    def p(text,style=None):
        return d.add_paragraph(str(text),style=style)
    def tab(headers,rows,widths=None,caption=''):
        if caption:p(caption,'Caption').paragraph_format.keep_with_next=True
        table=d.add_table(rows=1,cols=len(headers));table.style='Table Grid';table.autofit=False
        if widths:
            for col,w in zip(table.columns,widths):col.width=Cm(17.2*w/sum(widths))
        for cell,txt in zip(table.rows[0].cells,headers):
            cell.text=str(txt);shade=OxmlElement('w:shd');shade.set(qn('w:fill'),'17334C');cell._tc.get_or_add_tcPr().append(shade)
            for pa in cell.paragraphs:
                for r in pa.runs:r.font.bold=True;r.font.color.rgb=RGBColor(255,255,255)
        repeat=OxmlElement('w:tblHeader');table.rows[0]._tr.get_or_add_trPr().append(repeat)
        for values in rows:
            cells=table.add_row().cells
            for cell,value in zip(cells,values):cell.text=str(value)
        for row in table.rows:
            if widths:
                for cell,w in zip(row.cells,widths):cell.width=Cm(17.2*w/sum(widths))
            node=OxmlElement('w:cantSplit');row._tr.get_or_add_trPr().append(node)
            for cell in row.cells:
                for pa in cell.paragraphs:
                    pa.paragraph_format.line_spacing=1.15;pa.paragraph_format.space_after=Pt(3)
                    for run in pa.runs:run.font.size=Pt(8.5)
        p('')
    p('설계과제 최종보고서','Title');p('설계과제명: '+TITLE,'Subtitle')
    tab(['항목','내용'],[['교과목명','알고리즘'],['담당교수','정진우'],['조','9조'],['실행 환경','macOS arm64'],['작성 기준일','2026년 12월 7일']],[1,3])
    tab(['학번','이름'],TEAM,[1.5,2.5]);p('입력 조건별 결과 품질·시간·메모리·탐색량의 비교','Heading 2')
    p('단일 승자를 선정하지 않고 관측·가능한 원인·해석 한계를 구분한다. 제공 HWP 양식의 장·절 구조를 따른다.')
    d.add_page_break();p('목차','Title')
    f=OxmlElement('w:fldSimple');f.set(qn('w:instr'),r'TOC \o "1-3" \h \z \u')
    d.add_paragraph()._p.append(f);p('편집 프로그램에서 목차를 업데이트하면 해당 프로그램의 페이지 번호가 반영됩니다.','Caption')
    settings=d.settings.element;update=OxmlElement('w:updateFields');update.set(qn('w:val'),'true');settings.append(update)
    for kind,b in m.blocks:
        if kind=='chapter':d.add_page_break();p(b,'Heading 1')
        elif kind in ('h2','h3'):p(b,'Heading 2' if kind=='h2' else 'Heading 3')
        elif kind=='page':d.add_page_break()
        elif kind=='p':p(b)
        elif kind=='small':p(b,'Caption')
        elif kind=='note':
            pa=p(b);sh=OxmlElement('w:shd');sh.set(qn('w:fill'),'E9F4F1');pa._p.get_or_add_pPr().append(sh)
        elif kind=='code':
            pa=d.add_paragraph();pa.paragraph_format.line_spacing=1.0
            run=pa.add_run(b);run.font.name='Courier New';run.font.size=Pt(8)
        elif kind=='table':tab(b['headers'],b['rows'],b['widths'],b['caption'])
        elif kind=='fig':
            d.add_picture(b['path'],width=Cm(16.8));d.paragraphs[-1].paragraph_format.keep_with_next=True;p(b['caption'],'Caption')
    d.save(destination)


def validate(m,pdf,docx):
    from pypdf import PdfReader
    import zipfile
    r=PdfReader(pdf);text='\n'.join(p.extract_text() for p in r.pages)
    for word in ['macOS','1. 서론','9. 참고문헌','6.2.4','504','594','149,759','1.098','11.899','28.375','단일 승자','가능한 설명','해석 한계']:
        assert word in text,word
    for phrase in ['DP를 완료한 정확 탐색 사례의 기본 선택','DP is the recommended exact solver']:
        assert phrase not in text,phrase
    with zipfile.ZipFile(docx) as z:
        xml=z.read('word/document.xml').decode();assert 'macOS' in xml and '149,759' in xml
        images=[x for x in z.namelist() if x.startswith('word/media/')]
        assert len(images)>=10,len(images)
    import re
    compact=lambda x:re.sub(r'\s+','',x)
    pdf_text=compact(text)
    for kind,value in m.blocks:
        if kind in ('chapter','h2','h3','p','small','note'):
            assert compact(value) in pdf_text, ('missing PDF paragraph',value[:90])
    counts=Counter(kind for kind,_ in m.blocks)
    (ASSET/'report_text.txt').write_text(text)
    return {'pdf':str(pdf),'docx':str(docx),'pages':len(r.pages),'figures':counts['fig'],'tables':counts['table'],'pdf_bytes':pdf.stat().st_size,'docx_bytes':docx.stat().st_size,'sha256':hashlib.sha256(pdf.read_bytes()).hexdigest()}


def main():
    from pypdf import PdfReader,PdfWriter
    parser=argparse.ArgumentParser();parser.add_argument('--output-dir',type=Path,default=ROOT/'docs/submission');args=parser.parse_args()
    ev=base.Evidence();fontfiles=[base.ASSET/'ReportKR-Regular.ttf',base.ASSET/'ReportKR-Bold.ttf']
    if not all(f.exists() for f in fontfiles):fontfiles=base.fonts(Path.home()/'Library/Fonts/NotoSansKR-VariableFont_wght.ttf')
    expected=['architecture','quality','demo_performance','scale_n','scale_s','scale_goal','tradeoff','sensitivity_heatmap']
    figs={key:base.ASSET/(key+'.png') for key in expected}
    if not all(f.exists() for f in figs.values()):figs=base.charts(ev,fontfiles[0])
    figs.update(extra_charts(ev,fontfiles[0]));m=content(ev,figs)
    args.output_dir.mkdir(parents=True,exist_ok=True)
    stem='설계과제_최종보고서_9조_macOS_알고리즘성능비교'
    raw=ASSET/'submission_body.pdf';pdf=args.output_dir/(stem+'.pdf');docx=args.output_dir/(stem+'.docx')
    render_pdf(m,ev,fontfiles,raw);render_docx(m,docx)
    evidence,_=base.make_archive(ev);reader=PdfReader(raw);writer=PdfWriter();writer.clone_document_from_reader(reader)
    writer.add_attachment('project_evidence.zip',evidence)
    writer.add_metadata({'/Title':'설계과제 최종보고서 — '+TITLE,'/Author':'9조','/Subject':'macOS 조건별 알고리즘 성능 비교', '/CreationDate':"D:20261207000000+09'00'"})
    with pdf.open('wb') as f:writer.write(f)
    info=validate(m,pdf,docx);(ASSET/'manifest.json').write_text(json.dumps(info,ensure_ascii=False,indent=2)+'\n')
    (ASSET/'manuscript.json').write_text(json.dumps(m.blocks,ensure_ascii=False,indent=2)+'\n')
    print(json.dumps(info,ensure_ascii=False))

if __name__=='__main__':main()
