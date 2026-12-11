#!/usr/bin/env python3
"""Save the BTL cluster histograms ("Clu" in the name) from a DQM file into a PDF.

Usage (on lxplus, after cmsenv):
    python3 plot_btl_clu.py DQM_V0001_R000000001__Global__CMSSW_X_Y_Z__RECO.root [output.pdf]
"""
import sys

import ROOT

DIR = "DQMData/Run 1/MTD/Run summary/BTL/LocalReco"

if len(sys.argv) < 2:
    sys.exit(__doc__)
infile = sys.argv[1]
outfile = sys.argv[2] if len(sys.argv) > 2 else "btl_clusters.pdf"

ROOT.gROOT.SetBatch(True)
f = ROOT.TFile.Open(infile)
if not f or f.IsZombie():
    sys.exit(f"Cannot open {infile}")
d = f.Get(DIR)
if not d:
    sys.exit(f"Directory '{DIR}' not found in {infile}")

names = sorted({k.GetName() for k in d.GetListOfKeys() if "Clu" in k.GetName()})
hists = [h for h in (d.Get(n) for n in names) if h and h.InheritsFrom("TH1")]
if not hists:
    sys.exit("No histogram with 'Clu' in the name")

c = ROOT.TCanvas("c", "c", 900, 700)
c.Print(outfile + "[")
for h in hists:
    c.Clear()
    is2d = h.GetDimension() == 2
    c.SetRightMargin(0.14 if is2d else 0.05)
    h.Draw("colz" if is2d else "")
    c.Print(outfile, "Title:" + h.GetName())
    print(f"{h.GetName():45s} entries = {h.GetEntries():10.0f}  mean = {h.GetMean():.4g}")
c.Print(outfile + "]")
print(f"\n{len(hists)} histograms saved to {outfile}")
