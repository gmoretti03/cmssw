// Export to JSON, event by event, the BTL RecHits (with global position),
// the merged clusters, the simulated (truth) merged clusters and the generated
// particles: input for the event display.

#include <cmath>
#include <fstream>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "FWCore/Framework/interface/Frameworkfwd.h"
#include "FWCore/Framework/interface/one/EDAnalyzer.h"
#include "FWCore/Framework/interface/Event.h"
#include "FWCore/Framework/interface/EventSetup.h"
#include "FWCore/Framework/interface/MakerMacros.h"
#include "FWCore/MessageLogger/interface/MessageLogger.h"
#include "FWCore/ParameterSet/interface/ParameterSet.h"
#include "FWCore/Utilities/interface/Exception.h"

#include "DataFormats/ForwardDetId/interface/BTLDetId.h"
#include "DataFormats/ForwardDetId/interface/MTDDetId.h"
#include "DataFormats/FTLRecHit/interface/FTLRecHitCollections.h"
#include "DataFormats/FTLRecHit/interface/FTLMergedClusterCollections.h"
#include "DataFormats/HepMCCandidate/interface/GenParticle.h"
#include "DataFormats/HepMCCandidate/interface/GenParticleFwd.h"
#include "SimDataFormats/CaloAnalysis/interface/MtdSimLayerCluster.h"
#include "SimDataFormats/CaloAnalysis/interface/MtdSimLayerClusterFwd.h"
#include "SimDataFormats/CaloAnalysis/interface/MtdSimMergedClusterFwd.h"
#include "SimDataFormats/TrackingHit/interface/PSimHit.h"
#include "SimDataFormats/TrackingHit/interface/PSimHitContainer.h"
#include "SimDataFormats/TrackingAnalysis/interface/TrackingParticle.h"
#include "SimDataFormats/TrackingAnalysis/interface/TrackingParticleFwd.h"

#include "Geometry/Records/interface/MTDDigiGeometryRecord.h"
#include "Geometry/Records/interface/MTDTopologyRcd.h"
#include "Geometry/MTDGeometryBuilder/interface/MTDGeometry.h"
#include "Geometry/MTDGeometryBuilder/interface/MTDTopology.h"
#include "Geometry/MTDGeometryBuilder/interface/ProxyMTDTopology.h"
#include "Geometry/MTDGeometryBuilder/interface/RectangularMTDTopology.h"
#include "Geometry/MTDCommonData/interface/MTDTopologyMode.h"

class BtlEventExporter : public edm::one::EDAnalyzer<> {
public:
  explicit BtlEventExporter(const edm::ParameterSet&);

private:
  void beginJob() override;
  void analyze(const edm::Event&, const edm::EventSetup&) override;
  void endJob() override;

  const std::string fileName_;
  std::ofstream out_;
  bool first_ = true;
  // truth clusters whose path could not be exported, and why
  int noSimHit_ = 0;
  int noDirection_ = 0;
  int fromMomentum_ = 0;

  const edm::EDGetTokenT<FTLRecHitCollection> hitsToken_;
  const edm::EDGetTokenT<FTLMergedClusterCollection> clustersToken_;
  const edm::EDGetTokenT<reco::GenParticleCollection> genToken_;
  const edm::EDGetTokenT<MtdSimMergedClusterCollection> simToken_;
  const edm::EDGetTokenT<edm::PSimHitContainer> simHitsToken_;
  const edm::ESGetToken<MTDGeometry, MTDDigiGeometryRecord> geomToken_;
  const edm::ESGetToken<MTDTopology, MTDTopologyRcd> topoToken_;
};

BtlEventExporter::BtlEventExporter(const edm::ParameterSet& cfg)
    : fileName_(cfg.getParameter<std::string>("fileName")),
      hitsToken_(consumes<FTLRecHitCollection>(edm::InputTag("mtdRecHits", "FTLBarrel"))),
      clustersToken_(consumes<FTLMergedClusterCollection>(edm::InputTag("mtdMergedClusters", "FTLBarrel"))),
      genToken_(consumes<reco::GenParticleCollection>(edm::InputTag("genParticles"))),
      simToken_(consumes<MtdSimMergedClusterCollection>(edm::InputTag("mtdSimMergedClusterProducer"))),
      simHitsToken_(consumes<edm::PSimHitContainer>(edm::InputTag("g4SimHits", "FastTimerHitsBarrel"))),
      geomToken_(esConsumes<MTDGeometry, MTDDigiGeometryRecord>()),
      topoToken_(esConsumes<MTDTopology, MTDTopologyRcd>()) {}

