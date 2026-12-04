#include "BidPrice.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <utility>

#include <sys/stat.h>

#include <Generics/Hash.hpp>
#include <Generics/Time.hpp>
#include <String/SubString.hpp>

namespace AdServer::Bidding::BidPrice
{
  namespace
  {
    const char DISABLE_FILE[] = "/opt/foros/server/var/run/bid_price.disable";
    const char CONFIG_FILE[] = "/opt/foros/server/etc/bid_price.json";
    const char MODEL_FILE[] = "/opt/foros/server/etc/bid_price_model.bin";
    constexpr double PRICE_EPS = 1e-9;

    bool
    file_exists_(const char* path) noexcept
    {
      struct stat st;
      return ::stat(path, &st) == 0;
    }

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

    unsigned long long
    murmur_hash_(std::string_view value) noexcept
    {
      size_t hash = 0;
      {
        Generics::Murmur64Hash hasher(hash);
        hash_add(hasher, String::SubString(value.data(), value.size()));
      }
      return static_cast<unsigned long long>(hash);
    }

    std::string
    trim_copy_(std::string_view value)
    {
      std::size_t b = 0;
      while (b < value.size() && std::isspace(static_cast<unsigned char>(value[b])))
      {
        ++b;
      }
      std::size_t e = value.size();
      while (e > b && std::isspace(static_cast<unsigned char>(value[e - 1])))
      {
        --e;
      }
      return std::string(value.substr(b, e - b));
    }

    bool
    parse_int_0_100_(const std::string& text, int& out) noexcept
    {
      if (text.empty())
      {
        return false;
      }
      char* end = nullptr;
      const long v = std::strtol(text.c_str(), &end, 10);
      if (end == text.c_str() || (end && *end != '\0'))
      {
        return false;
      }
      if (v < 0 || v > 100)
      {
        return false;
      }
      out = static_cast<int>(v);
      return true;
    }

    bool
    parse_double_(const std::string& text, double& out) noexcept
    {
      if (text.empty())
      {
        return false;
      }
      char* end = nullptr;
      const double v = std::strtod(text.c_str(), &end);
      if (end == text.c_str() || (end && *end != '\0'))
      {
        return false;
      }
      out = v;
      return true;
    }

    bool
    currency_equal_(std::string_view left, std::string_view right) noexcept
    {
      if (left.empty() || right.empty())
      {
        return true;
      }
      if (left.size() != right.size())
      {
        return false;
      }
      for (std::size_t i = 0; i < left.size(); ++i)
      {
        const auto a = std::toupper(static_cast<unsigned char>(left[i]));
        const auto b = std::toupper(static_cast<unsigned char>(right[i]));
        if (a != b)
        {
          return false;
        }
      }
      return true;
    }

    // Minimal JSON object walker for bid_price.json (objects/strings/numbers).
    class JsonWalker
    {
    public:
      explicit JsonWalker(std::string text)
        : text_(std::move(text))
      {}

      bool
      parse_root(Config& config)
      {
        skip_ws_();
        if (!consume_('{'))
        {
          return false;
        }
        while (true)
        {
          skip_ws_();
          if (peek_() == '}')
          {
            get_();
            return true;
          }
          std::string key;
          if (!parse_string_(key) || !consume_(':'))
          {
            return false;
          }
          skip_ws_();
          if (key == "sources")
          {
            if (!parse_sources_(config))
            {
              return false;
            }
          }
          else if (key == "default_mode")
          {
            std::string mode;
            if (!parse_string_(mode))
            {
              return false;
            }
            const Mode parsed = parse_mode(mode);
            if (parsed == Mode::Off && mode != "off")
            {
              config.default_mode = Mode::Off;
              config.default_percent = 0;
            }
            else
            {
              config.default_mode = parsed;
            }
          }
          else if (key == "default_percent")
          {
            std::string num;
            if (!parse_number_token_(num) || !parse_int_0_100_(num, config.default_percent))
            {
              config.default_mode = Mode::Off;
              config.default_percent = 0;
              // still accept file; value forced off
            }
          }
          else if (key == "max_uplift")
          {
            std::string num;
            if (!parse_number_token_(num) || !parse_double_(num, config.max_uplift))
            {
              config.max_uplift = 0.15;
            }
          }
          else if (key == "max_shade")
          {
            std::string num;
            if (!parse_number_token_(num) || !parse_double_(num, config.max_shade))
            {
              config.max_shade = 0.30;
            }
          }
          else if (key == "min_wr_ratio")
          {
            std::string num;
            double value = 0.85;
            if (!parse_number_token_(num) || !parse_double_(num, value) ||
              value < 0.0 || value > 1.0)
            {
              config.min_wr_ratio = 0.85;
            }
            else
            {
              config.min_wr_ratio = value;
            }
          }
          else if (key == "shade_step")
          {
            std::string num;
            double value = 0.05;
            if (!parse_number_token_(num) || !parse_double_(num, value) ||
              value <= 0.0 || value > 1.0)
            {
              config.shade_step = 0.05;
            }
            else
            {
              config.shade_step = value;
            }
          }
          else if (key == "schedule")
          {
            if (!parse_schedule_(config.schedule))
            {
              config.schedule = ScheduleConfig{};
            }
          }
          else if (!skip_value_())
          {
            return false;
          }

          skip_ws_();
          if (peek_() == ',')
          {
            get_();
            continue;
          }
          if (peek_() == '}')
          {
            get_();
            return true;
          }
          return false;
        }
      }

