# Vendored code, see vendor/libresprite/README.md. It does not use CompilerConfig because
# it does not compile cleanly with our warning flags.
add_library(LibreSpriteImageLib STATIC)

set(LIBRESPRITE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/vendor/libresprite)

target_sources(LibreSpriteImageLib
  PRIVATE
    ${LIBRESPRITE_DIR}/doc/algo.cpp
    ${LIBRESPRITE_DIR}/doc/algorithm/floodfill.cpp
    ${LIBRESPRITE_DIR}/doc/algorithm/polygon.cpp
    ${LIBRESPRITE_DIR}/doc/blend_funcs.cpp
    ${LIBRESPRITE_DIR}/doc/blend_mode.cpp
    ${LIBRESPRITE_DIR}/doc/brush.cpp
    ${LIBRESPRITE_DIR}/doc/brush_type.cpp
    ${LIBRESPRITE_DIR}/doc/image.cpp
    ${LIBRESPRITE_DIR}/doc/image_impl.cpp
    ${LIBRESPRITE_DIR}/doc/mask.cpp
    ${LIBRESPRITE_DIR}/doc/object.cpp
    ${LIBRESPRITE_DIR}/doc/palette.cpp
    ${LIBRESPRITE_DIR}/doc/primitives.cpp
    ${LIBRESPRITE_DIR}/doc/remap.cpp
    ${LIBRESPRITE_DIR}/doc/rgbmap.cpp
    ${LIBRESPRITE_DIR}/gfx/clip.cpp
)

target_include_directories(LibreSpriteImageLib SYSTEM
  PUBLIC
    ${LIBRESPRITE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/vendor/support
)

if(MSVC)
  target_compile_definitions(LibreSpriteImageLib PRIVATE _CRT_SECURE_NO_WARNINGS)
  target_compile_options(LibreSpriteImageLib PRIVATE /EHsc /W0)
else()
  target_compile_options(LibreSpriteImageLib PRIVATE -w)
endif()

add_library(TbPaintLib STATIC)

target_sources(TbPaintLib
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/BrushEffects.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ColorRamp.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/FreehandStroke.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ImportImage.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/PaintDocument.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/PaintImage.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/PaintMask.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/PaintPalette.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/PaintRect.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/PaintSelection.cpp

  PUBLIC FILE_SET headers TYPE HEADERS
    BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/include
    FILES
      ${CMAKE_CURRENT_SOURCE_DIR}/include/paint/AnimationSettings.h
      ${CMAKE_CURRENT_SOURCE_DIR}/include/paint/BrushEffects.h
      ${CMAKE_CURRENT_SOURCE_DIR}/include/paint/ColorRamp.h
      ${CMAKE_CURRENT_SOURCE_DIR}/include/paint/FreehandStroke.h
      ${CMAKE_CURRENT_SOURCE_DIR}/include/paint/ImportImage.h
      ${CMAKE_CURRENT_SOURCE_DIR}/include/paint/PaintDocument.h
      ${CMAKE_CURRENT_SOURCE_DIR}/include/paint/PaintImage.h
      ${CMAKE_CURRENT_SOURCE_DIR}/include/paint/PaintMask.h
      ${CMAKE_CURRENT_SOURCE_DIR}/include/paint/PaintPalette.h
      ${CMAKE_CURRENT_SOURCE_DIR}/include/paint/PaintRect.h
      ${CMAKE_CURRENT_SOURCE_DIR}/include/paint/PaintSelection.h
)

target_link_libraries(TbPaintLib
  PRIVATE
    CompilerConfig
    PrecompileStdHeaders
    LibreSpriteImageLib
  PUBLIC
    KdLib
    TbBaseLib
)

add_subdirectory(test)
