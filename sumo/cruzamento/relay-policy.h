#pragma once
#include "ns3/box.h"
#include "ns3/vector.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace cruzamento {
// Coordenadas cartesianas do trace original. Y cresce para o norte.
inline ns3::Box BuildingBox() { return ns3::Box(65, 90, -28, -7, 0, 15); }
inline ns3::Vector RsuPosition() { return ns3::Vector(78, -42, 3); }
inline constexpr uint32_t RsuStation = 100000;
inline constexpr double MaxFreshness = 0.9; // atualização a cada segundo

// Interseção segmento/caixa pelo método dos slabs, incluindo tangência.
inline bool Intersects(ns3::Vector a, ns3::Vector b, const ns3::Box& box) {
  double lo = 0, hi = 1;
  const double p[] = {a.x, a.y, a.z}, q[] = {b.x, b.y, b.z};
  const double mn[] = {box.xMin, box.yMin, box.zMin};
  const double mx[] = {box.xMax, box.yMax, box.zMax};
  for (int i = 0; i < 3; ++i) {
    double d = q[i] - p[i];
    if (std::abs(d) < 1e-12) {
      if (p[i] < mn[i] || p[i] > mx[i]) return false;
    } else {
      double t0 = (mn[i] - p[i]) / d, t1 = (mx[i] - p[i]) / d;
      if (t0 > t1) std::swap(t0, t1);
      lo = std::max(lo, t0); hi = std::min(hi, t1);
      if (lo > hi) return false;
    }
  }
  return true;
}
inline bool Shadow(ns3::Vector p) { return Intersects(RsuPosition(), p, BuildingBox()); }
inline bool HorizontalRegion(ns3::Vector p) {
  return std::abs(p.y) <= 4 && std::abs(p.x - 100) <= 120;
}
// Parado/quase parado: a velocidade não fornece uma previsão de entrada útil.
// Procura a sombra ao longo da própria via nos dois sentidos, até near metros.
// A resolução espacial é 25 cm, incluindo o limite near na última amostra.
inline double StationaryEntryDistance(ns3::Vector p, double near) {
  if (!HorizontalRegion(p) || Shadow(p) || !std::isfinite(near) || near <= 0)
    return std::numeric_limits<double>::infinity();
  double distance = 0;
  while (distance < near) {
    distance = std::min(distance + 0.25, near);
    for (double direction : {-1.0, 1.0}) {
      ns3::Vector point(p.x + direction*distance, p.y, p.z);
      if (HorizontalRegion(point) && Shadow(point)) return distance;
    }
  }
  return std::numeric_limits<double>::infinity();
}
// Usa somente posição/velocidade próprias e mapa estático, sem posições de vizinhos.
// Resultado: distância até a sombra (geométrica se parado, prevista se movendo).
// Infinito significa inelegível. near também limita os candidatos parados.
inline double EntryDistance(ns3::Vector p, ns3::Vector v, double near = 35,
                            double horizon = 6) {
  if (!HorizontalRegion(p) || Shadow(p))
    return std::numeric_limits<double>::infinity();
  const double speed = std::hypot(v.x, v.y);
  if (speed < 0.5) return StationaryEntryDistance(p, near);
  if (std::abs(v.x) < 0.5 ||
      std::abs(v.y) > 0.25 * std::abs(v.x))
    return std::numeric_limits<double>::infinity();
  for (double t = 0.05; t <= horizon + 1e-9; t += 0.05) {
    ns3::Vector future(p.x + v.x*t, p.y + v.y*t, p.z);
    if (speed*t > near) break;
    if (HorizontalRegion(future) && Shadow(future)) return speed*t;
  }
  return std::numeric_limits<double>::infinity();
}
} // namespace cruzamento
