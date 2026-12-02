// ============================================================================
// Atividade 2 - Veículos do SUMO no ns-3
//
// Ponto de partida: scratch/ab-sem-fio.cc (copiado; o original não foi alterado).
// Os trechos alterados/adicionados estão marcados com [ATV2].
//
// Execução (na raiz do ns-3):
//   ./ns3 run "scratch/vanet-sumo --traceFile=scratch/sumo/mobility.tcl --nVeiculos=42"
// ============================================================================

#include "ns3/applications-module.h"
#include "ns3/core-module.h"
#include "ns3/internet-module.h"
#include "ns3/log.h"
#include "ns3/mobility-module.h" // [ATV2] já incluído no original; traz o Ns2MobilityHelper
#include "ns3/netanim-module.h"
#include "ns3/network-module.h"
#include "ns3/wifi-module.h"

using namespace ns3;
using namespace std;

//   veículo 0 (cliente)  <--- 802.11p ad hoc, alcance 100 m --->  veículo 1 (servidor)
//   [ATV2] as posições agora vêm do trace do SUMO, não mais fixas em 0 e 50 m.

// [ATV2] Trace sink do CourseChange (slide 25). Cada "setdest" do trace dispara
// um CourseChange, por isso ligamos apenas aos nós 0 e 1 (o trace tem ~20 mil).
void CourseChange(std::string context, Ptr<const MobilityModel> m) {
  Vector p = m->GetPosition();
  std::cout << Simulator::Now().GetSeconds() << "s " << context
            << " x=" << p.x << " y=" << p.y << std::endl;
}

// [ATV2] Auxiliar para a discussão: imprime a distância entre os veículos 0 e 1
// a cada 1 s, para conferir quando estão a menos de 100 m (dentro do alcance).
void ImprimeDistancia(Ptr<Node> a, Ptr<Node> b) {
  Ptr<MobilityModel> ma = a->GetObject<MobilityModel>();
  Ptr<MobilityModel> mb = b->GetObject<MobilityModel>();
  double d = ma->GetDistanceFrom(mb);
  std::cout << "t=" << Simulator::Now().GetSeconds() << "s distancia(0,1)=" << d
            << " m" << (d <= 100.0 ? "  [EM ALCANCE]" : "  [fora de alcance]")
            << std::endl;
  Simulator::Schedule(Seconds(1.0), &ImprimeDistancia, a, b);
}

