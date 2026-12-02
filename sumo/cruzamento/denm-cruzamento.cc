// Experimento DENM/UPER com retransmissão geográfica seletiva em 802.11p.
// Transporte experimental por PacketSocket: consultar ../../README.md.
#include "relay-policy.h"
#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/mobility-module.h"
#include "ns3/buildings-module.h"
#include "ns3/wifi-module.h"
#include "ns3/wave-module.h"
#include "ns3/DENM.h"
#include "ns3/Seq.hpp"
#include "ns3/Setter.hpp"
#include "ns3/Getter.hpp"
#include "ns3/Encoding.hpp"
#include <fstream>
#include <iomanip>
#include <map>
#include <regex>
#include <set>
#include <sstream>

using namespace ns3;
using namespace cruzamento;

// A perda extra atua no PHY de TODOS os enlaces, inclusive veículo -> veículo.
// Não há descarte artificial de pacotes pela aplicação na região de sombra.
class ObstacleLoss : public PropagationLossModel {
public:
  static TypeId GetTypeId() {
    static TypeId tid = TypeId("ns3::DraftCrossingObstacleLoss")
      .SetParent<PropagationLossModel>().AddConstructor<ObstacleLoss>();
    return tid;
  }
  Ptr<Building> building;
  double lossDb = 35;
private:
  double DoCalcRxPower(double power, Ptr<MobilityModel> a, Ptr<MobilityModel> b) const override {
    return power - (building && Intersects(a->GetPosition(), b->GetPosition(),
                                           building->GetBoundaries()) ? lossDb : 0);
  }
  int64_t DoAssignStreams(int64_t) override { return 0; }
};

// Cabeçalho externo; os bytes da DENM permanecem idênticos no retransmissor.
class RelayHeader : public Header {
public:
  uint32_t sender = RsuStation;
  uint8_t hop = 0;
  bool valid = true;
  static TypeId GetTypeId() {
    static TypeId tid = TypeId("ns3::DraftDenmRelayHeader").SetParent<Header>()
      .AddConstructor<RelayHeader>();
    return tid;
  }
  TypeId GetInstanceTypeId() const override { return GetTypeId(); }
  uint32_t GetSerializedSize() const override { return 8; }
  void Serialize(Buffer::Iterator i) const override {
    i.WriteHtonU16(0x444e); i.WriteU8(1); i.WriteU8(hop); i.WriteHtonU32(sender);
  }
  uint32_t Deserialize(Buffer::Iterator i) override {
    const auto magic = i.ReadNtohU16(); const auto version = i.ReadU8();
    hop = i.ReadU8(); sender = i.ReadNtohU32();
    valid = magic == 0x444e && version == 1 && hop <= 1;
    return 8;
  }
  void Print(std::ostream& os) const override { os << "sender=" << sender << " hop=" << unsigned(hop); }
};

std::string EncodeDenm(uint64_t referenceMs) {
  auto denm = asn1cpp::makeSeq(DENM);
  asn1cpp::setField(denm->header.messageId, 1);
  asn1cpp::setField(denm->header.protocolVersion, 2);
  asn1cpp::setField(denm->header.stationId, RsuStation);
  auto& m = denm->denm.management;
  asn1cpp::setField(m.actionID.originatingStationId, RsuStation);
  asn1cpp::setField(m.actionID.sequenceNumber, 1);
  asn1cpp::setField(m.detectionTime, 1000L);
  asn1cpp::setField(m.referenceTime, static_cast<long>(referenceMs));
  asn1cpp::setField(m.validityDuration, 120L);
  asn1cpp::setField(m.stationType, 15); // roadSideUnit
  // Trace cartesiano sem georreferenciamento: valores ASN.1 "unavailable".
  asn1cpp::setField(m.eventPosition.latitude, 900000001L);
  asn1cpp::setField(m.eventPosition.longitude, 1800000001L);
  asn1cpp::setField(m.eventPosition.positionConfidenceEllipse.semiMajorConfidence, 4095);
  asn1cpp::setField(m.eventPosition.positionConfidenceEllipse.semiMinorConfidence, 4095);
  asn1cpp::setField(m.eventPosition.positionConfidenceEllipse.semiMajorOrientation, 3601);
  asn1cpp::setField(m.eventPosition.altitude.altitudeValue, 800001);
  asn1cpp::setField(m.eventPosition.altitude.altitudeConfidence, 15);
  auto situation = asn1cpp::makeSeq(SituationContainer);
  asn1cpp::setField(situation->informationQuality, 7);
  asn1cpp::setField(situation->eventType.causeCode, 3); // roadworks
  asn1cpp::setField(situation->eventType.subCauseCode, 0);
  asn1cpp::setField(denm->denm.situation, situation);
  auto encoded = asn1cpp::uper::encode(denm);
  NS_ABORT_MSG_IF(encoded.empty(), "Falha ao codificar DENM UPER");
  return encoded;
}

