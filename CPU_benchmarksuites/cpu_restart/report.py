"""Build the fresh CPU report from collected CSVs. Run from project root."""
import csv
from collections import Counter
from datetime import datetime
from itertools import groupby
import json
from pathlib import Path
from statistics import median
from xml.sax.saxutils import escape
from reportlab.lib.colors import HexColor, white
from reportlab.lib.pagesizes import A4
from reportlab.lib.styles import ParagraphStyle
from reportlab.pdfgen.canvas import Canvas
from reportlab.platypus import Paragraph

root=Path('results/cpu_restart')
dest=Path('output/pdf/dyncolor-fresh-cpu-study.pdf')
graphs=['soc-Slashdot0902','flickrEdges','roadNet-CA','cit-Patents','graph500-scale21-ef16']
short=['Slashdot','Flickr','roadNet-CA','cit-Patents','Graph500 scale 21']
names=dict(zip(graphs,short))
def read(name):
    path=root/(name+'.csv')
    return list(csv.DictReader(path.open())) if path.exists() else []
normal=read('normal')+read('extra_large')
temporal=read('temporal')
targeted=read('targeted')
clash=read('clash')
prof=read('prof')
ablation=read('ablation')
host=read('host_samples')
logs=[json.loads(l) for l in (root/'runs.jsonl').read_text().splitlines()]
def pick(data,**criteria):
    return [r for r in data if all(r[k]==str(v) for k,v in criteria.items())]
def vals(data,col): return [float(r[col]) for r in data if r[col]!='']
def v(data,col): return median(vals(data,col))
def fmt(data,col,prec=3): return f'{v(data,col):,.{prec}f}'
def seeds(data): return len({r['run_seed'] for r in data})
def sortedby(data,key):
    for k,rows in groupby(sorted(data,key=key),key=key): yield k,list(rows)
def label(a,b):
    return {'g1':'G1','g1fast':'G1 fast','bchn':f'BCHN {b}','bchnfast':f'BCHN {b} fast','naive':'First-fit','naive_smallid':'First-fit, small ID','static':'Static'}[a]
def alg(data,a,b,init='random'):
    return pick(data,algo=a,beta=b,init=init)
def pair(data,a,b,col='upd_us'):
    old,new=alg(data,a,b),alg(data,a+'fast',b)
    fast={r['run_seed']:float(r[col]) for r in new}
    return [float(r[col])/fast[r['run_seed']] for r in old if r['run_seed'] in fast]
def ratio(q): return f'{median(q):.2f}x'
def spread(q): return f'{min(q):.2f} to {max(q):.2f}'
def cmptext(q): return f'{ratio(q)} ({spread(q)})' if len(q)>1 else ratio(q)
g1b=[('g1',0),('bchn',2),('bchn',25)]
order=[('naive',0,'zero'),('g1',0,'random'),('g1fast',0,'random'),('g1',0,'zero'),('bchn',2,'random'),('bchnfast',2,'random'),('bchn',2,'zero'),('bchn',4,'random'),('bchn',25,'random'),('bchnfast',25,'random')]

W,H=A4
c=Canvas(str(dest),pagesize=A4)
c.setTitle('Fresh CPU replication | Dynamic graph colouring')
navy=HexColor('#16354A')
green=HexColor('#167568')
pale=HexColor('#EDF5F3')
grey=HexColor('#536976')
pg=0
x=43
width=W-2*x
y=0
bookmarked=set()
def para(msg,size=10,leading=14,colour=navy,after=7):
    global y
    p=Paragraph(msg,ParagraphStyle('p',fontName='Helvetica',fontSize=size,leading=leading,textColor=colour))
    _,h=p.wrap(width,1000);y-=h
    assert y>43,(pg,y,msg[:90])
    p.drawOn(c,x,y);y-=after
def page(section,title,description):
    global y,pg
    if pg: c.showPage()
    pg+=1
    c.bookmarkPage(str(pg));c.addOutlineEntry(title,str(pg),level=0)
    part=section.split(' / ',1)[0]
    if part not in bookmarked:
        c.bookmarkPage('part-'+part)
        bookmarked.add(part)
    c.setFillColor(green);c.rect(0,H-8,W,8,fill=1,stroke=0)
    c.setFont('Helvetica-Bold',9);c.drawString(x,H-38,section.upper())
    c.setFillColor(navy);c.setFont('Times-Bold',25);c.drawString(x,H-72,title)
    y=H-91;para(description,10,14,grey,14)
    c.setStrokeColor(HexColor('#C7D9D6'));c.line(x,39,W-x,39)
    c.setFillColor(grey);c.setFont('Helvetica',8);c.drawString(x,25,'DYNCOLOR  /  FRESH CPU REPLICATION');c.drawRightString(W-x,25,f'{pg:02d}')
def heading(msg):
    global y
    y-=3;c.setFillColor(navy);c.setFont('Helvetica-Bold',12);c.drawString(x,y-10,msg);y-=20
