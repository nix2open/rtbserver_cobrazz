#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

#include <Frontends/Modules/BiddingFrontend/KeywordFormatter.hpp>

namespace
{
  __attribute__((noinline)) void overwrite_stack()
  {
    volatile char scratch[4096];
    for (std::size_t i = 0; i < sizeof(scratch); ++i)
    {
      scratch[i] = '!';
    }
  }

  template<typename StringType>
  void check_numeric_lifetime()
  {
    AdServer::Bidding::BasicKeywordFormatter<StringType> formatter("otm");
    formatter.add_yob(1984UL);
    formatter.add_age(42UL);
    formatter.add_yob(0UL);
    formatter.add_age(std::numeric_limits<unsigned long>::max());
    overwrite_stack();
    const std::string maximum = std::to_string(std::numeric_limits<unsigned long>::max());
    const std::string expected = "rtbyob1984\nrtbotmyob1984\nrtbage42\nrtbotmage42\n"
      "rtbyob0\nrtbotmyob0\nrtbage" + maximum + "\nrtbotmage" + maximum;
    std::string actual;
    formatter.assign_to(actual);
    if (actual != expected)
    {
      throw std::runtime_error("Numeric keyword changed after its source buffer expired");
    }
    formatter.assign_to(actual);
    if (actual != expected + '\n' + expected)
    {
      throw std::runtime_error("Repeated keyword serialization changed numeric values");
    }
  }

  template<typename StringType>
  void check_geo_keywords()
  {
    AdServer::Bidding::BasicKeywordFormatter<StringType> formatter("otm");
    const AdServer::CampaignSvcs::CoordDecimal lat("48.8566");
    const AdServer::CampaignSvcs::CoordDecimal lon("44.8");
    formatter.add_geo(lat, lon);
    overwrite_stack();

    const std::string expected =
      "poadgeopp1x48d8x44d8\n"
      "poadgeopp2x48d85x44d80\n"
      "poadgeopp3x48d856x44d800";
    std::string actual;
    formatter.assign_to(actual);
    if (actual != expected)
    {
      throw std::runtime_error(
        std::string("Unexpected geo keywords: ") + actual);
    }

    const auto p1 = formatter.make_geo_keyword(lat, lon, 1);
    if (std::string(p1.data(), p1.size()) != "poadgeopp1x48d8x44d8")
    {
      throw std::runtime_error("Unexpected p1 geo keyword");
    }
  }
}

int main()
{
  try
  {
    check_numeric_lifetime<std::string>();
    check_numeric_lifetime<Generics::MonoString>();
    check_geo_keywords<std::string>();
    check_geo_keywords<Generics::MonoString>();
    std::cout << "KeywordFormatterTest: OK" << std::endl;
    return 0;
  }
  catch (const std::exception& ex)
  {
    std::cerr << ex.what() << std::endl;
    return 1;
  }
}
