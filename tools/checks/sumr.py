import re,sys,collections
import os
L=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','..','run','routes',sys.argv[1],'last-game.log')
rows=[];gp=[]
for line in open(L,encoding='utf-8',errors='replace'):
    m=re.search(r'vr-onboss\] game frame (\d+): control mode 018d(\w+), bone (\d+), his root in its frame (\S+) (\S+) (\S+)',line)
    if m: rows.append((int(m.group(1)),m.group(2),int(m.group(3)),float(m.group(4)),float(m.group(5)),float(m.group(6))))
    m=re.search(r'vr-gp\] game frame (\d+): mode (\w+); point (\w+) (\w+) st (\S+) (\S+)',line)
    if m: gp.append((int(m.group(1)),m.group(2),m.group(4)))
if not rows: print(sys.argv[1],'no rows'); sys.exit()
modes=collections.Counter(r[1] for r in rows)
f=rows[0]; l=rows[-1]
dist=lambda a,b: sum((x-y)**2 for x,y in zip(a[3:],b[3:]))**.5
path=sum(dist(a,b) for a,b in zip(rows,rows[1:]) if a[1]=='9eb0' and b[1]=='9eb0')
polys=[g[2] for g in gp if g[1]=='9eb0']
ch=sum(1 for a,b in zip(polys,polys[1:]) if a!=b)
print(sys.argv[1], 'frames %d..%d'%(f[0],l[0]), 'last mode',l[1], 'net %.2f'%dist(f,l), 'far %.2f'%max(dist(f,r) for r in rows), 'path at rest %.2f'%path, 'polygon changes at rest',ch, dict(modes.most_common(5)))
