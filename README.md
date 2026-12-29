# Twite

![Twite icon](app/TrenchBroom/resources/graphics/images/AppIcon.png)

**TrenchBroom with integrated texture editing.** Twite is a level editor for Quake-engine based games that will put a layered pixel art editor beside the map view, so that every brush stroke shows in the 3D view as it happens.

Twite is in early development. The texture editor does not exist yet, see the [plan](docs/PLAN.md).

## Relation to TrenchBroom

Twite is a modified version of [TrenchBroom](https://github.com/TrenchBroom/TrenchBroom) by Kristian Duske and the TrenchBroom contributors. It was forked in December 2026 from commit `8a938d8`; the git history shows every change since. It is not affiliated with the TrenchBroom project, so please report Twite's bugs [here](https://github.com/SebastianSchneiderbauer/Twite/issues) and not there.

Twite uses its own settings folder and can be installed beside TrenchBroom. Maps stay compatible with both. New maps use the Valve 220 format by default.

The [TrenchBroom manual](https://trenchbroom.github.io/manual/latest) covers everything except texture editing.

## Features from TrenchBroom
* **General**
  - Full support for editing in 3D and in up to three 2D views
  - High performance renderer with support for huge maps
  - Unlimited Undo and Redo
  - Macro-like command repetition
  - Issue browser with automatic quick fixes
  - Point file support
  - Automatic backups
  - .obj file export
  - Free and cross platform
* **Brush Editing**
  - Robust vertex editing with edge and face splitting and manipulating multiple vertices together
  - Clipping tool with two and three points
  - Scaling and shearing tools
  - CSG operations: merge, subtract, intersect
  - UV view for easy texture manipulations
  - Precise texture lock for all brush editing operations
  - Multiple material collections
* **Entity Editing**
  - Entity browser with drag and drop support
  - Support for FGD and DEF files for entity definitions
  - Mod support
  - Entity link visualization
  - Displays 3D models in the editor
  - Smart entity property editors
* **Supported Games**
  - Quake (Standard and Valve 220 file formats)
  - Quake 2
  - Quake 3 (partial, no patches or brush primitives yet)
  - Hexen 2
  - Daikatana
  - Generic (for custom engines)
  - More games can be supported with custom game configurations


## License

GPLv3 or later, like TrenchBroom. See [LICENSE.txt](LICENSE.txt).

## Compiling

Read [BUILD.md](BUILD.md) for instructions.

# Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) for more information.

# Credits
- [Qt](https://www.qt.io/)
- [FreeType](https://www.freetype.org/)
- [FreeImage](https://freeimage.sourceforge.io/)
- [LibreSprite](https://github.com/LibreSprite/LibreSprite), MIT-licensed image code by David Capello and the LibreSprite contributors
- [TinyXML](http://www.grinninglizard.com/tinyxml/)
- miniz
- [Assimp](https://www.assimp.org/)
- [Catch2](https://github.com/catchorg/Catch2)
- [CMake](https://cmake.org/)
- [Pandoc](https://www.pandoc.org/)
- Quake icons by [Th3 ProphetMan](https://www.deviantart.com/th3-prophetman)
- Hexen 2 icon by [thedoctor45](https://www.deviantart.com/thedoctor45)
- [Source Sans Pro](https://fonts.google.com/specimen/Source+Sans+Pro) font
