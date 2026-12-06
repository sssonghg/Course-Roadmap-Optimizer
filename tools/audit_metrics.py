"""Post-hoc metric diagnostics; alternatives do not change the production objective."""
import csv
import json
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]


def read(path):
    with (ROOT/path).open(encoding='utf-8-sig',newline='') as f:
        return list(csv.DictReader(f))


def audit(rows,out):
    sections={}
    for row in read(Path('data/metrics/O_sections_2025_2026_43x4.csv')):
        sections.setdefault(row['course_code'],{})[(int(row['year']),int(row['term']))]=int(row['sections'])
    offering=[]
    for code,counts in sections.items():
        by_year=[sum(1<<(term-1) for term in (1,2) if counts[(year,term)]>0) for year in (2025,2026)]
        means=[(counts[(2025,t)]+counts[(2026,t)])/2 for t in (1,2)]
        offering.append(dict(code=code,year_masks=by_year,mask=by_year[0]|by_year[1],
            annual_pattern_changed=by_year[0]!=by_year[1],means=means,
            normalized=[x/max(means) if max(means)>0 else 0 for x in means]))
    indexed={r['code']:r for r in offering}
    reach={year:set() for year in (2025,2026)}
    for edge in read(Path('data/metrics/G_edges_source.csv')):
        if edge['score_eligible']=='1':reach[int(edge['entry_year'])].add((edge['from_course_code'],edge['to_course_code']))
    for year,pairs in reach.items():
        while True:
            more={(a,d) for a,b in pairs for c,d in pairs if b==c}
            if more<=pairs:break
            pairs|=more
    diagnostics=[]
    for row in rows:
        if not row.get('valid') or row['phase']!='sensitivity':continue
        folder=out/'fixtures'/row['case']
        with (folder/'profile.csv').open() as f:profile=next(csv.DictReader(f))
        with (folder/'completed.csv').open() as f:done={r['original_course_code'] for r in csv.DictReader(f)}
        year=int(profile['entry_year']);plan=dict(row['plan']);missing=[]
        for u,v in reach[year]:
            if v in plan and u not in plan and u not in done:missing.append([u,v])
        eligible=row['G_pairs']+len(missing)
        alternative=row['G_satisfied']/eligible if eligible else 0
        both=[];single=0
        for code,off in row['plan']:
            if code=='SPECIAL_RESEARCH':continue
            data=indexed[code]
            if data['mask']==3:
                term=(int(profile['plan_start_term'])-1+off)%2
                both.append(data['normalized'][term])
            elif data['mask'] in (1,2):single+=1
        diagnostics.append(dict(case=row['case'],order=row['order'],algorithm=row['algorithm'],
            G=row['G'],G_pairs=row['G_pairs'],zero_pair_G_alternative_1=1 if not row['G_pairs'] else row['G'],
            omitted_predecessor_pairs=sorted(missing),G_with_missing_predecessors_unsatisfied=alternative,
            single_term_courses=single,both_term_courses=len(both),O=row['O'],
            O_both_terms_only=sum(both)/len(both) if both else None))
    summary=dict(policy='Production G=0 when no pairs; existing completed→new pairs count as satisfied. Alternative scores are post-hoc diagnostics only, not optimized alternatives.',
        zero_pair_plans=sum(r['G_pairs']==0 for r in diagnostics),
        plans_with_omitted_predecessors=sum(bool(r['omitted_predecessor_pairs']) for r in diagnostics),
        plans_with_single_term_courses=sum(r['single_term_courses']>0 for r in diagnostics),
        changed_annual_offering_patterns=sum(r['annual_pattern_changed'] for r in offering),
        offering_union_rule='An opening is allowed if observed in either 2025 or 2026; future repetition is an assumption.',
        offering=offering,plan_diagnostics=diagnostics)
    (out/'metric_audit.json').write_text(json.dumps(summary,ensure_ascii=False,indent=2))
    return summary
