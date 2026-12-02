// ============================================================================
// Atividade 3 - Uma RSU no cruzamento
//
// Ponto de partida: scratch/vanet-sumo.cc (Atividade 2), que por sua vez veio
// do ab-sem-fio.cc. Os trechos novos desta atividade estão marcados com [ATV3];
// [DESAFIO] marca o uso do activity.tcl.
//
// Execução (na raiz do ns-3):
//   ./ns3 run "scratch/vanet-rsu --traceFile=scratch/sumo/mobility.tcl --nVeiculos=42"
//   # desafio: clientes só enquanto o veículo existe no SUMO
//   ./ns3 run "scratch/vanet-rsu --traceFile=scratch/sumo/mobility.tcl --nVeiculos=42
//              --activityFile=scratch/sumo/activity.tcl"   (tudo em uma linha)
// ============================================================================

#include "ns3/applications-module.h"
#include "ns3/core-module.h"
#include "ns3/flow-monitor-module.h" // [ATV3] FlowMonitor (slide 26)
#include "ns3/internet-module.h"
#include "ns3/mobility-module.h"
#include "ns3/network-module.h"
#include "ns3/wifi-module.h"

#include <fstream>
#include <map>
#include <regex>

using namespace ns3;

// [DESAFIO] Lê o activity.tcl gerado pelo traceExporter. As linhas têm o formato
//   $ns_ at 4.0 "$g(2) start"; # SUMO-ID: fluxo_ol.1
//   $ns_ at 62.9 "$g(2) stop"; # SUMO-ID: fluxo_ol.1
// e devolvem, para cada id de nó, o instante em que o veículo entra e sai do SUMO.
std::map<uint32_t, std::pair<double, double>> LeActivity(const std::string &arquivo) {
  std::map<uint32_t, std::pair<double, double>> janelas;
  std::ifstream in(arquivo);
  NS_ABORT_MSG_IF(!in.is_open(), "Não foi possível abrir " << arquivo);
  std::regex re(R"(at\s+([0-9.eE+-]+)\s+"\$g\((\d+)\)\s+(start|stop))");
  std::string linha;
  std::smatch m;
  while (std::getline(in, linha)) {
    if (std::regex_search(linha, m, re)) {
      double t = std::stod(m[1]);
      uint32_t id = std::stoul(m[2]);
      if (m[3] == "start")
        janelas[id].first = t;
      else
        janelas[id].second = t;
    }
  }
  return janelas;
}