def table(headers,rows,widths,font=9,rowh=21):
    global y
    widths=[w*width/sum(widths) for w in widths]
    for idx,line in enumerate([headers]+rows):
        if idx==0: bg=navy
        else: bg=pale if idx%2 else HexColor('#F5F8FA')
        c.setFillColor(bg);c.rect(x,y-rowh,width,rowh,fill=1,stroke=0)
        c.setFillColor(white if idx==0 else navy);face='Helvetica-Bold' if idx==0 else 'Helvetica';c.setFont(face,font)
        xx=x
        for val,w in zip(line,widths):
            s=str(val);assert c.stringWidth(s,face,font)<w-6,(pg,s,w)
            c.drawString(xx+4,y-rowh/2-font/3,s);xx+=w
        y-=rowh
    y-=10;assert y>44,(pg,y)

def cover():
    global pg
    pg=1
    ink=HexColor('#12313E')
    muted=HexColor('#516973')
    cream=HexColor('#F9F7F1')
    c.bookmarkPage('cover')
    c.addOutlineEntry('Cover and contents','cover',level=0)
    c.setFillColor(cream);c.rect(0,0,W,H,fill=1,stroke=0)
    c.setFillColor(ink);c.rect(0,H-322,W,322,fill=1,stroke=0)
    c.setFillColor(HexColor('#A3D8CD'));c.setFont('Helvetica-Bold',10)
    c.drawString(x,H-53,'DYNCOLOR  /  EXPERIMENTAL REPORT')
    c.setFillColor(white);c.setFont('Times-Roman',43)
    c.drawString(x,H-115,'Fresh CPU replication')
    c.setFont('Helvetica',13)
    c.drawString(x,H-151,'Dynamic graph colouring on a single logical CPU')
    desc=Paragraph('A source-built rerun of the sequential experiments, with matched original and optimized trials, explicit timing scopes, and an audit of processor activity.',
                   ParagraphStyle('cover_desc',fontName='Helvetica',fontSize=11,leading=17,textColor=HexColor('#D6E9E6')))
    _,hh=desc.wrap(357,400)
    desc.drawOn(c,x,H-188-hh)
    for i,alpha in enumerate((.16,.31,.51,.74,.89,.56,.41)):
        top=H-283
        c.setFillColor(HexColor('#38766F'))
        c.rect(x+i*72,top,62,9,fill=1,stroke=0)
        c.setFillColor(HexColor('#A3D8CD'))
        c.rect(x+i*72,top,62*alpha,9,fill=1,stroke=0)
    stats=[(f'{len(logs):,}','Serial CPU benchmark trials'),
           ('31.7M','Edges in the largest input'),
           ('416','Correctness and sanitizer checks passed')]
    yy=H-377
    for number, caption in stats:
        c.setFillColor(green);c.setFont('Times-Bold',24);c.drawString(x,yy,number)
        c.setFillColor(ink);c.setFont('Helvetica-Bold',11);c.drawString(x+110,yy+3,caption)
        c.setStrokeColor(HexColor('#CFDCD9'));c.line(x,yy-11,W-x,yy-11)
        yy-=42
    c.setFillColor(green);c.setFont('Helvetica-Bold',9);c.drawString(x,yy-7,'CONTENTS')
    contents=['Measured gains', 'Hardware and timing controls', 'Ordinary updates by graph',
              'Conflict costs and profiling', 'Timestamped replays', 'Targeted hub tests',
              'Repeatability and contention', 'Validation and input provenance']
    for i,name in enumerate(contents,1):
        at=yy-12-i*24
        c.setFillColor(green);c.setFont('Helvetica-Bold',9);c.drawString(x,at,f'{i:02d}')
        c.setFillColor(ink);c.setFont('Helvetica',10.5);c.drawString(x+29,at,name)
        c.linkRect('',f'part-{i:02d}',(x,at-5,W-x,at+13),thickness=0)
    c.setStrokeColor(HexColor('#CFDCD9'));c.line(x,39,W-x,39)
    c.setFillColor(muted);c.setFont('Helvetica',8)
    c.drawString(x,25,'DYNCOLOR  /  FRESH CPU REPLICATION')
    c.drawRightString(W-x,25,'01')

cover()
page('01 / Findings','Fresh CPU replication','Dynamic graph colouring on an Intel Core i5-1235U. All results below come from newly executed C++ programs. The associated archive contains observations for each seed, phase, graph and implementation.')
heading('What optimization changed')
para('Values compare the original and optimized version on the same input and seed. Each cell shows the median paired update speedup, followed by the minimum and maximum across seeds when available. A value above 1 favours the optimized implementation.')
rows=[]
for g in graphs:
    d=pick(normal,graph=g)
    rows.append([names[g]]+[cmptext(pair(d,a,b)) for a,b in g1b])
table(['Graph','G1 speedup','BCHN beta 2','BCHN beta 25'],rows,[100,133,133,133],8.3)
gains=[]
for g in graphs:
    for a,b in g1b:
        matched=pair(pick(normal,graph=g),a,b)
        gains.append((median(matched),names[g],label(a,b),matched))
