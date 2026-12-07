#!/usr/bin/env python3
"""Build the self-contained Korean project PDF from saved evidence, without rebenchmarking.
Usage: python tools/build_project_report.py [--font Korean-font.ttf] [--output file.pdf]
Optional document dependencies: tools/report_requirements.txt. No solver dependency changes.
"""
from __future__ import annotations
import argparse
from collections import Counter, defaultdict
import csv
from datetime import datetime
import hashlib
from html import escape
import io
import json
import math
import os
from pathlib import Path
import re
import statistics as stat
import subprocess
import sys
import textwrap
import unicodedata
import zipfile

ROOT=Path(__file__).resolve().parents[1]
os.chdir(ROOT)
ASSET=ROOT/'build/report_assets';ASSET.mkdir(parents=True,exist_ok=True)
RDIR=ROOT/'generated/research'
ALGS=['greedy','dp','backtracking']
LABELS={'greedy':'Greedy','dp':'DP','backtracking':'Backtracking','oracle':'완전탐색 기준'}
COLORS={'greedy':'#2878B5','dp':'#159895','backtracking':'#D78022'}
ORDERS=['RGTO','RGOT','RTGO','RTOG','ROGT','ROTG']


def read_csv(path):
    with Path(path).open(encoding='utf-8-sig',newline='') as f:return list(csv.DictReader(f))


def load_json(path):return json.loads(Path(path).read_text())


def normalized_file(folder,name):
    return next(p for p in Path(folder).iterdir() if unicodedata.normalize('NFC',p.name)==name)


def fonts(source):
    from fontTools.ttLib import TTFont as Font
    from fontTools.varLib.instancer import instantiateVariableFont
    paths=[]
    for weight,tag in [(400,'Regular'),(700,'Bold')]:
        dest=ASSET/f'ReportKR-{tag}.ttf'
        f=Font(source)
        if 'fvar' in f:f=instantiateVariableFont(f,{'wght':weight},inplace=True)
        f.save(dest);paths.append(dest)
    return paths


class Evidence:
    def __init__(self):
        self.rows=[json.loads(x) for x in (RDIR/'results.jsonl').read_text().splitlines()]
        self.analysis=load_json(RDIR/'analysis.json')
        self.manifest=load_json(RDIR/'manifest.json')
        self.audit=load_json(RDIR/'metric_audit.json')
        self.decisions=load_json('experiments/final_decisions.json')
        self.cases=load_json('experiments/cases.json')
        self.scaling=load_json(RDIR/'scaling_cases.json')
        self.regression=load_json('build/research_regressions/differential_results.json')
        self.courses={r['course_id']:r for r in read_csv('generated/dataset_courses.csv')}
        self.modules=read_csv('data/source/module_catalog_16.csv')
        self.members=read_csv('data/source/module_membership_2025_2026.csv')
        self.recs=read_csv('data/metrics/T_recommendations_2025_2026.csv')
        self.lookup={(r['case'],r['order'],r['algorithm']):r for r in self.rows if r['phase']=='sensitivity'}
        self.case_map={c['id']:c for c in self.cases}
        self.performance=defaultdict(list)
        for r in self.rows:
            if r['phase']=='performance':self.performance[(r['case'],r['algorithm'])].append(r)
        self.head=subprocess.check_output(['git','rev-parse','HEAD'],text=True).strip()
        assert len(self.rows)==594
        assert not self.analysis['exact_disagreements']
        assert self.regression['exact_comparisons']==288
        assert sum(x['reference']=='oracle' and x['algorithm']!='greedy' for x in self.analysis['accuracy'])==216
        assert self.decisions['metric_priority']['value']=='RGTO'

    def get(self,case,algo='dp',order='RGTO'):return self.lookup[(case,order,algo)]
    def median(self,case,algo,field='cpu_ms'):
        return stat.median(r[field] for r in self.performance[(case,algo)])
    def name(self,code):return self.courses.get(code,{}).get('course_name',code)
    def credit(self,code):return float(self.courses[code]['credits'])


def charts(ev,fontfile):
    import matplotlib
    matplotlib.use('Agg')
    import matplotlib.pyplot as plt
    from matplotlib import font_manager
    from matplotlib.patches import FancyBboxPatch, FancyArrowPatch
    import numpy as np
    font_manager.fontManager.addfont(str(fontfile))
    font_manager.fontManager.addfont(str(fontfile).replace('Regular','Bold'))
    family=font_manager.FontProperties(fname=str(fontfile)).get_name()
    plt.rcParams.update({'font.family':family,'axes.unicode_minus':False,'font.size':10,
        'axes.spines.top':False,'axes.spines.right':False,'axes.titleweight':'bold',
        'axes.labelcolor':'#24364B','text.color':'#182B40','axes.edgecolor':'#B5C3D1',
        'figure.facecolor':'white','savefig.facecolor':'white'})
    paths={}
    def save(fig,name):
        fig.savefig(ASSET/f'{name}.png',dpi=220,bbox_inches='tight')
        fig.savefig(ASSET/f'{name}.pdf',bbox_inches='tight')
        plt.close(fig);paths[name]=ASSET/f'{name}.png'
    for kind,ids,label in [
        ('scale_n',[c['id'] for c in ev.scaling if c['id'].startswith('size_n_')],'후보 과목 수 n'),
        ('scale_s',[c['id'] for c in ev.scaling if c['id'].startswith('size_s_')],'계획 학기 수 s'),
        ('scale_goal',[c['id'] for c in ev.scaling if c['id'].startswith('size_goal_') and c['goal']<=24],'신규 이수 목표 학점')]:
        fig,ax=plt.subplots(figsize=(8,3.6))
        for algo in ALGS:
            runs=[ev.performance[(c,algo)] for c in ids]
            field='n' if kind=='scale_n' else 's' if kind=='scale_s' else 'goal'
            xs=[rs[0][field] for rs in runs]
            ys=[stat.median(r['cpu_ms'] for r in rs) for rs in runs]
            low=[y-min(r['cpu_ms'] for r in rs) for y,rs in zip(ys,runs)]
            high=[max(r['cpu_ms'] for r in rs)-y for y,rs in zip(ys,runs)]
            ax.errorbar(xs,ys,yerr=[low,high],marker='o',capsize=3,lw=2,
                label=LABELS[algo],color=COLORS[algo])
        ax.set_yscale('log');ax.set_xlabel(label);ax.set_ylabel('알고리즘 함수 CPU 시간 (ms, 로그 축)')
        ax.set_xticks(xs);ax.grid(alpha=.2,which='both');ax.legend(frameon=False,ncol=3)
        ax.set_title('후보 수 변화 · s=4, 목표=6학점' if kind=='scale_n' else
                     '학기 수 변화 · n=9, 목표=12학점' if kind=='scale_s' else
                     '목표 학점 변화 · n=9, s=4')
        fig.tight_layout();save(fig,kind)
    fig,axes=plt.subplots(1,2,figsize=(8.4,3.5))
    for ax,field,title in [(axes[0],'cpu_ms','CPU 시간 중앙값'),(axes[1],'process_peak_rss_kib','프로세스 최대 RSS')]:
        vals=[ev.median('demo',a,field) if field=='cpu_ms' else max(r[field] for r in ev.performance[('demo',a)])/1024 for a in ALGS]
        bars=ax.bar([LABELS[a] for a in ALGS],vals,color=[COLORS[a] for a in ALGS],width=.6)
        if field=='cpu_ms':ax.set_yscale('log');ax.set_ylabel('ms · 로그 축');ax.set_ylim(.03,1500)
        else:ax.set_ylabel('MiB');ax.set_ylim(0,max(vals)*1.3)
        for b,v in zip(bars,vals):ax.text(b.get_x()+b.get_width()/2,v*(1.18 if field=='cpu_ms' else 1.04),f'{v:.3f}',ha='center',fontsize=10)
        ax.set_title(title);ax.grid(axis='y',alpha=.2)
    fig.tight_layout();save(fig,'demo_performance')
    fig,ax=plt.subplots(figsize=(7.5,3.5))
    vals=[sum(x['objective_match'] is True for x in ev.analysis['accuracy'] if x['algorithm']==a and x['reference_outcome']=='ok') for a in ALGS]
    bars=ax.bar([LABELS[a] for a in ALGS],vals,color=[COLORS[a] for a in ALGS],width=.55)
    ax.set_ylim(0,94);ax.set_ylabel('기준 최적 점수와 일치한 사례 × 순서 수')
    ax.set_title('최적 기준이 확인된 유효 조건 84개에서의 품질')
    for b,v in zip(bars,vals):ax.text(b.get_x()+b.get_width()/2,v+1,f'{v}/84 ({100*v/84:.2f}%)',ha='center')
    ax.grid(axis='y',alpha=.2);fig.tight_layout();save(fig,'quality')
    fig,axes=plt.subplots(1,3,figsize=(8.4,3.0))
    for ax,key,title in zip(axes,['G','T','O'],['G ↑ 순서 준수율','T ↓ 평균 학기 차이','O ↑ 분반 선택 기회']):
        vals=[ev.get('A_small',order=o)[key] for o in ['RGTO','RTGO']]
        bars=ax.bar(['RGTO','RTGO'],vals,color=['#159895','#D78022'],width=.6)
        for b,v in zip(bars,vals):ax.text(b.get_x()+b.get_width()/2,v+.035,f'{v:.4f}',ha='center',fontsize=10)
        ax.set_ylim(0,max(vals)*1.25);ax.set_title(title,fontsize=10);ax.grid(axis='y',alpha=.2)
    fig.tight_layout();save(fig,'tradeoff')
    valid_cases=[c['id'] for c in ev.cases if ev.get(c['id']).get('valid')]
    fig,axes=plt.subplots(1,3,figsize=(9.2,6.3))
    for ax,key in zip(axes,['G','T','O']):
        data=np.array([[ev.get(c,order=o)[key]-ev.get(c)[key] for o in ORDERS] for c in valid_cases])
        vmax=max(.001,float(np.abs(data).max()));im=ax.imshow(data,cmap='RdBu_r',vmin=-vmax,vmax=vmax,aspect='auto')
        ax.set_xticks(range(6),ORDERS,rotation=65,fontsize=8)
        ax.set_yticks(range(len(valid_cases)),valid_cases if key=='G' else ['']*len(valid_cases),fontsize=8)
        ax.set_title(f'Δ{key} · RGTO 대비',fontsize=11)
        fig.colorbar(im,ax=ax,shrink=.7,pad=.03)
    fig.tight_layout();save(fig,'sensitivity_heatmap')
    # Architecture is drawn natively so labels stay crisp and no stock image is needed.
    fig,ax=plt.subplots(figsize=(9,4.1));ax.set_xlim(0,10);ax.set_ylim(0,5);ax.axis('off')
    def box(x,y,w,h,txt,color='#EAF1F8'):
        ax.add_patch(FancyBboxPatch((x,y),w,h,boxstyle='round,pad=.08,rounding_size=.12',facecolor=color,edgecolor='#9DB0C2'))
        ax.text(x+w/2,y+h/2,txt,ha='center',va='center',fontsize=10)
    def arrow(a,b):ax.add_patch(FancyArrowPatch(a,b,arrowstyle='-|>',mutation_scale=12,color='#536B82'))
    box(.1,1.5,2,1.5,'CSV 원자료\n학생 프로필·기이수\n교과목·G/T/O')
    box(2.7,1.5,1.8,1.5,'공통 준비\n정규화·후보 조건\nG 추이 폐쇄')
    for y,label in [(3.6,'Greedy'),(2.1,'DP'),(.6,'Backtracking')]:
        box(5.2,y,1.8,.8,label,'#E1F3EF');arrow((4.6,2.25),(5.1,y+.4));arrow((7.1,y+.4),(7.8,2.25))
    box(7.9,1.5,1.9,1.5,'공통 최종 검증\n초과학점 → RGTO\n계획·지표·상태')
    arrow((2.2,2.25),(2.6,2.25));fig.tight_layout();save(fig,'architecture')
    return paths


