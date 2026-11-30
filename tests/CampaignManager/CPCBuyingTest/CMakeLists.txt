add_executable(CPCBuyingTest
  CPCBuyingTest.cpp
)

target_link_libraries(CPCBuyingTest
  PRIVATE
    Boost::headers
    CampaignConfig
    CampaignTypes
    HTTP
)

target_include_directories(CPCBuyingTest
  PRIVATE
    ${CMAKE_SOURCE_DIR}
)
