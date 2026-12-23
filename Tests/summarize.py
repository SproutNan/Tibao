"""Use with replay.py --audit. Reads aggregate key counts and unnamed 2-4 key windows."""
from collections import Counter
from pathlib import Path
import csv,sys,statistics
keys="A S D F H G Z X C V ISO B Q W E R Y T 1 2 3 4 6 5 = 9 7 - 8 0 ] O U [ I P Enter L J Quote K Semicolon Backslash Comma Slash N M Period Tab Space Backtick Backspace Unused Esc Home PageUp Delete End PageDown Left Right Down Up Other".split()
assert len(keys)==64
def decode(x,n):
    return [keys[(x>>(6*i))&63] for i in reversed(range(n))]
def fmt(xs):return ' '.join(xs)
def kind(xs):
    if 'Backspace' in xs or 'Delete' in xs:return 'deletion'
    if 'Space' in xs:return 'space'
    if all(len(x)==1 and x.isalpha() for x in xs):return 'letters'
    return 'other'
def read(path):
    with open(path) as f:
        print(f.readline().strip());print(f.readline().strip());f.readline()
        base=Counter()
        for i in range(64):
            k,c=map(int,f.readline().split(','));base[keys[k]]=c
        rows=f.read().splitlines(); cut=next((i for i,r in enumerate(rows) if r.startswith('active_keys,')),len(rows))
        hits=[{k:int(v) for k,v in r.items()} for r in csv.DictReader(rows[:cut])]
        held=[{k:int(v) for k,v in r.items()} for r in csv.DictReader(rows[cut:])]
    return base,hits,held
def report(path,folder=None):
    base,hits,held=read(path);total=sum(base.values())
    ranks={k:i+1 for i,(k,v) in enumerate(base.most_common())}
    print('base',total,base.most_common(20))
    if folder: folder.mkdir(exist_ok=True)
    def names(row):return [keys[k] for k in range(52) if row['active_keys']&(1<<k)]
    holds=Counter(' + '.join(names(h)) for h in held)
    print('holds',len(held),'subsequent distinct',sum(bool(h['new_keys_before_release']) for h in held),'same key',sum(bool(h['same_keys_before_release']) for h in held))
    print('hold groups',Counter(h['reason'] for h in held),holds.most_common(15))
    print('held keys',Counter(k for h in held for k in names(h)).most_common(15))
    if folder and held:
        with (folder/'held_keys.csv').open('w',encoding='utf-8-sig',newline='') as f:
            w=csv.writer(f);w.writerow(['首次满足久压条件时的在按键集合（无顺序）','句数','松开原键前有其他普通按下的句数'])
            for k,n in holds.most_common():
                end=sum(bool(h['new_keys_before_release']) for h in held if ' + '.join(names(h))==k)
                w.writerow([("'" + k if k.startswith(('=','-','+','@')) else k),n,end])
    results=[]
    for m,name in [(2,'conservative'),(0,'original'),(1,'sensitive')]:
        hs=[r for r in hits if r['mode']==m]
        count=Counter(keys[r['key']] for r in hs)
        groups=Counter()
        for r in hs:
            xs=decode(r['sequence'],r['nkeys']);r['names']=fmt(xs)
            assert xs[-1]==keys[r['key']]
            groups[kind(xs)]+=1
            if folder and m==2: results.append([r['names'],r['span_ms'],xs[-1],ranks[xs[-1]],r['occurrences'],r['following_1s'],r['backspace_1s'],r['tied']])
        print(name,len(hs),groups,'trigger=',count.most_common(15))
        print('top10,top20 key hits',*[sum(v for k,v in count.items() if ranks[k]<=n) for n in [10,20]],'base mass',*[round(sum(v for k,v in base.most_common(n))/total,4) for n in [10,20]])
        print('occurrences >=100 / >=1000 / >=10000',*[sum(r['occurrences']>=n for r in hs) for n in [100,1000,10000]],'median',statistics.median([r['occurrences'] for r in hs]) if hs else 0)
        print('next 1s typing / deleting / ties / span zero',*[sum(bool(r[k]) for r in hs) for k in ['following_1s','backspace_1s','tied']],sum(r['span_ms']==0 for r in hs))
        print('most frequent sequences',Counter((r['names'],r['occurrences']) for r in hs).most_common(10))
        if m==2:
            for h in hs:print(h['names'],h['span_ms'],'ms',h['occurrences'],'occ',h['following_1s'],'following',h['backspace_1s'],'corrections',h['tied'],'tied')
        if folder:
            with (folder/(name+'_keys.csv')).open('w',encoding='utf-8-sig',newline='') as f:
                w=csv.writer(f);w.writerow(['频次排名','触发键','普通按下次数','占全部普通按下 (%)','首次触发句数','每百万次该键按下对应的首次触发数'])
                for k,v in base.most_common():
                    if v:w.writerow([ranks[k],'Equals' if k=='=' else 'Minus' if k=='-' else k,v,round(100*v/total,5),count[k],round(1e6*count[k]/v,4)])
    if folder:
        with (folder/'conservative_windows.csv').open('w',encoding='utf-8-sig',newline='') as f:
            w=csv.writer(f);w.writerow(['最近四次普通按下（记录顺序）','时间跨度 (ms)','触发键','触发键频次排名','相同顺序共出现次数','同句随后1秒内普通按下次数','含退格或删除 (1 为是)','存在同毫秒时间戳 (1 为是)'])
            for row in results:
                w.writerow([("'" + v if isinstance(v,str) and v.startswith(('=','-','+','@')) else v) for v in row])
if __name__=='__main__':report(sys.argv[1],Path(sys.argv[2]) if len(sys.argv)>2 else None)