void BtlEventExporter::beginJob() {
  out_.open(fileName_);
  if (!out_)
    throw cms::Exception("BtlEventExporter") << "Cannot open " << fileName_;
  out_ << "{\"events\":[";
}

void BtlEventExporter::analyze(const edm::Event& event, const edm::EventSetup& setup) {
  const MTDGeometry& geom = setup.getData(geomToken_);
  const MTDTopology& topology = setup.getData(topoToken_);
  const auto layout = MTDTopologyMode::crysLayoutFromTopoMode(topology.getMTDTopologyMode());

  const auto& hits = event.get(hitsToken_);
  const auto& clusters = event.get(clustersToken_);

  // (module, row, column) -> merged cluster index
  std::map<std::tuple<uint32_t, int, int>, int> owner;

  out_ << (first_ ? "" : ",") << "\n{\"id\":" << event.id().event() << ",\"clusters\":[";
  first_ = false;

  int ic = 0;
  for (const auto& detSet : clusters) {
    for (const auto& c : detSet) {
      for (size_t i = 0; i < c.nHits(); ++i) {
        const uint32_t module = BTLDetId(c.hDetId(i)).geographicalId(layout).rawId();
        owner[{module, static_cast<int>(c.hRow(i)), static_cast<int>(c.hCol(i))}] = ic;
      }
      out_ << (ic ? "," : "") << "{\"e\":" << c.energy() << ",\"t\":" << c.time() << ",\"st\":" << c.timeError()
           << ",\"n\":" << c.nHits() << ",\"nmod\":" << c.nClusters() << "}";
      ++ic;
    }
  }

  // (module, row, column) -> (truth cluster index, energy it left in that crystal);
  // a crystal shared by several truth clusters goes to the one with most energy
  std::map<std::tuple<uint32_t, int, int>, std::pair<int, float>> truth;

  // Geant4 hits of each crystal: they carry the particle's direction and momentum
  std::map<std::tuple<uint32_t, int, int>, std::vector<const PSimHit*>> simHits;
  for (const auto& simHit : event.get(simHitsToken_)) {
    const BTLDetId detId(simHit.detUnitId());
    const DetId geoId = detId.geographicalId(layout);
    const MTDGeomDet* det = geom.idToDet(geoId);
    if (det == nullptr)
      continue;
    const auto& proxy = static_cast<const ProxyMTDTopology&>(det->topology());
    const auto& topo = static_cast<const RectangularMTDTopology&>(proxy.specificTopology());
    simHits[{geoId.rawId(), detId.row(topo.nrows()), detId.column(topo.nrows())}].push_back(&simHit);
  }
  // PSimHit positions are in mm, in the crystal frame
  const auto toGlobal = [&](const PSimHit& simHit, const Local3DPoint& point) {
    const BTLDetId detId(simHit.detUnitId());
    const MTDGeomDet* det = geom.idToDet(detId.geographicalId(layout));
    const auto& proxy = static_cast<const ProxyMTDTopology&>(det->topology());
    const auto& topo = static_cast<const RectangularMTDTopology&>(proxy.specificTopology());
    const LocalPoint crystal(0.1 * point.x(), 0.1 * point.y(), 0.1 * point.z());
    return det->toGlobal(
        topo.pixelToModuleLocalPoint(crystal, detId.row(topo.nrows()), detId.column(topo.nrows())));
  };

  out_ << "],\"sims\":[";
  int is = 0;
  for (const auto& sim : event.get(simToken_)) {
    std::map<std::tuple<uint32_t, int, int>, float> crystals;
    for (const auto& layerCluster : sim.clusters()) {
      const auto ids = layerCluster->detIds_and_rows();
      const auto energies = layerCluster->hits_and_energies();
      for (size_t i = 0; i < ids.size(); ++i) {
        if (MTDDetId(ids[i].first).mtdSubDetector() != MTDDetId::BTL)
          continue;
        const uint32_t module = BTLDetId(ids[i].first).geographicalId(layout).rawId();
        crystals[{module, static_cast<int>(ids[i].second.first), static_cast<int>(ids[i].second.second)}] +=
            energies[i].second;
      }
    }
    if (crystals.empty())
      continue;  // endcap cluster
    for (const auto& [key, energy] : crystals) {
      const auto found = truth.find(key);
      if (found == truth.end() || energy > found->second.second)
        truth[key] = {is, energy};
    }
    const auto& particles = sim.trackingParticles();
    const int pdg = (!particles.empty() && particles[0].isNonnull()) ? particles[0]->pdgId() : 0;
    out_ << (is ? "," : "") << "{\"e\":" << 1000. * sim.simEnergy() << ",\"t\":" << sim.simTime()
         << ",\"type\":" << sim.hitProdType() << ",\"pdg\":" << pdg << ",\"ncry\":" << crystals.size();

    // the Geant4 hit of this cluster closest in time to the cluster time
    const PSimHit* first = nullptr;
    for (const auto& [key, energy] : crystals) {
      const auto found = simHits.find(key);
      if (found == simHits.end())
        continue;
      for (const PSimHit* simHit : found->second) {
        if (first == nullptr || std::abs(simHit->tof() - sim.simTime()) < std::abs(first->tof() - sim.simTime()))
          first = simHit;
      }
    }
    if (first == nullptr) {
      ++noSimHit_;
    } else {
      const GlobalPoint entry = toGlobal(*first, first->entryPoint());
      GlobalVector path = toGlobal(*first, first->exitPoint()) - entry;
      if (path.mag() == 0) {
        // very short deposit: take the direction of the momentum instead
        const BTLDetId detId(first->detUnitId());
        path = geom.idToDet(detId.geographicalId(layout))->toGlobal(first->momentumAtEntry());
        if (path.mag() > 0)
          ++fromMomentum_;
      }
      if (path.mag() > 0 && first->pabs() > 0) {
        const GlobalVector p = path.unit() * first->pabs();
        out_ << ",\"x\":" << entry.x() << ",\"y\":" << entry.y() << ",\"z\":" << entry.z() << ",\"px\":" << p.x()
             << ",\"py\":" << p.y() << ",\"pz\":" << p.z() << ",\"spdg\":" << first->particleType();
      } else {
        ++noDirection_;
      }
    }
    out_ << "}";
    ++is;
  }

  out_ << "],\"hits\":[";
  bool firstHit = true;
  for (const auto& hit : hits) {
    const BTLDetId detId(hit.id());
    const DetId geoId = detId.geographicalId(layout);
    const MTDGeomDet* det = geom.idToDet(geoId);
    if (det == nullptr)
      throw cms::Exception("BtlEventExporter") << "Invalid DetId " << geoId.rawId();
    const auto& proxy = static_cast<const ProxyMTDTopology&>(det->topology());
    const auto& topo = static_cast<const RectangularMTDTopology&>(proxy.specificTopology());

    // crystal centre, shifted along the bar by the measured position
    const LocalPoint local =
        topo.pixelToModuleLocalPoint(LocalPoint(hit.position(), 0, 0), hit.row(), hit.column());
    const GlobalPoint global = det->toGlobal(local);

    const auto it = owner.find({geoId.rawId(), hit.row(), hit.column()});
    const auto sim = truth.find({geoId.rawId(), hit.row(), hit.column()});
    out_ << (firstHit ? "" : ",") << "{\"x\":" << global.x() << ",\"y\":" << global.y() << ",\"z\":" << global.z()
         << ",\"e\":" << hit.energy() << ",\"t\":" << hit.time() << ",\"st\":" << hit.timeError()
         << ",\"pos\":" << hit.position() << ",\"cl\":" << (it == owner.end() ? -1 : it->second)
         << ",\"sim\":" << (sim == truth.end() ? -1 : sim->second.first)
         << ",\"side\":" << detId.mtdSide() << ",\"rod\":" << detId.mtdRR() << ",\"ru\":" << detId.runit()
         << ",\"dm\":" << detId.dmodule() << ",\"sm\":" << detId.smodule()
         << ",\"bar\":" << static_cast<int>(hit.column()) << "}";
    firstHit = false;
  }

  out_ << "],\"gen\":[";
  bool firstGen = true;
  for (const auto& p : event.get(genToken_)) {
    if (p.status() != 1 || p.charge() == 0 || p.pt() < 0.5)
      continue;
    out_ << (firstGen ? "" : ",") << "{\"pdg\":" << p.pdgId() << ",\"q\":" << p.charge() << ",\"pt\":" << p.pt()
         << ",\"eta\":" << p.eta() << ",\"phi\":" << p.phi() << ",\"vx\":" << p.vx() << ",\"vy\":" << p.vy()
         << ",\"vz\":" << p.vz() << "}";
    firstGen = false;
  }
  out_ << "]}";
}

void BtlEventExporter::endJob() {
  out_ << "\n]}\n";
  out_.close();
  edm::LogPrint("BtlEventExporter") << "Truth paths: " << fromMomentum_ << " taken from the momentum, " << noSimHit_
                                    << " without a Geant4 hit, " << noDirection_ << " without a direction";
}

DEFINE_FWK_MODULE(BtlEventExporter);
