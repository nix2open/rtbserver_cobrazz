#include "RequestInfoFiller.hpp"

#include <String/StringManip.hpp>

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
    parse_urlencoded(ParamMap& params, const String::SubString& body)
    {
      String::StringManip::SplitAmp splitter(body);
      String::SubString token;
      while (splitter.get_token(token))
      {
        String::SubString name;
        String::SubString value;
        String::StringManip::split('=', token, name, value);
        std::string key;
        std::string val;
        String::StringManip::mime_url_decode(name, key);
        String::StringManip::mime_url_decode(value, val);
        add_param(params, key, val);
      }
    }
  }

  void
  RequestInfoFiller::fill(ParamMap& params, const FCGI::HttpRequest& request)
  {
    params.clear();

    const HTTP::ParamList& args = request.params();
    for (HTTP::ParamList::const_iterator it = args.begin(); it != args.end(); ++it)
    {
      add_param(params, it->name, it->value);
    }

    if (request.method() == FCGI::HttpRequest::RM_POST)
    {
      const String::SubString body(
        request.body().data(), request.body().size());
      if (!body.empty())
      {
        parse_urlencoded(params, body);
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