best=max(gains)
positive=sum(m>1 for m,_,_,_ in gains)
consistent=sum(min(q)>1 for _,_,_,q in gains)
para(f'{positive} of 15 graph/method pairs had a median speedup above 1. All matched seeds favoured the optimized method in {consistent} pairs. The largest median ratio was {best[0]:.2f}x for {best[2]} on {best[1]}, equivalent to {(1-1/best[0])*100:.1f}% less time per update.')
largest=pick(normal,graph=graphs[-1])
para(f'The largest input, Graph500 scale 21, contains {int(largest[0]["m"]):,} distinct undirected edges. Every dynamic normal-stream trial processed 200,000 updates after loading about 90% of its edges. Static greedy received the final graph.')
heading('What passed')
para('The baseline suite passed 152 of 152 checks over three seeds. The optimized suite passed 202 of 202. A separate Ubuntu build with AddressSanitizer and UndefinedBehaviorSanitizer passed 62 of 62 baseline checks at seed 1.')
heading('How to read a timing gain')
para('Speedup uses runtime from the uninstrumented binary. Per-clash timing and component profiling use separate instrumented runs. Recolourings can include refreshes and recursive repairs. A conflict is specifically an insertion whose endpoints share a colour when the edge arrives.')
para('The results measure these implementations on this machine. Published complexity bounds depend on the sampling structures and update model. Measured benefits depend on graph, initialization, hierarchy size, degree distribution and available memory.')
heading('Report guide')
para('Method and machine conditions follow. Each graph then has a page for ordinary updates and initialization. Later sections cover conflicts, timing components, hash-table variants, ten temporal workloads, hub-targeted updates and reproducibility.')

page('01 / Paired measurements','Update speedups by graph','Each bar shows a median paired speedup across three input seeds, using original runtime divided by optimized runtime. The vertical line marks 1x. The x-axis uses a common linear scale across graphs and methods.')
maximum=max(1.2,max(g[0] for g in gains)*1.12)
start_x=x+145
axis_width=width-207
scale=axis_width/maximum
for graph in graphs:
    heading(names[graph])
    data=pick(normal,graph=graph)
    for i,(a,b) in enumerate(g1b):
        value=median(pair(data,a,b))
        c.setFillColor(navy);c.setFont('Helvetica',9)
        c.drawString(x+9,y-9,label(a,b))
        c.setFillColor(HexColor(['#477E96','#B57A44','#167568'][i]))
        c.rect(start_x,y-10,scale*value,7,fill=1,stroke=0)
        c.setStrokeColor(grey);c.line(start_x+scale,y-13,start_x+scale,y+1)
        c.setFillColor(navy);c.drawString(start_x+scale*value+5,y-10,f'{value:.2f}x')
        y-=20
    y-=6
para('Individual seed values and the same-seed timing repeat are included later. A gain smaller than the observed variation deserves a cautious reading.')
page('02 / Method','Timing and process contention','Windows 11 build 26200, Intel Core i5-1235U, 12 logical processors, 15.72 GiB physical RAM. Windows used its Balanced power plan. GCC 16.2.0 from MSYS2 UCRT64 built the Windows binaries with C++17, -O2 and -march=native.')
heading('Serial timing protocol')
para('Each invocation launches one benchmark process. The wrapper sets and verifies affinity mask 4 (logical CPU 2). The benchmark also requests high process priority. Builds, dataset downloads and correctness suites finished before the principal timing queue. The driver shuffles normal-stream configurations deterministically within seed. The archive records the actual order.')
busy=[r['host_busy_pct'] for r in logs]
cpu_wall=[r['cpu_s']/r['wall_s'] for r in logs if r['wall_s']>=1]
para(f'Across logged processes, whole-host busy time ranged from {min(busy):.1f}% to {max(busy):.1f}% (median {median(busy):.1f}%). For processes lasting at least one second, median process CPU time / elapsed time was {median(cpu_wall):.3f}. That ratio covers parsing and checking as well as timed updates. Windows accounts CPU time in coarse ticks.')
if host:
    para(f'An additional ten-second sampler on logical CPU 11 recorded {len(host):,} samples after the run began. Available physical memory ranged from {min(vals(host,"available_MiB")):,.0f} to {max(vals(host,"available_MiB")):,.0f} MiB. Host samples include application and operating-system activity. They cannot identify brief interruptions inside a specific timed update.')
    para(f'Windows reports CPUs 2 and 3 on the same physical core. Its sibling, CPU 3, showed median activity of {v(host,"cpu3_busy_pct"):.1f}% across the samples, with a maximum of {max(vals(host,"cpu3_busy_pct")):.1f}%. This activity is one possible source of variation between repeated timings.')
pre=[r for r in logs if 'preflight_cpu2_pct' in r]
if pre:
    failed=sum(max(r['preflight_cpu2_pct'],r['preflight_cpu3_pct'])>=15 for r in pre)
    para(f'Before each of {len(pre):,} launches, the wrapper sampled the selected core and its sibling for 0.6 seconds. It retried up to eight samples to find both below 15% utilization. {failed:,} launches reached the retry limit while still above that threshold. The complete preflight and run-time activity observations are in runs.jsonl.',9,12)
