#pragma once

#include <string>

#include <HTTP/Http.hpp>

#include "CanonicalMmpEvent.hpp"

namespace AdServer::Mmp
{
  class RequestInfoFiller
  {
  public:
    static void
    fill(ParamMap& params, const FCGI::HttpRequest& request);

    static std::string
    raw_query(const FCGI::HttpRequest& request);
  };
}
