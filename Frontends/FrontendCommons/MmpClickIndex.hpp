#pragma once

#include <cstdint>
#include <string>

namespace FrontendCommons
{
  struct MmpClickIndexRecord
  {
    std::int64_t click_time = 0;
    std::string click_id;
    std::string request_id;
    std::string cloud_id;
    unsigned adv_account_id = 0;
    unsigned campaign_id = 0;
    unsigned ccg_id = 0;
    unsigned cc_id = 0;
    unsigned tag_id = 0;
    unsigned colo_id = 0;
    std::string source_id;
    std::string uid;
    std::string idfa;
    std::string gaid;
    std::string app_id;
    unsigned creative_id = 0;
  };

  // Shared on-disk click index for MMP postback join (docs/MMP_POSTBACK_SPEC.md).
  void
  mmp_click_index_put(
    const std::string& index_dir,
    const MmpClickIndexRecord& record) noexcept;

  bool
  mmp_click_index_get(
    const std::string& index_dir,
    const std::string& click_id,
    MmpClickIndexRecord& out) noexcept;
}