int main(int argc, char *argv[]) {
  PacketMetadata::Enable();
  Time::SetResolution(Time::NS);
  LogComponentEnable("UdpEchoClientApplication", LOG_LEVEL_INFO);
  LogComponentEnable("UdpEchoServerApplication", LOG_LEVEL_INFO);

  // [ATV2] Parâmetros por linha de comando (slide 20): arquivo de trace e
  // número de veículos do trace (grep -o 'node_([0-9]*)' mobility.tcl | sort -u | wc -l)
  std::string traceFile = "scratch/sumo/mobility.tcl";
  uint32_t nVeiculos = 42;
  double tFim = 120.0; // [ATV2] = <end> do .sumocfg; não passar do fim do trace
  bool verCourseChange = false;

  CommandLine cmd(__FILE__);
  cmd.AddValue("traceFile", "Trace ns-2 gerado pelo SUMO", traceFile);
  cmd.AddValue("nVeiculos", "Número de veículos no trace", nVeiculos);
  cmd.AddValue("tFim", "Fim da simulação (s)", tFim);
  cmd.AddValue("verCourseChange", "Imprime os CourseChange dos nós 0 e 1", verCourseChange);
  cmd.Parse(argc, argv);

  // [ATV2] IMPORTANTE (não está nos slides): os veículos começam fora de alcance,
  // então as requisições ARP do veículo 0 falham. Por padrão o ns-3 marca a
  // entrada ARP como "morta" por 100 s (ArpCache::DeadTimeout) e descarta tudo
  // nesse período -> nenhum echo chegaria, mesmo com os carros lado a lado.
  // Com 1 s, o ARP é retentado logo e as respostas aparecem quando entram em alcance.
  Config::SetDefault("ns3::ArpCache::DeadTimeout", TimeValue(Seconds(1.0)));

  // [ATV2] Antes eram 2 nós; agora um nó por veículo do trace.
  // Os veículos são criados PRIMEIRO para receberem os ids 0..N-1,
  // que o Ns2MobilityHelper casa com $node_(0)..$node_(N-1).
  NodeContainer nodes;
  nodes.Create(nVeiculos);

  // [ATV2] Mobilidade do SUMO no lugar do ConstantPositionMobilityModel.
  // O helper instala um ConstantVelocityMobilityModel em cada nó do trace.
  Ns2MobilityHelper ns2 = Ns2MobilityHelper(traceFile);
  ns2.Install();

  // [ATV2] Original: YansWifiChannelHelper::Default() (sem limite de alcance).
  // Agora o alcance é cortado em 100 m com RangePropagationLossModel,
  // como no 2fix1mov.cc (lá eram 50 m).
  YansWifiChannelHelper wifChHelper;
  wifChHelper.SetPropagationDelay("ns3::ConstantSpeedPropagationDelayModel");
  wifChHelper.AddPropagationLoss("ns3::RangePropagationLossModel", "MaxRange",
                                 DoubleValue(100.0));
  Ptr<YansWifiChannel> wifiChannel = wifChHelper.Create();

  YansWifiPhyHelper wifiPhyLayer;
  wifiPhyLayer.SetChannel(wifiChannel);

  wifiPhyLayer.SetPcapDataLinkType(YansWifiPhyHelper::DLT_IEEE802_11);

  // O módulo "wave" foi removido do ns-3; o 802.11p agora é configurado
  // direto pelo WifiHelper, com MAC ad hoc (sem AP).
  WifiMacHelper wifi80211pMac;
  wifi80211pMac.SetType("ns3::AdhocWifiMac");
  WifiHelper wifi80211p;
  wifi80211p.SetStandard(WIFI_STANDARD_80211p);
  wifi80211p.SetRemoteStationManager("ns3::ConstantRateWifiManager", "DataMode",
                                     StringValue("OfdmRate6MbpsBW10MHz"),
                                     "ControlMode",
                                     StringValue("OfdmRate6MbpsBW10MHz"));

  NetDeviceContainer netDevContainer =
      wifi80211p.Install(wifiPhyLayer, wifi80211pMac, nodes);

  InternetStackHelper internetStackHelper;
  internetStackHelper.Install(nodes);

  Ipv4AddressHelper ipv4;
  ipv4.SetBase("10.0.0.0", "255.0.0.0");
  Ipv4InterfaceContainer a = ipv4.Assign(netDevContainer);

  // [ATV2] REMOVIDO o bloco do ConstantPositionMobilityModel do original
  // (posições fixas em x=0 e x=50); quem posiciona os nós agora é o trace.

  UdpEchoServerHelper echoServer(9);

  ApplicationContainer serverApps = echoServer.Install(nodes.Get(1));
  serverApps.Start(Seconds(0.5));  // [ATV2] era 1.0
  serverApps.Stop(Seconds(tFim));  // [ATV2] era 10.0

  // [ATV2] Veículo 0 envia 1 pacote/s ao veículo 1 durante todo o trace
  UdpEchoClientHelper echoClient(a.GetAddress(1), 9);
  echoClient.SetAttribute("MaxPackets", UintegerValue(static_cast<uint32_t>(tFim))); // era 5
  echoClient.SetAttribute("Interval", TimeValue(Seconds(1.0)));
  echoClient.SetAttribute("PacketSize", UintegerValue(1024));

  ApplicationContainer clientApps = echoClient.Install(nodes.Get(0));
  clientApps.Start(Seconds(1.0)); // [ATV2] era 2.0
  clientApps.Stop(Seconds(tFim)); // [ATV2] era 10.0

  // [ATV2] Tracing do movimento (slide 25), opcional para não poluir a saída
  if (verCourseChange) {
    Config::Connect("/NodeList/0/$ns3::MobilityModel/CourseChange",
                    MakeCallback(&CourseChange));
    Config::Connect("/NodeList/1/$ns3::MobilityModel/CourseChange",
                    MakeCallback(&CourseChange));
  }
  // [ATV2] Distância 0-1 a cada segundo, para comparar com as respostas do echo
  Simulator::Schedule(Seconds(1.0), &ImprimeDistancia, nodes.Get(0), nodes.Get(1));

  Simulator::Stop(Seconds(tFim)); // [ATV2] era 10.0; não passa do fim do trace
  Simulator::Run();
  Simulator::Destroy();

  return 0;
}
