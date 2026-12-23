"""Compare three Tibao profiles with Aalto 136M. Python 3 + cc, standard library only."""
import argparse, ctypes as ct, json, os, subprocess, sys, tempfile, zipfile
from pathlib import Path
cols='raw usable modifiers unmapped malformed_or_nonpositive sentences original sensitive conservative'.split()
def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('zipfile', help='local Keystrokes.zip from https://userinterfaces.aalto.fi/136Mkeystrokes/')
    parser.add_argument('--limit',type=int,default=0,help='first N participant files in archive order, 0 = all')
    parser.add_argument('--audit',action='store_true',help='analyze trigger keys and sustained holds, write CSV to stdout')
    parser.add_argument('--ignore',default='51', help='comma-separated Mac virtual key codes, default 51 (Backspace). Empty string disables the whitelist.')
    args=parser.parse_args()
    try:
        ignored=sorted({int(x) for x in args.ignore.split(',') if x.strip()})
        if any(x<0 or x>255 for x in ignored):raise ValueError
    except ValueError:
        parser.error("expected Mac key codes from 0 to 255")
    with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(args.zipfile) as z:
        lib=Path(tmp)/'replay.so'
        subprocess.run(['cc',*(['-DAUDIT'] if args.audit else []),'-O3','-std=c11','-fPIC','-dynamiclib' if sys.platform=='darwin' else '-shared',str(Path(__file__).with_suffix('.c')),'-o',str(lib)],check=True)
        dll=ct.CDLL(str(lib))
        dll.set_ignored.argtypes=[ct.c_uint]
        dll.set_ignored.restype=None
        for code in ignored: dll.set_ignored(code)
        fn=dll.replay
        fn.argtypes=[ct.c_char_p,ct.c_size_t,ct.POINTER(ct.c_uint64)];fn.restype=ct.c_int
        group={}
        for line in z.read("Keystrokes/files/metadata_participants.txt").splitlines()[1:]:
            cols_meta=line.split(b'\t')
            if len(cols_meta)<12 or cols_meta[5]!=b'qwerty' or cols_meta[9] not in (b'laptop',b'full'):continue
            try: wpm=float(cols_meta[11])
            except ValueError: wpm=0
            group[cols_meta[0].decode()]=(cols_meta[9].decode(),wpm>=80)
        totals={s:[0]*14 for s in ['all','laptop','full','80wpm_and_above']}
        users=0
        for entry in z.infolist():
            if not entry.filename.lower().endswith('_keystrokes.txt'):continue
            tag=group.get(Path(entry.filename).name.split('_')[0])
            if not tag:continue
            if entry.file_size>100_000_000:raise ValueError('unexpected input size')
            raw=z.read(entry)
            row=(ct.c_uint64*len(cols))()
            if fn(raw,len(raw),row):raise ValueError('could not parse participant')
            users+=1
            for key in ['all',tag[0]]+(['80wpm_and_above'] if tag[1] else []):
                t=totals[key]
                for j,v in enumerate(row): t[j]+=v
                for j in range(3):t[j+9]+=int(row[6+j]>0)
                t[12]+=1
                t[13]+=int(row[5]>0)
            if users%10000==0: print(users, 'participants processed',file=sys.stderr,flush=True)
            if args.limit and users>=args.limit: break
        if args.audit:
            dll.dump.restype=None
            dll.dump()
            return
        final={}
        for key,t in totals.items():
            if not t[5]:continue
            assert sum(t[1:5])==t[0]
            out=dict(whitelist=ignored,files=t[12],files_used=t[13],**dict(zip(cols[:6],t[:6])))
            for i,m in enumerate(cols[6:]):
                out[m]=dict(sentences_triggered=t[i+6],participants_triggered=t[i+9],
                    per_10000_sentences=round(1e4*t[i+6]/t[5],3),pct_participants=round(100*t[i+9]/t[13],4))
            final[key]=out
        assert users and 'all' in final
        print(json.dumps(final,indent=2))
if __name__=='__main__':main()
