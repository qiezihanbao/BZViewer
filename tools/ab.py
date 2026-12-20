import bench, os, csv, statistics as st
from pathlib import Path
root=bench.ROOT
cases=[None]+list(bench.sample_files())+[root/'build/verification/rst2.jpg']
versions={'v1':root/'build/previous/BZViewer.exe','v2':root/'build/v2-prehybrid/dist/BZViewer.exe'}
with (root/'build/ab.csv').open('w',newline='') as f:
    out=csv.writer(f);out.writerow('version,mode,run,case,show_ms,submit_ms,flush_ms,private_ws,ws,commit,peak_ws,w,h,tw,th,frames,dpi,host_ms'.split(','))
    for mode in ['warp','default']:
        os.environ['FLUXENT_FORCE_WARP']='1' if mode=='warp' else '0'
        for case in cases:
            if mode=='default' and case and 'rst' in case.name:continue
            group={v:[] for v in versions}
            for i in range(4):
                for v in list(versions)[::1 if i%2==0 else -1]:
                    bench.exe=versions[v];r=bench.run(case);out.writerow([v,mode,i,*r]);f.flush()
                    if i:group[v].append(r)
            for v,rows in group.items():print(mode,case.name if case else "empty",v,[round(st.median(x),2) for x in list(zip(*rows))[1:8]],rows[0][10:12],flush=True)
