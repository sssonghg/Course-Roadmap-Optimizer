#!/usr/bin/env python3
"""Reproducible PDF 11.6/11.7 experiments. Python standard library only."""
import argparse
import csv
import hashlib
import html
import json
import os
from pathlib import Path
import platform
import re
import shlex
import statistics
import subprocess
import sys
import time
import unicodedata
from audit_metrics import audit

ROOT = Path(__file__).resolve().parents[1]
ORDERS = json.loads((ROOT / 'experiments/protocol.json').read_text())['orders']
REQUIRED = ['CSC2001', 'CSC2007', 'CSC2008', 'CSC2011', 'CSC4018', 'CSC4019']
ALGORITHMS = ['greedy', 'dp', 'backtracking']


def write_csv(path, rows):
    with path.open('w', encoding='utf-8', newline='') as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0]))
        w.writeheader()
        w.writerows(rows)


def fixture(case, directory):
    directory.mkdir(parents=True, exist_ok=True)
    profile = dict(student_id='RESEARCH_FAKE', entry_year=case.get('entry_year', 2025),
                   current_grade=case.get('grade', 3), transferred_to_computer_ai='not_applicable',
                   program_type='general', major_scope='single_major', remaining_major_credits=case['goal'],
                   module_priority_ids=';'.join(map(str, case['modules'])), plan_start_year=2030,
                   plan_start_term=case.get('start_term', 1), plan_semester_count=case['semesters'],
                   max_major_credits_per_term=case.get('cap', 18), pathway_option=case.get('route', 'A'))
    write_csv(directory / 'profile.csv', [profile])
    completed = case.get('completed', [])
    if completed == 'all_required':
        completed = REQUIRED
    cols = ['student_id', 'original_course_code', 'original_course_name', 'is_passed',
            'is_general_education', 'earned_credits', 'official_major_credit_recognized',
            'official_professional_credit_recognized', 'official_design_credit_recognized']
    with (directory / 'completed.csv').open('w', newline='') as f:
        w = csv.DictWriter(f, fieldnames=cols)
        w.writeheader()
        for code in completed:
            credit = 1 if code.startswith('DAI') else 3
            w.writerow(dict(zip(cols, ['RESEARCH_FAKE', code, code, 'yes', 'no', credit, credit, 0, 0])))
    return directory / 'profile.csv', directory / 'completed.csv'


def run(case, order, algo, phase, out, timeout, repeat=0):
    profile, completed = fixture(case, out / 'fixtures' / case['id'])
    cmd = [str(ROOT / 'build/research_runner'), str(profile), str(completed), order, algo]
    members=list(csv.DictReader((ROOT/'data/source/module_membership_2025_2026.csv').open(encoding='utf-8-sig')))
    mandatory=REQUIRED if case.get('route','A')=='A' else REQUIRED[:5]+['SPECIAL_RESEARCH']
    candidates=set(mandatory)|{r['course_code'] for r in members if int(r['entry_year'])==case.get('entry_year',2025) and int(r['module_id']) in case['modules']}
    done=case.get('completed',[])
    done=set(REQUIRED if done=='all_required' else done)
    if any(code.startswith('DAI') for code in done):done.add('SPECIAL_RESEARCH')
    row = dict(case=case['id'], scenario=case['scenario'], phase=phase, order=order,
               algorithm=algo, repeat=repeat,N=43,n=len(candidates-done),s=case['semesters'],goal=case['goal'])
    try:
        p = subprocess.run(cmd, cwd=ROOT, env=os.environ | {'COURSE_BT_STATS': '1'},
                           text=True, capture_output=True, timeout=timeout)
        if p.returncode:
            raise RuntimeError(f'{cmd}: {p.returncode}\n{p.stderr}\n{p.stdout}')
        row.update(json.loads(p.stdout))
        row['outcome'] = {0: 'ok', 1: 'search_failed' if algo == 'greedy' else 'infeasible',
                          2: 'input_incomplete', 4: 'internal_error', 5: 'resource_limit'}.get(row['status'], 'unknown')
        if row['status'] == 4:
            raise RuntimeError(f'internal error: {row}')
        if algo == 'dp':
            stats = re.findall(r'전이 수=(\d+), 최대 보관 상태 수=(\d+), 상태·해시 배열 최대 예약량=(\d+)', p.stderr)
            row['transitions'] = max((int(x[0]) for x in stats), default=0)
            row['peak_states'] = max((int(x[1]) for x in stats), default=0)
            row['reserved_bytes'] = max((int(x[2]) for x in stats), default=0)
        if algo == 'backtracking':
            for key in ['states', 'pruned', 'valid_evaluated', 'max_depth']:
                m = re.search(r'\b' + key + r'=(\d+)', p.stderr)
                row[key] = int(m[1]) if m else 0
        row['stderr'] = p.stderr
    except subprocess.TimeoutExpired:
        row.update(outcome='timeout', valid=False, timeout_seconds=timeout)
    return row


