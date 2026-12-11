#!/usr/bin/env python3
"""Print one BTL event hit by hit: RecHits and merged clusters.

Usage (on lxplus, after cmsenv):
    python3 dump_btl_event.py step3.root        # first event with a cluster of at least 2 hits
    python3 dump_btl_event.py step3.root 7      # event number 7 in the file (starting from 1)
"""
import sys

import ROOT
from DataFormats.FWLite import Events, Handle

ROOT.gROOT.SetBatch(True)

N_CRYSTALS = 16  # crystal bars in a sensor module

if len(sys.argv) < 2:
    sys.exit(__doc__)
filename = sys.argv[1]
wanted = int(sys.argv[2]) if len(sys.argv) > 2 else None

events = Events(filename)
h_hits = Handle("FTLRecHitCollection")
h_clus = Handle("edmNew::DetSetVector<FTLMergedCluster>")


def module_key(raw):
    """(side, rod, RU, detector module, sensor module) of a BTL DetId."""
    d = ROOT.BTLDetId(raw)
    return (d.mtdSide(), d.mtdRR(), d.runit(), d.dmodule(), d.smodule())


def module_name(key):
    side, rod, ru, dm, sm = key
    return f"side {'+' if side else '-'}z  rod {rod:2d}  RU {ru}  DM {dm:2d}  SM {sm}"


def read(event):
    event.getByLabel("mtdRecHits", "FTLBarrel", h_hits)
    event.getByLabel("mtdMergedClusters", "FTLBarrel", h_clus)
    hits = [h for h in h_hits.product()]
    clusters = [c for c in h_clus.product().data()]
    return hits, clusters


found = False
for number, event in enumerate(events, start=1):
    if wanted is not None and number != wanted:
        continue
    hits, clusters = read(event)
    if wanted is None and not any(c.nHits() >= 2 for c in clusters):
        continue
    found = True
    break

if not found:
    sys.exit("No matching event in the file")

# which cluster each crystal belongs to
owner = {}
for ic, c in enumerate(clusters):
    for i in range(c.nHits()):
        owner[module_key(c.hDetId(i).rawId()) + (c.hRow(i), c.hCol(i))] = ic

print(f"\n=== Event {number} in the file: {len(hits)} BTL RecHits, {len(clusters)} merged clusters ===\n")

modules = {}
for h in hits:
    modules.setdefault(module_key(h.id().rawId()), []).append(h)

for key in sorted(modules):
    print(module_name(key))
    print("         bar  E [MeV]   t [ns]  sigma_t [ps]   x along bar [cm]  cluster")
    strip = ["."] * N_CRYSTALS
    for h in sorted(modules[key], key=lambda h: (h.column(), h.row())):
        ic = owner.get(key + (h.row(), h.column()))
        label = "-" if ic is None else str(ic)
        print(
            f"   {h.column():9d}  {h.energy():7.3f}  {h.time():7.3f}  {1000 * h.timeError():12.1f}"
            f"  {h.position():18.2f}  {label}"
        )
        if 0 <= h.column() < N_CRYSTALS:
            strip[h.column()] = "o" if ic is None else str(ic % 10)
    print("   bars 0..15:   " + " ".join(strip) + "\n")

print("Merged clusters:")
for ic, c in enumerate(clusters):
    print(
        f"  [{ic}] {c.nHits()} hits  E = {c.energy():.3f} MeV  t = {c.time():.3f} ns"
        f"  sigma_t = {1000 * c.timeError():.1f} ps  on {c.nClusters()} module(s)"
    )
print("\n(cluster '-' or 'o' = hit not in any cluster, typically below threshold)")
