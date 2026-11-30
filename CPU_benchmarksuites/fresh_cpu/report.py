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

root=Path('results/fresh_cpu')
dest=Path('output/pdf/fresh-cpu-replication.pdf')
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
    c.setFillColor(green);c.rect(0,H-8,W,8,fill=1,stroke=0)
    c.setFont('Helvetica-Bold',9);c.drawString(x,H-38,section.upper())
    c.setFillColor(navy);c.setFont('Helvetica-Bold',23);c.drawString(x,H-72,title)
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

page('02 / Method','Timing and process contention','Windows 11 build 26200, Intel Core i5-1235U, 12 logical processors, 15.72 GiB physical RAM. Windows used its Balanced power plan. GCC 16.2.0 from MSYS2 UCRT64 built the Windows binaries with C++17, -O2 and -march=native.')
heading('Serial timing protocol')
para('Each invocation launches one benchmark process. The wrapper sets and verifies affinity mask 4 (logical CPU 2). The benchmark also requests high process priority. Builds, dataset downloads and correctness suites finished before the principal timing queue. The driver shuffles normal-stream configurations deterministically within seed. The archive records the actual order.')
busy=[r['host_busy_pct'] for r in logs]
cpu_wall=[r['cpu_s']/r['wall_s'] for r in logs if r['wall_s']>=1]
para(f'Across logged processes, whole-host busy time ranged from {min(busy):.1f}% to {max(busy):.1f}% (median {median(busy):.1f}%). For processes lasting at least one second, median process CPU time / elapsed time was {median(cpu_wall):.3f}. That ratio covers parsing and checking as well as timed updates. Windows accounts CPU time in coarse ticks.')
if host:
    para(f'An additional ten-second sampler on logical CPU 11 recorded {len(host):,} samples after the run began. Available physical memory ranged from {min(vals(host,"available_MiB")):,.0f} to {max(vals(host,"available_MiB")):,.0f} MiB. Host samples include application and operating-system activity. They cannot identify brief interruptions inside a specific timed update.')
    para(f'Windows reports CPUs 2 and 3 on the same physical core. Its sibling, CPU 3, showed median activity of {v(host,"cpu3_busy_pct"):.1f}% across the samples, with a maximum of {max(vals(host,"cpu3_busy_pct")):.1f}%. This activity is one possible source of variation between repeated timings.')
heading('What the clocks include')
para('The normal suite times constructor setup, loading from empty, and steady-state updates separately. A random 10% starts absent. Each chunk of up to 10,000 updates performs deletions followed by insertions. Every normal trial has 100,000 of each. Stream generation, file parsing and the final checker sit outside the update timer. Static time includes CSR construction and greedy colouring of the final graph.')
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

for g in graphs[:3]:
    page('04 / Conflict timing and profiling',names[g]+' operation costs','Separate instrumented trials count monochromatic insertions and time the repair they trigger. Tables use medians across seeds. The count and time in a row can therefore come from different seeds.')
    d=pick(clash,graph=g)
    if not d: continue
    methods=[(a,b) for a,b,init in order if init!='zero' and b!=4]
    methods.insert(0,('naive',0))
    rows=[]
    for a,b in methods:
        load=pick(d,algo=a,beta=b,phase='load')
        up=pick(d,algo=a,beta=b,phase='updates')
        rows.append([label(a,b),fmt(load,'clashes',0),fmt(up,'clashes',0),fmt(up,'median_ns',1),fmt(up,'p99_ns',1),fmt(up,'total_ms',3)])
    table(['Method','Load clashes','Update clashes','Fix p50, ns','Fix p99, ns','Fix total, ms'],rows,[105,77,85,75,77,77],8.1,18)
    para('Clashes count top-level insertion conflicts. Work within one timed repair can include a recolouring chain. A refresh outside that interval contributes to the normal update time. When the sample has only a handful of conflicts, the p99 estimates have little tail resolution.',9.5,13)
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
    repeat=pick(read('clash_repeat'),graph=g,phase='updates',algo='naive')
    if repeat: para(f'The second first-fit clash pass recorded a median p99 of {fmt(repeat,"p99_ns",1)} ns, compared with {fmt(pick(d,phase="updates",algo="naive"),"p99_ns",1)} ns in the first pass. Both passes are retained in the archive.',9.5,13)

