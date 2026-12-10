#include "MmpConfig.hpp"

#include <fstream>
#include <sstream>
#include <sys/stat.h>

namespace AdServer::Mmp
{
  namespace
  {
    const char CONNECTORS_FILE[] = "/opt/foros/server/etc/mmp/connectors.json";
    const char CLOUDS_FILE[] = "/opt/foros/server/etc/mmp/clouds.json";

    std::uint64_t
    file_mtime_ns_(const char* path) noexcept
    {
      struct stat st;
      if (::stat(path, &st) != 0)
      {
        return 0;
      }
#if defined(__APPLE__)
      return static_cast<std::uint64_t>(st.st_mtime) * 1000000000ULL +
        static_cast<std::uint64_t>(st.st_mtimespec.tv_nsec);
#else
      return static_cast<std::uint64_t>(st.st_mtim.tv_sec) * 1000000000ULL +
        static_cast<std::uint64_t>(st.st_mtim.tv_nsec);
#endif
    }

    FieldMapping
    map_from(
      std::initializer_list<const char*> from,
      const char* type = "string",
      const char* def = "",
      std::initializer_list<const char*> transforms = {})
    {
      FieldMapping m;
      for (const char* f : from)
      {
        m.from.emplace_back(f);
      }
      m.type = type;
      m.default_value = def;
      for (const char* t : transforms)
      {
        m.transform.emplace_back(t);
      }
      return m;
    }

    FieldMapping
    map_const(const char* value)
    {
      FieldMapping m;
      m.type = "const";
      m.const_value = value;
      return m;
    }

    FieldMapping
    map_enum_bool(
      const char* from,
      std::initializer_list<const char*> true_values)
    {
      FieldMapping m;
      m.from.emplace_back(from);
      m.type = "enum_bool";
      for (const char* t : true_values)
      {
        m.true_values.emplace_back(t);
      }
      return m;
    }

    // Minimal cloud JSON: look for "cloud_id_key": { ... "enabled": true ... }
    bool
    extract_bool_field(const std::string& obj, const char* key, bool def)
    {
      const std::string needle = std::string("\"") + key + "\"";
      const auto pos = obj.find(needle);
      if (pos == std::string::npos)
      {
        return def;
      }
      const auto colon = obj.find(':', pos + needle.size());
      if (colon == std::string::npos)
      {
        return def;
      }
      auto i = colon + 1;
      while (i < obj.size() && (obj[i] == ' ' || obj[i] == '\t' || obj[i] == '\n'))
      {
        ++i;
      }
      if (obj.compare(i, 4, "true") == 0)
      {
        return true;
      }
      if (obj.compare(i, 5, "false") == 0)
      {
        return false;
      }
      return def;
    }

    unsigned
    extract_uint_field(const std::string& obj, const char* key, unsigned def)
    {
      const std::string needle = std::string("\"") + key + "\"";
      const auto pos = obj.find(needle);
      if (pos == std::string::npos)
      {
        return def;
      }
      const auto colon = obj.find(':', pos + needle.size());
      if (colon == std::string::npos)
      {
        return def;
      }
      return static_cast<unsigned>(std::strtoul(obj.c_str() + colon + 1, nullptr, 10));
    }
  }

  Config::Config()
  {
    load_builtin_connectors_(connectors_);
    CloudConfig example;
    example.enabled = true;
    clouds_["example_cloud"] = std::make_shared<const CloudConfig>(example);
    reload_if_needed();
  }