def objective(row, order):
    if not row.get('valid'):
        return None
    values = {'R': tuple(-v for v in row['R']), 'G': (-row['G'],),
              'T': (row['T'],), 'O': (-row['O'],)}
    return (row['excess'],) + sum((values[x] for x in order), ())


def compare(a, b, order):
    av, bv = objective(a, order), objective(b, order)
    if av is None or bv is None:
        return None
    for x, y in zip(av, bv):
        if abs(x-y) > 1e-9:
            return 1 if x < y else -1
    return 0


def analyze(rows):
    failures, accuracy, sensitivity = [], [], []
    grouped = {}
    for r in rows:
        if r['phase'] == 'sensitivity':
            grouped.setdefault((r['case'], r['order']), {})[r['algorithm']] = r
    for (case, order), group in grouped.items():
        oracle = group.get('oracle')
        exact = [group[a] for a in ['dp', 'backtracking'] if group[a]['outcome'] in ('ok', 'infeasible')]
        reference = oracle if oracle and oracle['outcome'] in ('ok', 'infeasible') else (exact[0] if exact else None)
        for r in group.values():
            if r['algorithm'] == 'oracle':
                continue
            feasible_witness = any(x.get('valid', False) for x in group.values())
            match = compare(r, reference, order) if reference else None
            feasibility_mismatch = (r['outcome'] == 'infeasible' and feasible_witness) or (r.get('valid') and reference is not None and reference['outcome'] == 'infeasible')
            entry = dict(case=case, order=order, algorithm=r['algorithm'], reference=reference['algorithm'] if reference else 'none',
                         reference_outcome=reference['outcome'] if reference else 'unresolved', outcome=r['outcome'],
                         objective_match=(match == 0) if match is not None else None,
                         proved_feasible=feasible_witness, proved_infeasible=reference is not None and reference['outcome'] == 'infeasible')
            accuracy.append(entry)
            if r['algorithm'] != 'greedy' and (feasibility_mismatch or (match is not None and match != 0)):
                failures.append(entry)
        for algo, r in group.items():
            base = grouped.get((case, 'RGTO'), {}).get(algo)
            if not base or not base.get('valid') or not r.get('valid'):
                continue
            bp, rp = dict(base['plan']), dict(r['plan'])
            bs, rs = set(bp), set(rp)
            sensitivity.append(dict(case=case, algorithm=algo, order=order,
                dG=r['G']-base['G'], dT=r['T']-base['T'], dO=r['O']-base['O'],
                R_changed=r['R'] != base['R'], selected_changed=bs != rs,
                assignment_changed=bp != rp,
                selected_jaccard=len(bs & rs)/len(bs | rs) if bs | rs else 1,
                common_courses_rescheduled=sum(bp[c] != rp[c] for c in bs & rs)))
    return dict(exact_disagreements=failures, accuracy=accuracy, sensitivity=sensitivity)


def table(headers, body):
    return '<table><thead><tr>' + ''.join('<th>'+html.escape(str(x))+'</th>' for x in headers) + '</tr></thead><tbody>' + ''.join('<tr>'+''.join('<td>'+html.escape(str(x))+'</td>' for x in row)+'</tr>' for row in body) + '</tbody></table>'