struct Window { double start = -1, stop = -1; };
std::map<uint32_t, Window> ReadActivity(const std::string& path) {
  std::ifstream file(path);
  NS_ABORT_MSG_IF(!file, "Não foi possível ler " << path);
  std::regex pattern(R"(at\s+([0-9.eE+-]+)\s+"\$g\((\d+)\)\s+(start|stop))");
  std::map<uint32_t, Window> result;
  std::string line; std::smatch match;
  while (std::getline(file, line)) if (std::regex_search(line, match, pattern)) {
    auto& w = result[std::stoul(match[2])];
    if (match[3] == "start") w.start = std::stod(match[1]);
    else w.stop = std::stod(match[1]);
  }
  NS_ABORT_MSG_IF(result.empty(), "activity.tcl vazio ou inválido");
  for (const auto& item : result)
    NS_ABORT_MSG_IF(item.second.start < 0 || item.second.stop <= item.second.start,
                    "Janela inválida para veículo " << item.first);
  return result;
}

struct Reception {
  bool shadow = false, direct = false, relay = false;
  double x = 0, y = 0, firstDelay = -1;
};
struct Pending { EventId event; std::string payload; };

class Experiment {
public:
  NodeContainer vehicles, rsu;
  NetDeviceContainer devices;
  std::vector<Ptr<Socket>> sockets;
  std::map<uint32_t, Window> windows;
  std::map<std::pair<uint64_t,uint32_t>, Reception> opportunities;
  std::map<std::pair<uint32_t,uint64_t>, Pending> pending;
  std::set<std::pair<uint32_t,uint64_t>> seen;
  Ptr<UniformRandomVariable> jitter = CreateObject<UniformRandomVariable>();
  std::ofstream events, delivery, mobilityLog;
  bool relays = true;
  double finish = 120, near = 35, horizon = 6;
  uint32_t originTx = 0, relayTx = 0, suppressed = 0, candidates = 0;

  // Observação passiva: não agenda transmissões nem consome números aleatórios.
  void SampleMobility() {
    for (uint32_t id = 0; id < vehicles.GetN(); ++id) {
      Vector p = Position(id);
      mobilityLog << Simulator::Now().GetSeconds() << ',' << id << ',' << Active(id)
                  << ',' << p.x << ',' << p.y << ',' << p.z << '\n';
    }
    if (Simulator::Now().GetSeconds() + 0.1 < finish)
      Simulator::Schedule(MilliSeconds(100), &Experiment::SampleMobility, this);
  }
  void WriteScene(const std::string& output, bool buildingEnabled) {
    std::ofstream scene(output + "-scene.json");
    NS_ABORT_MSG_IF(!scene, "Falha ao gravar metadados de visualização");
    auto b = BuildingBox(); auto r = RsuPosition();
    scene << "{\"duration\":" << finish << ",\"sample_interval\":0.1,\"rsu\":{\"id\":"
          << RsuStation << ",\"x\":" << r.x << ",\"y\":" << r.y << "},\"building\":{\"enabled\":"
          << (buildingEnabled ? "true" : "false") << ",\"xmin\":" << b.xMin
          << ",\"xmax\":" << b.xMax << ",\"ymin\":" << b.yMin << ",\"ymax\":" << b.yMax
          << "},\"vehicles\":[";
    bool first = true;
    for (const auto& item : windows) {
      if (!first) scene << ',';
      first = false;
      scene << "{\"id\":" << item.first << ",\"start\":" << item.second.start
            << ",\"stop\":" << item.second.stop << '}';
    }
    scene << "]}\n";
  }