def make_archive(ev):
    selected=[]
    for folder in ['src','include','team_slots','tests','tools','experiments','data/source','data/metrics','docs']:
        for p in (ROOT/folder).rglob('*'):
            if p.is_file() and p.suffix in ('.c','.h','.py','.txt','.md','.csv','.json') and '__pycache__' not in p.parts:
                selected.append(p)
    for p in ROOT.glob('*.sh'):selected.append(p)
    for p in ROOT.glob('*.bat'):selected.append(p)
    for p in (ROOT/'data/examples').rglob('*.csv'):
        if 'FAKE' in p.name or p.name.startswith('completed_courses_demo'):selected.append(p)
    for p in RDIR.rglob('*'):
        if p.is_file() and p.suffix in ('.json','.jsonl','.csv','.html'):selected.append(p)
    selected.extend(p for p in (ROOT/'references').glob('*.pdf'))
    selected.append(ROOT/'build/research_regressions/differential_results.json')
    selected=sorted(set(selected))
    manifest={'snapshot_commit':ev.head,'working_tree_status':subprocess.check_output(['git','status','--short'],text=True),'date':'2026-12-07','files':{str(p.relative_to(ROOT)):hashlib.sha256(p.read_bytes()).hexdigest() for p in selected}}
    buffer=io.BytesIO()
    with zipfile.ZipFile(buffer,'w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        def add(name,data):
            info=zipfile.ZipInfo(name,date_time=(2026,12,7,0,0,0));info.compress_type=zipfile.ZIP_DEFLATED;z.writestr(info,data)
        for p in selected:add(str(p.relative_to(ROOT)),p.read_bytes())
        add('EVIDENCE_MANIFEST.json',json.dumps(manifest,ensure_ascii=False,indent=2).encode())
        add('README_EVIDENCE.txt',('Self-contained evidence for the Korean project report.\nAll students in the included research fixtures are fictional.\nThe historical benchmark manifest records the measured source state; later documentation does not overwrite it.\nRun bash run_tests.sh or bash run_research.sh from the extracted root.\n').encode())
    return buffer.getvalue(),manifest


def build(ev,paths,fontfiles,dest,archive_manifest):
    from reportlab.lib import colors
    from reportlab.lib.enums import TA_LEFT,TA_CENTER
    from reportlab.lib.pagesizes import A4
    from reportlab.lib.styles import ParagraphStyle
    from reportlab.pdfbase import pdfmetrics
    from reportlab.pdfbase.ttfonts import TTFont
    from reportlab.platypus import (BaseDocTemplate,PageTemplate,Frame,Paragraph,Spacer,PageBreak,
        Table,TableStyle,Image,KeepTogether,Preformatted,CondPageBreak)
    from reportlab.platypus.tableofcontents import TableOfContents
    pdfmetrics.registerFont(TTFont('ReportKR',str(fontfiles[0])))
    pdfmetrics.registerFont(TTFont('ReportKR-Bold',str(fontfiles[1])))
    pdfmetrics.registerFontFamily('ReportKR',normal='ReportKR',bold='ReportKR-Bold',italic='ReportKR',boldItalic='ReportKR-Bold')
    PW,PH=A4;LM=46;RM=46;W=PW-LM-RM
    navy=colors.HexColor('#15314A');teal=colors.HexColor('#168C87');grey=colors.HexColor('#52677B')
    styles={
        'body':ParagraphStyle('Body',fontName='ReportKR',fontSize=9.4,leading=15.8,spaceAfter=8,wordWrap='CJK',textColor=navy),
        'small':ParagraphStyle('Small',fontName='ReportKR',fontSize=8,leading=12.3,spaceAfter=6,wordWrap='CJK',textColor=grey),
        'cell':ParagraphStyle('Cell',fontName='ReportKR',fontSize=7.7,leading=11.4,wordWrap='CJK',textColor=navy),
        'tiny':ParagraphStyle('Tiny',fontName='ReportKR',fontSize=6.7,leading=9.5,wordWrap='CJK',textColor=navy),
        'headcell':ParagraphStyle('HeadCell',fontName='ReportKR-Bold',fontSize=7.8,leading=11.4,wordWrap='CJK',textColor=colors.white),
        'h1':ParagraphStyle('H1',fontName='ReportKR-Bold',fontSize=21,leading=29,spaceBefore=9,spaceAfter=19,wordWrap='CJK',textColor=navy,keepWithNext=True),
        'h2':ParagraphStyle('H2',fontName='ReportKR-Bold',fontSize=12,leading=18,spaceBefore=13,spaceAfter=8,wordWrap='CJK',textColor=teal,keepWithNext=True),
        'kicker':ParagraphStyle('Kicker',fontName='ReportKR-Bold',fontSize=8.3,leading=12,spaceAfter=5,textColor=teal),
        'code':ParagraphStyle('Code',fontName='Courier',fontSize=7.5,leading=11,spaceBefore=5,spaceAfter=10,textColor=navy,borderPadding=8,backColor=colors.HexColor('#F2F6FA')),
        'cover':ParagraphStyle('Cover',fontName='ReportKR-Bold',fontSize=30,leading=42,spaceAfter=20,wordWrap='CJK',textColor=navy),
        'coverSub':ParagraphStyle('CoverSub',fontName='ReportKR',fontSize=13,leading=22,spaceAfter=20,wordWrap='CJK',textColor=grey),
    }
    class Doc(BaseDocTemplate):
        def afterFlowable(self,flowable):
            if isinstance(flowable,Paragraph) and flowable.style.name=='H1':
                text=flowable.getPlainText()
                if text=='목차':return
                key='sec_'+hashlib.sha1(text.encode()).hexdigest()[:12]
                self.canv.bookmarkPage(key);self.canv.addOutlineEntry(text,key,0)
                self.notify('TOCEntry',(0,text,self.page,key))
    def footer(canvas,doc):
        if doc.page==1:return
        canvas.saveState();canvas.setStrokeColor(colors.HexColor('#CBD6DF'))
        canvas.line(LM,PH-34,PW-RM,PH-34);canvas.setFont('ReportKR',7.3);canvas.setFillColor(grey)
        canvas.drawString(LM,PH-25,'희망 학습 분야 맞춤형 수강 로드맵 최적화 · 종합 보고서')
        canvas.drawString(LM,25,'2026.12.07  |  구현·검증·민감도·발표 근거')
        canvas.drawRightString(PW-RM,25,str(doc.page));canvas.restoreState()
    doc=Doc(str(dest),pagesize=A4,leftMargin=LM,rightMargin=RM,topMargin=52,bottomMargin=43,
        title='희망 학습 분야 맞춤형 수강 로드맵 최적화 — 코드·실험·발표 종합 보고서',author='Course Roadmap Optimizer project',
        subject='Standalone Korean project reference with code design, measured evidence, complexity and presentation guide',pageCompression=1)
    doc.addPageTemplates([PageTemplate(id='main',frames=[Frame(LM,43,W,PH-95,leftPadding=0,rightPadding=0,topPadding=0,bottomPadding=0)],onPage=footer)])
    story=[]
    def p(text,style='body'):story.append(Paragraph(text,styles[style]))
    def raw(text,style='body'):p(escape(str(text)).replace('\n','<br/>'),style)
    def h2(text):raw(text,'h2')
    def chapter(num,title,kicker='PROJECT REFERENCE'):
        if story:story.append(PageBreak())
        raw(kicker,'kicker');raw(f'{num}. {title}','h1')
    def table(headers,rows,widths=None,tiny=False,compact=False,dense=False):
        cs=styles['tiny' if tiny else 'cell']
        def cell(v,head=False):
            if isinstance(v,Paragraph):return v
            return Paragraph(escape(str(v)).replace('\n','<br/>'),styles['headcell'] if head else cs)
        data=[[cell(x,True) for x in headers]]+[[cell(x) for x in row] for row in rows]
        if widths:widths=[W*x/sum(widths) for x in widths]
        t=Table(data,colWidths=widths or [W/len(headers)]*len(headers),repeatRows=1,hAlign='LEFT')
        t.setStyle(TableStyle([('BACKGROUND',(0,0),(-1,0),navy),('VALIGN',(0,0),(-1,-1),'TOP'),
            ('LEFTPADDING',(0,0),(-1,-1),6),('RIGHTPADDING',(0,0),(-1,-1),6),
            ('TOPPADDING',(0,0),(-1,-1),2 if dense else 3 if compact or tiny else 6),('BOTTOMPADDING',(0,0),(-1,-1),2 if dense else 3 if compact or tiny else 6),
            ('LINEBELOW',(0,0),(-1,0),.5,navy),('LINEBELOW',(0,1),(-1,-1),.25,colors.HexColor('#D8E1E9')),
            ('ROWBACKGROUNDS',(0,1),(-1,-1),[colors.white,colors.HexColor('#F2F6F9')])]))
        if len(rows)<=8:story.append(KeepTogether([t,Spacer(1,10)]))
        else:story.append(t);story.append(Spacer(1,10))
    def note(text):
        t=Table([[Paragraph(text,styles['body'])]],colWidths=[W]);t.setStyle(TableStyle([
            ('BACKGROUND',(0,0),(-1,-1),colors.HexColor('#EAF5F3')),('BOX',(0,0),(-1,-1),.4,colors.HexColor('#B9D9D2')),
            ('LEFTPADDING',(0,0),(-1,-1),12),('RIGHTPADDING',(0,0),(-1,-1),12),('TOPPADDING',(0,0),(-1,-1),10),('BOTTOMPADDING',(0,0),(-1,-1),4)]));story.append(t);story.append(Spacer(1,10))
    def code(txt):
        # ASCII pseudocode is intentionally kept separate from explanatory Korean.
        story.append(Preformatted(textwrap.dedent(txt).strip(),styles['code'],maxLineLength=94))
    def fig(name,caption):
        from PIL import Image as PILImage
        file=paths[name];iw,ih=PILImage.open(file).size
        height=min(W*ih/iw,400);width=height*iw/ih
        story.append(KeepTogether([Image(str(file),width=width,height=height,hAlign='CENTER'),Paragraph(escape(caption),styles['small'])]))
    def met(r):
        if not r.get('valid'):return r['outcome']
        return f"E={r['excess']:.1f}, R={r['R']}, G={r['G']:.4f}, T={r['T']:.4f}, O={r['O']:.4f}"
    def fmt(v,n=3):return f'{v:.{n}f}'

    # Cover.
    story.append(Spacer(1,50));raw('ALGORITHM IMPLEMENTATION & EVALUATION','kicker')
    p('희망 학습 분야 맞춤형<br/>수강 로드맵 최적화','cover')
    p('코드 구조 · 알고리즘 설계 · 입력 크기와 복잡도<br/>실험 결과 · RGTO 민감도 · 최종 결정 · 발표 설계','coverSub')
    note('이 PDF 하나로 프로젝트의 목적, 구현, 검증, 결과와 한계를 설명할 수 있도록 구성했다. 본문은 외부 링크 없이 읽을 수 있고, 부록에는 전체 교과목·실험 입력·상세 수치가 있다. 원문 코드와 원시 결과도 PDF 내부 첨부 ZIP에 포함했다.')
    table(['항목','기준'],[
        ['기준일 / 구현 스냅샷',f'2026-12-07 / {ev.head[:12]} (demo/integration)'],
        ['측정 자료','594회 실행: 민감도 450회 + 규모·데모 성능 144회'],
        ['정확도 검증','독립 기준 탐색과 DP·백트래킹 대조 504건 일치'],
        ['최종 정책','하드 제약 → 초과학점 최소화 → R → G → T → O'],
        ['범위','2025/2026 일반과정의 전공 로드맵. 전체 대학 졸업·실제 수강신청 보장은 제외']],[1.3,3.2])
    raw('실험의 교육적 판단과 측정 사실을 구분한다. “모든 입력에서 최적”, “평균 Θ 검증”, “항상 가장 빠른 알고리즘”을 주장하지 않는다.','small')
    story.append(PageBreak());raw('목차','h1')
    toc=TableOfContents();toc.levelStyles=[ParagraphStyle('TOC0',fontName='ReportKR',fontSize=9.3,leading=14,leftIndent=0,firstLineIndent=0,spaceBefore=0,textColor=navy)]
    story.append(toc)

    chapter('01','한눈에 보는 결론과 읽는 방법')
    p('이 프로젝트는 학생이 원하는 학습 분야와 남은 전공학점·학기를 입력하면, 필수과목과 졸업 경로를 충족하는 학기별 전공 수강 계획을 만든다. 같은 문제를 Greedy, Dynamic Programming(DP), Backtracking으로 풀고 공통 기준으로 비교한다.')
    table(['질문','이 보고서의 답'],[
        ['실제로 구현했는가?','세 알고리즘, CSV 입력, 공통 검증·평가, 학기별 출력, 실패·임시 계획 안내를 구현했다.'],
        ['정확한가?','소규모 기준 탐색 대조 504건에서 DP·백트래킹 점수가 일치했다. 유한한 테스트 근거이며 보편적 증명은 아니다.'],
        ['무엇이 빠른가?','기존 데모에서 그리디 ≈0.101ms, DP ≈4.252ms, 백트래킹 ≈336.495ms. 작은 사례에서는 백트래킹이 DP보다 빠르기도 한다.'],
        ['어떤 품질 차이가 있는가?','최적 기준이 확인된 유효 사례×순서 84개에서 그리디 82개, DP와 백트래킹 각 84개가 최적 점수와 일치했다.'],
        ['무엇이 한계인가?','42후보 전체 입학 사례에서 DP는 자원 한도, 백트래킹은 3초 초과. 그리디 계획은 유효하지만 최적성 미확인이다.']],[1,3])
    h2('평가 배점 50점과 이 문서의 연결')
    table(['평가 항목','배점','제시할 증거'],[
        ['실질적 문제 여부',10,'학생 조건이 충돌하는 구체 사례, 실제 교육과정·개설 데이터, 대상 범위'],
        ['알고리즘 적합성',10,'조합 탐색 구조, 탐욕 선택·상태 병합·가지치기의 차이'],
        ['구현 결과 우수성',10,'실제 로드맵, 하드 PASS, 독립 검증, 실패·경계 사례 처리'],
        ['보고서 우수성',10,'재현 정보, 수식·코드 대응, 입력·원시 수치·한계 명시'],
        ['알고리즘 평가',10,'n/s/목표 변화, 품질·시간·메모리, 민감도와 해석']],[1.5,.45,3.5])
    p('발표는 보고서 항목을 제외한 네 항목을 모두 다루되, 구현 결과와 알고리즘 평가에 약 60%의 시간을 배분한다. 구현·실험의 설명은 02~22장, 발표용 구성과 예상 질문은 23장, 재현 명령은 24장에 있다.')

    chapter('02','실질적 문제와 적용 범위')
    p('남은 학점만 채우면 되는 문제가 아니다. 학생마다 이미 이수한 과목, 희망 분야, 졸업 경로, 남은 학기, 학기당 전공학점 상한이 다르다. 어떤 과목은 특정 학기에만 개설되고 종합설계 1·2는 별도 학기에 순서대로 들어야 한다. 좋은 분야 과목을 먼저 넣은 결정이 필수과목의 자리를 막을 수 있다.')
    h2('해결할 실제 질문')
    note('“전공 24학점이 남았고, 4학기 안에 인공지능 → 시스템소프트웨어 → 컴퓨터보안을 우선해서 공부하고 싶다. 필수과목과 종합설계 순서까지 맞추려면 어느 학기에 무엇을 들어야 할까?”')
    table(['포함','제외'],[
        ['2025/26 일반과정에 대응하는 전공필수와 졸업 경로','전체 졸업학점·교양·BSM·영어·평점 요건'],
        ['학생 입력 잔여 전공학점과 기이수 과목','개인별 학점 인정 심사 자체'],
        ['전공 과목 개설 학기·학기당 학점 상한','실제 분반 시간표 충돌·수강 정원'],
        ['분야 선호, 권장 순서와 시기, 상대 분반 기회','미래 개설·수강신청 성공 확률의 보장']],[1,1])
    p('복수전공·편입·전과·휴복학 등은 별도 알고리즘 이름으로 구분하지 않는다. 동일한 필수 요건이 적용되는 범위에서 잔여 학점과 기이수·인정 과목으로 상태를 표현한다. CSV의 program/scope/transfer는 지원하는 공통 정책 키를 사용하므로, 실제 개인의 학적 판정을 대신하는 입력으로 해석하지 않는다.')
    p('과거 자료를 현실 제약의 근거로 삼았다는 점은 실질적 문제성을 뒷받침한다. 다만 이 문서는 기존 저장소의 원자료를 활용한 구현·실험 결과이며, 학교의 최신 행정 규정을 새로 검증한 문서는 아니다.')

    chapter('03','문제 정의와 입력 크기 n')
    note('<b>주 입력 크기 n은 “기이수·희망 모듈 조건을 적용한 뒤, 수강 여부와 학기를 결정할 후보 과목 수”다.</b> 전체 카탈로그 크기 N과 결과에 선택된 과목 수 k를 구분한다.')
    table(['기호','정의','기존 데모'],[
        ['N','원본의 전체 논리 과목군 수',43],['n','미이수 필수 + 선택 모듈의 미이수 후보 수',15],
        ['s','계획할 학기 수',4],['k','최종 계획에 선택된 과목 수',8],
        ['C_remaining','신규 이수 목표 학점',24],['L','학기당 최대 전공학점',18],
        ['q / e / h','권장 시기 레코드 / 외부 권장 관계 / 기이수 레코드 수','점수 비용의 보조 변수']],[.7,3,1])
    p('실험 n은 공통 조건 in_curriculum && !already_completed && plan_course_allowed 를 통과한 수다. 개설 학기와 학점으로 추가 가지치기하기 전의 후보 수이므로 원시 결과의 n을 알고리즘 간 같은 정의로 비교한다. 입력 원본 CSV의 줄 수나 실제 선택 수 k를 n으로 바꾸지 않는다.')
    h2('수학적 표현')
    code('''x[i,t] in {0,1}     # course i assigned to semester t
sum_t x[i,t] <= 1
sum_i sum_t credit[i] * x[i,t] >= C_remaining
sum_i credit[i] * x[i,t] <= L        for every semester t
x[i,t] = 0                          if term t is not offered
min_lex (E, -R1, ..., -Rm, -G, T, -O)
E = max(0, total_new_credits - C_remaining)''')
    p('필수 이수, 경로, 종합설계 순서, 기이수·선택 모듈 제한을 추가한 조합 최적화 문제다. 일반 권장 화살표는 G 점수로 평가하며 수강 불가능을 뜻하는 하드 선수조건으로 강제하지 않는다.')
    p('선택 과목 하나에 미선택 또는 s개 학기 중 하나라는 s+1개 선택지가 있다. 필수·개설·용량을 무시한 선택 과목 모델의 배정 수는 (s+1)^n이다. 이는 실제로 그만큼 모두 방문했다는 뜻이 아니라 탐색 공간의 출발점이다. 현재 구현의 N=43, n≤42 및 여러 상수 한도를 일반화한 점근 분석과 실제 제한된 실행을 구분한다.')

    chapter('04','데이터 구성과 16개 학습 모듈')
    p('카탈로그는 43개 논리 과목군이며 개별 관리 7개와 모듈 소속 36개로 나뉜다. 교육과정 정책은 2025·2026 일반과정 2개다. 원본 개설 로더에는 2023~2026 자료가 있어도 하드 개설 제약과 O 평가는 별도 2025/26 지표 자료를 사용한다.')
    table(['원자료','용도'],[
        ['course_catalog_master.csv','코드·논리 과목군·학점의 기본 카탈로그'],
        ['curriculum_by_entry_year.csv / module_membership_2025_2026.csv','해당 교육과정 포함 여부와 모듈 소속'],
        ['G_edges_source.csv','공식 이수체계도에서 옮긴 권장 화살표와 출처'],
        ['T_recommendations_2025_2026.csv','학년·학기별 권장 시기'],
        ['O_sections_2025_2026_43x4.csv','과목×4학기의 분반 수; 개설 마스크와 O 산정'],
        ['official_course_equivalence.csv / special_course_aliases.csv','허용된 동등 과목 정규화 및 DAI 연구주제 별칭'],
        ['research_group_policy_2025_2026.csv','연구 과목군 1학점·경로 B의 프로젝트 채택 정책']],[1.8,2.7])
    table(['번호','모듈','과목 수'],[[m['module_id'],m['module_name'],m['course_count']] for m in ev.modules],[.5,2,.6],compact=True)
    p('필수 4과목은 CSC2001 기초프로그래밍, CSC2007 자료구조, CSC2008 알고리즘, CSC2011 컴퓨터구성이다. 경로 A는 CSC4018 종합설계1 → CSC4019 종합설계2, 경로 B는 종합설계1과 연구 한 과목이다. 전체 코드·학점·모듈·개설 유형은 부록 A에 수록했다.')
    p('SPECIAL_RESEARCH는 등록 학수번호가 아닌 계획용 1학점 과목군이다. 실제 DAI 이수 코드·학점으로 기이수 여부를 확인하며 DAI0000은 무효다. R/T/O에서는 연구 과목군을 제외하고 경로·전공학점에는 반영한다. 미래 연구주제·지도교원·정원 확인은 별도다.')

    chapter('05','사용자 입력과 자료 구조')
    table(['입력','의미·검사'],[
        ['student_id','한 학생 프로필을 기이수 CSV와 연결하는 키'],
        ['entry_year / current_grade','2025/26 교육과정 선택과 현재 학년을 구분. 현재 학년 1~12 허용'],
        ['remaining_major_credits','기이수 목록에서 재추정하지 않는 사용자 확인 잔여 학점. 반학점 단위'],
        ['module_priority_ids','1~16 모듈 중 1개 이상 중복 없이 선호 순서대로 선택'],
        ['plan_start_year / plan_start_term','실제 시작 연도·학기. 1·2학기의 개설 패턴 적용'],
        ['plan_semester_count / max_major_credits_per_term','1~16학기, 학기당 양수·18학점 이하의 상한'],
        ['pathway_option','A 또는 B. 알고리즘이 임의로 경로·기간을 바꾸지 않음'],
        ['기이수 CSV','코드·통과 여부·학점·인정 학점. 필수 충족·재추천 금지·G에 반영'],
        ['metric_priority_order','과거 CSV에 있어도 무시. 지표 순서는 시스템 RGTO, 분야 선호만 사용자 입력']],[1.6,3])
    h2('C 구조체와 소유 관계')
    table(['구조체','역할'],[
        ['DS_Dataset','동적 과목·정책·교육과정·개설·동등 과목 배열'],
        ['DS_Profile / DS_Context','사용자 값, 기이수 레코드, in_curriculum·already_completed 플래그'],
        ['LexData','모듈 인덱스, 권장 그래프·추이 폐쇄, 권장 시기, 분반 수·개설 마스크'],
        ['DS_Plan','{course_index, semester_offset} 배열과 count'],
        ['PlanHardCheck / LexScore','검증 상태·학점·실패 수와 R 벡터·G/T/O 및 정보 커버리지']],[1.3,3])
    p('학점은 credits_half라는 정수로 저장한다. 3학점은 6, 연구 1학점은 2다. 이렇게 하면 부동소수점 학점 합산 오차 없이 용량과 예산을 비교할 수 있다. G/T/O 비교에는 허용 오차를 사용한다. 알고리즘별 공유 입력은 수정하지 않고 각자의 계획을 돌려준다.')

    chapter('06','하드 제약과 실패·임시 계획')
    table(['번호','검증 조건','실패 예'],[
        ['H1','신규 학점 ≥ 잔여 목표','24학점 목표에 21학점만 배정'],
        ['H2','기이수+신규로 필수 4과목 충족','자료구조 미이수·미배정'],
        ['H3','선택 경로의 필수과목 충족','경로 B의 연구 누락'],
        ['H4','종합설계1이 2보다 앞선 별도 학기','동일 학기에 1·2 배정'],
        ['H5','학기별 전공학점 ≤ 입력 상한','18학점 제한에 21학점'],
        ['H6','기이수 재추천·동일 과목 중복 금지','기이수 과목을 신규 계획에 추가'],
        ['H7','모든 배정이 계획 학기 범위 안','4학기 계획에서 offset=4'],
        ['H8','선택 모듈과 필수·경로 과목만 선택','미선택 분야를 임의 추천'],
        ['H9','과거 2025/26 기준 개설 학기에 배정','2학기 전용 과목을 1학기에 배정']],[.4,2.2,2])
    p('잔여 학점이 0이어도 미이수 필수·경로 과목은 배정해야 한다. 반대로 잔여 0이고 모든 필수를 이수했다면 빈 계획도 유효하다. 같은 모듈 여러 과목을 한 학기에 듣는 것은 허용되며, 일반 화살표를 어겼다는 이유만으로 계획을 탈락시키지 않는다.')
    table(['상태','의미'],[
        ['TEAM_OK / PLAN_PASS','정의한 전공 범위의 유효 계획. 최적성은 알고리즘·완료 여부에 따름'],
        ['Greedy의 TEAM_NO_SOLUTION','탐색 실패. 해가 실제로 없다는 증명이 아님'],
        ['완료한 정확 탐색의 TEAM_NO_SOLUTION','현재 모델·입력에서 유효해 부재로 판정'],
        ['TEAM_INPUT_INCOMPLETE / UNKNOWN_DATA','입력·비교에 필요한 자료가 부족함'],
        ['TEAM_RESOURCE_LIMIT / timeout','자원/실험 시간 한도로 결론 미확인'],
        ['TEAM_INTERNAL_ERROR','실행 오류. 해 존재에 대한 결론을 내리지 않음']],[1.7,3])
    p('사전 검사는 후보 학점 합계·전체 학기 용량·필수 개설·종합설계 순서를 검사해 변경할 조건을 안내한다. 통과는 해 존재의 증명이 아니다. 실패 시 별도 필수 우선 first-fit 임시 계획을 만들고 학점 부족·누락 필수·경로를 표시한다. 임시 계획을 최종 유효해 또는 최적해로 집계하지 않는다.')

    chapter('07','공통 목적함수와 R·G 계산')
    code('''1. Require every hard constraint to pass.
2. Minimize excess credits E.
3. Lexicographically maximize R = (R1, ..., Rm).
4. Maximize G; then minimize T; then maximize O.
5. Keep the first encountered plan on a complete objective tie.''')
    p('사전식 비교는 상위 지표에 차이가 있으면 하위 지표를 보지 않는 방식이다. R/G/T/O를 임의 가중합으로 더하지 않는다. 따라서 각각의 단위를 통일할 필요가 없고, “O의 점수가 T를 얼마나 상쇄하는가” 같은 교환 가중치를 만들지 않는다.')
    h2('R: 희망 분야의 신규 학점 벡터')
    code('''R[j] = sum(credit[i] for each newly selected course i in module[j])
Compare R[1] first; if tied compare R[2], and so on.''')
    p('분야 선호가 데이터베이스 → 인공지능 → 시스템소프트웨어라면 (6,6,6)은 (6,3,9)보다 우수하다. 1순위 학점이 같고 2순위가 더 크기 때문이다. 기이수·개별 관리 필수/경로 과목은 R에 넣지 않는다. 설계 모듈의 일반 선택 과목은 R에 포함한다.')
    h2('G: 직·간접 권장 학습 순서 준수율')
    code('''P = applicable direct + transitive course pairs
G = satisfied_pairs / len(P)       if len(P) > 0 else 0
satisfied(u,v) = 1                 only when semester(u) < semester(v)''')
    p('A→B→C이면 A→B, B→C, A→C를 평가한다. A/B/C처럼 순차 배정하면 3/3, A·B/C면 2/3, 모두 동시 또는 완전 역순이면 0이다. 이미 이수한 과목은 신규보다 앞선 것으로 처리하고, 기이수끼리의 관계는 신규 계획의 G 분모에 넣지 않는다.')
    note('선행과목 자체를 선택하지 않으면 해당 과목 쌍이 분모에서 빠질 수 있다. 현재 정의를 유지하되 G_satisfied/G_pairs와 누락 선행관계를 함께 보고한다. 분모가 다른 두 계획의 G만 보고 교육적 우열을 과도하게 해석하지 않는다.')

    chapter('08','T·O 계산과 손계산 검증')
    h2('T: 권장 학기와의 평균 절대 거리')
    code('''academic_term = 2 * (grade - 1) + actual_term
assigned_term[i] = 2 * (current_grade - 1) + start_term + offset[i]
T = mean(abs(assigned_term[i] - recommended_term[i]))''')
    p('권장 3학년 1학기는 5다. 실제 2학년 2학기(4)와 3학년 2학기(6)는 모두 거리 1이다. 일찍 듣는 것과 늦게 듣는 것에 임의 가중치를 주지 않는다. 입학 연도는 교육과정을 고르고 현재 학년은 이 거리 계산에 쓰인다. 5학년 이상도 같은 식으로 계산한다.')
    h2('O: 과목별 상대 분반 선택 기회')
    code('''F[i,t] = (sections[i,2025,t] + sections[i,2026,t]) / 2
O[i,t] = F[i,t] / max(F[i,1], F[i,2])
O = mean(O[i,assigned_actual_term[i]])''')
    p('예를 들어 A의 평균 분반 수가 (5,2), B가 (2,5)면 A를 1학기·B를 2학기에 둘 때 O=1이다. 반대로 배정하면 (0.4+0.4)/2=0.4다. 두 과목 모두 권장 시기가 현재 학기라면 offset 0·1의 T는 0.5다. 학년을 2년 늦추면 같은 배정의 T가 4.5가 된다. 이 값들은 objective_regression.c의 손계산 회귀 검사와 일치한다.')
    table(['경계 상황','정책'],[
        ['평가할 G 쌍 0개','G=0, 분모 0을 함께 표시'],
        ['신규 평가 과목 0개','T=0, O=0으로 알려진 값 처리'],
        ['연구 과목군','R/T/O에서 제외, 학점·경로에는 1학점 반영'],
        ['권장 시기·분반 정보 누락','알 수 없는 지표를 0점으로 임의 대체해 최종 순위를 만들지 않음'],
        ['단일 학기 개설 과목','허용 학기에 배정하면 O=1. 구조적 편향으로 진단']],[1.2,3])
    p('O는 과목 안에서 어느 학기가 상대적으로 분반이 많은지를 나타낸다. 정원·신청 인원·시간표가 없으므로 실제 수강신청 성공 확률은 아니다. 과거 패턴의 미래 유지도 가정이다.')

    chapter('09','코드 구조와 실행 흐름')
    fig('architecture','그림 1. 탐색 방식은 다르지만 입력 준비와 최종 검증·평가는 공유한다.')
    table(['파일','주요 함수·책임'],[
        ['src/csv_io.c','csv_open / csv_next / csv_cell: BOM·CSV 레코드 파싱과 오류 처리'],
        ['src/dataset.c','ds_load / ds_find_course / ds_canonical_equivalent: 원자료 로딩·논리 코드 정규화'],
        ['src/profile.c','ds_load_profile / ds_load_completed / ds_build_context: 학생 조건과 플래그'],
        ['src/lexicographic.c','lex_load / lex_score_plan / lex_compare: G 폐쇄, R/G/T/O와 사전식 비교'],
        ['src/plan_validation.c','plan_validate_hard / plan_precheck / plan_make_provisional: 검증·진단'],
        ['team_slots/{greedy,dp,backtracking}.c','동일 함수 계약으로 각 탐색 구현'],
        ['team_slots/team_runner.c','세 결과 출력, 공통 검사 후 쌍별 비교'],
        ['tools/research_runner.c / run_research.py','알고리즘 함수 측정, 독립 프로세스·순서·반복·제한·집계'],
        ['tests/exhaustive_oracle.c','독립된 작은 문제 전수 배정 탐색 기준']],[1.5,3])
    code('''TeamStatus team_run_dp(const DS_Dataset *d,
                       const DS_Context *student,
                       const LexData *metrics,
                       DS_Plan *result);
/* Greedy and Backtracking expose the same signature. */''')
    p('C11 핵심 코드에는 Python 패키지가 필요 없다. Python 표준 라이브러리는 실험 자동화에 사용한다. 이 PDF 생성에만 추가한 ReportLab·Matplotlib 등은 실행 알고리즘 의존성이 아니다. 원자료 준비의 Floyd–Warshall과 CSV 로딩은 알고리즘 함수 CPU·벽시계 시간 측정에서 제외한다.')

    chapter('10','Greedy: 빠른 단계별 선택')
    p('현재 구현은 과목을 한 번 정렬하는 O(n log n) 그리디가 아니다. 필수를 먼저 배치하고, 남은 학점을 채울 때 가능한 과목·학기의 부분 계획을 매번 평가해 하나를 확정한다.')
    code('''plan = empty
while required courses remain:
    choose the course with the fewest feasible semester slots
    obey capstone 1 -> 2 ordering and preserve a later slot
    place it in the feasible semester with the best partial score
while new_credits(plan) < goal:
    inspect every allowed unselected course and feasible semester
    prefer smaller immediate excess, then the system metric order
    append the best course-semester choice
return common_hard_check(plan)''')
    h2('적합한 이유와 보장하지 않는 것')
    p('학생에게 빠르게 계획 초안을 제시해야 할 때 유리하다. 제한된 학기 수와 43개 원본 과목에서 한 번에 하나씩 선택하므로 실행 부담이 작다. 필수과목을 배치 가능한 학기가 적은 순으로 처리하는 것은 좁은 선택지를 먼저 확보하려는 설계다.')
    p('하지만 과거 배정을 되돌리지 않아 부분 계획에서 좋은 선택이 최종 계획의 최선이 아닐 수 있다. 이후 특정 학기 전용 과목을 넣을 공간을 놓칠 수 있으며, 탐색 실패는 해 부재 증명이 아니다. 실제로 A_small의 RGTO/RGOT 조건에서 유효하지만 기준 최적 점수보다 낮은 결과가 나왔다.')
    table(['코드 지점','해석'],[
        ['place_required','필수 목록은 현재 고정된 6개 역할. capstone2는 1 이후에 배치'],
        ['pick_best','원본 N개를 훑고 후보와 s개 학기를 평가'],
        ['score_with','현재 계획 복사 후 과목 하나를 추가해 공통 점수 계산'],
        ['greedy_last_evaluations','점수 계산 호출 수. 노드나 DP 전이와 동일 단위가 아님']],[1.1,3])
    p('기존 데모는 점수 평가 52회로 8과목·24학점의 계획을 만들었다. 이는 빠른 실행의 실제 탐색 지표지만 일반 입력에서 52회로 고정된다는 뜻은 아니다.')

    chapter('11','DP: 학기·과목 집합 상태 병합')
    code('''state = (processed_semesters, selected_course_mask)
current = { empty_mask: empty_plan }
for each semester:
    next = empty hash layer
    for state in current:
        enumerate feasible subsets of remaining courses this semester
        reject opening/capacity/capstone/credit-budget violations
        update cumulative G-pairs, T-distance sum, O-score sum
        keep only the better plan for the same new mask
    current = next
validate and compare complete plans in the final layer''')
    p('선택 집합은 uint64_t 마스크로 표현하며 후보 상한은 63개다. 같은 학기·같은 집합에 도달한 계획은 앞으로 고를 수 있는 과목과 최종 점수 분모가 같으므로 한 상태로 합친다. R도 집합이 같으면 동일하다.')
    h2('왜 부분 평균이 아닌 누적량을 비교하는가')
    p('G는 준수 쌍 수, T는 거리 합, O는 점수 합을 누적한다. 같은 집합끼리는 분모가 같아서 이 누적값을 비교할 수 있다. 이후 학기에 추가한 과목은 현재까지 선택된 모든 과목보다 뒤에 있으므로 미래와의 권장 순서 기여도 동일한 조건이 된다. 기이수→신규 기여는 같은 최종 집합에서 고정된다. 서로 다른 집합의 부분 평균만 비교해 버리면 안전한 상태 제거가 되지 않는다.')
    h2('초과학점 우선과 예산 재시도')
    p('필수 학점을 확보하고 0/1 학점 가능성 표로 만들 수 있는 총 예산을 추린다. 잔여 목표 이상에서 작은 예산부터 학기 DP를 수행하며, 시간표 제약으로 해가 없으면 다음 예산을 시도한다. 가능한 최소 예산에서 찾은 계획끼리 RGTO를 비교한다. 따라서 DP 시간에는 예산 시도 횟수 b도 영향을 준다.')
    table(['실제 제한','값·의미'],[
        ['DP_MAX_COURSES',63],['DP_MAX_STATES','층당 524,288 상태'],['DP_HASH_SIZE','층당 1,048,576 슬롯'],
        ['DP_MAX_TRANSITIONS','30,000,000 전이 카운터 한도'],['층 보관','이전·다음 두 층'],
        ['최대 배열 예약량','100,663,296바이트 = 96MiB. 상주 RSS와 다름']],[1.5,3])
    p('상한을 넘으면 TEAM_RESOURCE_LIMIT를 반환하고 결과 계획을 비운다. 한도 초과는 “불가능”이나 “최적해 확보”가 아니다. 기존 데모의 전이는 51,106회, 최대 보관 상태는 2,208개였다.')

    chapter('12','Backtracking: 되돌리기와 가지치기')
    code('''explore(course_position, total_credits):
    prune if mandatory lower bound exceeds capacity or best total
    prune if remaining upper bound cannot reach the goal
    if all courses decided:
        run the common hard checker and score comparator
        update the best plan
        return
    for each historically available semester:
        reject capacity / capstone-order violations
        add the course; recurse; undo the assignment
    if the course is optional:
        recurse without selecting it''')
    p('필수과목을 먼저 놓고 종합설계1을 2보다 먼저 탐색한다. 각 과목마다 학기 배정 또는 선택 과목 미선택 분기를 만들며, 돌아올 때 학기 학점·계획 길이를 원상 복구한다. 일반 권장 화살표는 하드 가지치기에 쓰지 않는다.')
    h2('안전한 학점 상·하한')
    table(['경계','가지치기 근거'],[
        ['하한: 현재 학점 + 남은 필수 학점','이후 선택으로 줄일 수 없다. 전체 용량 또는 현 최선의 총학점을 넘으면 버림'],
        ['상한: 현재 학점 + 남은 후보 최대 학점','넉넉한 상한으로도 목표에 못 미치면 이후 유효해가 없음'],
        ['같은 총학점의 분기','G/T/O를 더 좋게 만들 수 있으므로 동점 학점이라는 이유만으로 제거하지 않음'],
        ['필수 개설·종합설계 순서','물리적으로 배정 불가능한 학기·경로 분기 제외']],[1.4,3])
    p('첫 유효 계획을 찾은 뒤에도 더 좋은 목적함수 값을 찾기 위해 계속 탐색한다. 그래서 “첫 해가 빨리 나오면 전체 실행도 끝난다”는 설명은 현재 구현에 맞지 않는다. 비교 불가나 미확정 학점이 최적성 판정을 막는 경우도 별도로 처리한다.')
    p('기존 데모는 상태 959,115개, 가지치기 카운터 517,028회, 평가한 유효 계획 110,600개, 최대 깊이 15였다. 가지치기 카운터에는 진입 노드 제거와 개별 학기 배정 거부가 함께 포함되므로 단순히 pruned/states를 “제거한 트리 노드 비율”로 해석하지 않는다.')

    chapter('13','정확성의 논리와 독립 기준 탐색')
    table(['알고리즘','정확성 설명','확인 범위'],[
        ['Greedy','지역 선택 이후 대안을 되돌리지 않음','반환 계획의 유효성은 공통 검사로 확인. 최적성·해 발견 보장 없음'],
        ['DP','동일 학기·집합의 동등한 미래를 병합하고 최소 학점 예산에서 최선 누적값 유지','정의한 모델·비교 가능한 데이터·탐색 완료 조건. 작은 문제에서 독립 대조'],
        ['Backtracking','가능 배정을 탐색하고 명백히 불가능하거나 이길 수 없는 분기만 제거','정의한 모델·완료 조건. 작은 문제에서 독립 대조']],[.8,2,2.1])
    h2('독립 oracle가 같은 알고리즘의 복사본이 아닌 이유')
    p('기준 탐색은 필수과목도 미선택 분기를 열어 두고 잎에서 공통 하드 검증으로 거부한다. DP의 집합 병합과 백트래킹의 학점 상·하한 가지치기를 사용하지 않는다. 개설 학기와 학기 용량을 위반하는 배정만 일찍 제외하며, 나머지 과목별 배정 조합을 끝까지 검사한다.')
    code('''visit(i):
    if i == n:
        check H1..H9; score the valid complete plan
        keep the lexicographically best score
        return
    visit(i+1)                  # skip even required courses
    for each open semester t with enough capacity:
        assign course i to t
        visit(i+1)
        undo''')
    p('기준 탐색은 최대 10후보·1천만 노드로 제한한다. 한도를 넘으면 기준 정답으로 사용하지 않는다. 본 민감도 자료에서는 18개 소규모 사례×6순서=108회 oracle가 완료됐고, 두 정확 알고리즘과의 대조가 216건이다.')
    note('oracle도 최종 하드 검사와 점수 함수를 공유한다. 따라서 탐색 구현의 차등 검증이지 점수 수식까지 독립적으로 증명한 것은 아니다. 수식은 별도의 손계산 회귀 예제로 보완한다. 서로 다른 계획이라도 목적함수 값이 같으면 최적 점수 일치로 센다.')

    chapter('14','시간·공간복잡도: 가정과 조건부 Θ')
    p('고정 상한이 있는 현재 프로그램의 런타임과 상한을 일반화한 알고리즘 분석을 구분한다. n 하나만으로 실행이 결정되지 않는다. s, 목표 학점, 학점 상한, 필수 비율, 개설 유형, 가지치기, 데이터 N/q/e/h도 영향을 준다. 입력분포를 정하지 않은 평균 Θ는 만들 수 없다.')
    h2('공통 점수 함수 비용 C')
    code('''C = O(N^2 + k*q + e*(N+h) + k*m)
# N^2 : scan all course pairs for G
# k*q : recommendation lookup for selected courses
# e*(N+h) : external completed-course relations
# k*m : module-preference accumulation
# Under N=Theta(n), q=O(N), bounded external data:
C = Theta(n^2)''')
    p('lex_score_plan은 실제로 전체 과목 쌍 N²을 순회한다. 후보 n이 작아도 N=43인 점수 비용이 사라지지 않는다. 위 단순화 가정이 성립할 때만 C=Θ(n²)라고 설명한다. G 추이 폐쇄 전처리는 최악 O(N³), 공간 Θ(N²)이며 함수 실행시간 실험에서 제외했다.')
    h2('Greedy 선택 단계')
    code('''sum over i = 0 .. k-1:
    scan N courses and test whether already selected
    score roughly (n-i) * s feasible course-semester trials
T_select = Theta(N*k^2 + k*n*s*C)  # dense feasibility assumptions
If N=Theta(n), k=Theta(n), C=Theta(n^2): Theta(s*n^4)''')
    p('Θ(knsC)라는 흔한 요약은 점수 계산이 선택 확인·학점 계산 비용을 지배하고, 대부분의 후보·학기가 배정 가능하다는 조건이 붙는다. 실제 필수 배치 단계는 현재 고정된 역할 수와 종합설계의 미래 학기 확인 비용을 별도로 가진다. k가 작고 s가 고정된 정상 선택 사례는 훨씬 작다. 정렬 그리디의 Θ(n log n)를 그대로 대입하면 안 된다.')
    h2('DP의 집합 상태와 전이')
    code('''max distinct masks per semester: 2^n
sum over existing masks A of 2^(n-|A|) = 3^n
# Each course: already selected / selected now / still unselected.''')
    p('모든 집합이 도달 가능하고 제약을 무시한 한 층의 전이 조합 수는 Θ(3^n)이다. 실제 시간은 전이 수만이 아니다. 재귀가 각 과목 위치와 미래 개설 학기를 확인하고, save_transition은 추가 과목마다 count_bits 반복으로 선행 쌍 수를 센다. 따라서 이 코드의 전체 실행을 단순 Θ(s·3^n)이라고 확정하지 않는다.')
    code('''Let b = credit-budget attempts, A = state capacity.
A conservative expected-hash upper bound is:
O(P + b*s*A + b*s*n*(n+s)*3^n + b*2^n*C)
P = candidate/recommendation/reach/credit preprocessing.
# n*(n+s) safely includes explicit bit-count and enumeration loops.
# Hash collision worst case is not expected O(1).''')
    p('64비트 마스크와 63후보 한도에서 비트 연산의 실제 비용은 제한된다. 그러나 count_bits를 상수 시간 하드웨어 popcount로 구현한 것처럼 n에 대한 일반화 식에서 생략하면 낙관적이다. 위 식은 보수적 상한이며, 현재 코드가 최악에 반드시 그만큼 실행된다는 빅세타 주장이 아니다.')
    h2('Backtracking의 열거 모델')
    code('''Unpruned optional-course tree: Theta((s+1)^n) nodes.
If every leaf is evaluated and C dominates:
    Theta((s+1)^n * C)
Actual bounded search is driven by visited nodes V and scored leaves F:
    O(P + s*V + F*C)''')
    p('필수과목은 미선택 분기가 없고 과목별 가능한 학기가 s보다 적을 수 있다. 현 구현은 강한 학점 가지치기도 한다. 그러므로 (s+1)^n의 Θ는 가지치기 없는 모델의 노드 수이지, 현재 모든 입력의 정확한 최악 실행시간이라고 단정하는 값이 아니다.')
    table(['경우','올바른 설명'],[
        ['최선','유효 입력에서 목표>총 학기 용량이면 백트래킹은 후보 구성 전에 Θ(1)로 종료 가능. 입력 로딩은 제외한다.'],
        ['정상적인 빠른 경우','선택 수 k가 작거나 제약이 초기에 탐색을 줄이는 경우. 탐색량을 함께 보고한다.'],
        ['평균','입력 확률분포 미정이므로 단일 Θ 미정. 실험 중앙값은 같은 입력의 실행 잡음 요약이다.'],
        ['느린 경우','그리디는 많은 후보 재평가, DP는 많은 집합·부분집합, 백트래킹은 느슨한 제약의 많은 배정이 부담이다.'],
        ['메모리','공유 입력 외에도 score의 N개 배열과 BT 후보 calloc(N)이 있다. 그리디/BT를 후보 n만의 공간이라고 단정하지 않는다.']],[.8,3.7])
    p('일반화한 추가 작업 공간은 그리디 O(N+n+s), 백트래킹 O(N+n+s), DP 상태 저장 O(n·2^n)에 공통 작업 공간을 더한 형태다. 실제 DP는 A=524,288의 고정 두 층 배열을 예약한다. 실험 RSS에는 공유 원자료·런타임도 들어가므로 점근 작업 공간과 같지 않다.')

    chapter('15','테스트 범위와 504건의 정확한 의미')
    table(['검사','대상','건수·결과'],[
        ['기본 공통 함수','v13_test.c: 정책·43과목·모듈·학점·R/G/T/O·경로 B','기존 및 보완 assert 통과'],
        ['손계산·경계','objective_regression.c: H6/H7, 잔여0, 빈 계획, 합성 필수 개설, G/T/O','계산값·상태 일치'],
        ['본 민감도 oracle','18개 소규모 사례 × 6순서 × 정확 알고리즘 2개','216건 일치'],
        ['고정 시드 차등 검사','24개 사례 × 6순서 × 정확 알고리즘 2개','288건 일치'],
        ['자원 제한 강제','DP_MAX_TRANSITIONS=1로 별도 빌드','RESOURCE_LIMIT와 빈 결과 확인'],
        ['프로필·진단','과거 사용자 RGTO 무시, 임시 계획, 경로 실패 메시지','자동 회귀 통과']],[1.2,2.4,1.4])
    p('216+288=504는 DP·백트래킹과 기준 탐색 사이의 대조 건수다. 서로 다른 학생 입력 504개라는 뜻이 아니다. 본 민감도 oracle는 108회, 회귀 oracle는 144회 실행됐고 각 결과를 정확 알고리즘 두 개와 비교했다.')
    p('본 연구 결과 594회와 회귀 검사 실행도 구분한다. 594는 본 민감도 450회와 성능 144회의 합이다. 추가 회귀의 24×6×4=576회 알고리즘·기준 탐색 실행은 여기에 포함되지 않는다. 자원 제한 강제 검사와 CLI 검사는 또 별도다. 추가 회귀의 프로세스 제한은 5초로 본 성능 실험의 3초와 구분한다.')
    p(f"고정 시드 회귀에서는 그리디가 유효해를 놓친 조건 {len(ev.regression['greedy_missed'])}개, 유효하지만 최적 점수와 달랐던 조건 {len(ev.regression['greedy_suboptimal'])}개가 기록됐다. 이 검사에서 실패가 없었다고 그리디의 해 발견을 보장할 수는 없다.")
    p('테스트 명령은 -std=c11 -O2 -Wall -Wextra -Werror를 사용한다. 손계산 회귀는 AddressSanitizer·UndefinedBehaviorSanitizer를 적용한 별도 실행에서도 통과했다. Windows 실행 스크립트는 제공하지만 실기 검증 환경은 macOS다. 오래된 v11/v12 테스트는 역사 자료이며 최종 run_tests.sh가 실행하는 현재 검사는 v13과 보완 검사들이다.')

    chapter('16','실험 설계와 시나리오')
    table(['통제·측정','정의'],[
        ['동일 조건','같은 CSV 원자료, 사용자 입력, 하드 제약, 초과학점 기준, 지표 순서'],
        ['민감도','R 고정 6순열. 같은 알고리즘을 순서별 재실행'],
        ['성능','확정 RGTO에서 16개 규모·데모 사례, 각 알고리즘 3회'],
        ['프로세스','실행마다 새 프로세스, 순차 실행; 프로세스 제한 3초'],
        ['CPU / wall','알고리즘 함수 진입~반환 구간만. 로딩과 그래프 준비 제외'],
        ['RSS','getrusage의 프로세스 최대 상주 메모리. 입력·런타임 포함'],
        ['통계','성능 3회 중앙값, 최소~최대 범위. 유의성 검정이나 입력분포 추정 아님'],
        ['한도 초과','완료 시간 평균에 넣지 않고 timeout/resource_limit로 분리']],[1.2,3.4])
    p(f"측정 환경: {escape(ev.manifest['platform'])}; Python {ev.manifest['python'].splitlines()[0].split(' (')[0]}; {escape(ev.manifest['compiler'])}. 정확한 CPU 칩 모델·배터리·부하 제어 기록은 없으므로 다른 기기와 절대 시간을 직접 비교하지 않는다. 메모리 단위는 KiB→MiB로 환산한다.")
    table(['사례','설명','n','s','목표'],[[c['id'],c['scenario'],ev.get(c['id'],'greedy')['n'],c['semesters'],c['goal']] for c in ev.cases],[1.4,2,.35,.35,.5],tiny=True)
    p('전체 입학·일부 필수 이수·잔여 학점 적음·학기 부족·엇복학·초과학기·여러 분야·다른 학점 목표·인정 과목이라는 PDF A~I를 포함한다. 경로 B, 부족 학점·용량·종합설계·개설 점검, 잔여0, 2026 코호트를 추가했다. 모두 가상 학생이며 실제 인정 심사를 수행한 사례는 아니다.')
    note('사례 이름과 실제 정답을 구분한다. X_mandatory_opening은 이름에 “불가능”이 있지만 CSC4019가 실제 자료상 양 학기 개설이므로 유효해가 나왔다. 실제 불가능은 D_short_horizon, X_credit_shortage, X_capacity, X_capstone_order 네 사례다. 필수 개설 불일치 진단은 실제 자료의 실패 사례라고 주장하지 않고 개설 마스크를 바꾼 합성 회귀로 따로 검사했다.')
    p('규모 변화는 n, s, 목표 학점을 각각 바꾼다. n 실험에서 모듈을 추가하면 과목 구성과 권장 그래프도 달라진다. 따라서 곡선은 실제 구성 사례의 크기별 관측이며 n만의 순수 인과효과나 점근 차수를 증명한 실험은 아니다. n이 커도 목표가 6학점이면 적은 과목만 선택하므로 대규모 전체 로드맵과 난도가 다르다.')

    chapter('17','실제 데모: 15후보 → 8과목·24학점')
    p('입력은 2025 코호트, 현재 3학년, 시작 2027년 1학기, 4학기 계획, 학기당 18학점, 잔여 24학점, 경로 A다. 분야 선호는 인공지능(7) → 시스템소프트웨어(9) → 컴퓨터보안(10)이며 기이수는 없다. 세 구현 모두 아래 배정을 생성했다. 원시 배열 순서는 달라도 과목·학기 대응은 같다.')
    demo=next(r for r in ev.rows if r['case']=='demo' and r['algorithm']=='dp')
    schedule=[]
    for off in range(4):
        chosen=[code for code,t in demo['plan'] if t==off]
        schedule.append([f'{2027+off//2}-{off%2+1}', '\n'.join(code+' '+ev.name(code) for code in chosen),sum(ev.credit(c) for c in chosen)])
    table(['학기','과목','신규 학점'],schedule,[.8,3.5,.6])
    table(['알고리즘','E / R / G / T / O','하드 검증'],[[LABELS[a],met(next(r for r in ev.rows if r['case']=='demo' and r['algorithm']==a)),'PASS'] for a in ALGS],[1,3.6,.6])
    p('목표 24학점 충족, 초과 0, 필수 4과목 충족, 종합설계 1·2 순서 충족, 각 학기 18학점 이하, 중복·미선택 모듈·개설 위반 없음이다. G는 3/3이고 T=1.25, O≈0.85096이다. 인공지능에 6학점, 나머지 선택 분야 신규 학점은 0인 R=(6,0,0)이다.')
    note('이 데모에서는 결과 품질이 동점이다. 따라서 이 사례 하나만으로 그리디의 최적성을 일반화하거나 DP·백트래킹의 필요성이 없다고 결론 내리지 않는다. 다음 장의 반례와 큰 입력도 함께 보여준다.')

    chapter('18','결과 품질: 동점 사례와 그리디 차이 사례')
    fig('quality','그림 2. 최적 기준이 확인된 유효 사례×순서 84개. 반복 실행 수가 아니라 조건의 수다.')
    table(['알고리즘','유효해 생성 / 해 존재 확인 90조건','최적 점수 일치 / 최적 기준 84조건'],[
        ['Greedy','90/90','82/84 = 97.62%'],['DP','84/90; 나머지 자원 제한 6','84/84'],
        ['Backtracking','84/90; 나머지 시간 초과 6','84/84']],[1,2,2])
    p('90조건은 15개 유효 사례×6순서이며 전체 입학 6조건도 포함한다. 이 중 최적 기준을 확인한 14개 소규모 사례×6순서가 84조건이다. 불가능 4사례×6=24조건은 유효해율의 분모와 분리한다. 84조건은 통계적으로 독립된 무작위 학생 표본이 아니다.')
    story.append(PageBreak());h2('A_small: 그리디가 유효하지만 덜 좋은 결과')
    table(['알고리즘','RGTO 목적함수 값'],[[LABELS[a],met(ev.get('A_small',a))] for a in ALGS],[1,4])
    g=ev.get('A_small','greedy');d=ev.get('A_small')
    table(['과목','그리디 offset','DP offset'],[[code+' '+ev.name(code),dict(g['plan']).get(code,'미선택'),dict(d['plan']).get(code,'미선택')] for code in sorted(set(dict(g['plan']))|set(dict(d['plan'])))],[3,.8,.8])
    p('이 사례의 RGTO와 RGOT 두 조건에서 그리디가 기준 최적 점수와 달랐다. 어떤 지표가 먼저 차이나는지는 위 실제 값을 사전식 순서로 비교하면 된다. 단순 “성공”과 “최적 점수 일치”를 구분해야 하는 이유다. 결과 품질과 실행시간을 한 가중합 점수로 섞지 않는다.')

    chapter('19','실행시간·메모리·탐색량 비교')
    fig('demo_performance','그림 3. 데모 3회 실행. 시간은 중앙값, RSS는 반복 중 최대. 왼쪽은 로그 축이다.')
    table(['알고리즘','CPU ms 중앙값','wall ms 중앙값','RSS 최대 MiB'],[[LABELS[a],fmt(ev.median('demo',a)),fmt(ev.median('demo',a,'wall_ms')),fmt(max(r['process_peak_rss_kib'] for r in ev.performance[('demo',a)])/1024)] for a in ALGS],[1.2,1,1,1])
    p(f"이 데모에서 DP는 백트래킹보다 CPU 중앙값 기준 약 {ev.median('demo','backtracking')/ev.median('demo','dp'):.1f}배 빨랐다. 그리디는 두 정확 탐색보다 빨랐고 점수는 동점이었다. 이는 같은 기기·입력·빌드의 측정값이며 일반적 고정 배수는 아니다.")
    table(['알고리즘','탐색 지표','추가 지표'],[
        ['Greedy','점수 평가 52회','되돌리기 없음'],['DP','전이 51,106회','최대 보관 상태 2,208개; 배열 예약 96MiB'],
        ['Backtracking','방문 상태 959,115개','가지치기 카운터 517,028; 유효 계획 평가 110,600']],[1,1.8,2])
    p('점수 평가·전이·방문 상태는 서로 다른 작업이므로 세 숫자를 같은 연산 단위로 나누지 않는다. RSS 약 3MiB와 11MiB는 전체 프로세스 상주량이고 DP의 96MiB는 최대 예약 배열 크기다. 모든 예약 페이지가 물리 메모리로 상주하지 않아 차이가 난다.')
    story.append(PageBreak());h2('후보 수 n 증가')
    fig('scale_n','그림 4. s=4·목표=6학점 고정. 점은 중앙값, 오차선은 3회의 최소~최대이며 신뢰구간이 아니다.')
    p('n은 3,5,9,14,24,36으로 늘었다. 작은 n에서는 백트래킹이 DP보다 빠르고, 큰 n에서는 DP가 유리해지는 관측이 있다. DP는 고정 상태·해시 배열 준비 비용이 있는 반면, 백트래킹은 적은 후보·선택 과목에서 매우 작은 트리만 방문할 수 있다.')
    p('이 실험은 필수 과목이 기이수이고 목표가 6학점이므로 전체 후보 대부분을 선택할 필요가 없다. n=36에서 빨랐다는 사실을 n=42·60학점 전체 입학 문제도 쉽다는 근거로 사용하지 않는다.')
    h2('학기 수 s 증가')
    fig('scale_s','그림 5. n=9·목표=12학점 고정. 개설 유형에 따른 실제 분기 수의 증가를 관측한다.')
    p('학기가 많아지면 같은 과목을 배정할 시점의 수가 늘어난다. 백트래킹은 배정 조합을 다시 탐색하는 부담이 커지고 DP는 같은 선택 집합을 병합한다. 단 한 학기의 빽빽한 제약에서는 백트래킹이 매우 빠르며, 측정 차이가 수십 마이크로초인 구간의 순위는 과도하게 해석하지 않는다.')
    story.append(PageBreak());h2('신규 목표 학점 증가와 불가능 입력')
    fig('scale_goal','그림 6. n=9·s=4 고정. 30학점 목표는 사전 불가능 사례여서 유효 계획 곡선에서 제외했다.')
    p('목표가 커지면 무조건 더 느리다는 단조 관계는 없다. 예를 들어 목표가 후보 총량에 가까워지면 선택 가능한 부분집합과 학점 가지치기 양상이 달라진다. 30학점 목표는 9개 일반 후보의 총량을 넘어서 정확 탐색이 사전 검사로 빠르게 종료한다. 이 빠른 실패 시간을 성공 사례의 우수한 처리 성능으로 섞지 않는다.')
    h2('42후보 전체 입학 사례')
    table(['알고리즘','RGTO 결과','해석'],[[LABELS[a],ev.get('A_full_entry',a)['outcome'], '유효 계획, 최적성 미확인' if a=='greedy' else '자원 한도: 결과 미확인' if a=='dp' else '프로세스 3초 제한: 결과 미확인'] for a in ALGS],[1,1,2.7])
    p('시간 제한은 프로세스 전체에 걸리므로 3초 초과가 알고리즘 함수 자체의 정확한 3,000ms 관측값은 아니다. 함수 시간이 반환되지 않은 관측은 완료 중앙값에 넣지 않는다. 큰 문제의 실패를 구현 오류나 수학적 해 부재로 혼동하지 않는 것 자체가 평가의 중요한 부분이다.')

    chapter('20','RGTO 민감도 분석과 최종 선택')
    p('R은 프로젝트의 핵심 목적이므로 첫 자리에 고정했다. G/T/O의 3!=6순서를 동일 사례·알고리즘으로 재실행했다. 초기 프로토콜은 교육적 순서 G, 권장 시기 T, 보조적인 분반 기회 O를 우선하는 정책이며 실험은 그 손익과 안정성을 확인한다.')
    table(['순서','비교 우선순위'],[[o,' → '.join(o)] for o in ORDERS],[1,3])
    fig('tradeoff','그림 7. A_small의 DP. R·초과학점은 같지만 G와 T/O 사이에 손익이 있다.')
    table(['순서','G ↑','T ↓','O ↑'],[[o,fmt(ev.get('A_small',order=o)['G'],4),fmt(ev.get('A_small',order=o)['T'],4),fmt(ev.get('A_small',order=o)['O'],4)] for o in ORDERS],[1,1,1,1])
    p('RGTO→RTGO에서 G는 1.0000→0.8333, T는 1.6250→1.5000, O는 0.9135→1.0000으로 바뀐다. 권장 시기와 분반 기회를 얻는 대신 권장 순서 준수율을 잃는다. 같은 과목 집합의 일부 학기 배정이 달라진 결과다.')
    story.append(PageBreak());fig('sensitivity_heatmap','그림 8. 유효한 DP 사례 14개의 순서별 변화. 각 패널 단위·색상 범위가 다르므로 패널 간 색 강도를 직접 비교하지 않는다.')
    changes=[]
    for algo in ALGS:
        for order in ORDERS[1:]:
            vals=[r for r in ev.analysis['sensitivity'] if r['algorithm']==algo and r['order']==order]
            changes.append([LABELS[algo],order,f"{sum(r['assignment_changed'] for r in vals)}/{len(vals)}",f"{sum(r['selected_changed'] for r in vals)}/{len(vals)}"])
    table(['알고리즘','순서','학기/구성 변화','과목 집합 변화'],changes,[1.2,.8,1,1],compact=True)
    p('Jaccard는 선택 과목 집합의 교집합/합집합이며, 공통 과목의 학기 변경 수와 별도로 기록했다. 배정이 달라도 목적함수가 완전 동점일 수 있어 배정 변화 자체가 품질 저하를 뜻하지 않는다. 전체 상세 순서별 DP 결과는 부록 D에 있다.')
    note('<b>최종 결정: RGTO 유지.</b> 실험에서 드러난 손익을 바탕으로 프로젝트의 교육적 순서 우선 원칙을 유지한다. 민감도 분석만으로 객관적·유일한 교육적 최적 순서가 자동 증명됐다는 주장은 하지 않는다. 사용자에게는 분야 선호 순서만 입력받는다.')

    chapter('21','G·O 편향과 대안 재평가')
    au=ev.audit
    table(['진단','기록된 실행 출력 수'],[
        ['G 평가 쌍이 0개',au['zero_pair_plans']],['선택 후속 과목의 선행과목이 생략됨',au['plans_with_omitted_predecessors']],
        ['단일 학기 개설 과목 포함',au['plans_with_single_term_courses']],['2025/26 개설 유형이 달라진 과목',au['changed_annual_offering_patterns']]],[3,1])
    p('앞의 세 수는 민감도에서 유효한 알고리즘·oracle 출력들을 집계한 것으로 같은 계획이 여러 순서·알고리즘에서 반복될 수 있다. 서로 다른 학생 수나 독립 사건 수가 아니다. 마지막 수만 과목 수다.')
    h2('G 대안: 누락 선행관계를 미준수로 추가')
    code('''G_alternative = satisfied_pairs / (eligible_pairs + omitted_predecessor_pairs)
# If the denominator is zero, keep zero for this diagnostic.
# Another diagnostic sets zero-pair G to one.''')
    h2('O 대안: 양 학기 개설 과목만 평균')
    code('''O_both = mean(O[i,term] for selected i with offering_mask == 3)
# No both-term course: undefined / null, not a fabricated zero score.''')
    example=next(r for r in au['plan_diagnostics'] if r['algorithm']=='dp' and r['order']=='RGTO' and r['omitted_predecessor_pairs'])
    table(['예시: '+example['case'],'현재','대안 재평가'],[
        ['G',fmt(example['G'],4),fmt(example['G_with_missing_predecessors_unsatisfied'],4)],
        ['O',fmt(example['O'],4),'정의 불가' if example['O_both_terms_only'] is None else fmt(example['O_both_terms_only'],4)],
        ['누락 선행 쌍 수 / 단일 학기 과목 수',len(example['omitted_predecessor_pairs']),example['single_term_courses']]],[2,1,1])
    p('이 대안들은 기존 계획을 다시 채점한 진단이다. 대안 수식으로 세 알고리즘을 다시 최적화한 결과가 아니므로, 대안의 최적 계획·시간·공정성 우월성을 주장하지 않는다. 최종 주 실험에는 검증한 PDF 정의를 유지한다.')
    changed=[r for r in au['offering'] if r['annual_pattern_changed']]
    table(['개설 유형 변화 과목','2025 마스크','2026 마스크','채택 마스크'],[[r['code']+' '+ev.name(r['code']),*r['year_masks'],r['mask']] for r in changed],[2,.8,.8,.8])
    p('마스크 1은 1학기, 2는 2학기, 3은 양 학기다. 기존 구현은 두 해 관측의 합집합을 채택한다. 연도 불일치를 숨기지 않고 미래에도 합집합대로 열릴 것이라는 가정의 위험을 명시한다.')

    chapter('22','조건별 비교 결과와 해석')
    table(['결정','확정 내용','근거 유형'],[
        ['목적함수','하드 → 초과학점 → RGTO','정책 + 민감도에서 확인한 손익'],
        ['G/O 수식','PDF 기본 정의 유지, 편향·분모·대안 점수 공개','검증 + 진단. 대안 우월성 미검증'],
        ['실험 예산','프로세스 3초, 정상 완료 성능 3회','실제 측정한 재현 가능한 조건'],
        ['동점','같은 목적함수면 동점. 각 알고리즘 첫 계획 유지','비교 규칙'],
        ['불완전 결과','한도 초과·자료 부족·임시 계획을 유효 최적해와 분리','정확성·해석 규칙'],
        ['입력 규모','n은 후보 수, N/s/k·목표·상한 별도 표기','실제 함수·실험 정의']],[.9,2.7,1.4])
    table(['입력 조건','관측 결과','가능한 원인·해석 한계'],[
        ['n=3, s=4, 목표 6','백트래킹 0.062ms, DP 1.098ms','작은 탐색량과 DP 고정 준비 비용이 부합한다. 비용별 시간 분리는 미측정이다.'],
        ['n=36, s=4, 목표 6','DP 3.754ms, 백트래킹 11.899ms','집합 상태 병합과 방문 수 증가가 순위 변화의 가능한 설명이다. 보편적 전환점은 아니다.'],
        ['n=9, s=1→6, 목표 12','백트래킹 0.020→28.375ms, DP 0.083→2.380ms','학기 배정 분기 증가와 상태 병합의 차이가 관측과 일치한다.'],
        ['n=42, s=8, 목표 60','그리디 유효해, DP 자원 한도, 백트래킹 시간 초과','정확 탐색의 완료 범위와 한계다. 이 사례의 최적성은 미확인이다.']],[1.2,2.1,1.7])
    p('프로젝트의 목적은 단일 승자나 기본 알고리즘을 고르는 것이 아니라 조건별 품질·시간·메모리·탐색량을 비교하는 것이다. 관측과 코드 구조에 부합하는 원인 가설을 구분하며, 고정 비용을 별도로 프로파일링한 결과처럼 단정하지 않는다. 실제 실행기는 세 알고리즘을 계속 비교한다.')
    h2('현재 한계와 후속 연구')
    p('대규모 정확 탐색 개선, 더 넓은 사례·반복·환경에서의 성능 검증, G/O 대안 목적함수로 재최적화, 개설 예측 검증은 후속 연구다. 현재 측정만으로 교육적 만족도나 실제 졸업·수강신청 성공률을 평가한 것은 아니다. 평균 입력분포도 정의하지 않았다. 이 한계를 숨기지 않는 것이 구현 결과와 알고리즘 평가의 신뢰도를 높인다.')

    chapter('23','50점 평가에 맞춘 발표 산출물')
    p('10~12분 기준 10장으로 구성한다. 3번 구현 결과와 5번 알고리즘 평가에 약 60%의 시간을 배정하고, 긴 코드와 수식 유도는 부록으로 둔다. 실험이 끝난 뒤에도 정책을 계속 미결로 남기지 않고, 측정 사실과 채택 원칙을 구분해 결론을 설명한다.')
    table(['장','슬라이드 제목','보여줄 근거','평가'],[
        [1,'왜 학생에게 필요한 문제인가','가상 학생의 충돌 조건·기존 수작업 부담','①'],
        [2,'문제 정의와 입력 크기','N=43, n=15, s=4, k=8 및 n 정의','①②⑤'],
        [3,'세 알고리즘의 다른 선택','같은 예제의 탐욕·상태 병합·되돌리기','②'],
        [4,'실제로 생성한 로드맵','학기별 과목·학점 표와 하드 PASS','③'],
        [5,'정확성과 예외 처리','504대조의 단위, 0학점·경로 실패·임시 계획','③'],
        [6,'공정한 실험 설계','동일 입력/목적함수, 함수 시간, RSS, 제한','⑤'],
        [7,'결과 품질 차이','84조건의 82/84 vs 84/84, A_small 반례','③⑤'],
        [8,'시간·메모리·규모 변화','그림 3~6와 42후보 한도','⑤'],
        [9,'RGTO를 왜 유지했는가','그림 7의 G와 T/O 손익','⑤'],
        [10,'조건별 차이와 가능한 원인','관측·원인 가설·한계와 후속 연구','②③⑤']],[.35,1.3,2.5,.6])
    h2('필수 시각 자료 6개')
    p('① 학기별 실제 로드맵, ② 구현 구조, ③ 품질 비교, ④ n/s/목표에 따른 시간 그래프, ⑤ CPU·RSS 비교, ⑥ RGTO 손익표를 사용한다. 터미널 스크린샷만 연속으로 보여주지 않는다. 그래프 축의 단위·로그 여부·고정 조건을 슬라이드 안에 표기한다.')
    h2('발표에서 그대로 사용할 수 있는 핵심 문장')
    note('“입력 크기 n은 원본 과목 수가 아니라 학생 조건을 적용한 뒤 배정을 결정할 후보 과목 수입니다. 동일 입력과 목적함수로 세 구현을 비교했습니다. 작은 문제에서는 기준 탐색으로 정확도를 확인했고, 큰 문제에서는 자원 한계도 결과로 분리했습니다.”')
    note('“그리디는 빠른 응답에 유리하지만 최적 점수를 놓친 사례가 있었습니다. DP는 중복 상태를 합쳐 데모의 백트래킹보다 빨랐지만, 작은 문제에서는 상태 준비 비용 때문에 반대 결과도 있었습니다. 따라서 단일 승자를 정하지 않고 입력 조건과 품질·시간·메모리의 손익을 비교합니다.”')
    story.append(PageBreak());h2('질문 대응: 교수님이 물을 수 있는 지점')
    qa=[
        ['n이 정확히 무엇인가?','미이수 필수와 선택 모듈의 미이수 과목 중 수강 여부·학기를 결정할 후보 수다. N·s·k·목표 학점을 함께 제시한다.'],
        ['평균·최선·최악 Θ는?','분포 없는 평균 Θ는 미정이다. 조건부 선택 비용과 가지치기 없는 열거 Θ, 실제 구현의 보수적 상한을 구분한다. 14장을 근거로 답한다.'],
        ['DP면 다항시간 아닌가?','이 구현은 학점만의 배낭 DP가 아니라 과목 집합 상태다. 최대 2^n 집합과 부분집합 전이가 있으므로 지수적이다.'],
        ['504건 일치면 정답이 보장되나?','유한한 작은 문제 대조이며 증명은 아니다. 공통 점수를 공유하는 한계도 있고 손계산 회귀로 보완했다.'],
        ['세 결과가 같으면 왜 세 개를 구현했나?','데모는 동점이지만 A_small에서 그리디의 품질 차이가 있고, 규모별 시간·메모리와 큰 입력의 한도가 다르다.'],
        ['RGTO가 객관적으로 최고인가?','아니다. 민감도로 손익을 확인했고 교육적 순서 우선의 사전 정책과 결합해 유지한 것이다.'],
        ['왜 제한이 3초·반복 3회인가?','현재 프로젝트가 채택한 재현 가능한 예산이다. 최적·충분한 예산이라고 증명한 값이 아니며 유의성 주장을 하지 않는다.'],
        ['메모리 96MiB와 RSS가 왜 다른가?','96MiB는 두 층의 배열 예약 상한, RSS는 실제 프로세스 상주 최고치다. 측정 대상이 다르다.'],
        ['백트래킹 가지치기 비율은?','pruned에는 학기 거부와 노드 제거가 혼재한다. states 대비 단순 비율을 전체 트리 감소율로 발표하지 않는다.'],
        ['실제로 졸업 가능한가?','프로젝트의 전공 범위 검증이다. 전체 졸업·미래 개설·정원·시간표·인정 심사는 별도다.'],
    ]
    table(['질문','답변 요지'],qa,[1.35,3.65])
    h2('짧은 데모 순서')
    p('정상 데모를 실행해 n과 학기별 계획·PASS·동점을 먼저 보인다. A_small의 그리디와 DP 점수 차이를 사전 저장 표로 보여준다. 다음으로 종합설계 1·2가 남은 1학기 사례의 실패·임시 계획 안내를 보여준다. 긴 전체 실험은 발표 중 재실행하지 않고 저장된 결과와 재현 명령을 제공한다.')

    chapter('24','재현 방법과 PDF 안의 증거 묶음')
    code('''# In the repository root; C11 compiler and Python >= 3.9:
bash run_tests.sh
bash run_team_demo.sh
bash run_research.sh

# Preserve the original measurement; use another output directory:
bash run_research.sh --output generated/research_again

# Windows:
run_tests_windows.bat
run_team_demo_windows.bat
run_research_windows.bat''')
    p('프로필 입력은 run_profile_input.sh, 개인 입력 실행은 run_team_user.sh를 사용한다. 개인 파일을 편집하기 전에 예제와 구분해 보존한다. 실행기는 CSV 루트·프로필·기이수·metrics 경로를 인자로 받을 수 있다. 전체 실험을 다시 실행하면 기기 부하에 따라 시간이 달라질 수 있다.')
    table(['산출물','내용'],[
        ['results.jsonl / results.csv','594개 실행의 상태·n/s/목표·시간·RSS·지표·배정·탐색 통계'],
        ['analysis.json','기준 정확도 대조, 순서별 지표 차이·과목·학기 변화'],
        ['metric_audit.json','G 분모·누락 선행관계와 O 대안 점수·개설 변화'],
        ['manifest.json','당시 환경·빌드 옵션·기준 Git HEAD·수정 상태·각 파일 SHA-256'],
        ['final_decisions.json','실험 후 위임받아 확정한 정책과 한계'],
        ['differential_results.json','고정 시드 회귀의 원시 실행·그리디 차이·대조 건수']],[1.3,3.5])
    p('측정 manifest의 기준 HEAD는 '+ev.manifest['git_head'][:12]+'이고 당시 수정된 소스를 파일별 SHA-256으로 기록했다. 보고서 작성 시점 HEAD '+ev.head[:12]+'에는 결과·최종 정책 문서가 반영돼 있다. 보고서 제작 중의 파일 변경은 내부 첨부 EVIDENCE_MANIFEST.json의 작업 상태와 파일별 해시로 함께 기록한다. HEAD 하나만으로 당시 측정 상태를 완전히 특정한다고 주장하지 않고 수정 상태와 해시를 함께 보존한다.')
    h2('PDF 내부 첨부')
    p(f"이 파일에는 project_evidence.zip을 첨부했다. {len(archive_manifest['files'])}개 원문 소스·테스트·설정·원자료·가상 예제·설계 및 교육과정 PDF·실험 파일과 파일별 SHA-256을 포함한다. PDF 뷰어의 첨부파일 목록에서 열거나 저장할 수 있다. 브라우저 내장 뷰어에서 첨부가 보이지 않으면 첨부를 지원하는 PDF 뷰어를 사용한다. 본문·부록의 설명과 결과를 읽는 데 첨부 추출은 필요하지 않다.")
    p('보고서 생성은 선택적 문서 전용 의존성을 사용한다. tools/report_requirements.txt를 별도 가상환경에 설치한 뒤 tools/build_project_report.py를 실행한다. 한글 TTF 경로는 --font로 지정할 수 있다. 실행 알고리즘의 의존성을 바꾸지 않으며 기존 벤치마크를 자동 재측정하지 않는다.')
    raw('원 설계 PDF SHA-256: '+ev.manifest['design_pdf_sha256'],'small')

    chapter('부록 A','43과목 전체 카탈로그')
    p('학점과 과목명은 현재 로딩 결과다. 모듈·권장 시기는 2025 코호트 기준으로 표기하며, 2026 자료는 내부 원문 CSV에 모두 포함했다. “개별”은 R에 넣지 않는 개별 관리 과목군이다. 개설은 2025/26 합집합이다.')
    membership={r['course_code']:r for r in ev.members if r['entry_year']=='2025'}
    rec={r['course_code']:r for r in ev.recs if r['entry_year']=='2025'}
    off={r['code']:r for r in ev.audit['offering']}
    cat=[]
    for code,r in sorted(ev.courses.items()):
        t=rec.get(code);target=f"{t['target_year']}-{t['target_term']}" if t else '제외/없음'
        mask=3 if code=='SPECIAL_RESEARCH' else off.get(code,{}).get('mask',0)
        cat.append([code,r['course_name'],r['credits'],membership.get(code,{}).get('module_name','개별'),{0:'없음',1:'1학기',2:'2학기',3:'양 학기'}[mask],target])
    table(['코드','과목명','학점','모듈','개설','권장'],cat,[1.2,2,.4,1.1,.65,.65],tiny=True,dense=True)
    h2('개설 분반 원시 요약')
    table(['코드','25-1','25-2','26-1','26-2'],[[r['code']]+[next((x['sections'] for x in read_csv('data/metrics/O_sections_2025_2026_43x4.csv') if x['course_code']==r['code'] and x['year']==str(y) and x['term']==str(t)),'—') for y,t in [(2025,1),(2025,2),(2026,1),(2026,2)]] for r in sorted(ev.audit['offering'],key=lambda x:x['code'])],[1.5,.65,.65,.65,.65],tiny=True,dense=True)
    p('SPECIAL_RESEARCH의 일반 분반 행과 경로용 개설 마스크는 구분한다. 실제 로더는 별도 연구 개설 이력을 바탕으로 계획용 그룹의 양 학기 가능성을 확인한다. 등록 가능한 특정 연구주제의 분반·정원을 이 표가 보장하지 않는다.')

    chapter('부록 B','19개 사례의 입력 명세')
    p('공통 기본값: student_id=RESEARCH_FAKE, 입학=2025, 현재 학년=3, 시작=2030년 1학기, 상한=18학점, 경로 A. 아래는 각 사례의 전체 차이를 명시한다. all_required는 A의 필수 4과목+종합설계1·2를 뜻한다. 각 행의 학점은 신규 목표다.')
    for c in ev.cases:
        h2(c['id']+' · '+c['scenario'])
        done=c.get('completed',[])
        if done=='all_required':done=['CSC2001','CSC2007','CSC2008','CSC2011','CSC4018','CSC4019']
        raw(f"코호트 {c.get('entry_year',2025)}, 현재 {c.get('grade',3)}학년, 시작 2030-{c.get('start_term',1)}, {c['semesters']}학기, 목표 {c['goal']}학점, 상한 {c.get('cap',18)}학점, 경로 {c.get('route','A')}, 모듈 순서 {c['modules']}. n={ev.get(c['id'],'greedy')['n']}.",'small')
        raw('기이수: '+(', '.join(done) if done else '없음')+'.','small')
    p('가상 기이수 일반 과목은 테스트 생성기에서 3학점, DAI3069는 1학점으로 기록했다. 이 입력은 인정 시나리오를 표현하기 위한 고정 실험값이며 실제 개인의 인정 심사 결과가 아니다.')

    chapter('부록 C','확정 RGTO의 전 사례 결과')
    p('시간·메모리가 아닌 목적함수와 상태를 제시한다. R은 입력 분야의 선호 순서대로 나열한다. 한도 초과·자료 불충분 결과에 0점 벡터를 최종 점수처럼 부여하지 않는다.')
    for c in ev.cases:
        h2(c['id'])
        table(['알고리즘','결과'],[[LABELS[a],met(ev.get(c['id'],a))] for a in ALGS],[1,4])

    chapter('부록 D','6순열별 DP의 상세 지표')
    p('독립 기준과 점수가 일치한 소규모 DP를 중심으로 순서 민감도를 모두 표기한다. A_full_entry의 6개 순서는 모두 자원 한도였다. 그리디·백트래킹·oracle의 모든 순서별 원문도 PDF 내부 results.jsonl/csv에 포함돼 있다.')
    for c in ev.cases:
        h2(c['id'])
        data=[]
        for order in ORDERS:
            r=ev.get(c['id'],order=order)
            if r.get('valid'):data.append([order,fmt(r['excess'],1),str(r['R']),fmt(r['G'],4),fmt(r['T'],4),fmt(r['O'],4)])
            else:data.append([order,r['outcome'],'—','—','—','—'])
        table(['순서','E / 상태','R','G','T','O'],data,[.8,1.3,2,.7,.7,.7],tiny=True)

    chapter('부록 E','16개 성능 사례의 전체 수치')
    p('CPU·wall은 3회 중앙값(ms), RSS는 3회 프로세스 최대치의 최대(MiB)다. 탐색에 성공한 경우와 사전 불가능 종료는 상태로 구분한다. 이 표의 수치는 기존 594회 측정 자료에서 산출했고 보고서 작성 때 새로 성능 실험을 섞지 않았다.')
    for c in ev.scaling:
        story.append(CondPageBreak(145))
        h2(c['id']+' · '+c['scenario'])
        r=ev.performance[(c['id'],'greedy')][0]
        raw(f"n={r['n']}, s={r['s']}, 목표={r['goal']}학점. 모듈={c['modules']}.",'small')
        data=[]
        for a in ALGS:
            rs=ev.performance[(c['id'],a)]
            data.append([LABELS[a],rs[0]['outcome'],fmt(ev.median(c['id'],a)),f"{min(x['cpu_ms'] for x in rs):.3f}~{max(x['cpu_ms'] for x in rs):.3f}",fmt(ev.median(c['id'],a,'wall_ms')),fmt(max(x['process_peak_rss_kib'] for x in rs)/1024)])
        table(['알고리즘','상태','CPU','최소~최대','wall','RSS'],data,[1.25,1.15,.7,1.05,.7,.7],tiny=True)

    chapter('부록 F','핵심 코드 읽기와 변경 이력')
    p('코드 원문은 내부 첨부에 전부 보존했다. 아래는 구현을 설명하거나 교수 질문에 답할 때 먼저 읽을 함수의 지도다. 파일별 세부 행 번호는 코드 변경에 따라 달라질 수 있으므로 함수명으로 찾는다.')
    table(['읽는 순서','핵심 함수','확인할 내용'],[
        [1,'ds_load_profile / ds_build_context','사용자 지표 입력 무시, 시스템 정책·기이수 플래그'],
        [2,'plan_course_allowed / plan_validate_hard','후보 정의와 H1~H9'],
        [3,'lex_load / lex_score_plan / lex_compare','추이 폐쇄·분모·T/O 평균·사전식'],
        [4,'team_run_greedy / pick_best','원본 N순회, 부분 평가, 되돌리기 부재'],
        [5,'team_run_dp / enumerate_semester_choices','집합 비트마스크·학기 부분집합·예산'],
        [6,'save_transition / state_is_better','상태 병합·G/T/O 누적량·해시·한도'],
        [7,'team_run_backtracking / explore','필수 우선·상하한·되돌리기·비교 불가'],
        [8,'oracle_run / visit','독립 배정 탐색과 leaf 검증'],
        [9,'research_runner main / run_research.py','측정 구간·제한·반복·통계·비교'],
        [10,'audit_metrics.audit','G/O 대안 재채점과 분모 진단']],[.45,2,2.55])
    h2('통합 이후 보완한 내용')
    p('DP·그리디·백트래킹을 main 기준 임시 통합 브랜치에 병합했다. 이후 PDF 대조에서 빠진 시스템 RGTO 정책, 소규모 기준 탐색, 민감도·규모 실험, 실패 원인·임시 계획, 자원 한도 구분, 경계·손계산 회귀를 추가했다. 현재 통합 브랜치는 원격 demo/integration에 공유하며 main으로 병합한 상태는 아니다.')
    p('이 보고서에서는 복잡도 설명도 실제 루프에 맞춰 보수적으로 정리했다. DP의 명시적 count_bits 반복과 백트래킹의 원본 N개 후보 예약을 포함해, 단순한 상태·노드 수를 전체 실행시간·공간의 빅세타로 오인하지 않도록 했다. 알고리즘 계산 동작을 바꾼 것은 아니다.')
    h2('출처와 근거의 우선순위')
    table(['근거','의미'],[
        ['제공 설계 PDF 5.2·7·10·11·12절','입력 정책·제약·지표·민감도·평가 범위'],
        ['학교 이수체계도 2025·2026 및 저장소 원자료','교육과정·모듈·권장 관계·시기·분반의 저장 근거'],
        ['현재 C/Python 원문','실제 동작과 측정·집계 방식의 기준'],
        ['results.jsonl + manifest + 회귀 원시 자료','수치·상태·환경·스냅샷에 대한 실증 근거'],
        ['final_decisions.json','위임받아 채택한 최종 정책. 자연과학적 사실이나 유일 최적의 증명과 구분']],[1.6,3.4])
    p('이 문서는 링크를 눌러야만 이해되는 요약본이 아니라 읽어서 이해할 수 있는 종합본이다. 세부 원문 확인과 재현이 필요하면 같은 PDF의 내부 첨부를 사용한다. 외부 참고 문서가 달라져도 이 PDF의 측정 당시 결과와 입력은 함께 보존된다.')
    doc.multiBuild(story)
    return len(story)


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--font',type=Path)
    parser.add_argument('--output',type=Path,default=Path('docs/희망_학습_분야_수강_로드맵_프로젝트_종합보고서.pdf'))
    args=parser.parse_args()
    source=args.font
    if source is None:
        candidates=[Path.home()/'Library/Fonts/NotoSansKR-VariableFont_wght.ttf',Path('/System/Library/Fonts/Supplemental/Arial Unicode.ttf')]
        source=next((p for p in candidates if p.exists()),None)
    if source is None:raise SystemExit('Pass --font pointing to a Korean TrueType font.')
    ev=Evidence();ff=fonts(source);cp=charts(ev,ff[0]);archive,am=make_archive(ev)
    raw=ASSET/'project_report_body.pdf';build(ev,cp,ff,raw,am)
    from pypdf import PdfReader,PdfWriter
    reader=PdfReader(raw);writer=PdfWriter();writer.clone_document_from_reader(reader)
    writer.add_attachment('project_evidence.zip',archive)
    writer.add_metadata({'/Title':'희망 학습 분야 맞춤형 수강 로드맵 최적화 — 프로젝트 종합보고서',
        '/Author':'Course Roadmap Optimizer project','/Subject':'코드·입력 크기·알고리즘·실험·민감도·발표 종합본',
        '/CreationDate':"D:20261207000000+09'00'"})
    args.output.parent.mkdir(parents=True,exist_ok=True)
    with args.output.open('wb') as f:writer.write(f)
    check=PdfReader(args.output)
    text='\n'.join(p.extract_text() or '' for p in check.pages)
    assert len(check.pages)>30
    for token in ['594','504','RGTO','42','입력','평가','부록']:
        assert token in text,token
    assert 'project_evidence.zip' in check.attachments
    (ASSET/'report_extracted_text.txt').write_text(text)
    (ASSET/'report_manifest.json').write_text(json.dumps({'pages':len(check.pages),'file':str(args.output),'sha256':hashlib.sha256(args.output.read_bytes()).hexdigest(),'source_commit':ev.head,'embedded_files':len(am['files']),'evidence_zip_bytes':len(archive)},ensure_ascii=False,indent=2))
    print(json.dumps({'pdf':str(args.output),'pages':len(check.pages),'bytes':args.output.stat().st_size,'embedded_files':len(am['files'])},ensure_ascii=False))

if __name__=='__main__':main()