    private:
      std::string text_;
      std::size_t i_ = 0;
      std::string num_tmp_;

      char peek_() const noexcept { return i_ < text_.size() ? text_[i_] : '\0'; }
      char get_() noexcept { return i_ < text_.size() ? text_[i_++] : '\0'; }

      void
      skip_ws_() noexcept
      {
        while (i_ < text_.size() &&
          std::isspace(static_cast<unsigned char>(text_[i_])))
        {
          ++i_;
        }
      }

      bool
      consume_(char c) noexcept
      {
        skip_ws_();
        if (peek_() != c)
        {
          return false;
        }
        get_();
        return true;
      }

      bool
      parse_string_(std::string& out)
      {
        skip_ws_();
        if (get_() != '"')
        {
          return false;
        }
        out.clear();
        while (i_ < text_.size())
        {
          const char c = get_();
          if (c == '"')
          {
            return true;
          }
          if (c == '\\' && i_ < text_.size())
          {
            out.push_back(get_());
            continue;
          }
          out.push_back(c);
        }
        return false;
      }

      bool
      parse_number_token_(std::string& out)
      {
        skip_ws_();
        out.clear();
        if (peek_() == '-')
        {
          out.push_back(get_());
        }
        bool any = false;
        while (std::isdigit(static_cast<unsigned char>(peek_())))
        {
          out.push_back(get_());
          any = true;
        }
        if (peek_() == '.')
        {
          out.push_back(get_());
          while (std::isdigit(static_cast<unsigned char>(peek_())))
          {
            out.push_back(get_());
            any = true;
          }
        }
        return any;
      }

      bool
      skip_value_()
      {
        skip_ws_();
        const char c = peek_();
        if (c == '"')
        {
          std::string tmp;
          return parse_string_(tmp);
        }
        if (c == '{')
        {
          get_();
          while (true)
          {
            skip_ws_();
            if (peek_() == '}')
            {
              get_();
              return true;
            }
            std::string key;
            if (!parse_string_(key) || !consume_(':') || !skip_value_())
            {
              return false;
            }
            skip_ws_();
            if (peek_() == ',')
            {
              get_();
              continue;
            }
            if (peek_() == '}')
            {
              get_();
              return true;
            }
            return false;
          }
        }
        if (c == '[')
        {
          get_();
          while (true)
          {
            skip_ws_();
            if (peek_() == ']')
            {
              get_();
              return true;
            }
            if (!skip_value_())
            {
              return false;
            }
            skip_ws_();
            if (peek_() == ',')
            {
              get_();
              continue;
            }
            if (peek_() == ']')
            {
              get_();
              return true;
            }
            return false;
          }
        }
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '-')
        {
          std::string num;
          return parse_number_token_(num);
        }
        while (std::isalpha(static_cast<unsigned char>(peek_())))
        {
          get_();
        }
        return true;
      }

      bool
      parse_bool_token_(bool& out)
      {
        skip_ws_();
        if (text_.compare(i_, 4, "true") == 0)
        {
          i_ += 4;
          out = true;
          return true;
        }
        if (text_.compare(i_, 5, "false") == 0)
        {
          i_ += 5;
          out = false;
          return true;
        }
        return false;
      }