heading('What the clocks include')
para('The normal suite times constructor setup, loading from empty, and steady-state updates separately. A random 10% starts absent. Each chunk of up to 10,000 updates performs deletions followed by insertions. Every normal dynamic trial has 100,000 of each. Stream generation, file parsing and the final checker sit outside the update timer. Static time includes CSR construction and greedy colouring of the final graph.')
para('Temporal runs time the actual insertion and deletion groups for each day, after sorting events and generating the expiry stream. Targeted runs time a graph build followed by a separate toggle phase. Peak memory is the whole process peak working set, including graph input, auxiliary storage and any check run before sampling.')
heading('Uncertainty and checks')
para('Medians summarize the mean time per operation for each seed. Ranges show the observed seed spread. Three different seeds also change the stream, so their spread combines workload variation with timing variation. A single observation has no measured seed spread. Speedups compare the two implementations on the same machine and stream.')
para('No other benchmark from this campaign ran alongside a measured process. The host remained a shared Windows desktop. Processor affinity controls where the benchmark runs. Other programs can still share the core, caches, memory bandwidth and power budget. Background traffic or paging may affect a timing result.')

page('02 / Implementations','What each comparison tests','All methods maintain vertex colours for an undirected changing graph. Delta denotes the fixed maximum-degree bound for the run. Both randomized implementations use at most Delta + 1 colours.')
heading('1. G1 from Ghaffari and Koo')
para('The paper assigns random levels once. If a newly inserted edge joins equal colours, the higher-priority endpoint recolours. It draws an eligible colour unused among its lower-or-equal-level neighbours. This can displace a higher neighbour, triggering another repair. Rare random refreshes are part of G1. The original implementation maintains a vector of higher-or-equal neighbours, a position map for deletions, and colour counts for lower-or-equal neighbours.')
heading('2. G1 fast')
para('The optimized map reuses the slot found during lookup, marks deleted entries for later reuse and occasionally rebuilds the table. Removing a final vector entry avoids moving and re-indexing a neighbour. The optimized refresh computes level-dependent integer thresholds in advance and tests two endpoint refreshes with one random draw. Fixed-seed outputs can differ because the random stream is consumed differently.')
heading('3. BCHN and the beta parameter')
para('BCHN moves vertices between degree-dependent levels. A legal colour is absent above or at the current level and occurs at most once below. When a lower neighbour uses a chosen unique colour, repair continues downward. In C++, contiguous neighbour slots group vertices by level and a position map locates a neighbour inside the array. A count table tracks colours among same-or-higher neighbours. The paper specifies beta greater than 20. Smaller values exercise a deeper hierarchy experimentally.')
heading('4. BCHN fast')
para('A common map/deletion optimization also applies to BCHN. When beta to the fourth power reaches the degree bound there is just one level. The fast path skips hierarchy updates and upper-colour-count maintenance, marks all neighbour colours on an actual conflict, and draws uniformly among the remaining colours. That shifts work from ordinary edge operations to a conflict-dependent neighbourhood scan. The constructor can still reserve hash storage.')
heading('5. First-fit, static greedy and sampling')
para('Dynamic first-fit repairs the larger-ID endpoint by scanning neighbours and choosing the lowest free colour. The alternate temporal policy repairs the smaller-ID endpoint. Static greedy rebuilds compressed sparse row adjacency and recolours all vertices in order. The randomized C++ samplers try 64 candidates before an exact palette scan. This fallback can cost O(Delta). The published timing theorems refer to the papers\' original structures.')
para('Implementation sources: include/g1.hpp, g1_fast.hpp, bchn.hpp, bchn_fast.hpp, fastmap.hpp and baselines.hpp. Paper identifiers: arXiv:2512.09218v3 and arXiv:1711.04355, Section 3.',9,12)

for g in graphs:
    d=pick(normal,graph=g)
    r=d[0]; srows=pick(d,algo='static')
    mean_degree=2*int(r['m'])/int(r['n'])
    page('03 / Random updates',names[g],f'{int(r["n"]):,} vertices, {int(r["m"]):,} distinct undirected edges, mean degree {mean_degree:.2f}, maximum degree {int(r["Delta"]):,}. All times in the first table are microseconds per operation. Steady-state columns exclude the build.')
    data=[];work=[]
    for a,b,init in order:
        rs=alg(d,a,b,init)
        tag=label(a,b)+(' / zero' if init=='zero' and a!='naive' else '')
        data.append([tag,str(seeds(rs)),fmt(rs,'load_us_per_edge'),fmt(rs,'ins_us'),fmt(rs,'del_us'),fmt(rs,'upd_us'),fmt(rs,'peak_mb',0)])
        work.append([tag,fmt(rs,'load_recolours_per_edge',4),fmt(rs,'recolours_per_upd',4),fmt(rs,'levels',0),fmt(rs,'colours_after_updates',0)])
    table(['Method','Seeds','Load','Insert','Delete','Update','Peak MiB'],data,[125,50,60,65,65,66,65],8.5,17)
    heading('Recolouring behaviour')
    table(['Method','Recolours/load edge','Recolours/update','Levels','Final colours'],work,[130,117,108,52,89],8.3,16)
    high=alg(d,'bchn',25);low=alg(d,'bchn',2);zero=alg(d,'g1',0,'zero');rand=alg(d,'g1',0);naive=alg(d,'naive',0,'zero')
    para(f'With beta 25 the hierarchy has {high[0]["levels"]} level. With beta 2 it has {low[0]["levels"]}. Median G1 recolourings per loaded edge changed from {fmt(rand,"load_recolours_per_edge",4)} with random colours to {fmt(zero,"load_recolours_per_edge",4)} with all vertices initially zero. Per-update counts displayed as 0.0000 can reflect rounding.',9.5,13)
    csr=v(srows,'static_csr_s'); greedy=v(srows,'static_greedy_s')
    ratio_static=median([(float(s['static_csr_s'])+float(s['static_greedy_s']))*1e6/float(next(rr['upd_us'] for rr in rand if rr['run_seed']==s['run_seed'])) for s in srows])
    para(f'Static greedy used {fmt(srows,"static_colours",0)} colours. Its median CSR build was {csr:.4f} s and greedy pass {greedy:.4f} s. Dividing a fresh rebuild by the observed G1 update cost gives a median break-even estimate of {ratio_static:,.0f} updates. A changing stream can move this threshold.',9.5,13)
    para(f'First-fit scans a neighbourhood only on a conflicting insertion. It used {fmt(naive,"colours_after_updates",0)} final colours and averaged {fmt(naive,"upd_us")} microseconds per update. The sampled algorithms draw from a palette of {int(r["Delta"])+1:,} colours.',9.5,13)
    pct=[median([100*(1-1/x) for x in pair(d,a,b)]) for a,b in g1b]
    para(f'Median paired reductions in update time were {pct[0]:.1f}% for G1, {pct[1]:.1f}% for BCHN beta 2, and {pct[2]:.1f}% for BCHN beta 25. Negative reductions indicate a measured slowdown.',9.5,13)