def report(rows, analysis, manifest, out):
    sens = [r for r in rows if r['phase'] == 'sensitivity']
    outcomes = [[a, sum(r['valid'] for r in sens if r['algorithm'] == a),
                 sum(r['algorithm'] == a for r in sens),
                 sum(r['algorithm'] == a and r['outcome'] == 'timeout' for r in sens),
                 sum(r['algorithm'] == a and r['outcome'] == 'resource_limit' for r in sens)] for a in ALGORITHMS]
    changes = [[a, o, sum(r['assignment_changed'] for r in analysis['sensitivity'] if r['algorithm']==a and r['order']==o),
                sum(r['algorithm']==a and r['order']==o for r in analysis['sensitivity'])] for a in ALGORITHMS for o in ORDERS[1:]]
    trades = [r for r in analysis['sensitivity'] if r['algorithm']=='dp' and r['order']!='RGTO' and
              (abs(r['dG'])>1e-9 or abs(r['dT'])>1e-9 or abs(r['dO'])>1e-9)]
    perf = {}
    for r in rows:
        if r['phase']=='performance':perf.setdefault((r['case'],r['algorithm']),[]).append(r)
    perf_rows=[]
    for (case,algo), runs in perf.items():
        ok=[r for r in runs if r['outcome'] in ('ok','infeasible','search_failed')]
        example=runs[0]
        perf_rows.append([case,algo,example.get('n','—'),example.get('s','—'),example.get('goal','—'),
            ','.join(sorted(set(r['outcome'] for r in runs))),
            f"{statistics.median(r['cpu_ms'] for r in ok):.3f}" if ok else '—',
            f"{statistics.median(r['wall_ms'] for r in ok):.3f}" if ok else '—',
            f"{max(r['process_peak_rss_kib'] for r in ok)/1024:.2f}" if ok else '—'])
    oracle_checks=[r for r in analysis['accuracy'] if r['reference']=='oracle' and r['algorithm']!='greedy']
    body='''<!doctype html><html lang="ko"><meta charset="utf-8"><title>PDF 검증 및 RGTO 민감도 분석</title>
<style>body{font:16px/1.65 system-ui;max-width:1250px;margin:40px auto;padding:0 20px;color:#172033}table{border-collapse:collapse;margin:18px 0;width:100%;font-size:14px}th,td{border:1px solid #ccd4df;padding:7px;text-align:left}th{background:#eef3fa}code{background:#eef3fa}h1,h2{line-height:1.3}.note{background:#fff5d9;padding:16px}img{max-width:100%}</style>
<h1>RGTO 민감도 분석 및 알고리즘 검증</h1>'''
    body += '<p>사전 등록 프로토콜: experiments/protocol.json. 시스템 정책은 RGTO를 유지한다. 이는 프로젝트 목적에 따른 정책 선택이며 교육적으로 유일한 최적 순서를 증명한 결과가 아니다.</p>'
    body += '<p>R을 고정하고 G/T/O 6순열을 동일 입력·알고리즘에서 재실행했다. 입력/목표가 바뀌는 규모 실험은 민감도 분석과 별도 집계했다. 모든 시나리오는 가상 학생이다.</p>'
    body += f'<p>독립 완전탐색을 기준으로 한 DP/백트래킹 비교 {len(oracle_checks)}건; 정확 알고리즘 간 불일치 {len(analysis["exact_disagreements"])}건.</p>'
    body += '<h2>유효해 생성과 한도</h2>'+table(['알고리즘','유효해','전체 실행','시간 제한','탐색 한도'],outcomes)
    body += '<p>전체 실행에는 해가 없는 사례도 포함한다. 유효해율과 해가 존재함이 확인된 사례의 성공률을 구분한다.</p>'
    rates=[]
    for algo in ALGORITHMS:
        known=[r for r in analysis['accuracy'] if r['algorithm']==algo and r['proved_feasible']]
        rates.append([algo,len(known),sum(r['outcome']=='ok' for r in known),sum(r['reference_outcome']=='ok' for r in known),sum(r['objective_match'] is True for r in known)])
    body += table(['알고리즘','해 존재 확인 사례','유효해 생성','최적 기준 확인 사례','기준 최적 점수 일치'],rates)
    body += '<h2>우선순위 변화와 안정성</h2>'+table(['알고리즘','순서','배정이 달라진 사례','비교 가능한 사례'],changes)
    body += '<p>다른 배정이 같은 점수를 가질 수 있다. 배정 변화만으로 품질 악화나 불안정한 알고리즘이라고 판단하지 않는다.</p>'
    body += table(['사례','순서','ΔG (↑)','ΔT (↓)','ΔO (↑)','과목 집합 변경','공통 과목 학기 변경 수'],
                  [[r['case'],r['order'],f"{r['dG']:+.4f}",f"{r['dT']:+.4f}",f"{r['dO']:+.4f}",r['selected_changed'],r['common_courses_rescheduled']] for r in trades])
    body += '<h2>확정 RGTO에서 규모별 성능</h2><p>CPU/벽시계는 함수 실행만 측정했다. RSS는 새 프로세스 전체의 최대 상주 메모리로 데이터 로딩과 런타임을 포함한다. DP의 96MiB 예약 공간은 실제 RSS와 다르다. 제한 시간 관측은 완료 시간 평균에 넣지 않는다. 정상 완료 반복의 중앙값을 제시한다.</p>'
    body += table(['사례','알고리즘','n','s','목표 학점','상태','CPU ms 중앙값','wall ms 중앙값','최대 RSS MiB'],perf_rows)
    body += '<h2>G/O 편향 점검</h2><p>G는 적용 가능한 관계가 없으면 0/0을 0으로 처리한다. 선행과목 미선택으로 분모가 줄어들 수 있으므로 원시 결과에 G_pairs/G_satisfied를 함께 저장했다. O는 한 학기에만 개설되는 과목에서 1이 되는 구조적 특성이 있어 개설 유형별 감사를 별도로 제공한다. 이는 제약·점수 정의의 한계이며 실제 수강신청 확률을 뜻하지 않는다.</p>'
    audit_data=json.loads((out/'metric_audit.json').read_text())
    body += table(['진단','실행 수 / 과목 수'],[
        ['G 평가 관계 0개인 유효 출력',audit_data['zero_pair_plans']],
        ['선택한 후속 과목의 선행과목을 생략한 출력',audit_data['plans_with_omitted_predecessors']],
        ['단일 학기 개설 과목을 포함한 출력',audit_data['plans_with_single_term_courses']],
        ['2025/26 개설 유형이 바뀐 과목',audit_data['changed_annual_offering_patterns']]])
    body += '<p>G의 누락 선행관계를 미준수로 추가하는 대안과 O를 양 학기 개설 과목에 한정하는 대안의 점수를 metric_audit.json에 저장했다. 이는 생성된 계획을 다시 평가한 진단이며, 대안 목적함수로 재최적화한 실험이 아니다. 네 알고리즘/기준 도구와 여섯 순서의 출력을 포함하므로 같은 계획이 중복 집계될 수 있다.</p>'
    body += '<h2>확정 RGTO의 결과 품질</h2>'
    baseline=[]
    for case in dict.fromkeys(r['case'] for r in sens):
        result=[]
        for algo in ALGORITHMS:
            row=next(r for r in sens if r['case']==case and r['order']=='RGTO' and r['algorithm']==algo)
            check=next((x for x in analysis['accuracy'] if x['case']==case and x['order']=='RGTO' and x['algorithm']==algo),None)
            quality='기준 최적 점수 일치' if check and check['objective_match'] else '유효, 기준보다 낮음' if check and check['objective_match'] is False and row.get('valid') else '유효, 최적성 미확인' if row.get('valid') else row['outcome']
            result.append(quality)
        baseline.append([case]+result)
    body += table(['사례']+ALGORITHMS,baseline)
    body += '<h2>원시 결과</h2><p><a href="results.csv">전체 결과 CSV</a> · <a href="analysis.json">정확도/민감도 JSON</a> · <a href="metric_audit.json">G/O 대안 점수</a> · <a href="manifest.json">환경 및 SHA-256</a></p>'
    body += '<h2>해석 범위</h2><p class="note">학교 공식 교육과정/개설 원자료의 사실 여부를 새로 재검증하거나 미래 개설·수강 정원을 예측한 실험은 아니다. 큰 입력의 시간/상태 한도 초과는 해 부재를 뜻하지 않는다. 평균복잡도의 입력 확률분포는 정의되지 않았으므로 이 표의 반복 시간은 평균 입력에 대한 Θ 증명이 아니다.</p>'
    body += '<h2>재현 정보</h2><pre>'+html.escape(json.dumps(manifest,ensure_ascii=False,indent=2))+'</pre></html>'
    (out/'report.html').write_text(body,encoding='utf-8')


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--output',default='generated/research')
    parser.add_argument('--timeout',type=float)
    parser.add_argument('--repetitions',type=int)
    parser.add_argument('--skip-build',action='store_true')
    args=parser.parse_args()
    os.chdir(ROOT)
    protocol=json.loads((ROOT/'experiments/protocol.json').read_text())
    timeout=args.timeout if args.timeout is not None else protocol['timeout_seconds']
    reps=args.repetitions if args.repetitions is not None else protocol['performance_repetitions']
    out=(ROOT/args.output).resolve();out.mkdir(parents=True,exist_ok=True)
    cmd=shlex.split(os.environ.get('CC','cc'))+['-std=c11','-O2','-Wall','-Wextra','-Werror','-Iinclude','-Itests']
    cmd += ['src/csv_io.c','src/dataset.c','src/profile.c','src/lexicographic.c','src/plan_validation.c',
            'team_slots/greedy.c','team_slots/dp.c','team_slots/backtracking.c',
            'tests/exhaustive_oracle.c','tools/research_runner.c','-lm','-o','build/research_runner']
    (ROOT/'build').mkdir(exist_ok=True)
    if not args.skip_build:subprocess.run(cmd,check=True)
    hashed=[p for folder in ['src','include','team_slots','tests','tools','data/source','data/metrics','experiments'] for p in (ROOT/folder).rglob('*') if p.is_file() and p.suffix not in ('.pyc',)]
    manifest=dict(protocol=protocol,design_pdf_sha256=hashlib.sha256(next(p for p in (ROOT/'references').iterdir() if unicodedata.normalize('NFC',p.name)=='프로젝트_설계기준_24p.pdf').read_bytes()).hexdigest(),actual_timeout_seconds=timeout,actual_repetitions=reps,
        platform=platform.platform(),python=sys.version,compiler=subprocess.check_output(shlex.split(os.environ.get('CC','cc'))+['--version'],text=True).splitlines()[0],
        build_command=cmd,git_head=subprocess.check_output(['git','rev-parse','HEAD'],text=True).strip(),
        git_status=subprocess.check_output(['git','status','--short'],text=True),
        input_sha256={str(p.relative_to(ROOT)):hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(hashed)})
    (out/'manifest.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2))
    cases=json.loads((ROOT/'experiments/cases.json').read_text())
    rows=[]
    with (out/'results.jsonl').open('w') as log:
        def collect(case,order,algo,phase,repeat=0):
            row=run(case,order,algo,phase,out,timeout,repeat)
            rows.append(row);log.write(json.dumps(row,ensure_ascii=False)+'\n');log.flush()
            return row
        for index,case in enumerate(cases):
            for order in ORDERS:
                results=[collect(case,order,a,'sensitivity') for a in ALGORITHMS]
                n=next((r['n'] for r in results if 'n' in r),100)
                if n<=protocol['oracle_max_candidates']:
                    collect(case,order,'oracle','sensitivity')
            print(f'sensitivity {index+1}/{len(cases)} {case["id"]}',flush=True)
        scaling=[]
        for modules in [[7],[7,10],[7,9,10],[1,4,7,9,10],list(range(1,11)),list(range(1,17))]:
            scaling.append(dict(id='size_n_'+str(len(modules)),scenario='후보수 변화',completed='all_required',modules=modules,goal=6,semesters=4))
        for s in [1,2,4,6]:
            scaling.append(dict(id=f'size_s_{s}',scenario='학기수 변화',completed='all_required',modules=[7,9,10],goal=12,semesters=s))
        for goal in [3,9,15,24,30]:
            scaling.append(dict(id=f'size_goal_{goal}',scenario='목표학점 변화',completed='all_required',modules=[7,9,10],goal=goal,semesters=4))
        scaling.append(dict(id='demo',scenario='기존 데모',modules=[7,9,10],goal=24,semesters=4))
        (out/'scaling_cases.json').write_text(json.dumps(scaling,ensure_ascii=False,indent=2))
        for case in scaling:
            for algo in ALGORITHMS:
                first=collect(case,'RGTO',algo,'performance')
                if first['outcome'] not in ('timeout','resource_limit'):
                    for repeat in range(1,reps):collect(case,'RGTO',algo,'performance',repeat)
            print('performance '+case['id'],flush=True)
    analysis=analyze(rows)
    (out/'analysis.json').write_text(json.dumps(analysis,ensure_ascii=False,indent=2))
    flat=[{k:json.dumps(v,ensure_ascii=False) if isinstance(v,(list,dict)) else v for k,v in r.items() if k!='stderr'} for r in rows]
    fields=sorted(set().union(*(r.keys() for r in flat)))
    with (out/'results.csv').open('w',newline='') as f:
        w=csv.DictWriter(f,fieldnames=fields);w.writeheader();w.writerows(flat)
    audit(rows,out)
    report(rows,analysis,manifest,out)
    print(f'Wrote {out}/report.html; exact disagreements={len(analysis["exact_disagreements"])}',flush=True)
    if analysis['exact_disagreements']:
        print(json.dumps(analysis['exact_disagreements'],ensure_ascii=False,indent=2))
        return 1
    return 0

if __name__=='__main__':sys.exit(main())
