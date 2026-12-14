"""Read numeric captures after the local client exits. No account data."""
import csv
import math
import statistics
import sys
from pathlib import Path


def describe(label, samples):
    if not samples:
        return label + " — chybí snímky"
    samples = sorted(samples)
    return (f"{label} — {len(samples)} snímků za {sum(samples)/1e6:.2f} s, "
            f"{len(samples)*1e6/sum(samples):.1f} FPS, "
            f"medián {statistics.median(samples)/1000:.2f} ms, "
            f"P99 {samples[math.ceil(0.99*len(samples))-1]/1000:.2f} ms, "
            f"maximum {samples[-1]/1000:.2f} ms, "
            f"nad 16,67 ms {sum(t>16666 for t in samples)}")


def report(prefix):
    file = Path(prefix + "-frames.csv")
    passes = Path(prefix + "-passes.csv")
    result = []
    if Path(prefix + "-invalid.bin").is_file():
        result.append("Klient zaznamenal chybu CRT. Uchovej soubor -invalid.bin a odpovídající EXE a PDB.")
    if not file.exists():
        return result + ["Klient nevytvořil soubor se snímky."]
    entries, times, moving, terrain = [], [], [], []
    foreground, foreground_gpu = [], {}
    last_world = False
    start = end = None
    failures = skipped = 0
    fences, gpu = [], []
    pacing = {}
    flip_max = reuse_max = present_max = waits_max = 0
    last_gpu = None
    actor_frames = mounted = rider_missing = duplicates = no_pose = 0
    poses = palettes = matrices = rigid = 0
    with file.open(encoding="ascii") as f:
        for row in csv.DictReader(line for line in f if line.endswith("\n")):
            if None in row.values() or None in row:
                continue
            world = row["world"] == "1"
            if not world:
                if start is not None:
                    moving.extend(times[start:end])
                    start = end = None
                last_world = False
                continue
            dt = int(row["frame_us"])
            failures += int(row["texture_failures"])
            skipped += int(row["skipped"])
            if not last_world:
                entries.append(dt)
                last_world = True
                continue
            if dt <= 0:
                continue
            period = int(row.get("pace_period", 0))
            if 1 <= period <= 8:
                key = (len(entries), period, int(row["pace_limit"]))
                frames, waits, active = pacing.setdefault(key, ([], [], []))
                frames.append(dt)
                waits.append(int(row["fence_us"]))
                active.append(row["foreground"] == "1")
            if "fence_us" in row:
                fences.append(int(row["fence_us"]))
                present_max = max(present_max, int(row.get("present_us", 0)))
                flip_max = max(flip_max, int(row.get("flip_wait_us", 0)))
                reuse_max = max(reuse_max, int(row.get("reuse_wait_us", 0)))
                waits_max = max(waits_max, int(row.get("fence_waits", 0)))
            # D3D12 timestamp queries arrive later and can repeat across CPU frames.
            sample = row.get("gpu_sample_frame")
            if row.get("foreground") == "1":
                foreground.append(dt)
                if sample and int(row["gpu_sample_us"]) > 0:
                    foreground_gpu[sample] = int(row["gpu_sample_us"])
            if sample and sample != last_gpu and int(row["gpu_sample_us"]) > 0:
                gpu.append(int(row["gpu_sample_us"]))
                last_gpu = sample
            if "player_draws" in row:
                actor_frames += 1
                draws = int(row["player_draws"])
                riding = row["mounted"] == "1"
                mounted += riding
                rider_missing += riding and draws == 0
                duplicates += draws > 1
                no_pose += int(row["missing_poses"]) > 0
                poses += int(row["poses"])
                palettes += int(row["palettes"])
                matrices += int(row["palette_matrices"])
                rigid += int(row["rigid_actor_draws"])
            if int(row["terrain_blocks"]) > 0:
                if start is None:
                    start = len(times)
                end = len(times)+1
                terrain.append(dt)
            times.append(dt)
    if start is not None:
        moving.extend(times[start:end])
    if not entries:
        return result + ["Vstup do světa nebyl zaznamenán."]
    result.append("První interval při každém vstupu do světa v ms — " + ", ".join(f"{e/1000:.2f}" for e in entries))
    result.append(describe("Ve světě bez vstupů", times))
    if foreground:
        result.append(describe("V popředí bez vstupů", foreground) +
                      f", nad 100 ms {sum(t > 100000 for t in foreground)}.")
        if foreground_gpu:
            samples_gpu = sorted(foreground_gpu.values())
            result.append(f"GPU — {len(samples_gpu)} unikátních vzorků přijatých v popředí, "
                          f"P99 {samples_gpu[math.ceil(0.99*len(samples_gpu))-1]/1000:.3f} ms.")
    if fences:
        fences.sort()
        result.append(f"Čekání CPU na dokončení příkazů GPU mimo vstupy — "
                      f"P99 {fences[math.ceil(0.99*len(fences))-1]/1000:.3f} ms, "
                      f"maximum {fences[-1]/1000:.3f} ms, "
                      f"nad 16,67 ms {sum(t>16666 for t in fences)}, "
                      f"nad 50 ms {sum(t>50000 for t in fences)}.")
        if waits_max:
            result.append(f"Nejvýše {waits_max} čekání na snímek. Nejdelší čekání před zobrazením "
                          f"{flip_max/1000:.3f} ms, před opětovným použitím obrazového bufferu "
                          f"{reuse_max/1000:.3f} ms. Samotné volání Present nejvýše {present_max/1000:.3f} ms.")
    if gpu:
        gpu.sort()
        result.append(f"Čas vykreslení na GPU — {len(gpu)} různých opožděných vzorků, "
                      f"P99 {gpu[math.ceil(0.99*len(gpu))-1]/1000:.3f} ms, maximum {gpu[-1]/1000:.3f} ms.")
    if pacing:
        result.append("Porovnání tempa po zahřátí. Každý úplný úsek trvá 15 sekund. "
                      "Při porovnání zkontroluj podíl snímků v popředí.")
        for (entry, period, limit), (frames, waits, active) in pacing.items():
            label = f"{limit} FPS" if limit else "bez limitu"
            result.append(describe(f"Vstup {entry}, úsek {period}, {label}", frames) +
                          f", v popředí {sum(active)/len(active):.1%}, "
                          f"čekání na GPU nejvýše {max(waits)/1000:.3f} ms, "
                          f"nad 16,67 ms {sum(t>16666 for t in waits)}.")
    if len(terrain) > 1:
        result.append(describe("Od první do poslední změny terénu včetně zastávek", moving))
    result.append(describe("Jen snímky s přestavbou terénu", terrain))
    result.append(f"Chyby nahrání textur {failures}, vynechaná vykreslení {skipped}.")
    if actor_frames:
        result.append(f"Opakované vykreslení hráče v barevném průchodu v {duplicates} z {actor_frames} snímků.")
        if mounted:
            result.append(f"Jízda v {mounted} snímcích, z toho bez vykreslení jezdce {rider_missing}.")
        else:
            result.append("Jízda nebyla zaznamenána.")
        result.append(f"Model s kostrou bez platné animace nebo vazby v {no_pose} snímcích. Zahrnuje i objekty na mapě.")
        result.append(f"Průměr na snímek — výpočty pózy {poses/actor_frames:.1f}, sady matic {palettes/actor_frames:.1f}, "
                      f"matice v sadách {matrices/actor_frames:.1f}, vykreslení pevných částí postav {rigid/actor_frames:.1f}.")
    samples = []
    if passes.exists():
        with passes.open(encoding="ascii") as f:
            samples = [r for r in csv.DictReader(f) if None not in r.values()]
    if Path(prefix).name.startswith("klasika-"):
        result.append("Srovnávací běh bez nových efektů.")
    elif not samples:
        result.append("Chybí vzorky efektů. Aktivaci moderní grafiky nelze potvrdit.")
    else:
        result.append(f"Rozlišení {samples[0]['width']} × {samples[0]['height']}. Vzorkuje se první a každý 120. snímek efektů.")
        effects = [("shadow_draws", "CSM"), ("water_draws", "Voda"), ("wind_draws", "Vítr")]
        if "look" in samples[0]:
            states = {(s["look"], s["profile"], s["exposure"], s["bloom"]) for s in samples}
            for look, profile, exposure, bloom in sorted(states):
                result.append(f"Varianta {look}, profil {profile}, expozice {exposure} %, záře {bloom} %.")
            if len(states) > 1:
                result.append("Nastavení se během měření měnilo. Pro srovnání použij samostatné běhy.")
            effects.extend([("terrain_draws", "Terén"), ("detail_draws", "Detailní vrstva terénu"),
                            ("mip_draws", "Detailní vrstva s mipmapami")])
        if "ridge_draws" in samples[0]:
            effects.append(("ridge_draws", "Vzdálené hřebeny"))
        if "shadow_check" in samples[0]:
            for mode, size in sorted({(s["shadow_check"], s["shadow_size"]) for s in samples}):
                result.append(f"Stíny {mode}, rozlišení kaskády {size} px.")
            effects.extend([("offscreen_draws", "Blízké stíny mimo záběr"),
                            ("offscreen_foliage", "Z toho vegetace mimo záběr")])
        if "aa" in samples[0]:
            modes = {"0": "vypnuto", "1": "FXAA", "2": "SMAA 1x"}
            for aa, stable in sorted({(s["aa"], s["stable_lod"]) for s in samples}):
                result.append(f"Vyhlazování {modes.get(aa, aa)}, stabilizace detailů {'zapnuta' if stable == '1' else 'vypnuta'}.")
            effects.extend([("foliage_draws", "Listí"), ("foliage_mips", "Listí s mipmapami")])
        if "outdoor_fog_draws" in samples[0]:
            effects.append(("outdoor_fog_draws", "Upravená mlha na venkovních površích"))
        if "actor_casters" in samples[0]:
            effects.append(("actor_casters", "Části postav a modelů s kostrou ve stínových mapách"))
        if "wind_casters" in samples[0]:
            effects.append(("wind_casters", "Vegetace s větrem ve stínových mapách"))
        for column, title in effects:
            counts = [int(s[column]) for s in samples]
            result.append(f"{title} — aktivní v {sum(c>0 for c in counts)} z {len(counts)} vzorků, nejvýše {max(counts)} vykreslení na vzorek.")
        if "exterior" in samples[0]:
            active = sum(row["exterior"] == "1" for row in samples)
            result.append(f"Venkovní mlha podle vzdálenosti byla zapnutá v {active} z {len(samples)} vzorků.")
        result.append("Počítadla potvrzují odeslání vykreslovacích příkazů. Výsledek posuď také na obrazovce.")
    lod = Path(prefix + "-lod.csv")
    if lod.exists():
        raw = shown = deferred = 0
        with lod.open(newline="") as stream:
            for row in csv.DictReader(stream):
                if row.get("shadow_only") != "0" or row["prev_raw"] == "-1":
                    continue
                raw += row["prev_raw"] != row["raw"]
                shown += row["prev_shown"] != row["shown"]
                deferred += row["prev_raw"] != row["raw"] and row["shown"] != row["raw"]
        result.append(f"Změny detailu v záběru za celý běh — původní výběr {raw}, vykresleno {shown}, odloženo při překročení hranice {deferred}.")
    return result


if __name__ == "__main__":
    prefix = sys.argv[1]
    result = "\n".join(report(prefix)) + "\n"
    Path(prefix + "-vysledek.txt").write_text(result, encoding="utf-8-sig")
    print(result)