page('03 / CPU work counters','Rare repairs and hierarchy moves','The benchmarks count internal work during updates as well as elapsed time. Entries below are median rates per update for original G1 and original BCHN at beta 2 with random initialization.')
rows=[]
for g in graphs:
    d=pick(normal,graph=g);gr=alg(d,'g1',0); br=alg(d,'bchn',2)
    rows.append([names[g],fmt(gr,'a_per_upd',4),fmt(gr,'b_per_upd',4),fmt(br,'a_per_upd',4),fmt(br,'b_per_upd',4),fmt(br,'c_per_upd',3)])
table(['Graph','Evictions','Refreshes','Up moves','Down moves','Move work'],rows,[110,77,80,75,80,74],8.5,21)
para('G1 evicts a higher neighbour when a new colour creates an upward conflict. Refreshes are separately triggered recolourings. BCHN moves vertices when degree invariants fail, and move work counts visited neighbours in the level-move code. A printed zero at four decimals can conceal a rare event.')
heading('Starting with one colour')
rows=[]
for g in graphs:
    d=pick(normal,graph=g);r=alg(d,'g1',0);z=alg(d,'g1',0,'zero')
    br=alg(d,'bchn',2);bz=alg(d,'bchn',2,'zero')
    # Restrict the random reference to the same seeds as the zero-init trials.
    ids={s['run_seed'] for s in z};r=[s for s in r if s['run_seed'] in ids];br=[s for s in br if s['run_seed'] in ids]
    rows.append([names[g],fmt(r,'upd_us'),fmt(z,'upd_us'),fmt(br,'upd_us'),fmt(bz,'upd_us')])
table(['Graph','G1 random us','G1 zero us','BCHN 2 random us','BCHN 2 zero us'],rows,[109,88,79,123,97],8.1,20)
para('These times use matched seed sets and measure steady-state operation after loading. An all-zero start usually costs many more recolourings during the build. By the update phase, previous repairs have already introduced other colours. Rates during the build and later updates appear on each graph page.')
fb=sum(int(r['fallbacks']) for r in normal if r['fallbacks'])
para(f'Across {len(normal):,} normal and additional large-graph trials, cumulative sampler fallbacks sum to {fb:,}. Each fallback scans the palette after 64 unsuccessful random candidates. Repeated algorithms and seeds contribute separate observations.')
para('On roadNet-CA, a maximum degree of 12 gives a one-level BCHN implementation for all tested beta settings. On Graph500 scale 21, the maximum degree is 107,400 and the mean is much lower. Sampling from the resulting large palette leaves very few insertion conflicts on random streams. The direct timers below count those events.')

conflict_methods=[('naive',0),('g1',0),('g1fast',0),('bchn',2),('bchnfast',2),('bchn',25),('bchnfast',25)]

def repair_latency(rs,key):
    timed=[r for r in rs if int(r['clashes'])>0]
    return fmt(timed,key,1) if timed else '-'

page('04 / First-fit comparison','Conflict time across the five graphs','Dynamic first-fit is the normal-colouring baseline. Its repair scans the larger-ID endpoint\'s neighbours and chooses the smallest free colour.')
heading('Steady-state updates | first-fit versus original G1')
rows=[]
for g in graphs:
    d=pick(clash,graph=g,phase='updates')
    ff=pick(d,algo='naive')
    g1=pick(d,algo='g1')
    rows.append([names[g],str(len(ff)),fmt(ff,'clashes',0),fmt(g1,'clashes',0),fmt(ff,'total_ms'),fmt(g1,'total_ms')])
