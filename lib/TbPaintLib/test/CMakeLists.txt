add_executable(TbPaintLibTest)
EMBED_UTF8_MANIFEST(TbPaintLibTest)

target_sources(TbPaintLibTest PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_BrushEffects.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_ColorRamp.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_FreehandStroke.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_ImportImage.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_PaintDocument.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_PaintImage.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_PaintMask.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_PaintPalette.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_PaintRect.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/tst_PaintSelection.cpp
)

add_compile_definitions(CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1)

target_link_libraries(TbPaintLibTest
  PRIVATE
    CompilerConfig
    PrecompileStdHeaders
    Catch2::Catch2WithMain
    TbPaintLib
)

include(Catch)
catch_discover_tests(TbPaintLibTest)
