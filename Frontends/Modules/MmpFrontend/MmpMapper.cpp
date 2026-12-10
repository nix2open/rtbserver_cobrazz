#include "MmpMapper.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <sstream>

namespace AdServer::Mmp
{
  namespace
  {
    std::string
    trim_copy(std::string value)
    {
      while (!value.empty() &&
        std::isspace(static_cast<unsigned char>(value.front())))
      {
        value.erase(value.begin());
      }
      while (!value.empty() &&
        std::isspace(static_cast<unsigned char>(value.back())))
      {
        value.pop_back();
      }
      return value;
    }

    void
    apply_transform(std::string& value, const std::vector<std::string>& transforms)
    {
      for (const auto& t : transforms)
      {
        if (t == "strip")
        {
          value = trim_copy(value);
        }
        else if (t == "lower")
        {
          std::transform(value.begin(), value.end(), value.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        }
        else if (t == "upper")
        {
          std::transform(value.begin(), value.end(), value.begin(),
            [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        }
      }
    }

    std::string
    pick_raw(const ParamMap& params, const FieldMapping& mapping)
    {
      if (mapping.type == "const")
      {
        return mapping.const_value;
      }
      for (const auto& key : mapping.from)
      {
        auto it = params.find(key);
        if (it != params.end() && !it->second.empty())
        {
          return it->second;
        }
      }
      return mapping.default_value;
    }

    bool
    parse_bool01(const std::string& raw)
    {
      const std::string v = trim_copy(raw);
      return v == "1" || v == "true" || v == "TRUE" || v == "yes" || v == "YES";
    }

    bool
    parse_enum_bool(const std::string& raw, const std::vector<std::string>& true_values)
    {
      const std::string v = trim_copy(raw);
      for (const auto& t : true_values)
      {
        if (v == t)
        {
          return true;
        }
      }
      return false;
    }

    std::int64_t
    parse_unix(const std::string& raw)
    {
      if (raw.empty())
      {
        return 0;
      }
      char* end = nullptr;
      const double v = std::strtod(raw.c_str(), &end);
      if (end == raw.c_str())
      {
        return 0;
      }
      if (v > 1e12)
      {
        return static_cast<std::int64_t>(v / 1000.0);
      }
      return static_cast<std::int64_t>(v);
    }

    void
    set_field(
      CanonicalMmpEvent& event,
      const std::string& field,
      std::string value,
      const FieldMapping& mapping)
    {
      apply_transform(value, mapping.transform);

      if (field == "event_time")
      {
        event.event_time = parse_unix(value);
      }
      else if (field == "install_time")
      {
        event.install_time = parse_unix(value);
      }
      else if (field == "event_name")
      {
        event.event_name = value.empty() ? mapping.default_value : value;
      }
      else if (field == "event_value")
      {
        event.event_value = value;
      }
      else if (field == "transaction_id")
      {
        event.transaction_id = value;
      }
      else if (field == "match_type")
      {
        event.match_type = value;
      }
      else if (field == "ip")
      {
        event.ip = value;
      }
      else if (field == "app_id")
      {
        event.app_id = value;
      }
      else if (field == "app_name")
      {
        event.app_name = value;
      }
      else if (field == "idfa")
      {
        event.idfa = value;
      }
      else if (field == "gaid")
      {
        event.gaid = value;
      }
      else if (field == "oaid")
      {
        event.oaid = value;
      }
      else if (field == "advertising_id")
      {
        event.advertising_id = value;
      }
      else if (field == "click_id")
      {
        event.click_id = value;
      }
      else if (field == "site_id_ext")
      {
        event.site_id_ext = value;
      }
      else if (field == "campaign_name")
      {
        event.campaign_name = value;
      }
      else if (field == "campaign_id_ext")
      {
        event.campaign_id_ext = value;
      }
      else if (field == "lang")
      {
        event.lang = value;
      }
      else if (field == "os")
      {
        event.os = value;
      }
      else if (field == "wifi")
      {
        event.wifi = value;
      }
      else if (field == "currency")
      {
        event.currency = value;
      }
      else if (field == "blocked_reason")
      {
        event.blocked_reason = value;
        if (!value.empty())
        {
          event.is_rejected = 1;
        }
      }
      else if (field == "blocked_sub_reason")
      {
        event.blocked_sub_reason = value;
      }
      else if (field == "blocked_reason_value")
      {
        event.blocked_reason_value = value;
      }
      else if (field == "revenue")
      {
        event.revenue = value.empty() ? 0 : std::strtod(value.c_str(), nullptr);
      }
      else if (field == "is_impression_based")
      {
        if (mapping.type == "enum_bool")
        {
          event.is_impression_based =
            parse_enum_bool(value, mapping.true_values) ? 1 : 0;
        }
        else
        {
          event.is_impression_based = parse_bool01(value) ? 1 : 0;
        }
      }
      else if (field == "is_organic")
      {
        event.is_organic = parse_bool01(value) ? 1 : 0;
      }
      else if (field == "is_retargeting")
      {
        event.is_retargeting = parse_bool01(value) ? 1 : 0;
      }
      else if (field == "is_rejected")
      {
        event.is_rejected = parse_bool01(value) ? 1 : 0;
      }
      else if (field == "is_attributed")
      {
        if (mapping.type == "const")
        {
          event.is_attributed = parse_bool01(mapping.const_value) ? 1 : 0;
        }
        else if (value.empty())
        {
          event.is_attributed = -1;
        }
        else
        {
          event.is_attributed = parse_bool01(value) ? 1 : 0;
        }
      }
    }
  }

  CanonicalMmpEvent
  Mapper::map_event(
    const ParamMap& params,
    const ConnectorConfig& connector,
    const CloudConfig* cloud)
  {
    CanonicalMmpEvent event;
    event.mmp_id = connector.mmp_id;
    event.connector_version = connector.connector_version;
    event.http_status = connector.success_http_status;

    auto cloud_it = params.find("cloud_id");
    if (cloud_it != params.end())
    {
      event.cloud_id = cloud_it->second;
    }

    for (const auto& [field, mapping] : connector.mapping)
    {
      set_field(event, field, pick_raw(params, mapping), mapping);
    }

    if (event.event_name.empty())
    {
      event.event_name = "install";
    }

    if (cloud)
    {
      auto alias = cloud->event_aliases.find(event.event_name);
      if (alias != cloud->event_aliases.end())
      {
        event.event_name = alias->second;
      }
      event.adv_account_id = cloud->adv_account_id;
    }

    std::transform(
      event.event_name.begin(),
      event.event_name.end(),
      event.event_name.begin(),
      [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    if (event.event_time <= 0)
    {
      event.event_time = static_cast<std::int64_t>(::time(nullptr));
    }

    return event;
  }

  std::string
  Mapper::dedup_key(const CanonicalMmpEvent& event)
  {
    if (!event.transaction_id.empty())
    {
      std::ostringstream ostr;
      ostr << event.cloud_id << '|' << event.mmp_id << '|' << event.transaction_id;
      return ostr.str();
    }

    std::ostringstream ostr;
    ostr << event.cloud_id << '|' << event.mmp_id << '|' << event.click_id << '|'
      << event.event_name << '|' << event.event_time << '|'
      << (event.idfa.empty() ? event.gaid : event.idfa);
    if (event.click_id.empty())
    {
      ostr << '|' << event.app_id;
    }
    return ostr.str();
  }
}
