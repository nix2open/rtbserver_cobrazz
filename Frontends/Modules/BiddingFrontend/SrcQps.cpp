#include "SrcQps.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>
#include <sstream>
#include <utility>

#include <sys/stat.h>

namespace AdServer::Bidding::SrcQps
{
  namespace
  {
    const char DISABLE_FILE[] = "/opt/foros/server/var/run/src_qps.disable";
    const char CONFIG_FILE[] = "/opt/foros/server/etc/src_qps.json";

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

    std::uint64_t
    now_ns_() noexcept
    {
      using clock = std::chrono::steady_clock;
      return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
          clock::now().time_since_epoch()).count());
    }

    std::string
    trim_copy_(std::string_view value)
    {
      std::size_t begin = 0;
      while (begin < value.size() &&
        std::isspace(static_cast<unsigned char>(value[begin])))
      {
        ++begin;
      }
      std::size_t end = value.size();
      while (end > begin &&
        std::isspace(static_cast<unsigned char>(value[end - 1])))
      {
        --end;
      }
      return std::string(value.substr(begin, end - begin));
    }

    bool
    parse_bool_token_(std::string_view token, bool& out) noexcept
    {
      const std::string v = trim_copy_(token);
      if (v == "true")
      {
        out = true;
        return true;
      }
      if (v == "false")
      {
        out = false;
        return true;
      }
      return false;
    }

    bool
    parse_u64_(std::string_view token, std::uint64_t& out) noexcept
    {
      try
      {
        const std::string v = trim_copy_(token);
        if (v.empty())
        {
          return false;
        }
        std::size_t idx = 0;
        const unsigned long long parsed = std::stoull(v, &idx, 10);
        if (idx != v.size())
        {
          return false;
        }
        out = static_cast<std::uint64_t>(parsed);
        return true;
      }
      catch (...)
      {
        return false;
      }
    }

    bool
    parse_int_(std::string_view token, int& out) noexcept
    {
      try
      {
        const std::string v = trim_copy_(token);
        if (v.empty())
        {
          return false;
        }
        std::size_t idx = 0;
        const long parsed = std::stol(v, &idx, 10);
        if (idx != v.size())
        {
          return false;
        }
        out = static_cast<int>(parsed);
        return true;
      }
      catch (...)
      {
        return false;
      }
    }

    bool
    parse_double_(std::string_view token, double& out) noexcept
    {
      try
      {
        const std::string v = trim_copy_(token);
        if (v.empty())
        {
          return false;
        }
        std::size_t idx = 0;
        const double parsed = std::stod(v, &idx);
        if (idx != v.size())
        {
          return false;
        }
        out = parsed;
        return true;
      }
      catch (...)
      {
        return false;
      }
    }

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
          if (key == "enabled")
          {
            std::string tok;
            if (!parse_literal_or_number_(tok) || !parse_bool_token_(tok, config.enabled))
            {
              config.enabled = false;
            }
          }
          else if (key == "default_max_qps")
          {
            std::string tok;
            std::uint64_t value = 0;
            if (!parse_literal_or_number_(tok) || !parse_u64_(tok, value))
            {
              config.default_max_qps = 0;
            }
            else
            {
              config.default_max_qps = value;
            }
          }
          else if (key == "default_priority")
          {
            std::string tok;
            int value = 0;
            if (!parse_literal_or_number_(tok) || !parse_int_(tok, value))
            {
              config.default_priority = 0;
            }
            else
            {
              config.default_priority = value;
            }
          }
          else if (key == "soft_pending_ratio")
          {
            std::string tok;
            double value = 0.7;
            if (!parse_literal_or_number_(tok) || !parse_double_(tok, value) ||
              value < 0.0 || value > 1.0)
            {
              config.soft_pending_ratio = 0.7;
            }
            else
            {
              config.soft_pending_ratio = value;
            }
          }
          else if (key == "sources")
          {
            if (!parse_sources_(config))
            {
              return false;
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

      char
      peek_() const noexcept
      {
        return i_ < text_.size() ? text_[i_] : '\0';
      }

      char
      get_() noexcept
      {
        return i_ < text_.size() ? text_[i_++] : '\0';
      }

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
          if (c == '\\')
          {
            if (i_ >= text_.size())
            {
              return false;
            }
            out.push_back(get_());
            continue;
          }
          out.push_back(c);
        }
        return false;
      }

      bool
      parse_literal_or_number_(std::string& out)
      {
        skip_ws_();
        out.clear();
        if (peek_() == '"')
        {
          return parse_string_(out);
        }
        while (i_ < text_.size())
        {
          const char c = peek_();
          if (std::isalnum(static_cast<unsigned char>(c)) ||
            c == '+' || c == '-' || c == '.' || c == 'e' || c == 'E')
          {
            out.push_back(get_());
            continue;
          }
          break;
        }
        return !out.empty();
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
          int depth = 1;
          while (i_ < text_.size() && depth > 0)
          {
            const char ch = get_();
            if (ch == '"')
            {
              while (i_ < text_.size())
              {
                const char s = get_();
                if (s == '\\')
                {
                  if (i_ < text_.size())
                  {
                    get_();
                  }
                  continue;
                }
                if (s == '"')
                {
                  break;
                }
              }
            }
            else if (ch == '{')
            {
              ++depth;
            }
            else if (ch == '}')
            {
              --depth;
            }
          }
          return depth == 0;
        }
        if (c == '[')
        {
          get_();
          int depth = 1;
          while (i_ < text_.size() && depth > 0)
          {
            const char ch = get_();
            if (ch == '"')
            {
              while (i_ < text_.size())
              {
                const char s = get_();
                if (s == '\\')
                {
                  if (i_ < text_.size())
                  {
                    get_();
                  }
                  continue;
                }
                if (s == '"')
                {
                  break;
                }
              }
            }
            else if (ch == '[')
            {
              ++depth;
            }
            else if (ch == ']')
            {
              --depth;
            }
          }
          return depth == 0;
        }
        std::string tmp;
        return parse_literal_or_number_(tmp);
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
          skip_ws_();
          if (!consume_('{'))
          {
            return false;
          }

          SourceSettings settings;
          settings.max_qps = config.default_max_qps;
          settings.priority = config.default_priority;
          bool has_max = false;
          bool has_prio = false;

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
            if (key == "max_qps")
            {
              std::string tok;
              std::uint64_t value = 0;
              if (parse_literal_or_number_(tok) && parse_u64_(tok, value))
              {
                settings.max_qps = value;
                has_max = true;
              }
              else
              {
                skip_value_();
              }
            }
            else if (key == "priority")
            {
              std::string tok;
              int value = 0;
              if (parse_literal_or_number_(tok) && parse_int_(tok, value))
              {
                settings.priority = value;
                has_prio = true;
              }
              else
              {
                skip_value_();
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

          (void)has_max;
          (void)has_prio;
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

    std::string
    normalize_source_(std::string_view source_id)
    {
      if (source_id.empty())
      {
        return UNKNOWN_SOURCE;
      }
      return std::string(source_id);
    }
  }

  SourceSettings
  resolve_source(const Config& config, std::string_view source_id) noexcept
  {
    const std::string key = normalize_source_(source_id);
    const auto it = config.sources.find(key);
    if (it != config.sources.end())
    {
      return it->second;
    }
    SourceSettings settings;
    settings.max_qps = config.default_max_qps;
    settings.priority = config.default_priority;
    return settings;
  }

  const char*
  limit_reason_to_string(LimitReason reason) noexcept
  {
    switch (reason)
    {
    case LimitReason::MaxQps: return "MaxSrcQps";
    case LimitReason::PriorityShed: return "SrcQpsPriority";
    case LimitReason::Disabled: return "disabled";
    case LimitReason::None:
    default: return "none";
    }
  }

  bool
  try_take_token(
    std::uint64_t max_qps,
    std::uint64_t now_ns,
    std::atomic<std::int64_t>& tokens_milli,
    std::atomic<std::uint64_t>& last_refill_ns) noexcept
  {
    if (max_qps == 0)
    {
      return true;
    }

    const std::int64_t capacity_milli =
      static_cast<std::int64_t>(max_qps) * 1000LL;
    const std::int64_t cost_milli = 1000LL;

    for (int attempt = 0; attempt < 8; ++attempt)
    {
      std::uint64_t last = last_refill_ns.load(std::memory_order_relaxed);
      if (last == 0)
      {
        if (last_refill_ns.compare_exchange_weak(
            last,
            now_ns,
            std::memory_order_relaxed,
            std::memory_order_relaxed))
        {
          tokens_milli.store(capacity_milli, std::memory_order_relaxed);
          last = now_ns;
        }
        else if (last == 0)
        {
          continue;
        }
      }

      std::int64_t tokens = tokens_milli.load(std::memory_order_relaxed);
      std::int64_t refilled = tokens;
      if (now_ns > last)
      {
        const std::uint64_t elapsed_ns = now_ns - last;
        // milli-tokens += max_qps * elapsed_ns / 1e6
        const std::uint64_t add =
          (max_qps * elapsed_ns) / 1000000ULL;
        if (add > 0)
        {
          const std::int64_t add_i = static_cast<std::int64_t>(
            std::min<std::uint64_t>(add, static_cast<std::uint64_t>(capacity_milli)));
          refilled = std::min(capacity_milli, tokens + add_i);
          std::uint64_t expected_last = last;
          if (!last_refill_ns.compare_exchange_weak(
              expected_last,
              now_ns,
              std::memory_order_relaxed,
              std::memory_order_relaxed))
          {
            continue;
          }
          // Best-effort publish refilled amount before consume.
          tokens_milli.compare_exchange_weak(
            tokens,
            refilled,
            std::memory_order_relaxed,
            std::memory_order_relaxed);
          tokens = tokens_milli.load(std::memory_order_relaxed);
          refilled = tokens;
        }
      }

      if (refilled < cost_milli)
      {
        return false;
      }

      const std::int64_t next = refilled - cost_milli;
      if (tokens_milli.compare_exchange_weak(
          refilled,
          next,
          std::memory_order_relaxed,
          std::memory_order_relaxed))
      {
        return true;
      }
    }

    return false;
  }

  Controller::Controller()
    : config_(std::make_shared<const Config>())
  {}

  void
  Controller::reload() noexcept
  {
    const bool disabled_now = file_exists_(DISABLE_FILE);
    const std::uint64_t mtime = file_mtime_ns_(CONFIG_FILE);

    bool need_config = false;
    {
      std::lock_guard lock(lock_);
      const bool was_disabled = disabled_;
      disabled_ = disabled_now;
      need_config = disabled_now || was_disabled || (mtime != config_mtime_ns_);
    }

    if (!need_config)
    {
      return;
    }

    auto loaded = std::make_shared<const Config>(
      disabled_now ? Config() : load_config_file_());

    std::lock_guard lock(lock_);
    disabled_ = disabled_now;
    config_ = loaded;
    config_mtime_ns_ = mtime;

    // Never erase buckets: pointers may be used off-lock on the hot path.
    auto ensure = [&](const std::string& key, const SourceSettings& settings)
    {
      auto it = buckets_.find(key);
      if (it == buckets_.end())
      {
        auto bucket = std::make_unique<Bucket>();
        bucket->tokens_milli.store(
          static_cast<std::int64_t>(settings.max_qps) * 1000LL,
          std::memory_order_relaxed);
        bucket->last_refill_ns.store(0, std::memory_order_relaxed);
        bucket->max_qps = settings.max_qps;
        bucket->priority = settings.priority;
        buckets_.emplace(key, std::move(bucket));
        return;
      }
      it->second->max_qps = settings.max_qps;
      it->second->priority = settings.priority;
    };

    ensure(UNKNOWN_SOURCE, resolve_source(*loaded, UNKNOWN_SOURCE));
    for (const auto& [source_id, settings] : loaded->sources)
    {
      ensure(source_id, settings);
    }
  }

  bool
  Controller::disabled() const noexcept
  {
    std::lock_guard lock(lock_);
    return disabled_;
  }

  bool
  Controller::active() const noexcept
  {
    std::lock_guard lock(lock_);
    return !disabled_ && config_ && config_->enabled;
  }

  Config
  Controller::config() const noexcept
  {
    std::lock_guard lock(lock_);
    return config_ ? *config_ : Config();
  }

  Controller::Bucket&
  Controller::bucket_for_(std::string_view source_id, const Config& config)
  {
    const std::string key = normalize_source_(source_id);
    auto it = buckets_.find(key);
    if (it != buckets_.end())
    {
      return *it->second;
    }

    const SourceSettings settings = resolve_source(config, key);
    auto bucket = std::make_unique<Bucket>();
    bucket->max_qps = settings.max_qps;
    bucket->priority = settings.priority;
    bucket->tokens_milli.store(
      static_cast<std::int64_t>(settings.max_qps) * 1000LL,
      std::memory_order_relaxed);
    bucket->last_refill_ns.store(0, std::memory_order_relaxed);
    auto& ref = *bucket;
    buckets_.emplace(key, std::move(bucket));
    return ref;
  }

  AdmitResult
  Controller::try_admit(
    std::string_view source_id,
    unsigned long pending_count,
    unsigned long max_pending) noexcept
  {
    AdmitResult result;
    std::shared_ptr<const Config> snap;
    Bucket* bucket = nullptr;
    int priority = 0;
    std::uint64_t limit = 0;
    double soft_ratio = 0.7;
    {
      std::lock_guard lock(lock_);
      if (disabled_ || !config_ || !config_->enabled)
      {
        result.ok = true;
        result.reason = LimitReason::Disabled;
        return result;
      }
      snap = config_;
      soft_ratio = snap->soft_pending_ratio;
      bucket = &bucket_for_(source_id, *snap);
      priority = bucket->priority;
      limit = bucket->max_qps;
    }

    if (max_pending > 0 && soft_ratio > 0.0)
    {
      const double soft = static_cast<double>(max_pending) * soft_ratio;
      if (static_cast<double>(pending_count) > soft && priority <= 0)
      {
        result.ok = false;
        result.reason = LimitReason::PriorityShed;
        return result;
      }
    }

    if (!try_take_token(
        limit,
        now_ns_(),
        bucket->tokens_milli,
        bucket->last_refill_ns))
    {
      result.ok = false;
      result.reason = LimitReason::MaxQps;
      return result;
    }

    result.ok = true;
    result.reason = LimitReason::None;
    return result;
  }

  std::uint64_t
  Controller::effective_max_qps(std::string_view source_id) const noexcept
  {
    std::lock_guard lock(lock_);
    if (!config_)
    {
      return 0;
    }
    return resolve_source(*config_, source_id).max_qps;
  }
}
