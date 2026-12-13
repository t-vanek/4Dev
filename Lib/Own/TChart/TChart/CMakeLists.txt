# Compiled data tables and strings (TChart.vcxproj)

add_library(TChart STATIC
    stdafx.cpp
    TChart.cpp
)
target_compile_definitions(TChart PRIVATE $<$<PLATFORM_ID:Windows>:WIN32> NDEBUG)
target_include_directories(TChart
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE
        "${TCLIENT_LIB_OWN}/TProtocol/Include"
)
target_link_libraries(TChart
    PRIVATE
        tclient_options
)
