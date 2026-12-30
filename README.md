# Twite

![Twite icon](app/TrenchBroom/resources/graphics/images/AppIcon.png)

**TrenchBroom with integrated texture editing.** Twite is a level editor for Quake-engine based games with a pixel art editor beside the map view. Every brush stroke shows on the walls in the 3D view as it happens.

Twite is in early development and has no releases yet, so you have to [build it yourself](BUILD.md). So far it has only been tested on macOS. The [plan](docs/PLAN.md) shows what is done and what comes next.

## Texture editing

Open the texture editor with *View > Toggle Texture Editor*, then select a face or click a texture in the browser.

- **Paint:** pencil (B), eraser (E), line (N), rectangle (R), ellipse (O), fill (G), select (S) and eyedropper (I), with a palette of the texture's colours, a pixel grid and zoom. Brushes have a size and an opacity, and the canvas shows what they will cover. Noise (D) adds dirt, shade (H) makes pixels one step lighter or darker, blur (U) softens, and a panel (K) makes shades between two colours.
- **Select:** move, stretch, rotate, flip, copy and paste the selected pixels. Hold Shift to add to the selection. While there is one, all tools only draw inside of it.
- **Resize:** press C and drag the corners of the frame, or type a size. This cuts the texture or adds transparent pixels, without scaling it. Return applies it.
- **Tabs:** each open texture has a tab with its own undo history. Selecting a brush opens the textures of all its faces. Lock the tabs to keep the current texture in view while you select other things. The + tab creates or imports a texture.
- **Layers:** the *Layers* button (L) shows them. Add, hide, rename, reorder and merge layers, and set their opacity. A texture with layers keeps them in an OpenRaster file (`textures_src/<name>.ora`), the open format that Krita and GIMP use too.
- **Animated textures for Godot:** the *Animate* button (A) gives a texture frames, scrolling and glow, and plays them on the walls in the map views too. In the game, they move with an unmodified [Qodot](https://github.com/QodotPlugin/Qodot), or another map loader that uses a Godot material (`.tres`) with the same name as the texture. Everywhere else, the texture stays still and shows its first frame. A material that Twite didn't write is never changed.
- **Seamless textures:** repeat the texture in all directions (T) and draw across its edges. Strokes can also be mirrored (X and Y).
- **Import:** *File > Import Image...*, or drop or paste an image into the texture editor. A preview shows the result while you choose the size, the part of the image, the colours and the dithering.
- **Save:** *File > Save Texture* appears in place of *Save Document* while the texture editor has the focus. The original file is kept once as `<name>.png.bak`.
- **Fork:** *File > Fork Texture* copies a texture and gives the copy to the selected faces at once. With a single face selected, the copy has exactly the size of that face, already lined up, which makes variations for one specific wall easy. This is how you change textures that cannot be saved in place, such as those in WADs or JPEG files.
- **New:** *File > New Texture...* creates a blank texture in any size up to 4096 × 4096.
- **Try first, name later:** forks and new textures have no file until you press Ctrl+S (Cmd+S on macOS) and choose a name and a folder. If you close the tab instead, the texture is gone and its faces look as before.
- **Rename, delete, reveal:** right-click a texture in the browser. The faces of the open map follow; other maps are not changed.

**Current limits:** Twite saves PNG and TGA files only. The Quake, Hexen 2 and Half-Life profiles load their textures from WADs, so you can paint there, but not save, fork or create textures yet. Writing WADs is planned.

## Relation to TrenchBroom

Twite is a modified version of [TrenchBroom](https://github.com/TrenchBroom/TrenchBroom) by Kristian Duske and the TrenchBroom contributors. It was forked in December 2026 from commit `8a938d8`; the [comparison with TrenchBroom](https://github.com/TrenchBroom/TrenchBroom/compare/master...SebastianSchneiderbauer:Twite:master) shows every change since. It is not affiliated with the TrenchBroom project, so please report Twite's bugs [here](https://github.com/SebastianSchneiderbauer/Twite/issues) and not there.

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

GPLv3 or later, like TrenchBroom. See [LICENSE.txt](LICENSE.txt). The Twite logo and the icons made from it are licensed under [CC BY-SA 2.0](https://creativecommons.org/licenses/by-sa/2.0/) instead, see the credits.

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
- Logo: [photo of flying twites](https://www.flickr.com/photos/145489125@N03/53540050139/) by [peterichman](https://www.flickr.com/photos/145489125@N03/), [CC BY-SA 2.0](https://creativecommons.org/licenses/by-sa/2.0/). One bird was cut out, colored brownish orange and placed on a plain background.
- Quake icons by [Th3 ProphetMan](https://www.deviantart.com/th3-prophetman)
- Hexen 2 icon by [thedoctor45](https://www.deviantart.com/thedoctor45)
- [Source Sans Pro](https://fonts.google.com/specimen/Source+Sans+Pro) font
