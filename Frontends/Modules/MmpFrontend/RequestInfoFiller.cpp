#include "RequestInfoFiller.hpp"

namespace AdServer::Mmp
{
  namespace
  {
    void
    add_param(ParamMap& params, const std::string& key, const std::string& value)
    {
      if (key.empty())
      {
        return;
      }
      auto it = params.find(key);
      if (it == params.end() || it->second.empty())
      {
        params[key] = value;
      }
    }

    void
    add_params(ParamMap& params, const HTTP::ParamList& args)
    {
      for (HTTP::ParamList::const_iterator it = args.begin();
        it != args.end(); ++it)
      {
        add_param(params, it->name, it->value);
      }
    }
  }

  void
  RequestInfoFiller::fill(ParamMap& params, const FCGI::HttpRequest& request)
  {
    params.clear();
    add_params(params, request.params());

    if (request.method() == FCGI::HttpRequest::RM_POST)
    {
      const std::string_view body = request.body();
      if (!body.empty())
      {
        HTTP::ParamList body_params;
        FCGI::HttpRequest::parse_params(body, body_params);
        add_params(params, body_params);
      }
    }
  }

  std::string
  RequestInfoFiller::raw_query(const FCGI::HttpRequest& request)
  {
    std::string out;
    const HTTP::ParamList& args = request.params();
    for (HTTP::ParamList::const_iterator it = args.begin(); it != args.end(); ++it)
    {
      if (!out.empty())
      {
        out.push_back('&');
      }
      out.append(it->name);
      out.push_back('=');
      out.append(it->value);
      if (out.size() > 4096)
      {
        out.resize(4096);
        break;
      }
    }
    return out;
  }
}