      bool
      parse_schedule_(ScheduleConfig& schedule)
      {
        skip_ws_();
        if (!consume_('{'))
        {
          return false;
        }
        ScheduleConfig parsed;
        parsed.enabled = true; // presence implies intent; "enabled":false turns off
        while (true)
        {
          skip_ws_();
          if (peek_() == '}')
          {
            get_();
            break;
          }
          std::string key;
          if (!parse_string_(key) || !consume_(':'))
          {
            return false;
          }
          skip_ws_();
          bool ok = true;
          if (key == "enabled")
          {
            ok = parse_bool_token_(parsed.enabled);
          }
          else if (key == "timezone")
          {
            ok = parse_string_(parsed.timezone);
          }
          else if (key == "peak_start_hour")
          {
            std::string num;
            ok = parse_number_token_(num) && parse_int_0_100_(num, parsed.peak_start_hour) &&
              parsed.peak_start_hour <= 23;
          }
          else if (key == "peak_end_hour")
          {
            std::string num;
            ok = parse_number_token_(num) && parse_int_0_100_(num, parsed.peak_end_hour) &&
              parsed.peak_end_hour <= 24;
          }
          else if (key == "peak_max_shade")
          {
            ok = parse_number_token_(num_tmp_) && parse_double_(num_tmp_, parsed.peak_max_shade);
          }
          else if (key == "peak_min_wr_ratio")
          {
            ok = parse_number_token_(num_tmp_) && parse_double_(num_tmp_, parsed.peak_min_wr_ratio);
          }
          else if (key == "offpeak_max_shade")
          {
            ok = parse_number_token_(num_tmp_) && parse_double_(num_tmp_, parsed.offpeak_max_shade);
          }
          else if (key == "offpeak_min_wr_ratio")
          {
            ok = parse_number_token_(num_tmp_) &&
              parse_double_(num_tmp_, parsed.offpeak_min_wr_ratio);
          }
          else if (key == "budget_catchup_fill_below")
          {
            ok = parse_number_token_(num_tmp_) &&
              parse_double_(num_tmp_, parsed.budget_catchup_fill_below);
          }
          else if (key == "catchup_max_shade")
          {
            ok = parse_number_token_(num_tmp_) &&
              parse_double_(num_tmp_, parsed.catchup_max_shade);
          }
          else if (key == "catchup_min_wr_ratio")
          {
            ok = parse_number_token_(num_tmp_) &&
              parse_double_(num_tmp_, parsed.catchup_min_wr_ratio);
          }
          else if (key == "catchup_ramp_hours")
          {
            ok = parse_number_token_(num_tmp_) &&
              parse_double_(num_tmp_, parsed.catchup_ramp_hours);
          }
          else if (!skip_value_())
          {
            return false;
          }
          if (!ok)
          {
            return false;
          }
          skip_ws_();
          if (peek_() == ',')
          {
            get_();
            continue;
          }
          if (peek_() == '}')
          {
            get_();
            break;
          }
          return false;
        }
        if (parsed.timezone != "Europe/Moscow" ||
          parsed.peak_start_hour < 0 || parsed.peak_end_hour < 0 ||
          parsed.peak_start_hour > 23 || parsed.peak_end_hour > 24 ||
          parsed.peak_start_hour >= parsed.peak_end_hour ||
          parsed.peak_max_shade < 0.0 || parsed.peak_max_shade > 1.0 ||
          parsed.offpeak_max_shade < 0.0 || parsed.offpeak_max_shade > 1.0 ||
          parsed.catchup_max_shade < 0.0 || parsed.catchup_max_shade > 1.0 ||
          parsed.peak_min_wr_ratio < 0.0 || parsed.peak_min_wr_ratio > 1.0 ||
          parsed.offpeak_min_wr_ratio < 0.0 || parsed.offpeak_min_wr_ratio > 1.0 ||
          parsed.catchup_min_wr_ratio < 0.0 || parsed.catchup_min_wr_ratio > 1.0 ||
          parsed.budget_catchup_fill_below < 0.0 ||
          parsed.budget_catchup_fill_below > 1.0 ||
          parsed.catchup_ramp_hours <= 0.0)
        {
          schedule = ScheduleConfig{};
          return true;
        }
        schedule = parsed;
        return true;
      }

