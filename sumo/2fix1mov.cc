#include "ns3/command-line.h"
#include "ns3/config.h"
#include "ns3/applications-module.h"
#include "ns3/core-module.h"
#include "ns3/internet-module.h"
#include "ns3/gnuplot.h"
#include "ns3/ipv4-address-helper.h"
#include "ns3/log.h"
#include "ns3/mobility-helper.h"
#include "ns3/mobility-model.h"
#include "ns3/mobility-module.h"
#include "ns3/network-module.h"
#include "ns3/on-off-helper.h"
#include "ns3/packet-socket-address.h"
#include "ns3/packet-socket-helper.h"
#include "ns3/string.h"
#include "ns3/uinteger.h"
#include "ns3/wifi-module.h"
#include "ns3/yans-wifi-channel.h"
#include "ns3/yans-wifi-helper.h"

using namespace ns3;

// Imprime quando o carro se associa / perde a associação com um AP
static void Associou(std::string context, Mac48Address ap) {
  std::cout << "t=" << Simulator::Now().GetSeconds()
            << "s carro ASSOCIOU ao AP " << ap << std::endl;
}

static void Desassociou(std::string context, Mac48Address ap) {
  std::cout << "t=" << Simulator::Now().GetSeconds()
            << "s carro PERDEU associacao com AP " << ap << std::endl;
}

int main(int argc, char *argv[]) {
  LogComponentEnable("UdpEchoClientApplication", LOG_LEVEL_INFO);
  LogComponentEnable("UdpEchoServerApplication", LOG_LEVEL_INFO);

  CommandLine cmd(__FILE__);
  cmd.Parse(argc, argv);

  NodeContainer carro;
  carro.Create(1);

  NodeContainer pontosDeConexao;
  pontosDeConexao.Create(2);

  YansWifiChannelHelper channel = YansWifiChannelHelper::Default();
  channel.SetPropagationDelay("ns3::ConstantSpeedPropagationDelayModel");
  channel.AddPropagationLoss(
      "ns3::RangePropagationLossModel", "MaxRange",
      DoubleValue(50.0)); // Definindo o alcance máximo para 50 metros

  YansWifiPhyHelper phy;
  phy.SetChannel(channel.Create());

  WifiHelper wifi;
  // O padrão do WifiHelper é 802.11ax, e o AARF só suporta padrões
  // legados (sem taxas HT/VHT/HE), então fixamos o 802.11g.
  wifi.SetStandard(WIFI_STANDARD_80211g);
  wifi.SetRemoteStationManager("ns3::AarfWifiManager");

  WifiMacHelper mac;
  Ssid ssid = Ssid("ns-3-ssid");
  mac.SetType("ns3::StaWifiMac", "Ssid", SsidValue(ssid), "ActiveProbing",
              BooleanValue(false));

  NetDeviceContainer staDevices;
  staDevices = wifi.Install(phy, mac, carro);

  mac.SetType("ns3::ApWifiMac", "Ssid", SsidValue(ssid));

  NetDeviceContainer apDevices;
  apDevices = wifi.Install(phy, mac, pontosDeConexao);

  MobilityHelper mobility;
  mobility.SetMobilityModel("ns3::ConstantVelocityMobilityModel");
  mobility.Install(carro);

  Ptr<ConstantVelocityMobilityModel> mobC =
      carro.Get(0)->GetObject<ConstantVelocityMobilityModel>();
  mobC->SetPosition(Vector(0, 30, 0));
  mobC->SetVelocity(Vector(10, 0, 0));

  mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
  mobility.Install(pontosDeConexao);

  Ptr<ConstantPositionMobilityModel> mobA =
      pontosDeConexao.Get(0)->GetObject<ConstantPositionMobilityModel>();
  mobA->SetPosition(Vector(0, 0, 0));

  mobA = pontosDeConexao.Get(1)->GetObject<ConstantPositionMobilityModel>();
  mobA->SetPosition(Vector(80, 0, 0));

  // Pilha IP em todos os nós (carro: 10.1.1.1, AP0: 10.1.1.2, AP1: 10.1.1.3)
  InternetStackHelper internet;
  internet.Install(carro);
  internet.Install(pontosDeConexao);

  Ipv4AddressHelper ipv4;
  ipv4.SetBase("10.1.1.0", "255.255.255.0");
  Ipv4InterfaceContainer staIf = ipv4.Assign(staDevices);
  Ipv4InterfaceContainer apIf = ipv4.Assign(apDevices);

  // Servidor UDP echo em cada ponto de conexão
  UdpEchoServerHelper echoServer(9);
  ApplicationContainer serverApps = echoServer.Install(pontosDeConexao);
  serverApps.Start(Seconds(0.5));
  serverApps.Stop(Seconds(10.0));

  // O carro manda um pacote a cada 0,5 s para cada AP. Só responde o AP
  // ao qual ele está associado no momento.
  for (uint32_t i = 0; i < pontosDeConexao.GetN(); ++i) {
    UdpEchoClientHelper echoClient(apIf.GetAddress(i), 9);
    echoClient.SetAttribute("MaxPackets", UintegerValue(100));
    echoClient.SetAttribute("Interval", TimeValue(Seconds(0.5)));
    echoClient.SetAttribute("PacketSize", UintegerValue(512));

    ApplicationContainer clientApps = echoClient.Install(carro.Get(0));
    clientApps.Start(Seconds(1.0));
    clientApps.Stop(Seconds(10.0));
  }

  Config::Connect("/NodeList/*/DeviceList/*/$ns3::WifiNetDevice/Mac/$ns3::StaWifiMac/Assoc",
                  MakeCallback(&Associou));
  Config::Connect("/NodeList/*/DeviceList/*/$ns3::WifiNetDevice/Mac/$ns3::StaWifiMac/DeAssoc",
                  MakeCallback(&Desassociou));

  Simulator::Stop(Seconds(10.0));

  Simulator::Run();
  Simulator::Destroy();

  return 0;
}
