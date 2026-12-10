#include "MmpClickIndex.hpp"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sys/stat.h>

namespace FrontendCommons
{
  namespace
  {
    bool
    file_exists_(const char* path) noexcept
    {
      struct stat st;
      return ::stat(path, &st) == 0;
    }

    void
    mkdir_p_(const std::string& path) noexcept
    {
      if (path.empty() || file_exists_(path.c_str()))
      {
        return;
      }
      std::string cur;
      cur.reserve(path.size());
      for (std::size_t i = 0; i < path.size(); ++i)
      {
        cur.push_back(path[i]);
        if (path[i] == '/' || i + 1 == path.size())
        {
          if (cur.size() > 1 && !file_exists_(cur.c_str()))
          {
            ::mkdir(cur.c_str(), 0755);
          }
        }
      }
    }

    std::string
    sanitize_id_(const std::string& click_id)
    {
      std::string out;
      out.reserve(click_id.size());
      for (char c : click_id)
      {
        if (std::isalnum(static_cast<unsigned char>(c)) ||
          c == '-' || c == '_' || c == '.')
        {
          out.push_back(c);
        }
        else
        {
          out.push_back('_');
        }
      }
      return out.empty() ? "_" : out;
    }
  }

  void
  mmp_click_index_put(
    const std::string& index_dir,
    const MmpClickIndexRecord& record) noexcept
  {
    if (record.click_id.empty() || index_dir.empty())
    {
      return;
    }
    try
    {
      mkdir_p_(index_dir);
      const std::string path =
        index_dir + "/" + sanitize_id_(record.click_id) + ".clk";
      std::ofstream out(path, std::ios::trunc);
      if (!out)
      {
        return;
      }
      out << record.click_time << '\n'
        << record.click_id << '\n'
        << record.request_id << '\n'
        << record.cloud_id << '\n'
        << record.adv_account_id << '\n'
        << record.campaign_id << '\n'
        << record.ccg_id << '\n'
        << record.cc_id << '\n'
        << record.tag_id << '\n'
        << record.colo_id << '\n'
        << record.source_id << '\n'
        << record.uid << '\n'
        << record.idfa << '\n'
        << record.gaid << '\n'
        << record.app_id << '\n'
        << record.creative_id << '\n';
    }
    catch (...)
    {
    }
  }

  bool
  mmp_click_index_get(
    const std::string& index_dir,
    const std::string& click_id,
    MmpClickIndexRecord& out) noexcept
  {
    if (click_id.empty() || index_dir.empty())
    {
      return false;
    }
    try
    {
      const std::string path =
        index_dir + "/" + sanitize_id_(click_id) + ".clk";
      std::ifstream in(path);
      if (!in)
      {
        return false;
      }
      MmpClickIndexRecord rec;
      std::string line;
      if (!std::getline(in, line)) return false;
      rec.click_time = std::strtoll(line.c_str(), nullptr, 10);
      if (!std::getline(in, rec.click_id)) return false;
      if (!std::getline(in, rec.request_id)) return false;
      if (!std::getline(in, rec.cloud_id)) return false;
      if (!std::getline(in, line)) return false;
      rec.adv_account_id = static_cast<unsigned>(std::strtoul(line.c_str(), nullptr, 10));
      if (!std::getline(in, line)) return false;
      rec.campaign_id = static_cast<unsigned>(std::strtoul(line.c_str(), nullptr, 10));
      if (!std::getline(in, line)) return false;
      rec.ccg_id = static_cast<unsigned>(std::strtoul(line.c_str(), nullptr, 10));
      if (!std::getline(in, line)) return false;
      rec.cc_id = static_cast<unsigned>(std::strtoul(line.c_str(), nullptr, 10));
      if (!std::getline(in, line)) return false;
      rec.tag_id = static_cast<unsigned>(std::strtoul(line.c_str(), nullptr, 10));
      if (!std::getline(in, line)) return false;
      rec.colo_id = static_cast<unsigned>(std::strtoul(line.c_str(), nullptr, 10));
      if (!std::getline(in, rec.source_id)) return false;
      if (!std::getline(in, rec.uid)) return false;
      if (!std::getline(in, rec.idfa)) return false;
      if (!std::getline(in, rec.gaid)) return false;
      if (!std::getline(in, rec.app_id)) return false;
      if (!std::getline(in, line)) return false;
      rec.creative_id = static_cast<unsigned>(std::strtoul(line.c_str(), nullptr, 10));
      out = rec;
      return true;
    }
    catch (...)
    {
      return false;
    }
  }
}