      bool
      parse_sources_(Config& config)
      {
        skip_ws_();
        if (!consume_('{'))
        {
          return false;
        }
        while (true)
        {
          skip_ws_();
          if (peek_() == '}')
          {
            get_();
            return true;
          }
          std::string source_id;
          if (!parse_string_(source_id) || !consume_(':'))
          {
            return false;
          }

          SourceSettings settings;
          settings.mode = Mode::Off;
          settings.percent = config.default_percent;
          bool mode_ok = true;
          bool percent_ok = true;
          bool has_percent = false;

          skip_ws_();
          if (!consume_('{'))
          {
            return false;
          }
          while (true)
          {
            skip_ws_();
            if (peek_() == '}')
            {
              get_();
              break;
            }
            std::string key;
            if (!parse_string_(key) || !consume_(':'))
            {
              return false;
            }
            skip_ws_();
            if (key == "mode")
            {
              std::string mode;
              if (!parse_string_(mode))
              {
                return false;
              }
              settings.mode = parse_mode(mode);
              if (settings.mode == Mode::Off && mode != "off")
              {
                mode_ok = false;
              }
            }
            else if (key == "percent")
            {
              std::string num;
              if (!parse_number_token_(num) || !parse_int_0_100_(num, settings.percent))
              {
                percent_ok = false;
              }
              else
              {
                has_percent = true;
              }
            }
            else if (!skip_value_())
            {
              return false;
            }
            skip_ws_();
            if (peek_() == ',')
            {
              get_();
              continue;
            }
            if (peek_() == '}')
            {
              get_();
              break;
            }
            return false;
          }

          if (!mode_ok || !percent_ok)
          {
            settings.mode = Mode::Off;
            settings.percent = 0;
          }
          else if (!has_percent)
          {
            settings.percent = config.default_percent;
          }
          config.sources[source_id] = settings;

          skip_ws_();
          if (peek_() == ',')
          {
            get_();
            continue;
          }
          if (peek_() == '}')
          {
            get_();
            return true;
          }
          return false;
        }
      }
    };

    Config
    load_config_file_() noexcept
    {
      try
      {
        std::ifstream in(CONFIG_FILE);
        if (!in)
        {
          return Config();
        }
        std::ostringstream buf;
        buf << in.rdbuf();
        JsonWalker walker(buf.str());
        Config parsed;
        if (!walker.parse_root(parsed))
        {
          return Config();
        }
        return parsed;
      }
      catch (...)
      {
        return Config();
      }
    }
  }

  const char*
  mode_to_string(Mode mode) noexcept
  {
    switch (mode)
    {
    case Mode::Shadow: return "shadow";
    case Mode::Margin: return "margin";
    case Mode::Optimal: return "optimal";
    case Mode::Off:
    default: return "off";
    }
  }

  Mode
  parse_mode(std::string_view value) noexcept
  {
    const std::string v = trim_copy_(value);
    if (v == "shadow")
    {
      return Mode::Shadow;
    }
    if (v == "margin")
    {
      return Mode::Margin;
    }
    if (v == "optimal")
    {
      return Mode::Optimal;
    }
    return Mode::Off;
  }

  bool
  is_treated(std::string_view request_id, int percent) noexcept
  {
    if (percent <= 0)
    {
      return false;
    }
    if (percent >= 100)
    {
      return true;
    }
    if (request_id.empty())
    {
      return false;
    }
    return static_cast<int>(murmur_hash_(request_id) % 100ULL) < percent;
  }

  bool
  keep_log_sample(std::string_view request_id, double rate) noexcept
  {
    if (rate >= 1.0)
    {
      return true;
    }
    if (rate <= 0.0 || request_id.empty())
    {
      return false;
    }
    std::string key;
    key.reserve(request_id.size() + 4);
    key.append(request_id.data(), request_id.size());
    key.append(":log");
    const auto threshold =
      static_cast<unsigned long long>(rate * 1000000.0 + 0.5);
    return (murmur_hash_(key) % 1000000ULL) < threshold;
  }

  SourceSettings
  resolve_source(const Config& config, std::string_view source_id) noexcept
  {
    if (!source_id.empty())
    {
      const auto it = config.sources.find(std::string(source_id));
      if (it != config.sources.end())
      {
        return it->second;
      }
    }
    SourceSettings settings;
    settings.mode = config.default_mode;
    settings.percent = config.default_percent;
    return settings;
  }

  int
  moscow_hour_now() noexcept
  {
    using clock = std::chrono::system_clock;
    const std::time_t utc = clock::to_time_t(clock::now());
    const std::time_t msk = utc + 3 * 3600;
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &msk);
#else
    gmtime_r(&msk, &tm);