table(['Graph','Seeds','First-fit clashes','G1 clashes','First-fit fix ms','G1 fix ms'],rows,[106,45,95,68,91,91],8.2,22)
para('Each run had 100,000 insertions and 100,000 deletions after the initial load. The timer measures only the repair call triggered when an inserted edge joins two vertices of the same colour. Total fix time sums those calls within one run. It excludes edge bookkeeping and a G1 refresh outside the timed call.')
heading('How to read the graph pages')
para('Each graph has two tables, one for initial loading and one for steady-state updates. First-fit, G1, G1 fast and the original and optimized BCHN variants at beta 2 and 25 used the same edge sequence for each seed. They maintain their own colours, so their conflict counts and the vertices they repair differ.')
para('Clash count and total fix time use medians across runs. Mean, p50 and p99 are per-run latency summaries aggregated by median across runs with at least one timed repair. A dash marks a method with no observed repair in that phase. A displayed 0.000 ms can also result from the CSV rounding a positive time.')
para('The smaller graphs have three fresh seeds. The larger graphs have one fresh instrumented seed. Sparse samples give little information about tail latency. BCHN beta 4 and all-zero G1/BCHN starts were covered by ordinary update timing only. The hub test measures the whole update phase separately.')
para('Source: results/cpu_restart/clash.csv. The repeated small-graph and temporal clash pass is preserved in clash_repeat.csv. The main tables use the first pass throughout.',9,12)

for g in graphs:
    d=pick(clash,graph=g)
    expected_seeds={'1','2','3'} if g in graphs[:3] else {'1'}
    page('04 / First-fit comparison',names[g]+' conflict time',
         f'{len(expected_seeds)} fresh instrumented seed(s) per method. Fix latency is in nanoseconds per clash. Total fix time is in milliseconds per phase.')
    for phase,title in [('load','Initial graph load'),('updates','Steady-state updates')]:
        heading(title)
        rows=[]
        for a,b in conflict_methods:
            rs=pick(d,algo=a,beta=b,phase=phase)
            assert len(rs)==len(expected_seeds) and {r['seed'] for r in rs}==expected_seeds,(g,a,b,phase)
            rows.append([label(a,b),fmt(rs,'clashes',0),repair_latency(rs,'avg_ns'),repair_latency(rs,'median_ns'),
                         repair_latency(rs,'p99_ns'),fmt(rs,'total_ms')])
        table(['Method','Clashes','Mean ns','p50 ns','p99 ns','Total fix ms'],rows,[123,67,72,70,70,94],8.4,19)
    ff=pick(d,phase='updates',algo='naive')
    ffg=pick(d,phase='updates',algo='g1')
    bf=pick(d,phase='updates',algo='bchnfast',beta=25)
    para(f'In the update phase, first-fit recorded {fmt(ff,"clashes",0)} clashes and {fmt(ff,"total_ms")} ms of repair time. G1 recorded {fmt(ffg,"clashes",0)} clashes and {fmt(ffg,"total_ms")} ms. BCHN fast at beta 25 recorded {fmt(bf,"clashes",0)} clashes and {fmt(bf,"total_ms")} ms. These repair totals are one component of the overall update time shown in the random-update section.',9.5,13)
    if g in graphs[:3]:
        repeat=pick(read('clash_repeat'),graph=g,phase='updates',algo='naive')
        para(f'On the independent repeat, first-fit recorded {fmt(repeat,"clashes",0)} median update clashes and {fmt(repeat,"total_ms")} ms cumulative repair time. The first-pass figures above remain the basis of the method comparison.',9.2,13)
    else:
        para('This graph has one instrumented seed. Most sampled-method update rows contain very few conflicts, so the measured latency percentiles are descriptive of this run.',9.2,13)

for g in graphs[:3]:
    page('04 / Operation profiling',names[g]+' operation costs','Separate profiler builds measure bookkeeping and colour repair components. The graph-specific conflict tables above use a dedicated repair timer.')
    methods=conflict_methods
    heading('Where individual operations spent work')
    rows=[]
    for a,b in methods[1:]:
        rs=pick(prof,graph=g,algo=a,beta=b)
        rows.append([label(a,b),fmt(rs,'hash_per_ins',2),fmt(rs,'hash_per_del',2),fmt(rs,'ins_refresh_ns',1),fmt(rs,'ins_mu_ns',1),fmt(rs,'ins_levels_ns',1)])
    table(['Method','Hash/insert','Hash/delete','Refresh ns','Counts ns','Levels ns'],rows,[110,76,80,80,76,74],8.3,17)
    para('Hash columns count table operations per insertion or deletion. The last three columns show mean nanoseconds per insertion inside the G1 refresh block, BCHN upper-colour count block and BCHN hierarchy block. Timers add overhead. Inclusive component times may overlap.',9.5,13)
    heading('Table layout controls')
    rows=[]
    for a,b in methods[1:]:
        rs=alg(pick(normal,graph=g),a,b)
        load=pick(ablation,graph=g,algo=a,beta=b,build='load35')
        shift=pick(ablation,graph=g,algo=a,beta=b,build='shift')
        rows.append([label(a,b),fmt(rs,'upd_us'),fmt(load,'upd_us'),fmt(shift,'upd_us') if shift else '-'])
    table(['Method','Default, us/update','35% initial load','Shift deletion'],rows,[130,125,124,117],8.4,16)
    para('The 35% build increases initial hash capacity for both maps. The shift build changes the optimized map back to backward-shift deletion while retaining slot reuse in the calling code. Capacity and deletion policy affect cache footprint. The ablations measure those specific code paths.',9.5,13)