  bool Active(uint32_t id) const {
    auto it = windows.find(id);
    const double now = Simulator::Now().GetSeconds();
    return it != windows.end() && now >= it->second.start && now < it->second.stop;
  }
  Vector Position(uint32_t id) const { return vehicles.Get(id)->GetObject<MobilityModel>()->GetPosition(); }
  double Eligibility(uint32_t id) const {
    if (!Active(id)) return std::numeric_limits<double>::infinity();
    auto mobility = vehicles.Get(id)->GetObject<MobilityModel>();
    return EntryDistance(mobility->GetPosition(), mobility->GetVelocity(), near, horizon);
  }
  void Log(const char* kind, uint32_t node, uint64_t ref, uint32_t sender, uint8_t hop,
           double entry = -1) {
    Vector p = node == RsuStation ? RsuPosition() : Position(node);
    Vector v = node == RsuStation ? Vector() : vehicles.Get(node)->GetObject<MobilityModel>()->GetVelocity();
    events << Simulator::Now().GetSeconds() << ',' << kind << ',' << node << ',' << ref
           << ',' << sender << ',' << unsigned(hop) << ',' << p.x << ',' << p.y
           << ',' << v.x << ',' << v.y << ',' << Shadow(p) << ',' << entry << '\n';
  }
  void SetRadio(uint32_t id, bool on) {
    auto phy = DynamicCast<WifiNetDevice>(devices.Get(id))->GetPhy();
    if (on) phy->ResumeFromOff(); else phy->SetOffMode();
    if (!on) for (auto& item : pending)
      if (item.first.first == id && item.second.event.IsRunning()) {
        Simulator::Cancel(item.second.event);
        Log("cancel_departure", id, item.first.second, id, 1);
      }
  }
  bool Send(uint32_t id, const std::string& payload, uint8_t hop) {
    auto packet = Create<Packet>(reinterpret_cast<const uint8_t*>(payload.data()), payload.size());
    RelayHeader header; header.sender = id; header.hop = hop; packet->AddHeader(header);
    uint32_t index = id == RsuStation ? vehicles.GetN() : id;
    return sockets[index]->Send(packet) >= 0;
  }
  void Generate() {
    uint64_t ref = Simulator::Now().GetMilliSeconds();
    // Denominador fixado no envio: cada par (atualização, veículo ativo na via horizontal).
    for (uint32_t id = 0; id < vehicles.GetN(); ++id) if (Active(id)) {
      Vector p = Position(id);
      if (HorizontalRegion(p)) {
        Reception r; r.shadow = Shadow(p); r.x = p.x; r.y = p.y;
        opportunities[{ref,id}] = r;
      }
    }
    NS_ABORT_MSG_IF(!Send(RsuStation, EncodeDenm(ref), 0), "RSU: falha no envio");
    ++originTx; Log("source_tx", RsuStation, ref, RsuStation, 0);
    if (Simulator::Now().GetSeconds() + 1 + MaxFreshness < finish)
      Simulator::Schedule(Seconds(1), &Experiment::Generate, this);
  }
  static void ReceiveThunk(Experiment* self, uint32_t id, Ptr<Socket> socket) {
    self->Receive(id, socket);
  }
  void Receive(uint32_t id, Ptr<Socket> socket) {
    Ptr<Packet> packet;
    while ((packet = socket->Recv())) {
      if (id == RsuStation || !Active(id) || packet->GetSize() <= 8) continue;
      RelayHeader header; packet->RemoveHeader(header);
      if (!header.valid || (header.hop == 0 && header.sender != RsuStation) ||
          (header.hop == 1 && header.sender >= vehicles.GetN())) continue;
      std::string payload(packet->GetSize(), '\0');
      packet->CopyData(reinterpret_cast<uint8_t*>(&payload[0]), payload.size());
      auto denm = asn1cpp::uper::decodeASN(payload, DENM);
      if (!denm || denm->header.messageId != 1 || denm->header.stationId != RsuStation ||
          denm->denm.management.actionID.originatingStationId != RsuStation ||
          denm->denm.management.actionID.sequenceNumber != 1) continue;
      uint64_t ref = asn1cpp::getField(denm->denm.management.referenceTime, uint64_t);
      double age = Simulator::Now().GetSeconds() - ref / 1000.0;
      if (age < 0 || age > MaxFreshness) { Log("expired", id, ref, header.sender, header.hop); continue; }
      const auto key = std::make_pair(id, ref);
      Log(header.hop == 0 ? "rx_direct" : "rx_relay", id, ref, header.sender, header.hop);
      auto opportunity = opportunities.find({ref,id});
      if (opportunity != opportunities.end()) {
        auto& r = opportunity->second;
        if (header.hop == 0) r.direct = true; else r.relay = true;
        if (r.firstDelay < 0) r.firstDelay = age;
      }
      // Uma cópia retransmitida ouvida cancela a tentativa local pendente.
      if (header.hop == 1) {
        auto it = pending.find(key);
        if (it != pending.end() && it->second.event.IsRunning()) {
          Simulator::Cancel(it->second.event); ++suppressed;
          Log("suppressed", id, ref, header.sender, 1);
        }
      }
      if (!seen.insert(key).second || !relays || header.hop != 0) continue;
      double distance = Eligibility(id);
      if (!std::isfinite(distance)) continue;
      ++candidates; Log("candidate", id, ref, header.sender, 0, distance);
      // Mais perto da sombra tem prioridade. Jitter dedicado evita empates.
      double delay = 0.010 + 0.080 * distance / near + jitter->GetValue(0, 0.010);
      auto& entry = pending[key]; entry.payload = payload;
      entry.event = Simulator::Schedule(Seconds(delay), &Experiment::Relay, this, id, ref);
    }
  }
  void Relay(uint32_t id, uint64_t ref) {
    auto key = std::make_pair(id,ref);
    double distance = Eligibility(id);
    if (!std::isfinite(distance) || Simulator::Now().GetSeconds() - ref/1000.0 > MaxFreshness) {
      Log("cancel_recheck", id, ref, id, 1); return;
    }
    if (Send(id, pending.at(key).payload, 1)) {
      ++relayTx; Log("relay_tx", id, ref, id, 1, distance);
    } else Log("send_failed", id, ref, id, 1);
  }
  void WriteSummary(const std::string& prefix) {
    uint32_t target = 0, targetDirect = 0, targetAny = 0, recovered = 0, allAny = 0;
    delivery << "reference_ms,node,x,y,shadow,direct,relay,received,first_delay_s\n";
    for (const auto& item : opportunities) {
      const auto& r = item.second;
      bool any = r.direct || r.relay;
      allAny += any;
      if (r.shadow) {
        ++target; targetDirect += r.direct; targetAny += any; recovered += !r.direct && r.relay;
      }
      delivery << item.first.first << ',' << item.first.second << ',' << r.x << ',' << r.y
               << ',' << r.shadow << ',' << r.direct << ',' << r.relay << ',' << any << ',' << r.firstDelay << '\n';
    }
    std::ofstream summary(prefix + "-summary.json");
    NS_ABORT_MSG_IF(!summary, "Falha ao abrir summary.json");
    summary << "{\n  \"source_tx\": " << originTx << ",\n  \"relay_tx\": " << relayTx
            << ",\n  \"candidates\": " << candidates << ",\n  \"suppressed\": " << suppressed
            << ",\n  \"horizontal_opportunities\": " << opportunities.size()
            << ",\n  \"horizontal_received\": " << allAny
            << ",\n  \"shadow_opportunities\": " << target
            << ",\n  \"shadow_direct\": " << targetDirect
            << ",\n  \"shadow_received\": " << targetAny
            << ",\n  \"shadow_recovered\": " << recovered
            << ",\n  \"shadow_pdr\": " << (target ? double(targetAny)/target : 0) << "\n}\n";
    std::cout << "RESUMO source_tx=" << originTx << " relay_tx=" << relayTx
              << " candidatos=" << candidates << " suprimidos=" << suppressed
              << " sombra_rx=" << targetAny << '/' << target << " recuperados=" << recovered
              << " PDR_sombra=" << (target ? 100.0*targetAny/target : 0) << "%\n";
  }
};

