#!/usr/bin/env python3
"""Seeded differential checks plus production CLI and diagnostics regressions."""
import csv
import importlib.util
import json
from pathlib import Path
import random
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
spec=importlib.util.spec_from_file_location('research',ROOT/'tools/run_research.py')
r=importlib.util.module_from_spec(spec);spec.loader.exec_module(r)


def main():
    rng=random.Random(20261207)
    out=ROOT/'build/research_regressions'
    out.mkdir(parents=True,exist_ok=True)
    comparisons=0;greedy_suboptimal=[];greedy_missed=[]
    raw=[]
    for i in range(24):
        modules=rng.choice([[1],[4],[7],[10],[4,10]])
        done=r.REQUIRED[:rng.randrange(7)]
        # Keep zero or one required course absent too; test chronological contradictions.
        case=dict(id=f'random_{i:02}',scenario='seeded regression',modules=modules,completed=done,
                  goal=rng.choice([0,3,6,9,12,18,24]),semesters=rng.randint(1,4),
                  cap=rng.choice([3,6,9,12,18]),start_term=rng.choice([1,2]),grade=rng.choice([1,3,5]),
                  entry_year=rng.choice([2025,2026]))
        for order in r.ORDERS:
            oracle=r.run(case,order,'oracle','regression',out,5)
            assert oracle['outcome'] in ('ok','infeasible'),oracle
            raw.append(oracle)
            for algo in r.ALGORITHMS:
                actual=r.run(case,order,algo,'regression',out,5);raw.append(actual)
                assert actual['outcome'] not in ('timeout','resource_limit','internal_error','input_incomplete'),actual
                if algo!='greedy':
                    assert actual['valid']==oracle['valid'],(actual,oracle)
                    if oracle['valid']:assert r.compare(actual,oracle,order)==0,(actual,oracle)
                    comparisons+=1
                elif oracle['valid']:
                    if not actual['valid']:greedy_missed.append((case,order))
                    elif r.compare(actual,oracle,order)!=0:greedy_suboptimal.append((case,order))
    (out/'differential_results.json').write_text(json.dumps(dict(seed=20261207,exact_comparisons=comparisons,
        greedy_missed=greedy_missed,greedy_suboptimal=greedy_suboptimal,raw=raw),ensure_ascii=False,indent=2))
    # Production must ignore every legacy user metric value, including a malformed one.
    case=dict(id='policy',scenario='policy',modules=[4],completed=r.REQUIRED,goal=3,semesters=2)
    profile,completed=r.fixture(case,out/'policy')
    with profile.open() as f:record=next(csv.DictReader(f))
    record['metric_priority_order']='OTRG';r.write_csv(profile,[record])
    p=subprocess.run([str(ROOT/'build/team_runner'),'data/source',str(profile),str(completed),'data/metrics'],cwd=ROOT,capture_output=True,text=True,check=True)
    assert 'SYSTEM RGTO ORDER: RGTO' in p.stdout,p.stdout
    assert 'SYSTEM RGTO ORDER: OTRG' not in p.stdout
    # Deterministic failures explain constraints and show explicitly provisional choices.
    case.update(id='route_failure',completed=r.REQUIRED[:4],goal=6,semesters=1)
    profile,completed=r.fixture(case,out/'route_failure')
    p=subprocess.run([str(ROOT/'build/team_runner'),'data/source',str(profile),str(completed),'data/metrics'],cwd=ROOT,capture_output=True,text=True,check=True)
    assert 'PROVISIONAL ONLY' in p.stdout and 'capstone 1 before capstone 2' in p.stdout,p.stdout
    assert 'Missing graduation-route course: CSC4019' in p.stdout,p.stdout
    assert 'SEARCH_FAILED: Greedy failure does not prove infeasibility.' in p.stdout
    assert 'NO_SOLUTION: exhaustive solver completed' in p.stdout
    print(f'[PASS] {comparisons} independent oracle comparisons; production policy; failure/provisional diagnostics')
    return 0

if __name__=='__main__':sys.exit(main())
