#include "../sumo/cruzamento/relay-policy.h"
#include <iostream>
#include <stdexcept>
using namespace cruzamento;
using ns3::Vector;
void Check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
int main() {
  Check(Shadow(Vector(75,-1.6,1.5)), "RSU -> rua horizontal deve atravessar predio");
  Check(!Shadow(Vector(20,-1.6,1.5)), "aproximacao oeste deve ter visada");
  Check(!Intersects(Vector(20,-1.6,1.5), Vector(90,-1.6,1.5), BuildingBox()),
        "relay pela rua deve contornar predio");
  Check(!Intersects(Vector(75,-50,20), Vector(75,10,20), BuildingBox()), "enlace acima do telhado");
  Check(Intersects(Vector(65,-50,3), Vector(65,10,3), BuildingBox()), "tangencia");
  Check(std::isfinite(EntryDistance(Vector(20,-1.6,1.5), Vector(10,0,0))), "aproximando");
  Check(!std::isfinite(EntryDistance(Vector(20,-1.6,1.5), Vector(-10,0,0))), "afastando");
  Check(!std::isfinite(EntryDistance(Vector(-90,-1.6,1.5), Vector(10,0,0))), "longe");
  Check(std::isfinite(EntryDistance(Vector(20,-1.6,1.5), Vector(0,0,0))), "parado proximo deve retransmitir");
  Check(std::isfinite(EntryDistance(Vector(130,-1.6,1.5), Vector(0,0,0))), "parado a leste da sombra");
  Check(!std::isfinite(EntryDistance(Vector(0,-1.6,1.5), Vector(0,0,0))), "parado distante continua excluido");
  Check(!std::isfinite(EntryDistance(Vector(75,-1.6,1.5), Vector(0,0,0))), "parado na sombra continua excluido");
  Check(!std::isfinite(EntryDistance(Vector(98.4,20,1.5), Vector(0,0,0))), "parado fora da via horizontal");
  Check(!std::isfinite(EntryDistance(Vector(39.281,-1.6,1.5), Vector(0,0,0), 1)), "near limita carro parado");
  Check(std::isfinite(EntryDistance(Vector(39.281,-1.6,1.5), Vector(0,0,0), 2, .01)), "parado independe de horizonte temporal");
  for (auto v : {Vector(0,0,0), Vector(.01,0,0), Vector(.14,0,0), Vector(-.14,0,0)})
    Check(std::isfinite(EntryDistance(Vector(39.281,-1.6,1.5), v)), "fila parada ou rastejando continua elegivel");
  Check(std::isfinite(EntryDistance(Vector(20,-1.6,1.5), Vector(10,0,0))) &&
        std::isfinite(EntryDistance(Vector(20,-1.6,1.5), Vector(0,0,0))), "parar durante backoff nao cancela elegibilidade");
  Check(!std::isfinite(EntryDistance(Vector(20,-1.6,1.5), Vector(0,1,0))), "movimento vertical continua excluido");
  Check(!std::isfinite(EntryDistance(Vector(75,-1.6,1.5), Vector(10,0,0))), "ja na sombra");
  Check(!std::isfinite(EntryDistance(Vector(98.4,20,1.5), Vector(0,-10,0))), "via vertical");
  Check(std::isfinite(EntryDistance(Vector(130,-1.6,1.5), Vector(-10,0,0))), "aproximacao leste");
  std::cout << "Geometria, selecao direcional e retransmissao em fila parada: OK\n";
}