  void
  Config::load_builtin_connectors_(ConnectorMap& out) const
  {
    {
      auto c = std::make_shared<ConnectorConfig>();
      c->mmp_id = 1;
      c->name = "appsflyer";
      c->mapping["event_time"] = map_from({"ts_event"}, "unix_seconds");
      c->mapping["install_time"] = map_from({"ts_install"}, "unix_seconds");
      c->mapping["event_name"] = map_from({"event_name"}, "string", "install");
      c->mapping["event_value"] = map_from({"event_value"});
      c->mapping["ip"] = map_from({"ip"});
      c->mapping["app_id"] = map_from({"app_id"});
      c->mapping["app_name"] = map_from({"app_name"});
      c->mapping["idfa"] = map_from({"idfa"}, "string", "", {"lower", "strip"});
      c->mapping["gaid"] =
        map_from({"gaid", "advertisers_id"}, "string", "", {"lower", "strip"});
      c->mapping["click_id"] = map_from({"click_id"});
      c->mapping["site_id_ext"] = map_from({"site_id"});
      c->mapping["is_impression_based"] =
        map_enum_bool("is_imp", {"1", "true", "impression", "view"});
      c->mapping["campaign_name"] = map_from({"campaign_name"});
      c->mapping["campaign_id_ext"] = map_from({"campaign_id"});
      c->mapping["advertising_id"] = map_from({"advertisers_id"});
      c->mapping["is_organic"] = map_from({"is_organic"}, "bool01");
      c->mapping["is_retargeting"] = map_from({"is_ret"}, "bool01");
      c->mapping["lang"] = map_from({"lang"});
      c->mapping["revenue"] = map_from({"revenue"}, "decimal");
      c->mapping["currency"] = map_from({"currency"}, "string", "", {"upper"});
      c->mapping["is_rejected"] = map_from({"is-rejected"}, "bool01");
      c->mapping["blocked_reason"] = map_from({"blocked-reason"});
      c->mapping["blocked_sub_reason"] = map_from({"blocked-sub-reason"});
      c->mapping["blocked_reason_value"] = map_from({"blocked-reason-value"});
      c->mapping["os"] = map_from({"os"}, "string", "", {"lower"});
      c->mapping["wifi"] = map_from({"wifi"});
      out[1] = c;
    }

    {
      auto c = std::make_shared<ConnectorConfig>();
      c->mmp_id = 2;
      c->name = "adjust";
      c->mapping["event_time"] = map_from({"ts_event"}, "unix_seconds");
      c->mapping["install_time"] = map_from({"ts_install"}, "unix_seconds");
      c->mapping["event_name"] = map_from({"event_name"}, "string", "install");
      c->mapping["ip"] = map_from({"ip"});
      c->mapping["app_id"] = map_from({"app_id"});
      c->mapping["app_name"] = map_from({"app_name"});
      c->mapping["idfa"] = map_from({"idfa"}, "string", "", {"lower", "strip"});
      c->mapping["gaid"] = map_from({"gaid"}, "string", "", {"lower", "strip"});
      c->mapping["click_id"] = map_from({"click_id"});
      c->mapping["is_impression_based"] = map_from({"is_imp"}, "bool01");
      c->mapping["is_attributed"] = map_from({"is_attributed"}, "bool01");
      c->mapping["campaign_name"] = map_from({"campaign_name"});
      c->mapping["is_retargeting"] = map_from({"is_reattr"}, "bool01");
      c->mapping["lang"] = map_from({"lang"});
      c->mapping["revenue"] = map_from({"revenue"}, "decimal");
      c->mapping["currency"] = map_from({"currency"}, "string", "", {"upper"});
      c->mapping["blocked_reason"] = map_from({"blocked-reason"});
      c->mapping["os"] = map_from({"os"}, "string", "", {"lower"});
      out[2] = c;
    }

    {
      auto c = std::make_shared<ConnectorConfig>();
      c->mmp_id = 3;
      c->name = "appmetrica";
      c->always_200_after_parse = true;
      c->success_http_status = 200;
      c->mapping["event_time"] = map_from({"ts_event"}, "unix_seconds");
      c->mapping["install_time"] = map_from({"ts_install"}, "unix_seconds");
      c->mapping["event_name"] = map_from({"event_name"}, "string", "install");
      c->mapping["event_value"] = map_from({"event_value"});
      c->mapping["transaction_id"] = map_from({"transaction_id"});
      c->mapping["ip"] = map_from({"ip"});
      c->mapping["app_id"] = map_from({"app_id"});
      c->mapping["app_name"] = map_from({"app_name", "app_id"});
      c->mapping["idfa"] = map_from({"idfa"}, "string", "", {"lower", "strip"});
      c->mapping["gaid"] = map_from({"gaid"}, "string", "", {"lower", "strip"});
      c->mapping["oaid"] = map_from({"oaid"}, "string", "", {"lower", "strip"});
      c->mapping["click_id"] = map_from({"click_id"});
      c->mapping["is_impression_based"] = map_enum_bool("is_imp", {"impression"});
      c->mapping["match_type"] = map_from({"match_type"});
      c->mapping["os"] = map_from({"os"}, "string", "", {"lower"});
      c->mapping["lang"] = map_from({"lang"});
      c->mapping["is_attributed"] = map_const("1");
      c->mapping["revenue"] = map_from({"revenue"}, "decimal");
      c->mapping["currency"] = map_from({"currency"}, "string", "", {"upper"});
      out[3] = c;
    }

    {
      auto c = std::make_shared<ConnectorConfig>();
      c->mmp_id = 4;
      c->name = "mytracker";
      c->mapping["event_time"] = map_from({"ts_event"}, "unix_seconds");
      c->mapping["install_time"] = map_from({"ts_install"}, "unix_seconds");
      c->mapping["event_name"] = map_from({"event_name"}, "string", "install");
      c->mapping["event_value"] = map_from({"event_value"});
      c->mapping["ip"] = map_from({"ip"});
      c->mapping["app_id"] = map_from({"app_id"});
      c->mapping["idfa"] = map_from({"idfa"}, "string", "", {"lower", "strip"});
      c->mapping["gaid"] = map_from({"gaid"}, "string", "", {"lower", "strip"});
      c->mapping["click_id"] = map_from({"click_id"});
      c->mapping["is_impression_based"] = map_from({"is_imp"}, "bool01");
      c->mapping["is_attributed"] = map_from({"is_attributed"}, "bool01");
      c->mapping["revenue"] = map_from({"revenue"}, "decimal");
      c->mapping["currency"] = map_from({"currency"}, "string", "", {"upper"});
      c->mapping["os"] = map_from({"os"}, "string", "", {"lower"});
      c->mapping["wifi"] = map_from({"wifi"});
      out[4] = c;
    }
  }

