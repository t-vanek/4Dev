"""Read the first visit to the character panel. Only numeric client counters are used."""
import csv, sys
from pathlib import Path
from grafika import describe

def summary(prefix):
    times=[]
    warm=[]
    peak=None
    last=None
    t=0
    failed=skipped=0
    first=None
    repeats=[]
    entry=None
    max_create=max_release=0
    nwait=0
    with Path(prefix+'-frames.csv').open(encoding='ascii') as f:
        for row in csv.DictReader(line for line in f if line.endswith('\n')):
            if row['world']!='1':
                if entry is not None:break
                continue
            r={k:int(v) for k,v in row.items()}
            failed+=r['texture_failures']
            skipped+=r['skipped']
            previous=last
            last=r
            if entry is None:
                entry=r['frame_us']
                continue
            dt=r['frame_us']
            times.append(dt)
            t+=dt
            nwait+=r['fence_us']>16666
            if r.get('panel_prepare_us'):warm.append(r['panel_prepare_us'])
            if peak is None or dt>peak['frame_us']:peak=r
            create=r['tex_create_us']+r['buffer_create_us']
            max_create=max(max_create,create)
            max_release=max(max_release,r['release_us'])
            # A character preview adds a 3D view and skinned geometry to the UI.
            # Cross-check the original transfer footprint when it is available.
            delta=r['draws']-previous['draws']
            if 185<=delta<=225 and r['skinned_draws']>previous['skinned_draws'] and r['views']>previous['views']:
                if first is None:
                    first=(t,delta,r)
                else:
                    repeats.append(dt)
    print(Path(prefix).name)
    if not times:
        print("Chybí měření ve světě.")
        return
    print(describe("První pobyt ve světě bez vstupního snímku",times))
    print(f"Vstup {entry/1000:.2f} ms. Chyby textur {failed}, vynechaná vykreslení {skipped}.")
    if first:
        when,delta,r=first
        match=r['staging_bytes']==9961472 and r['texture_uploads']==150
        print(f"První odpovídající panel v čase {when/1e6:.3f} s, +{delta} vykreslení, {r['frame_us']/1000:.3f} ms.")
        print(f"Přenosy {r['texture_uploads']} ({r['staging_bytes']} B), využito ze zásoby {r['reused_textures']}, "
              f"nové textury {r['texture_creates']}, nové buffery {r['buffer_creates']}.")
        print(f"Tvorba prostředků {(r['tex_create_us']+r['buffer_create_us'])/1000:.3f} ms, rozhraní {r['ui_us']/1000:.3f} ms.")
        print("Dávka odpovídá původním 150 přenosům." if match else "Dávka se liší od původních 150 přenosů. Příprava předem může snížit počet přenosů při otevření.")
        if repeats:print(describe("Další otevření podle změny počtu vykreslení",repeats))
    else:print("Srovnatelné otevření panelu nebylo rozpoznáno. Test prvního otevření je neprůkazný.")
    if warm:print(f"Nejdelší příprava skrytého panelu {max(warm)/1000:.3f} ms.")
    print(f"Maxima po vstupu pro tvorbu prostředků {max_create/1000:.3f} ms a uvolnění {max_release/1000:.3f} ms.")
    print(f"Nejdelší snímek {peak['frame_us']/1000:.3f} ms, z něj čekání na GPU {peak['fence_us']/1000:.3f} ms. Čekání nad 16,67 ms celkem {nwait}.")
    print()

if __name__=='__main__':
    for p in sys.argv[1:]:
        if Path(p+'-frames.csv').is_file():summary(p)
        else:print("Chybí záznam",Path(p).name)
