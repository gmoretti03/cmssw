# cmsRun export_cfg.py input=file:/path/to/step3.root output=btl_events.json
import FWCore.ParameterSet.Config as cms
from FWCore.ParameterSet.VarParsing import VarParsing
from Configuration.Eras.Era_Phase2C26I13M9_cff import Phase2C26I13M9

options = VarParsing("analysis")
options.register("input", "file:/eos/user/g/gmoretti/mtd/singlemu/step3.root",
                 VarParsing.multiplicity.singleton, VarParsing.varType.string, "step3 file")
options.register("output", "btl_events.json",
                 VarParsing.multiplicity.singleton, VarParsing.varType.string, "JSON file")
options.parseArguments()

process = cms.Process("BTLEXPORT", Phase2C26I13M9)
process.load("FWCore.MessageService.MessageLogger_cfi")
process.MessageLogger.cerr.FwkReport.reportEvery = 10
process.load("Configuration.Geometry.GeometryExtendedRun4D128Reco_cff")
process.load("Configuration.StandardSequences.FrontierConditions_GlobalTag_cff")
from Configuration.AlCa.GlobalTag import GlobalTag
process.GlobalTag = GlobalTag(process.GlobalTag, "auto:phase2_realistic_T35", "")

process.maxEvents = cms.untracked.PSet(input=cms.untracked.int32(options.maxEvents))
process.source = cms.Source("PoolSource", fileNames=cms.untracked.vstring(options.input))

# truth: rebuild the simulated merged clusters, as in mtdValidation_cfg.py
process.load("SimGeneral.HepPDTESSource.pythiapdt_cfi")
process.load("SimFastTiming.MtdAssociatorProducers.mtdSimLayerClusterToTPAssociatorByTrackId_cfi")
process.load("SimFastTiming.MtdAssociatorProducers.mtdSimLayerClusterToTPAssociation_cfi")
process.load("SimGeneral.CaloAnalysis.mtdSimMergedClusterProducer_cfi")

process.export = cms.EDAnalyzer("BtlEventExporter", fileName=cms.string(options.output))
process.p = cms.Path(process.mtdSimLayerClusterToTPAssociatorByTrackId
                     + process.mtdSimLayerClusterToTPAssociation
                     + process.mtdSimMergedClusterProducer
                     + process.export)
