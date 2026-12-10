add_library(MmpFrontend SHARED
  RequestInfoFiller.cpp
  MmpConfig.cpp
  MmpMapper.cpp
  MmpEventLogger.cpp
  MmpClickStore.cpp
  MmpFrontend.cpp
)

target_link_libraries(MmpFrontend
  PRIVATE
    Commons
    CommonModule
    FeConfigXSD
    FCGI
    LogCommons
    HTTP
    Generics
    Logger
)