#endif
    return tm.tm_hour;
  }

  EffectiveKnobs
  resolve_effective_knobs(
    const Config& config,
    int local_hour,
    std::optional<double> daily_fill_ratio) noexcept
  {
    EffectiveKnobs knobs;
    knobs.max_shade = config.max_shade;
    knobs.min_wr_ratio = config.min_wr_ratio;
    const ScheduleConfig& sch = config.schedule;
    if (!sch.enabled)
    {
      return knobs;
    }
    const int hour = (local_hour < 0) ? 0 : (local_hour > 23 ? 23 : local_hour);
    if (hour >= sch.peak_start_hour && hour < sch.peak_end_hour)
    {
      knobs.max_shade = sch.peak_max_shade;
      knobs.min_wr_ratio = sch.peak_min_wr_ratio;
      return knobs;
    }
    knobs.max_shade = sch.offpeak_max_shade;
    knobs.min_wr_ratio = sch.offpeak_min_wr_ratio;
    if (!daily_fill_ratio.has_value())
    {
      return knobs;
    }
    const double fill = *daily_fill_ratio;
    if (!(fill >= 0.0) || fill >= sch.budget_catchup_fill_below)
    {
      return knobs;
    }
    const double ramp = (sch.catchup_ramp_hours > 0.0) ? sch.catchup_ramp_hours : 1.0;
    double progress = (static_cast<double>(hour - sch.peak_end_hour)) / ramp;
    if (progress < 0.0)
    {
      progress = 0.0;
    }
    if (progress > 1.0)
    {
      progress = 1.0;
    }
    double under =
      (sch.budget_catchup_fill_below - fill) / sch.budget_catchup_fill_below;
    if (under < 0.0)
    {
      under = 0.0;
    }
    if (under > 1.0)
    {
      under = 1.0;
    }
    const double t = progress * under;
    knobs.max_shade =
      sch.offpeak_max_shade + (sch.catchup_max_shade - sch.offpeak_max_shade) * t;
    knobs.min_wr_ratio = sch.offpeak_min_wr_ratio +
      (sch.catchup_min_wr_ratio - sch.offpeak_min_wr_ratio) * t;
    return knobs;
  }

  Decision
  evaluate(const Config& config, const Input& input, bool disabled) noexcept
  {
    Decision d;
    d.original_price = input.original_price;
    d.sent_price = input.original_price;
    d.model_price = std::nullopt;
    d.change_price = false;

    if (disabled)
    {
      d.mode = Mode::Off;
      d.reason = "off";
      d.should_log = false;
      return d;
    }

    const SourceSettings settings = resolve_source(config, input.source_id);
    d.mode = settings.mode;
    d.percent = settings.percent;

    if (settings.mode == Mode::Off || settings.percent <= 0)
    {
      d.reason = "off";
      d.should_log = false;
      return d;
    }

    d.should_log = true;

    if (!is_treated(input.request_id, settings.percent))
    {
      d.bucket = "holdout";
      d.reason = "holdout";
      return d;
    }

    d.bucket = "treated";

    if (!input.deal_id.empty())
    {
      d.reason = "deal";
      return d;
    }

    if (!input.auction_type.has_value() || *input.auction_type != 1)
    {
      d.reason = "not_first_price";
      return d;
    }

    if (!currency_equal_(input.bidfloor_cur, input.bid_currency))
    {
      d.reason = "currency";
      return d;
    }

    if (!input.model_price.has_value())
    {
      d.reason = (settings.mode == Mode::Shadow) ? "shadow" : "no_model";
      return d;
    }

    const double model = *input.model_price;
    d.model_price = model;

    if (settings.mode == Mode::Shadow)
    {
      d.reason = "shadow";
      return d;
    }

    const int hour = input.local_hour.has_value() ?
      *input.local_hour : moscow_hour_now();
    const EffectiveKnobs knobs =
      resolve_effective_knobs(config, hour, input.daily_fill_ratio);

    const double original = input.original_price;
    const double shade_floor = original * (1.0 - knobs.max_shade);
    const double uplift_cap = original * (1.0 + config.max_uplift);
    double candidate = model;

    if (settings.mode == Mode::Margin)
    {
      candidate = std::min(original, model);
      candidate = std::max(candidate, shade_floor);
    }
    else if (settings.mode == Mode::Optimal)
    {
      candidate = std::min(std::max(model, shade_floor), uplift_cap);
    }
    else
    {
      d.reason = "off";
      return d;
    }

    if (candidate + PRICE_EPS < input.bidfloor)
    {
      if (input.bidfloor <= original + PRICE_EPS)
      {
        candidate = input.bidfloor;
      }
      else
      {
        d.reason = "below_floor";
        return d;
      }
    }

    if (candidate <= PRICE_EPS)
    {
      d.reason = "bad_price";
      return d;
    }

    if (settings.mode == Mode::Margin && candidate + PRICE_EPS >= original)
    {
      d.reason = "kept";
      return d;
    }

    if (std::fabs(candidate - original) <= PRICE_EPS)
    {
      d.reason = "kept";
      return d;
    }

    d.sent_price = candidate;
    d.change_price = true;
    d.reason = (candidate < original) ? "shaded" : "raised";
    return d;
  }

  bool
  Model::loaded() const noexcept
  {
    return loaded_;
  }

  void
  Model::clear() noexcept
  {
    loaded_ = false;
    global_ = LogitParams{};
    sources_.clear();
  }

  namespace
  {
    bool
    parse_logit_object_(const std::string& text, LogitParams& out)
    {
      // Lightweight extract of three numeric fields from a JSON object snippet.
      auto find_num = [&](const char* key, double& dest) -> bool {
        const std::string needle = std::string("\"") + key + "\"";
        const auto pos = text.find(needle);
        if (pos == std::string::npos)
        {
          return false;
        }
        auto colon = text.find(':', pos + needle.size());
        if (colon == std::string::npos)
        {
          return false;
        }
        std::size_t i = colon + 1;
        while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i])))
        {
          ++i;
        }
        std::size_t j = i;
        if (j < text.size() && (text[j] == '-' || text[j] == '+'))
        {
          ++j;
        }
        while (j < text.size() &&
          (std::isdigit(static_cast<unsigned char>(text[j])) || text[j] == '.' ||
            text[j] == 'e' || text[j] == 'E' || text[j] == '+' || text[j] == '-'))
        {
          ++j;
        }
        const std::string num = text.substr(i, j - i);
        return parse_double_(num, dest);
      };
      LogitParams tmp;
      if (!find_num("intercept", tmp.intercept) ||
        !find_num("log_price", tmp.log_price) ||
        !find_num("log_original", tmp.log_original))
      {
        return false;
      }
      out = tmp;
      return true;
    }

    std::string
    extract_object_after_key_(const std::string& text, const char* key)
    {
      const std::string needle = std::string("\"") + key + "\"";
      const auto pos = text.find(needle);
      if (pos == std::string::npos)
      {
        return {};
      }
      auto brace = text.find('{', pos + needle.size());
      if (brace == std::string::npos)
      {
        return {};
      }
      int depth = 0;
      for (std::size_t i = brace; i < text.size(); ++i)
      {
        if (text[i] == '{')
        {
          ++depth;
        }
        else if (text[i] == '}')
        {
          --depth;
          if (depth == 0)
          {
            return text.substr(brace, i - brace + 1);
          }
        }
      }
      return {};
    }
  }

  bool
  Model::load_json_file(const char* path) noexcept
  {
    clear();
    try
    {
      std::ifstream in(path);
      if (!in)
      {
        return false;
      }
      std::ostringstream oss;
      oss << in.rdbuf();
      const std::string text = oss.str();
      if (text.find("\"price_logit\"") == std::string::npos)
      {
        return false;
      }
      const std::string global_obj = extract_object_after_key_(text, "global");
      if (!global_obj.empty())
      {
        if (!parse_logit_object_(global_obj, global_))
        {
          return false;
        }
      }
      const std::string sources_obj = extract_object_after_key_(text, "sources");
      if (!sources_obj.empty())
      {
        // Iterate "name": { ... } pairs inside sources object.
        std::size_t i = 1;
        while (i + 1 < sources_obj.size())
        {
          while (i < sources_obj.size() && sources_obj[i] != '"')
          {
            if (sources_obj[i] == '}')
            {
              break;
            }
            ++i;
          }
          if (i >= sources_obj.size() || sources_obj[i] != '"')
          {
            break;
          }
          ++i;
          std::size_t name_end = i;
          while (name_end < sources_obj.size() && sources_obj[name_end] != '"')
          {
            ++name_end;
          }
          if (name_end >= sources_obj.size())
          {
            break;
          }
          const std::string name = sources_obj.substr(i, name_end - i);
          auto brace = sources_obj.find('{', name_end);
          if (brace == std::string::npos)
          {
            break;
          }
          int depth = 0;
          std::size_t end = brace;
          for (; end < sources_obj.size(); ++end)
          {
            if (sources_obj[end] == '{')
            {
              ++depth;
            }
            else if (sources_obj[end] == '}')
            {
              --depth;
              if (depth == 0)
              {
                break;
              }
            }
          }
          if (end >= sources_obj.size())
          {
            break;
          }
          const std::string block = sources_obj.substr(brace, end - brace + 1);
          LogitParams params;
          if (parse_logit_object_(block, params))
          {
            sources_[name] = params;
          }
          i = end + 1;
        }
      }
      loaded_ = true;
      return true;
    }
    catch (...)
    {
      clear();
      return false;
    }
  }

  double
  Model::p_win(
    std::string_view source_id,
    double price,
    double original_price) const noexcept
  {
    if (!loaded_ || price <= PRICE_EPS || original_price <= PRICE_EPS)
    {
      return 0.0;
    }
    LogitParams p = global_;
    if (!source_id.empty())
    {
      const auto it = sources_.find(std::string(source_id));
      if (it != sources_.end())
      {
        p = it->second;
      }
    }
    const double z = p.intercept + p.log_price * std::log(price) +
      p.log_original * std::log(original_price);
    if (z >= 30.0)
    {
      return 1.0;
    }
    if (z <= -30.0)
    {
      return 0.0;
    }
    return 1.0 / (1.0 + std::exp(-z));
  }

  std::optional<double>
  Model::recommend(
    const Config& config,
    Mode mode,
    std::string_view source_id,
    double original_price,
    double bidfloor) const noexcept
  {
    if (!loaded_ || original_price <= PRICE_EPS)
    {
      return std::nullopt;
    }
    const double u_min = -std::max(0.0, config.max_shade);
    const double u_max = (mode == Mode::Margin) ? 0.0 : std::max(0.0, config.max_uplift);
    const double step = (config.shade_step > 0.0 && config.shade_step <= 1.0)
      ? config.shade_step : 0.05;
    double best_price = original_price;
    double best_score = -1e300;
    bool any = false;
    const double base_p = p_win(source_id, original_price, original_price);
    const double wr_floor =
      base_p * std::min(1.0, std::max(0.0, config.min_wr_ratio));
    for (double u = u_min; u <= u_max + 1e-12; u += step)
    {
      const double price = original_price * (1.0 + u);
      if (price + PRICE_EPS < bidfloor || price <= PRICE_EPS)
      {
        continue;
      }
      const double pw = p_win(source_id, price, original_price);
      // Do not propose shades that crush predicted WR too hard vs baseline.
      if (pw + PRICE_EPS < wr_floor)
      {
        continue;
      }
      const double score = pw * (original_price - price);
      if (!any || score > best_score)
      {
        best_score = score;
        best_price = price;
        any = true;
      }
    }
    if (!any)
    {
      return std::nullopt;
    }
    return best_price;
  }

  Controller::Controller()
    : config_(std::make_shared<const Config>()),
      model_(std::make_shared<const Model>())
  {
  }

  void
  Controller::reload() noexcept
  {
    const bool disabled_now = file_exists_(DISABLE_FILE);
    const std::uint64_t mtime = file_mtime_ns_(CONFIG_FILE);
    const std::uint64_t model_mtime = file_mtime_ns_(MODEL_FILE);

    bool was_disabled = false;
    bool need_config = false;
    bool need_model = false;
    {
      std::lock_guard<std::mutex> lock(lock_);
      was_disabled = disabled_;
      disabled_ = disabled_now;
      need_config = disabled_now || was_disabled || (mtime != config_mtime_ns_);
      need_model = (model_mtime != model_mtime_ns_);
    }

    // Disk IO stays off the evaluate hot path (logger timer calls reload).
    std::shared_ptr<const Config> new_config;
    if (need_config)
    {
      new_config = std::make_shared<const Config>(
        disabled_now ? Config() : load_config_file_());
    }
    std::shared_ptr<const Model> new_model;
    if (need_model)
    {
      auto loaded = std::make_shared<Model>();
      if (model_mtime == 0 || !loaded->load_json_file(MODEL_FILE))
      {
        loaded->clear();
      }
      new_model = std::move(loaded);
    }

    if (!new_config && !new_model)
    {
      return;
    }

    std::lock_guard<std::mutex> lock(lock_);
    disabled_ = disabled_now;
    if (new_config)
    {
      config_ = std::move(new_config);
      config_mtime_ns_ = mtime;
    }
    if (new_model)
    {
      model_ = std::move(new_model);
      model_mtime_ns_ = model_mtime;
    }
  }

  bool
  Controller::disabled() const noexcept
  {
    if (file_exists_(DISABLE_FILE))
    {
      return true;
    }
    std::lock_guard<std::mutex> lock(lock_);
    return disabled_;
  }

  Config
  Controller::config() const noexcept
  {
    std::shared_ptr<const Config> snap;
    {
      std::lock_guard<std::mutex> lock(lock_);
      snap = config_;
    }
    return snap ? *snap : Config();
  }

  Decision
  Controller::evaluate(const Input& input) noexcept
  {
    // Kill-switch: no lock, no model copy, no recommend.
    if (file_exists_(DISABLE_FILE))
    {
      return BidPrice::evaluate(Config{}, input, true);
    }

    std::shared_ptr<const Config> snap;
    std::shared_ptr<const Model> model_snap;
    {
      std::lock_guard<std::mutex> lock(lock_);
      snap = config_;
      model_snap = model_;
    }
    if (!snap)
    {
      snap = std::make_shared<const Config>();
    }

    Input in = input;
    Config cfg = *snap;
    if (!in.local_hour.has_value())
    {
      in.local_hour = moscow_hour_now();
    }
    const EffectiveKnobs knobs =
      resolve_effective_knobs(cfg, *in.local_hour, in.daily_fill_ratio);
    cfg.max_shade = knobs.max_shade;
    cfg.min_wr_ratio = knobs.min_wr_ratio;
    if (!in.model_price.has_value() && model_snap && model_snap->loaded())
    {
      const SourceSettings settings = resolve_source(cfg, in.source_id);
      if (settings.mode != Mode::Off && settings.percent > 0)
      {
        in.model_price = model_snap->recommend(
          cfg, settings.mode, in.source_id, in.original_price, in.bidfloor);
      }
    }
    return BidPrice::evaluate(cfg, in, false);
  }

  void
  Controller::note_bid(std::string_view source_id) noexcept
  {
    if (source_id.empty())
    {
      return;
    }
    const std::uint64_t now =
      static_cast<std::uint64_t>(Generics::Time::get_time_of_day().tv_sec);
    SourceRate* slot = nullptr;
    {
      std::lock_guard<std::mutex> lock(lock_);
      auto& ptr = rates_[std::string(source_id)];
      if (!ptr)
      {
        ptr = std::make_unique<SourceRate>();
        ptr->window_start_sec.store(now, std::memory_order_relaxed);
      }
      slot = ptr.get();
    }
    if (!slot)
    {
      return;
    }
    const std::uint64_t start =
      slot->window_start_sec.load(std::memory_order_relaxed);
    if (now != start)
    {
      slot->window_start_sec.store(now, std::memory_order_relaxed);
      slot->count.store(1, std::memory_order_relaxed);
      return;
    }
    slot->count.fetch_add(1, std::memory_order_relaxed);
  }

  bool
  Controller::should_write_log(
    std::string_view source_id,
    std::string_view request_id) noexcept
  {
    note_bid(source_id);
    std::uint64_t count = 0;
    {
      std::lock_guard<std::mutex> lock(lock_);
      const auto it = rates_.find(std::string(source_id));
      if (it != rates_.end() && it->second)
      {
        count = it->second->count.load(std::memory_order_relaxed);
      }
    }
    if (count > 500)
    {
      return keep_log_sample(request_id, 0.10);
    }
    return true;
  }
}