if pick(clash,graph=graphs[-1]):
    page('04 / Large-graph conflicts','Conflicts at scale','One fresh instrumented seed for each method and graph. Counts distinguish a monochromatic insertion from all work in the repair chain. The ordinary update experiment has three seeds for each original/optimized pair.')
    for g in graphs[-2:]:
        heading(names[g])
        d=pick(clash,graph=g)
        rows=[]
        for a,b in [('naive',0),('g1',0),('g1fast',0),('bchn',2),('bchnfast',2),('bchn',25),('bchnfast',25)]:
            lo=pick(d,algo=a,beta=b,phase='load');up=pick(d,algo=a,beta=b,phase='updates')
            n=int(v(up,'clashes'))
            rows.append([label(a,b),fmt(lo,'clashes',0),fmt(up,'clashes',0),fmt(up,'median_ns',1) if n else '-',fmt(up,'p99_ns',1) if n else '-',fmt(up,'total_ms')])
        table(['Method','Load clashes','Update clashes','Fix p50 ns','Fix p99 ns','Fix total ms'],rows,[105,77,85,75,77,77],8.1,19)
        para(f'After bulk loading, the trial had 100,000 insertion opportunities. G1 recorded {fmt(pick(d,phase="updates",algo="g1"),"clashes",0)} insertion clashes. First-fit recorded {fmt(pick(d,phase="updates",algo="naive"),"clashes",0)}. Each method used its own maintained colours on the same update sequence.',9.5,13)
    para('An empty conflict sample has no observed repair latency. With one or two observed conflicts, per-seed p99 conveys little beyond those individual timed calls. Results for the large inputs extend the earlier three-graph conflict study.')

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
            line.extend([fmt(u,'median_ns',1),fmt(u,'p99_ns',1)])
        rows.append(line)
    table(['Method','30 d p50, ns','30 d p99, ns','365 d p50, ns','365 d p99, ns'],rows,[116,88,90,101,101],8.3,16)
    para('Latency percentiles come from separate timer-enabled trials. Counts and percentiles are medians of three per-seed summaries. The companion CSV files preserve each seed and the independent repeat pass.',9,12)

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

page('08 / Validation','Coverage and input provenance','The raw-results archive accompanies this report. It contains the tables, driver, build recipe, source and input hashes, run-order audit, correctness logs, profiler output, conflict samples summarized by run, and the report generator.')
tab=[]
for filename in ['normal','extra_large','large_clash','temporal','targeted','ablation','instrumented','temporal_instrumented','instrumented_repeat','temporal_instrumented_repeat','fixed_seed_repeat','gpu_cpu']:
    data=read(filename)
    if data: tab.append([filename,str(len(data)),', '.join(f'{k} ({v})' for k,v in sorted(Counter(r['check'] for r in data).items()))])
table(['Raw CSV','Trials','Final statuses'],tab,[190,71,235],8.4,17)
para('Dynamic G1 and BCHN use the independent structure checker, with properness, the colour range, neighbour lists and per-colour counts. BCHN also checks hierarchy invariants. First-fit uses a final colouring check even where the driver labels it full_ok. Static greedy checks the final colouring. Small correctness suites also check after individual updates, exercise churn and inject corruption.',9.5,13)
heading('Input identity and historical comparability')
para('The three smaller static inputs and all five temporal streams came from the existing data folder. The two missing large files were retrieved from the public MIT GraphChallenge S3 bucket. cit-Patents used snap/cit-Patents/cit-Patents_adj.tsv. Graph500 used synthetic/graph500-scale21-ef16/graph500-scale21-ef16_adj.tsv.gz and was decompressed before timing.',9.5,13)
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