for graph,rs in sortedby(temporal,lambda r:r['graph']):
    page('05 / Timestamped streams',graph,f'{int(rs[0]["events"]):,} timestamped events spanning {rs[0]["days"]} days. Undirected edges appear on their first active event. Reuse extends their last-use time. Edges expire at the start of a day once their age exceeds the selected window.')
    for window in ('30','365'):
        d=pick(rs,window_days=window)
        row=d[0]
        heading(window+'-day activity window')
        para(f'{int(row["n_ins"]):,} inserts and {int(row["n_del"]):,} deletes, with at most {int(row["max_edges"]):,} active edges and maximum degree {int(row["Delta"]):,}.',9.5,13)
        rows=[]
        for (a,b),r in sortedby(d,lambda s:(s['algo'],s['beta'])):
            u=pick(clash,graph=graph+'-'+window+'d',algo=a,beta=b)
            rows.append([label(a,b),fmt(r,'ins_us'),fmt(r,'del_us'),fmt(r,'total_s'),fmt(r,'colours',0),fmt(r,'recolours_per_ins',5),fmt(u,'clashes',0) if u else '-'])
        table(['Method','Insert us','Delete us','Total s','Colours','Recol/ins','Clashes'],rows,[110,64,67,55,61,75,64],8.1,17)
        n=pick(d,algo='naive'); gr=pick(d,algo='g1'); b2=pick(d,algo='bchn',beta='2')
        para(f'First-fit scanned {fmt(n,"naive_scan_per_ins")} neighbours per insertion on average. Its largest scan was {fmt(n,"naive_max_scan",0)} neighbours. The ratio of median total times (G1 / first-fit) was {v(gr,"total_s")/v(n,"total_s"):.2f}. BCHN at beta 2 used {b2[0]["levels"]} hierarchy levels.',9.5,13)
        if small_id:=pick(d,algo='naive_smallid'):
            para(f'The smaller-ID endpoint variant scanned {fmt(small_id,"naive_scan_per_ins")} neighbours per insertion on average and reached {fmt(small_id,"naive_max_scan",0)} in its largest scan. It has no separate clash-timer series.',9.5,13)
    heading('Repair cost when a clash occurred')
    rows=[]
    for a,b in [('naive',0),('g1',0),('bchn',2),('bchn',25)]:
        line=[label(a,b)]
        for w in ('30','365'):
            u=pick(clash,graph=graph+'-'+w+'d',algo=a,beta=b)
            line.extend([repair_latency(u,'median_ns'),repair_latency(u,'p99_ns'),fmt(u,'total_ms')])
        rows.append(line)
    table(['Method','30d p50 ns','30d p99 ns','30d total ms','365d p50 ns','365d p99 ns','365d total ms'],rows,[91,65,65,68,68,68,71],8,16)
    para('Percentiles summarize runs with timed repairs. Total ms is the median summed repair time per replay. The companion CSVs preserve each seed and the independent repeat pass.',9,12)

page('06 / Targeted streams','When first-fit must repair a hub','The generator first simulates deterministic first-fit and precomputes a sequence of insert-delete pairs. Each chosen insertion attempts to match the colour at a high-degree hub. G1 and BCHN replay that sequence independently of their random colouring.')
for (g,tog),d in sortedby(targeted,lambda r:(r['graph'],int(r['toggles']))):
    heading(f'{names.get(g,g)}  /  {tog:,} toggles, {2*tog:,} updates')
    rows=[]
    for (a,b),r in sortedby(d,lambda s:(s['algo'],s['beta'])):
        rows.append([label(a,b),fmt(r,'build_s'),fmt(r,'upd_s'),fmt(r,'total_s'),fmt(r,'us_per_update',4),fmt(r,'upd_recolours',0)])
    table(['Method','Build s','Update s','Total s','us/update','Repairs*'],rows,[118,65,72,70,77,94],8.4,17)
    n=pick(d,algo='naive'); gr=pick(d,algo='g1')
    para(f'The median first-fit / G1 time ratio was {v(n,"us_per_update")/v(gr,"us_per_update"):.2f}x for updates and {v(n,"total_s")/v(gr,"total_s"):.2f}x including the build. The median successful targeting count was {fmt(n,"targeted",0)}.',9.4,13)
para('*The benchmark records first-fit recolours, G1 recolour steps including refreshes, and BCHN top-level recolour calls during the update phase. The naive_scan_total field in the raw file accumulates scans since construction, including the build. Input generation is outside the build and update timers.',9,13)