int main(int argc, char** argv) {
  std::string traceFile = "sumo/cruzamento/mobility.tcl";
  std::string activityFile = "sumo/cruzamento/activity.tcl", output = "denm";
  bool buildingEnabled = true, pcap = false, visualTrace = false;
  double lossDb = 35, range = 150;
  uint32_t seed = 1, run = 1;
  Experiment exp;
  CommandLine cmd(__FILE__);
  cmd.AddValue("traceFile", "Mobilidade ns-2", traceFile);
  cmd.AddValue("activityFile", "Janelas de atividade SUMO", activityFile);
  cmd.AddValue("output", "Prefixo das saídas CSV/JSON/PCAP", output);
  cmd.AddValue("building", "Aplicar obstrução pelo prédio", buildingEnabled);
  cmd.AddValue("relay", "Habilitar retransmissão seletiva", exp.relays);
  cmd.AddValue("lossDb", "Perda adicional por enlace obstruído (dB)", lossDb);
  cmd.AddValue("range", "Alcance máximo dos rádios (m)", range);
  cmd.AddValue("near", "Distância máxima até entrada na sombra (m)", exp.near);
  cmd.AddValue("horizon", "Horizonte da previsão de entrada na sombra (s)", exp.horizon);
  cmd.AddValue("simTime", "Duração, até 120 s do trace", exp.finish);
  cmd.AddValue("seed", "Seed ns-3", seed);
  cmd.AddValue("run", "Substream ns-3", run);
  cmd.AddValue("pcap", "Gravar PCAP de todos os nós", pcap);
  cmd.AddValue("visualTrace", "Gravar mobilidade e cena para replay da rede", visualTrace);
  cmd.Parse(argc, argv);
  NS_ABORT_MSG_IF(!std::isfinite(exp.finish) || exp.finish < 2 || exp.finish > 120 ||
                  !std::isfinite(exp.near) || exp.near <= 0 ||
                  !std::isfinite(exp.horizon) || exp.horizon <= 0 ||
                  !std::isfinite(lossDb) || lossDb < 0 || !std::isfinite(range) || range <= 0,
                  "Parâmetros fora dos limites");
  RngSeedManager::SetSeed(seed); RngSeedManager::SetRun(run);
  exp.jitter->SetStream(10000);
  exp.windows = ReadActivity(activityFile);
  const uint32_t count = exp.windows.rbegin()->first + 1;
  NS_ABORT_MSG_IF(count != exp.windows.size(), "IDs de activity.tcl devem ser contíguos");
  std::ifstream trace(traceFile);
  NS_ABORT_MSG_IF(!trace, "Trace não encontrado: " << traceFile);
  // Valida o pareamento dos dois arquivos antes de instalar eventos ns-2.
  std::set<uint32_t> traceIds; std::string line; std::smatch match;
  std::regex nodePattern(R"(node_\((\d+)\))");
  while (std::getline(trace,line)) if (std::regex_search(line,match,nodePattern))
    traceIds.insert(std::stoul(match[1]));
  NS_ABORT_MSG_IF(traceIds.size() != count || *traceIds.rbegin() >= count, "Trace/activity incompatíveis");
  exp.events.open(output + "-events.csv"); exp.delivery.open(output + "-delivery.csv");
  NS_ABORT_MSG_IF(!exp.events || !exp.delivery, "Não foi possível criar saídas em " << output);
  exp.events << std::fixed << std::setprecision(6);
  exp.events << "time,event,node,reference_ms,sender,hop,x,y,vx,vy,shadow,entry_distance\n";
  exp.vehicles.Create(count); exp.rsu.Create(1);
  Ns2MobilityHelper mobility(traceFile); mobility.Install(exp.vehicles.Begin(), exp.vehicles.End());
  for (uint32_t i = 0; i < count; ++i) {
    auto m = exp.vehicles.Get(i)->GetObject<MobilityModel>();
    Vector p = m->GetPosition(); p.z = 1.5; m->SetPosition(p);
  }
  MobilityHelper fixed; fixed.SetMobilityModel("ns3::ConstantPositionMobilityModel");
  fixed.Install(exp.rsu);
  exp.rsu.Get(0)->GetObject<MobilityModel>()->SetPosition(RsuPosition());
  auto obstacle = CreateObject<ObstacleLoss>();
  if (buildingEnabled) {
    obstacle->building = CreateObject<Building>();
    obstacle->building->SetBoundaries(BuildingBox());
    obstacle->building->SetBuildingType(Building::Office);
    obstacle->building->SetExtWallsType(Building::ConcreteWithoutWindows);
    obstacle->building->SetNFloors(5);
  }
  obstacle->lossDb = lossDb;
  auto friis = CreateObject<FriisPropagationLossModel>();
  friis->SetAttribute("Frequency", DoubleValue(5.9e9));
  auto cutoff = CreateObject<RangePropagationLossModel>();
  cutoff->SetAttribute("MaxRange", DoubleValue(range));
  friis->SetNext(obstacle); obstacle->SetNext(cutoff);
  auto channel = CreateObject<YansWifiChannel>(); channel->SetPropagationLossModel(friis);
  channel->SetPropagationDelayModel(CreateObject<ConstantSpeedPropagationDelayModel>());
  YansWifiPhyHelper phy; phy.SetChannel(channel);
  phy.Set("ChannelSettings", StringValue("{180, 10, BAND_5GHZ, 0}"));
  phy.Set("TxPowerStart", DoubleValue(20)); phy.Set("TxPowerEnd", DoubleValue(20));
  NqosWaveMacHelper mac = NqosWaveMacHelper::Default();
  Wifi80211pHelper wifi = Wifi80211pHelper::Default();
  wifi.SetRemoteStationManager("ns3::ConstantRateWifiManager",
    "DataMode", StringValue("OfdmRate6MbpsBW10MHz"),
    "ControlMode", StringValue("OfdmRate6MbpsBW10MHz"),
    "NonUnicastMode", StringValue("OfdmRate6MbpsBW10MHz"));
  NodeContainer all(exp.vehicles, exp.rsu);
  exp.devices = wifi.Install(phy, mac, all);
  wifi.AssignStreams(exp.devices, 1);
  PacketSocketHelper socketHelper; socketHelper.Install(all);
  for (uint32_t i = 0; i <= count; ++i) {
    auto socket = Socket::CreateSocket(all.Get(i), PacketSocketFactory::GetTypeId());
    PacketSocketAddress local; local.SetSingleDevice(exp.devices.Get(i)->GetIfIndex());
    local.SetProtocol(0x88b5); // EtherType experimental; não simula BTP/GeoNetworking
    NS_ABORT_MSG_IF(socket->Bind(local) != 0, "Falha bind PacketSocket");
    PacketSocketAddress remote = local;
    remote.SetPhysicalAddress(Mac48Address::GetBroadcast());
    NS_ABORT_MSG_IF(socket->Connect(remote) != 0, "Falha connect PacketSocket");
    socket->SetRecvCallback(MakeBoundCallback(&Experiment::ReceiveThunk, &exp,
                                             i == count ? RsuStation : i));
    exp.sockets.push_back(socket);
    if (i < count) {
      exp.SetRadio(i, false);
      const auto& w = exp.windows.at(i);
      Simulator::Schedule(Seconds(w.start), &Experiment::SetRadio, &exp, i, true);
      Simulator::Schedule(Seconds(w.stop), &Experiment::SetRadio, &exp, i, false);
    }
  }
  if (pcap) { phy.SetPcapDataLinkType(YansWifiPhyHelper::DLT_IEEE802_11_RADIO); phy.EnablePcapAll(output); }
  if (visualTrace) {
    exp.mobilityLog.open(output + "-mobility.csv");
    NS_ABORT_MSG_IF(!exp.mobilityLog, "Falha ao abrir trace visual");
    exp.mobilityLog << std::fixed << std::setprecision(6) << "time,node,active,x,y,z\n";
    exp.WriteScene(output, buildingEnabled);
    // Amostra inicial depois dos eventos de mobilidade/ativação em t=0.
    Simulator::ScheduleNow(&Experiment::SampleMobility, &exp);
  }
  Simulator::Schedule(Seconds(1), &Experiment::Generate, &exp);
  Simulator::Stop(Seconds(exp.finish)); Simulator::Run();
  exp.WriteSummary(output);
  for (auto socket : exp.sockets) socket->Close();
  Simulator::Destroy();
}
