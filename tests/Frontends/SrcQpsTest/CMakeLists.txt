add_executable(SrcQpsTest
  SrcQpsTest.cpp
  ${CMAKE_SOURCE_DIR}/Frontends/Modules/BiddingFrontend/SrcQps.cpp)

target_include_directories(SrcQpsTest PRIVATE ${CMAKE_SOURCE_DIR})