repeat=read('fixed_seed_repeat')
if repeat:
    page('07 / Repeatability','Same-seed timing repeat','A second uninstrumented pass replays seed 1 on all five graphs. Graph, initialization, stream, compiler, binary, affinity and correctness checks match the first pass. Later execution and changed method order expose timing sensitivity.')
    rows=[];changes=[]
    for g in graphs:
        one=pick(normal,graph=g,run_seed=1);two=pick(repeat,graph=g)
        for a,b in g1b:
            q1=pair(one,a,b);q2=pair(two,a,b)
            first=v(alg(one,a+'fast',b),'upd_us'); second=v(alg(two,a+'fast',b),'upd_us')
            changes.append((abs(second/first-1),names[g],label(a,b)))
            rows.append([names[g],label(a,b),ratio(q1),ratio(q2),f'{first:.3f}',f'{second:.3f}'])
    table(['Graph','Method','First ratio','Repeat ratio','Fast first us','Fast repeat us'],rows,[101,89,70,82,75,79],8.3,19)
    para('First ratio and repeat ratio compare original/optimized runtime within their own pass. The last two columns show both observations for the optimized version in microseconds per update. First pass refers to the seed-1 observation rather than the three-seed median.')
    worst,g,lab=max(changes)
    para(f'Among these 15 comparisons the largest absolute relative change in optimized time was {100*worst:.1f}% for {lab} on {g}. One repeat quantifies observed dispersion on this host. Clock resolution, OS scheduling, memory pressure, caches and thermals can all contribute. The run log does not isolate a single cause.')

noise=read('interference_repeat')
if noise:
    page('07 / Process contention','Pairs retested after sibling activity','As a sensitivity check, the runner selected the three normal-stream method/graph/seed pairs with the largest CPU 3 busy percentage during either primary process. It replayed both sides of each comparison and retained the original results.')
    tab=[]
    for (g,b,seed),runs in sortedby(noise,lambda r:(r['graph'],r['beta'],r['run_seed'])):
        for a,be in g1b:
            if str(be)!=b or not pick(runs,algo=a): continue
            first=pick(normal,graph=g,run_seed=seed)
            original=pair(first,a,be)[0];rep=pair(runs,a,be)[0]
            tab.append([names[g],label(a,be),seed,f'{original:.2f}x',f'{rep:.2f}x'])
    table(['Graph','Method','Seed','Primary speedup','Retest speedup'],tab,[106,102,56,122,110],9)
    para('The primary tables include the original, predeclared runs. These additional observations quantify sensitivity to timing conditions. Whole-process measurements cannot identify whether sibling activity occurred inside a particular update interval.')
    heading('Per-process observations')
    lev=[r['cpu3_busy_pct'] for r in logs]
    para(f'Across {len(logs):,} completed CPU benchmark processes, sibling utilization had median {median(lev):.1f}% and maximum {max(lev):.1f}%. The host can still share cache and memory even during low-activity intervals. runs.jsonl records the individual values and run order.')

page('08 / Validation','Coverage and input provenance','The CPU-only raw-results archive accompanies this report. It contains the tables, driver, build recipe, source and input hashes, run-order audit, correctness logs, profiler output, conflict samples summarized by run, and the report generator.')
tab=[]
for filename in ['normal','extra_large','large_clash','temporal','targeted','ablation','instrumented','temporal_instrumented','instrumented_repeat','temporal_instrumented_repeat','fixed_seed_repeat','interference_repeat','gpu_cpu']:
    data=read(filename)
    if data: tab.append([filename,str(len(data)),', '.join(f'{k} ({v})' for k,v in sorted(Counter(r['check'] for r in data).items()))])
table(['Raw CSV','Trials','Final statuses'],tab,[190,71,235],8.4,17)
para('Dynamic G1 and BCHN use the independent structure checker, with properness, the colour range, neighbour lists and per-colour counts. BCHN also checks hierarchy invariants. First-fit uses a final colouring check even where the driver labels it full_ok. Static greedy checks the final colouring. Small correctness suites also check after individual updates, exercise churn and inject corruption.',9.5,13)
heading('Input identity and historical comparability')
para('The three smaller static inputs and all five temporal streams came from the existing data folder. The two large inputs had previously been retrieved from the public MIT GraphChallenge S3 bucket. cit-Patents used snap/cit-Patents/cit-Patents_adj.tsv. Graph500 used synthetic/graph500-scale21-ef16/graph500-scale21-ef16_adj.tsv.gz and was decompressed before timing.',9.5,13)
old=list(csv.DictReader(Path('results/bench.csv').open()))
for g in graphs:
    a=pick(old,graph=g)[0];b=pick(normal,graph=g)[0]
    assert all(a[k]==b[k] for k in ['n','m','Delta']),g
para('All five normalized vertex counts, edge counts and maximum degrees match the archived main benchmark. Exact SHA-256 identifiers for the files used now are in manifest.csv. The historical five-graph results include cloud CPU times. Numerical speedups in this report use fresh paired measurements.',9.5,13)
extra=read('gpu_cpu')
if extra:
    heading('Sequential comparator from the CUDA harness')
    rows=[]
    for g in graphs[:3]:
        rows.append([names[g]]+[fmt(pick(extra,graph=g,algo=a),'upd_us',4) for a in ('naive','g1')])
    table(['Graph','First-fit us/update','G1 us/update'],rows,[170,163,163],8.4,17)
    para('The comparator ran the CPU branch on this machine. The historical Tesla T4 results used their own contemporaneous CPU. A fresh GPU-to-CPU speedup would require a matching GPU run.',9.5,13)
heading('Timing precision')
para('CSV times retain the precision emitted by each executable. Speedups and percentages use the saved values. Trial-level data remain available for reaggregation, including slower observations. The largest two graphs could use several GiB of memory. Whole-process timings and host snapshots document conditions during those trials.',9.5,13)
c.save()
