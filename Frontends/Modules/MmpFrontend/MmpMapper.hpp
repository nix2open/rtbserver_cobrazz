#pragma once

#include <string>

#include "CanonicalMmpEvent.hpp"

namespace AdServer::Mmp
{
  class Mapper
  {
  public:
    static CanonicalMmpEvent
    map_event(
      const ParamMap& params,
      const ConnectorConfig& connector,
      const CloudConfig* cloud);

    static std::string
    dedup_key(const CanonicalMmpEvent& event);
  };
}