  bool
  Config::load_connectors_file_(const char* /*path*/, ConnectorMap& /*out*/) const noexcept
  {
    // Builtin connectors cover AF/Adjust/AM/MyTracker query keys.
    // Full nested JSON reload can be added later; keep last good / builtin.
    return false;
  }

  bool
  Config::load_clouds_file_(const char* path, CloudMap& out) const noexcept
  {
    std::ifstream in(path);
    if (!in)
    {
      return false;
    }
    std::ostringstream buf;
    buf << in.rdbuf();
    const std::string text = buf.str();

    // Parse objects under "clouds": { "id": { ... }, ... }
    const auto clouds_pos = text.find("\"clouds\"");
    if (clouds_pos == std::string::npos)
    {
      return false;
    }
    const auto brace = text.find('{', clouds_pos);
    if (brace == std::string::npos)
    {
      return false;
    }

    CloudMap parsed;
    std::size_t i = brace + 1;
    while (i < text.size())
    {
      while (i < text.size() && text[i] != '"' && text[i] != '}')
      {
        ++i;
      }
      if (i >= text.size() || text[i] == '}')
      {
        break;
      }
      const auto key_start = ++i;
      while (i < text.size() && text[i] != '"')
      {
        ++i;
      }
      if (i >= text.size())
      {
        break;
      }
      const std::string cloud_id = text.substr(key_start, i - key_start);
      ++i;
      const auto obj_start = text.find('{', i);
      if (obj_start == std::string::npos)
      {
        break;
      }
      int depth = 0;
      std::size_t j = obj_start;
      for (; j < text.size(); ++j)
      {
        if (text[j] == '{')
        {
          ++depth;
        }
        else if (text[j] == '}')
        {
          --depth;
          if (depth == 0)
          {
            break;
          }
        }
      }
      if (j >= text.size())
      {
        break;
      }
      const std::string obj = text.substr(obj_start, j - obj_start + 1);
      auto cloud = std::make_shared<CloudConfig>();
      cloud->enabled = extract_bool_field(obj, "enabled", true);
      cloud->adv_account_id = extract_uint_field(obj, "adv_account_id", 0);
      cloud->accept_organic = extract_bool_field(obj, "accept_organic", false);
      cloud->accept_rejected = extract_bool_field(obj, "accept_rejected", false);
      cloud->accept_unattributed =
        extract_bool_field(obj, "accept_unattributed", false);
      cloud->accept_retargeting =
        extract_bool_field(obj, "accept_retargeting", true);
      cloud->allow_ifa_fallback =
        extract_bool_field(obj, "allow_ifa_fallback", false);
      cloud->click_ttl_days = extract_uint_field(obj, "click_ttl_days", 7);
      parsed[cloud_id] = cloud;
      i = j + 1;
    }

    if (parsed.empty())
    {
      return false;
    }
    out.swap(parsed);
    return true;
  }

  void
  Config::reload_if_needed() noexcept
  {
    const std::uint64_t c_mtime = file_mtime_ns_(CONNECTORS_FILE);
    const std::uint64_t clouds_mtime = file_mtime_ns_(CLOUDS_FILE);

    std::lock_guard<std::mutex> lock(mutex_);
    if (c_mtime != 0 && c_mtime != connectors_mtime_ns_)
    {
      ConnectorMap next;
      load_builtin_connectors_(next);
      // Prefer builtin; file overlay reserved.
      connectors_.swap(next);
      connectors_mtime_ns_ = c_mtime;
    }

    if (clouds_mtime != 0 && clouds_mtime != clouds_mtime_ns_)
    {
      CloudMap next;
      if (load_clouds_file_(CLOUDS_FILE, next))
      {
        clouds_.swap(next);
        clouds_mtime_ns_ = clouds_mtime;
      }
    }
  }

  std::shared_ptr<const ConnectorConfig>
  Config::connector(unsigned mmp_id) const noexcept
  {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = connectors_.find(mmp_id);
    if (it == connectors_.end())
    {
      return {};
    }
    return it->second;
  }

  std::shared_ptr<const CloudConfig>
  Config::cloud(const std::string& cloud_id) const noexcept
  {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = clouds_.find(cloud_id);
    if (it == clouds_.end())
    {
      return {};
    }
    return it->second;
  }
}