int main(int argc, char *argv[]) {
  std::string traceFile = "scratch/sumo/mobility.tcl";
  std::string activityFile = ""; // [DESAFIO] vazio = clientes ligados o tempo todo
  uint32_t nVeiculos = 42;
  double tFim = 120.0;
  double xCentro = 100.0; // [ATV3] junção C do cruzamento.net.xml (x=200, y=200)
  double yCentro = 0.0;
  double alcance = 100.0;
  bool porFluxo = false;
  // Saída do FlowMonitor dentro de scratch/sumo (o ./ns3 run roda na raiz do ns-3)
  std::string flowmonFile = "scratch/sumo/flowmon.xml";

  CommandLine cmd(__FILE__);
  cmd.AddValue("traceFile", "Trace ns-2 gerado pelo SUMO", traceFile);
  cmd.AddValue("activityFile", "activity.tcl do traceExporter (opcional, desafio)", activityFile);
  cmd.AddValue("nVeiculos", "Número de veículos no trace", nVeiculos);
  cmd.AddValue("tFim", "Fim da simulação (s)", tFim);
  cmd.AddValue("xCentro", "Posição x da RSU", xCentro);
  cmd.AddValue("yCentro", "Posição y da RSU", yCentro);
  cmd.AddValue("alcance", "Alcance do rádio (m)", alcance);
  cmd.AddValue("flowmonFile", "XML de saída do FlowMonitor", flowmonFile);
  cmd.AddValue("porFluxo", "Imprime PDR/atraso de cada fluxo", porFluxo);
  cmd.Parse(argc, argv);

  // Mesmo ajuste da Atividade 2: sem isso o ARP de quem começa fora de
  // alcance fica "morto" por 100 s e o veículo não fala com a RSU.
  Config::SetDefault("ns3::ArpCache::DeadTimeout", TimeValue(Seconds(1.0)));

  // [ATV3] Nós e mobilidade (slide 29)
  NodeContainer veiculos;
  veiculos.Create(nVeiculos); // ids 0..N-1: casam com o trace
  NodeContainer rsu;
  rsu.Create(1); // [ATV3] id N: fora do trace (criada DEPOIS dos veículos)

  Ns2MobilityHelper ns2(traceFile);
  ns2.Install();

  // [ATV3] A RSU não está no trace, então precisa de um modelo de mobilidade
  // próprio (o canal Wi-Fi exige um): fica parada no centro do cruzamento.
  MobilityHelper fixa;
  fixa.SetMobilityModel("ns3::ConstantPositionMobilityModel");
  fixa.Install(rsu);
  rsu.Get(0)->GetObject<MobilityModel>()->SetPosition(Vector(xCentro, yCentro, 0));

  NodeContainer todos(veiculos, rsu); // [ATV3] Wi-Fi, pilha IP e endereços em todos

  // Canal com alcance limitado (igual à Atividade 2)
  YansWifiChannelHelper canal;
  canal.SetPropagationDelay("ns3::ConstantSpeedPropagationDelayModel");
  canal.AddPropagationLoss("ns3::RangePropagationLossModel", "MaxRange",
                           DoubleValue(alcance));
  YansWifiPhyHelper phy;
  phy.SetChannel(canal.Create());

  // 802.11p ad hoc (igual ao ab-sem-fio.cc)
  WifiMacHelper mac;
  mac.SetType("ns3::AdhocWifiMac");
  WifiHelper wifi;
  wifi.SetStandard(WIFI_STANDARD_80211p);
  wifi.SetRemoteStationManager("ns3::ConstantRateWifiManager", "DataMode",
                               StringValue("OfdmRate6MbpsBW10MHz"), "ControlMode",
                               StringValue("OfdmRate6MbpsBW10MHz"));
  NetDeviceContainer devs = wifi.Install(phy, mac, todos);

  InternetStackHelper internet;
  internet.Install(todos);
  Ipv4AddressHelper ipv4;
  ipv4.SetBase("10.0.0.0", "255.0.0.0");
  Ipv4InterfaceContainer ifs = ipv4.Assign(devs);

  // [ATV3] Aplicações (slide 30): servidor na RSU, um cliente por veículo
  UdpEchoServerHelper servidor(9);
  ApplicationContainer srv = servidor.Install(rsu);
  srv.Start(Seconds(0.5));
  srv.Stop(Seconds(tFim));

  UdpEchoClientHelper cliente(ifs.GetAddress(nVeiculos), 9); // IP da RSU (último nó)
  cliente.SetAttribute("Interval", TimeValue(Seconds(1.0)));
  cliente.SetAttribute("MaxPackets", UintegerValue(static_cast<uint32_t>(tFim)));
  cliente.SetAttribute("PacketSize", UintegerValue(1024));

  if (activityFile.empty()) {
    // Versão dos slides: todos os clientes de 1 s até o fim. Veículos que ainda
    // não entraram ou já saíram do SUMO continuam transmitindo ("fantasmas"),
    // parados na ponta da via, longe da RSU -> derrubam a PDR.
    ApplicationContainer apps = cliente.Install(veiculos);
    apps.Start(Seconds(1.0));
    apps.Stop(Seconds(tFim));
  } else {
    // [DESAFIO] Cada cliente só fica ligado enquanto o veículo existe no SUMO
    auto janelas = LeActivity(activityFile);
    for (uint32_t i = 0; i < nVeiculos; ++i) {
      auto it = janelas.find(i);
      if (it == janelas.end())
        continue;
      double ini = std::max(it->second.first, 1.0); // servidor sobe em 0.5 s
      double fim = std::min(it->second.second, tFim);
      if (fim <= ini)
        continue;
      ApplicationContainer app = cliente.Install(veiculos.Get(i));
      app.Start(Seconds(ini));
      app.Stop(Seconds(fim));
    }
  }

  // [ATV3] FlowMonitor (slide 26)
  FlowMonitorHelper fmHelper;
  Ptr<FlowMonitor> monitor = fmHelper.InstallAll();

  Simulator::Stop(Seconds(tFim));
  Simulator::Run();

  monitor->CheckForLostPackets();
  Ptr<Ipv4FlowClassifier> classif = DynamicCast<Ipv4FlowClassifier>(fmHelper.GetClassifier());

  // [ATV3] Métricas (slide 27). O echo gera 2 fluxos por veículo (ida e volta);
  // para a PDR consideramos só a ida veículo -> RSU (porta de destino 9).
  double somaPdr = 0, somaAtraso = 0;
  uint64_t tx = 0, rx = 0;
  uint32_t nFluxos = 0, nFluxosComRx = 0;
  for (auto &[id, s] : monitor->GetFlowStats()) {
    Ipv4FlowClassifier::FiveTuple t = classif->FindFlow(id);
    if (t.destinationPort != 9)
      continue; // ignora as respostas RSU -> veículo
    double pdr = s.txPackets ? 100.0 * s.rxPackets / s.txPackets : 0;
    double atraso = s.rxPackets ? s.delaySum.GetSeconds() / s.rxPackets : 0;
    if (porFluxo)
      std::cout << "Fluxo " << id << " " << t.sourceAddress << " -> " << t.destinationAddress
                << " tx=" << s.txPackets << " rx=" << s.rxPackets << " PDR=" << pdr
                << "% atraso=" << atraso * 1000 << " ms\n";
    somaPdr += pdr;
    nFluxos++;
    if (s.rxPackets) {
      somaAtraso += atraso;
      nFluxosComRx++;
    }
    tx += s.txPackets;
    rx += s.rxPackets;
  }
  double pdrMedia = nFluxos ? somaPdr / nFluxos : 0;
  double pdrAgregada = tx ? 100.0 * rx / tx : 0;
  double atrasoMedio = nFluxosComRx ? 1000 * somaAtraso / nFluxosComRx : 0;

  // Linha fixa, fácil de extrair com grep/awk no script da Atividade 3
  std::cout << "RESUMO nVeiculos=" << nVeiculos << " fluxos=" << nFluxos << " tx=" << tx
            << " rx=" << rx << " PDR_media=" << pdrMedia << " PDR_agregada=" << pdrAgregada
            << " atraso_ms=" << atrasoMedio << std::endl;

  monitor->SerializeToXmlFile(flowmonFile, true, true);
  Simulator::Destroy();
  return 0;
}
