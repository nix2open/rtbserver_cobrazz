#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

#include "CanonicalMmpEvent.hpp"

namespace AdServer::Mmp
{
  class Config
  {
  public:
    Config();

    // Hot-reload by mtime. Safe to call on every request.
    void
    reload_if_needed() noexcept;

    std::shared_ptr<const ConnectorConfig>
    connector(unsigned mmp_id) const noexcept;

    std::shared_ptr<const CloudConfig>
    cloud(const std::string& cloud_id) const noexcept;

  private:
    using ConnectorMap =
      std::unordered_map<unsigned, std::shared_ptr<const ConnectorConfig>>;
    using CloudMap =
      std::unordered_map<std::string, std::shared_ptr<const CloudConfig>>;

    void
    load_builtin_connectors_(ConnectorMap& out) const;

    bool
    load_connectors_file_(const char* path, ConnectorMap& out) const noexcept;

    bool
    load_clouds_file_(const char* path, CloudMap& out) const noexcept;

    mutable std::mutex mutex_;
    ConnectorMap connectors_;
    CloudMap clouds_;
    std::uint64_t connectors_mtime_ns_ = 0;
    std::uint64_t clouds_mtime_ns_ = 0;
  };
}
