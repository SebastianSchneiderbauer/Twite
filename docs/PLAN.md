# Twite: TrenchBroom with integrated texture editing

29 December 2026 · Sebastian Schneiderbauer

Twite is a TrenchBroom fork with a layered pixel art editor beside the map view, where every brush stroke shows in the 3D view as it happens. The first release works with ordinary image files in a textures folder; WAD support follows in a later update. TrenchBroom already has most of the plumbing. The three real gaps are partial texture uploads, saving textures and the paint tools themselves. New maps use the Valve 220 format by default.

## Name: Twite

**Twite** stands for “TrenchBroom with integrated texture editing”, in the spirit of old technical abbreviations such as WAD. A [twite](https://www.rspb.org.uk/birds-and-wildlife/twite) is also a small brown finch, which gives the project its mascot and icon.

- Write it **Twite** in text and `twite` for the binary, the repository and folders. It rhymes with “white”.
- Show the long form next to the name in the README, the About dialog and the repository description.
- The name is free on npm, PyPI and crates.io. A few small GitHub projects, mostly old Twitter tools, share it. Trademark registers and domains are unchecked.

## License: GPLv3 or later

Forking, renaming and even selling the result are all allowed. TrenchBroom ships the [GPLv3 text](https://github.com/TrenchBroom/TrenchBroom/blob/master/LICENSE.txt), and its source headers add “or any later version”. This is a reading of the license, not legal advice.

- **The fork stays GPLv3 or later.** Anyone who gets a binary must be able to get the matching source.
- **Copyright notices stay.** Keep the existing headers, mark changed files as modified, and credit Kristian Duske and the contributors in the About dialog.
- **MIT, zlib and Apache 2.0 code can go in.** So can GPLv3 and “GPLv2 or later” code.
- **“GPLv2 only” code cannot.** The FSF’s [compatibility matrix](https://gplv3.fsf.org/dd3-faq) rules out copying it into a GPLv3 project. That affects most of LibreSprite.
- **Aseprite’s code is off limits.** It moved from the GPL to a [proprietary EULA](https://github.com/aseprite/aseprite/blob/main/EULA.txt) in 2016.
- **Game textures are not covered.** Quake’s own textures belong to id Software, so forks of them should not ship with the app.

## What the texture editor does

The editor opens as a resizable pane between the map view and the inspector. Right-click a texture in the browser, or a face in the map, and choose one of three actions.

| Action | Result | Default safeguard |
| --- | --- | --- |
| **Modify** | Same name, so every face using it changes | Backs up the file first; textures inside game packages are read-only and offer Fork instead |
| **Fork** | Copy under a new name | The selected faces get the copy at once; a menu offers all faces or none. The name is asked for when it is saved |
| **New** | Blank or from an imported image | Suggests sizes such as 64×64 or 128×128, but accepts any |

**First release**

- Pencil, eraser, line, rectangle, flood fill, eyedropper, select and move
- Pixel-perfect strokes, mirror symmetry, and wrap-around drawing for seamless tiles
- Layers with visibility, opacity, reorder and merge
- Palette panel with saved palettes and an optional colour limit for a retro look
- Import by file dialog, drag and drop or paste, with resize, crop, palette matching and optional dithering
- Tiled 3×3 preview, pixel grid, and undo per texture

**Later**

- Painting directly on faces in the 3D view, then WAD2 and WAD3 support
- Shade ramps, dither brushes, gradient fill, blend modes and custom brushes
- Animated Quake textures (`+0name`, `+1name`) with frame playback
- Opening Aseprite files with their layers

**Not planned:** normal maps, PBR channels, smart materials or a node graph. Those are what Substance Painter is for, and classic Quake textures use none of them.

## Architecture: how live updates work

Live painting needs one small new path through the existing resource system, not a second renderer. This comes from reading upstream commit `8a938d8` (27 December 2026); the app itself has not been built yet.

```mermaid
flowchart LR
  subgraph live["During the stroke"]
    pane["Texture editor pane (new)<br/>Qt widget in TbUiLib"] --> paint["Paint document (new)<br/>TbPaintLib: layers and undo"]
    paint --> flat["Flatten changed area (new)<br/>merge layers, palette, mips"]
    flat --> patch["Pixel patch on Texture (new)<br/>texSubImage2D, same texture ID"]
    patch --> rm["ResourceManager (existing)<br/>20 ms timer uploads patches"]
    rm --> views["3D, 2D, UV and browser views (existing)<br/>redraw, geometry left alone"]
  end
  subgraph save["On save"]
    sv["Save (new)<br/>layers to .ora, pixels flattened"] --> wr["Format writers (new)<br/>PNG first, WAD later"]
    wr --> re["Asset reload (existing)<br/>only what changed on disk"]
  end
  pane --> sv
```

What the source shows, and what the fork has to add:

- **Layout is easy.** `MapWindow` is a horizontal splitter with the map view and the inspector. The editor becomes a third widget in it, and its size is saved like the others.
- **Textures upload whole, once.** `Texture::upload` creates a new GL texture and drops the pixel data. There is no partial upload in the `Gl` interface, so `texSubImage2D` goes into `Gl`, `GlQt`, `GlDebug` and `MockGl`.
- **Finished textures are never revisited.** `Resource::needsProcessing` returns false once a texture is ready. It must also return true while a pixel patch is waiting.
- **Notifications are too heavy for strokes.** `MapRenderer::resourcesWereProcessed` invalidates every face using the material. A pixels-only notification should just redraw; a size change still takes the full route.
- **Reload replaces `Material` objects.** The editor must refer to textures by name and reapply unsaved strokes after a reload, never hold a `Material*`.
- **Two undo histories.** Map edits and texture edits stay separate, and the focused pane decides what Ctrl+Z does.

The canvas can be a plain `QPainter` widget. Classic textures are small enough that it needs no GPU code.

## Formats and saving

**Valve 220 is the default map format.** The first entry under `fileformats` in each game’s `GameConfig.cfg` is the default. Quake, Half-Life and the Quake 3 style games already list a Valve variant first. Generic, Hexen 2 and the Quake 2 style games list another format first, so the fork reorders those.

Valve 220 stores the texture axes per face, but scale and offset are still counted in texels. Doubling a texture’s resolution would therefore double its size on the wall. When a fork or resize changes the resolution, the editor offers to keep the world size:

- new scale = old scale × old size ÷ new size
- new offset = old offset × new size ÷ old size

That rewrite is a normal map edit, so it is undoable.

| Target | Colours | Rules the editor enforces | When |
| --- | --- | --- | --- |
| PNG, TGA in a textures folder (Generic, Quake 3) | Full RGBA | None | First release, using the FreeImage library TrenchBroom already includes |
| WAD2 (Quake, Hexen 2) | Shared 256-colour game palette | Size in multiples of 16, 4 mip levels, names up to 15 characters | Later update |
| WAD3 (Half-Life) | Own 256-colour palette per texture | Same as WAD2 | Later update |
| WAL (Quake 2) | Shared palette | Keep surface flags and animation name | After WAD |

The paint engine does not know where a texture is stored. Each format is a separate writer behind one interface, so adding WADs later leaves the editor itself unchanged. Existing WADs still load and display from day one, because TrenchBroom reads them already; they just cannot be edited in place, only forked to PNG where the game supports it.

**Two Quake palette rules apply once WAD support arrives.** Indices [224 to 255 are fullbright](https://quakewiki.org/wiki/palette.lmp), so they glow in the dark. Import must not map ordinary colours onto them unless asked. Index 255 is the transparent colour in textures whose name starts with `{`.

**Three places a texture lives**

1. **Source file:** an OpenRaster `.ora` per texture, with all layers, kept in a `textures_src` folder. It is a zip of PNGs plus XML, which Krita and GIMP open. TrenchBroom already bundles a zip and an XML library.
2. **Game texture:** the flattened PNG in the textures folder, which the map and the engine use. Forks and new textures are simply new files there.
3. **Project WAD, later:** the same textures packed into `<mapname>_textures.wad` and added to the map’s `wad` property.

## Open source projects to build on

**Use the image core of LibreSprite’s `doc` module as the paint engine, and write the layer model and the interface fresh.** LibreSprite as a whole is GPLv2 only, which a GPLv3 fork cannot absorb. But every source file in `doc` and `render` carries an MIT header: about 18,000 lines, inherited from Aseprite before its license change. One file they include does not, see the notes on the vendored code. They cover layers, palettes, blending, flood fill, line and shape drawing, pixel-art rotation, colour matching and dithering.

This was tested, not just read. The two modules and their helpers were compiled outside LibreSprite with a small hand-written config header. A test program then blended two layers correctly and converted the result to a 256-colour palette. Flattening a 64×64 texture took about 0.02 ms.

| Project | License | Stack | Verdict |
| --- | --- | --- | --- |
| [LibreSprite](https://github.com/LibreSprite/LibreSprite) `doc`, `render` | MIT | C++ | **Reuse** as the paint engine |
| LibreSprite `app`, `filters` | GPLv2 only | C++ | Do not copy |
| [Slate](https://github.com/mitchcurtis/slate) | GPLv3 or later | C++, Qt Quick | **Borrow** tool and undo logic; its canvas is tied to QML, TrenchBroom uses Qt Widgets |
| [SLADE](https://github.com/sirjuddington/SLADE) | GPLv2 or later | C++ | **Borrow** WAD2 and WAD3 handling, for the later update |
| [qpakman](https://github.com/bunder/qpakman) | GPLv2 or later | C++ | **Borrow** mip and fullbright conversion, for the later update |
| [cute\_aseprite](https://github.com/RandyGaul/cute_headers) | zlib or public domain | C header | **Reuse** later to open Aseprite files |
| [Pixelorama](https://github.com/Orama-Interactive/Pixelorama) | MIT | Godot, GDScript | Study for tool design; wrong language to embed |
| [Blockbench](https://github.com/JannisX11/blockbench) | GPLv3 | JavaScript | Study for painting on 3D faces |
| [PixiEditor](https://github.com/PixiEditor/PixiEditor) | LGPLv3 | C# | Skip, wrong stack |
| [Aseprite](https://github.com/aseprite/aseprite) | Proprietary EULA | C++ | Do not copy |

[qthon](https://tunalad.github.io/projects/qthon) is the closest existing workflow: edit the WAD in a separate app, save, then reload it in TrenchBroom. Removing that round trip is the reason for this fork.

## Milestones

The live preview comes before the drawing tools, because it is the riskiest part and the reason the fork exists. Each milestone ends in something that can be demonstrated.

1. **Fork and rename.** Build upstream unchanged with Qt 6.10, then change the name, icon, settings folder and update check, and make Valve 220 the default.
   - Done when: the renamed app builds on Linux, macOS and Windows, runs beside TrenchBroom without sharing settings, and creates new maps in Valve 220.
2. **Live pixel path.** Add partial uploads, pending patches and the pixels-only notification, driven by a debug button that scribbles on a texture.
   - Done when: the scribble shows in the 3D, 2D and UV views within one 20 ms timer tick, with no geometry rebuild.
3. **Editor pane.** Bring in the paint engine and add the split view with pencil, eraser, eyedropper, fill, palette and undo.
   - Done when: dragging the pencil updates the wall during the stroke, and unsaved strokes survive an asset reload.
4. **Saving to the textures folder.** Add PNG export and `.ora` sources behind a format-neutral writer interface, then Modify, Fork and New.
   - Done when: a forked texture appears in the folder, on the wall and in the target engine without leaving the app.
5. **Import and layers.** Add the import dialog, palette matching, dithering, layer panel, symmetry, wrap-around drawing and tiled preview.
   - Done when: a photo can become a tiling pixel art texture without leaving the app. **This is the first public release, without WAD support.**
6. **Paint on faces.** Turn a click in the 3D view into a texture pixel. Face picking and UV calculation already exist, so this mostly connects them.
   - Done when: strokes in the 3D view land on the right pixel on rotated and scaled Valve 220 faces.
7. **WAD support.** Add the WAD2 and WAD3 writers, game palettes and the fullbright rules.
   - Done when: a WAD written by the app reads back identically, a Quake map using it compiles, and the texture looks right in the game.
8. **Animated textures for Godot.** Frames, scrolling and glow, saved as a Godot material that an unmodified Qodot uses instead of the image. This came before milestones 6 and 7, because the first game made with Twite uses Godot.
   - Done when: a texture that was animated in the app moves on the walls of a Godot game.
9. **Extras.** Aseprite import, WAL files and shade ramps.

## Hand-off to Claude Code

Milestones 1 to 4 are broken down below. Plan each later milestone in the repository when it is reached, because the code will have changed by then.

### Repository setup

The repository is a GitHub fork of TrenchBroom since 29 December 2026, and its main branch is `master`. It started as a plain repository, whose whole history moved over. To set up a clone:

```bash
git clone https://github.com/SebastianSchneiderbauer/Twite.git
cd Twite
git remote add upstream https://github.com/TrenchBroom/TrenchBroom.git
git remote set-url --push upstream DISABLED
```

**New pull requests target TrenchBroom by default**, because this is a fork. Always choose Twite as the target, with `gh pr create --repo SebastianSchneiderbauer/Twite` on the command line.

The clone must be complete, not shallow, and the tag must be there: the build reads its version number from `git describe`. Commit `8a938d8` is the version this plan was written against. It is on upstream's master, 82 commits after 2026.3-RC1; later release tags sit on separate release branches.

### Working rules

- Follow upstream’s `AGENTS.md` for build, tests, code style and commit prefixes. Add a `CLAUDE.md` that points to it and to `docs/PLAN.md`.
- **Rename what users see, not the code.** Keep the `tb` namespace, the `Tb…Lib` names and the file headers. Renaming them would make every upstream merge conflict.
- **Never rename the `_tb_` keys** in map files. They store layers and groups, and maps must stay readable in TrenchBroom.
- Put new code in new files where possible, and keep edits to upstream files small.
- Never copy from Aseprite or from LibreSprite’s `app` and `filters` folders. Record the source commit and license of everything vendored.
- Never open issues or pull requests on the TrenchBroom repository without asking first.

### Milestone 1: fork and rename

- [ ] **Baseline.** Build the `TrenchBroom` target unchanged with Qt 6.10, and with GCC 13 or later on Linux. Run all tests and note any that already fail. Done on macOS: all pass except `IssueBrowserView`, which crashes at random in upstream too. Linux and Windows are still open. Don't set `CCACHE_BASEDIR` locally, it breaks the `Unzip` test.
- [ ] **CI.** Remove `pr-bot`, `cherry-pick`, `pr-build-feedback` and `clean-commit`. Strip signing, notarization and manual deployment from the three platform workflows, then turn Actions on. The files are done; Actions cannot run yet.
- [x] **App identity.** Change the name and domain in `app/TrenchBroom/src/Main.cpp`, and the output name in `app/TrenchBroom/CMakeLists.txt`. Update the desktop, plist and Windows resource files. The icons are made by `graphics/twite/make_icons.py` in the app’s resources from a photo under CC BY-SA 2.0, so the credit in the README and the About dialog must stay, and the icons keep that license.
- [x] **Settings folder.** In `SystemPaths.cpp`, change `.TrenchBroom` to `.twite`, plus the log file name and the shared data folder.
- [x] **Visible text.** Update `AppInfoPanel.cpp`, `AboutDialog.cpp`, `ActionManager.cpp` and `CrashDialog.cpp`. The About dialog credits Kristian Duske and the TrenchBroom contributors and links to both repositories.
- [x] **Crash reports.** `CrashDialog.cpp` opens a new issue on TrenchBroom’s tracker. Point it at the Twite repository.
- [x] **Updater.** Make `shouldEnableUpdating` in `UpdateConfig.cpp` return false.
- [x] **Valve 220 default.** Reorder `fileformats` in the Generic, Hexen 2 and Quake 2 style game configs.

### Milestone 2: live pixel path

- [x] **Partial upload call.** Add `texSubImage2D` to `Gl`, `GlQt`, `GlDebug` and `MockGl`, with a case in `tst_MockGl.cpp`.
- [x] **Pixel patches.** Let a ready `Texture` queue a changed rectangle per mip level and upload it into the existing texture ID. Cover it in `tst_Texture.cpp`, including several patches queued before one upload.
- [x] **Processing.** Make `Resource::needsProcessing` return true while a patch waits. `Resource::process` only reports a change when the state type changes, so a patch needs its own result.
- [x] **Light notification.** Add a pixels-changed notifier to `ResourceManager` beside `resourcesWereProcessedNotifier`. `RenderView` listens and redraws; `MapRenderer` does not, so no geometry is rebuilt. Cover it in `tst_ResourceManager.cpp`.
- [x] **Proof.** Add a debug menu action that scribbles on the selected face’s texture, and check the 3D, 2D, UV and browser views.

Checked on macOS on 29 December 2026 with a Half-Life WAD. Four scribbles were uploaded at the next 20 ms timer tick (11 to 19 ms), and all views had started repainting 13 to 21 ms after the action, without a geometry callback in `MapRenderer`. The 2D views redraw too, but they draw brushes as wireframes and never show textures. Compressed textures (DXT, from DDS files) cannot take patches yet.

### Milestone 3: editor pane

The paint engine comes first and has no user interface, so it can be tested on its own.

- [x] **Vendor the image core.** Copy the needed files of LibreSprite's `doc`, `gfx` and `base` into `lib/TbPaintLib/vendor/libresprite`, with their license files, the source commit and a list of local changes. Build them as a separate target that only `TbPaintLib` links.
- [x] **`TbPaintLib` images.** Wrap an RGBA image with pixel access, line, rectangle and flood fill. Every drawing call returns the rectangle it changed. No public header includes a LibreSprite header.
- [x] **Paint document.** Hold an ordered list of layers with name, visibility and opacity, and flatten any rectangle of them.
- [x] **Undo.** Record the changed rectangle of a stroke, not the whole image. One drag is one undo step. The history has no memory limit yet; add one before large images are common.
- [x] **Connect to the live path.** Turn a flattened rectangle into one `TexturePatch` per mip level, in the format of the texture. Refuse compressed textures with a clear message.
- [x] **Paint session.** Load an existing texture into a paint document, refer to it by material name, and reapply unsaved pixels after an asset reload.
- [x] **Editor pane.** Add a third widget to the splitter in `MapWindow`, with a `QPainter` canvas, zoom and pixel grid. Save its size like the others.
- [x] **Tools.** Pencil, eraser, eyedropper and fill, plus a palette panel with the colours of the texture.
- [x] **Undo focus.** The focused pane decides whether undo and redo act on the map or on the texture.
- [x] **Proof.** Drag the pencil and watch the wall change during the stroke, then reload the assets and check that the unsaved strokes are still there.

### Milestone 4: saving to the textures folder

The files come first, without any user interface, because a mistake here could damage textures that other maps use.

- [x] **Encode images.** Write PNG and TGA with FreeImage, with an alpha channel only where it’s needed. JPEG is refused because every save would lose quality.
- [x] **Find the file.** `AssetManager::textureFilePath` returns the real file of a material’s texture, also through a Quake 3 shader. Textures in packages and WADs and the default assets are refused, so they can only be forked.
- [x] **Write safely.** `saveTexture` writes a complete new file before it replaces the old one, respects write protection, and keeps the original once as `<name>.png.bak`.
- [x] **Save (Modify).** Save the texture while the editor pane has the focus. Undo must still work afterwards, the asset reload must not discard the history, and a file that was changed on disk in the meantime must not be overwritten without asking.
- [x] **Unsaved strokes.** Ask before a window with unsaved textures closes.
- [x] **Layer sources.** Save and open `.ora` files in `textures_src`, a folder beside the textures folder.
  - Only textures that are more than one plain layer get such a file, because the image holds everything else.
  - The layers are used only if they look exactly like the texture. Otherwise the texture wins, a warning appears in the console, and saving asks before it replaces the layers.
  - Groups are resolved into their layers. Files with blend modes or translucent groups open without layers, because saving would lose those.
  - Files from Krita and GIMP themselves are still untested.
- [x] **Fork.** Copy the texture and give the copy to the selected faces, all faces or none. It is a draft until it is saved, as a PNG, or as a TGA if the game only loads that. This also covers JPEG, WAD and package textures. The copy goes to the last enabled mod, or to the game’s own folder. Within its textures, new textures go beside the current one until the user chooses another folder while saving. The app remembers that folder for each game.
  - Unsaved strokes move to the copy with their undo history, and the original returns to its file.
  - The shipped profiles for Quake, Hexen 2 and Half-Life load no image files at all, so Fork refuses there and says why. Forks from a WAD work in profiles that list `.png` or `.tga` as well. The other games need the WAD writer or one for their own format.
  - A fork of a Quake 3 shader material copies only the image that the editor shows, not the shader.
- [x] **New.** Create a blank texture with a chosen size, 64 × 64 by default, and offer to assign it to the selected faces. It’s an opaque grey, because a transparent texture could not be seen on the wall.
- [ ] **Proof.** Fork a texture and see it in the folder, on the wall and in the target engine without leaving the app.

### Milestone 5: import and layers

- [x] **Layer panel.** Add, remove, hide, rename, reorder and merge layers, and set their opacity.
- [x] **Import.** Open, drop or paste an image, and choose its size, crop, scaling, colours and dithering in the form that New uses. The canvas shows a live preview.
  - The colours are all colours, those of the open texture, or a number of the image's own colours. Game palettes and the fullbright rules come with WAD support.
  - With fewer colours, translucent pixels become opaque or transparent.
  - An image always becomes a new texture. Only pixels that were copied from a selection are pasted into a layer.
- [x] **More tools.** Line, rectangle, select and move, and pixel-perfect strokes.
- [x] **Symmetry, wrap-around drawing and tiled preview.** Three buttons next to the palette switch them, or the keys T, X and Y.
  - One button repeats the texture in all directions and turns on wrap-around drawing. Strokes on the copies change the texture itself, and fills cross its edges.
  - Strokes and fills can be mirrored from left to right, from top to bottom, or both. The lines are always in the middle of the texture.

### Milestone 8: animated textures for Godot

- [x] **Files.** The texture itself stays the first frame, so maps, texture browsers and other games work as before. Beside the textures folder, `textures_anim` holds an image with all frames side by side and the shaders that play it. `<name>.tres` beside the texture is the Godot material, which also holds the settings. It's written last, so Godot never finds a material whose files are missing.
  - Twite only changes materials that use its own shaders. Values that were changed in Godot arrive in Twite.
  - See-through textures get a nearly invisible standard material with the shader in its `next_pass`, because Qodot only recognises standard materials as see-through. Its alpha is 0.001 and not 0, because Qodot skips materials with an alpha of 0.
  - The Godot editor compresses images that are used in 3D, which blurs pixel art. A new strip gets import settings against this, which are not touched afterwards.
- [x] **Frames.** Each layer has one image per frame. The `.ora` file has one group per frame.
- [x] **Controls.** The *Animate* button or A opens the panel. The first click asks, because the textures only move in Godot. The checkbox in the preferences hides the controls again, and existing animations are still saved correctly.
- [ ] **Later.** A different duration for each frame, and starting or stopping an animation in the game.

### Notes on paint sessions

`PaintSession` in `TbAppLib` is the only way to change a paint document, so no change can miss the texture. Checked on macOS on 29 December 2026 with a Half-Life WAD: strokes from the debug action stayed on the wall after a plain asset reload and after the WAD was changed on disk twice, while an unpainted texture followed the file.

Still open, to be solved with saving in milestone 4 at the latest:

- If the texture file changes on disk, a paint document with unsaved strokes keeps its old pixels. Saving asks before it replaces the changed file, but nothing says so earlier.
- Two windows with the same texture have separate paint documents, and so do two shader materials that use the same image.

### Notes on the editor pane

*View > Toggle Texture Editor* (Ctrl+6, or Cmd+6 on macOS) shows the pane, which is hidden at first.

- **Tabs:** selecting faces or brushes opens the textures of all their faces, at most twelve, and shows the last one. A click in the browser opens that texture. These tabs are temporary: the next selection replaces them, unless the texture was painted on or the tab was kept with a double click. Each tab keeps its undo history, its layer and its view. Closing a tab keeps unsaved strokes until the map is closed, except for drafts.
- **Lock:** the button at the right end of the tabs. While it's on, selections open their tabs in the background and the current one stays. Textures that were just created, imported or forked are always shown. The app remembers the lock.
- **New tab:** the + button offers to create or import a texture.
- **Drafts:** textures that were created, imported or forked have no file in the game until they are saved. They are in a temporary folder that only this window uses, under the name that they will probably get: `wall_fork`, `new`, or the name of the image. Cmd+S or Ctrl+S in the canvas asks for the name and the folder. Closing the tab removes a draft without a question, and its faces get back the texture and the offset that they had. Saving the map asks about the drafts that it uses, and so does closing the window. An undo in the map can still bring back the name of a draft that is gone.
- **Rename, delete, reveal:** in the context menu of the material browser, for textures with a file of their own. The import settings, layers and animation move with the texture. All faces of the open map follow, also hidden and locked ones, but no other maps. Deleting says how many faces have the texture, and moves the files to the trash. Undoing older changes in the map can bring the old name back to its faces.
- **Fork one face:** if exactly one face with the shown texture is selected, *Fork* copies only the part that this face shows, repeated and shifted as on the wall. The menu of the button also offers the whole texture. The face gets the copy with a new offset, so it looks the same as before. Unsaved strokes are copied and also stay in the original. A rotated or slanted face gets the box around it. A solid outline shows which pixels can be seen on the wall, if a single face shows a part of its texture without crossing the edges. Several faces that show exactly the same part could share a copy later.

- **Tools:** B pencil, E eraser, D noise, H shade, U blur, N line, R rectangle, O ellipse, G fill, S select and move, I eyedropper. Pressing R or O again switches between an outline and a filled shape. Shift makes lines straight, rectangles and selections square, and ellipses round. The eyedropper returns to the previous tool after picking, and holding Alt picks a colour with any tool. Fill covers the connected area of exactly the same colour.
- **Brush:** the row above the tools has the size, 1 to 64 pixels, and the opacity. The [ and ] keys change the size. The pencil and the line share a brush, and the other brushes have their own. Rectangles and ellipses have only the opacity. The canvas shows the brush at the pointer. A stroke covers each pixel once, so crossing itself doesn’t make it stronger.
- **Pixel-perfect strokes:** the pencil and the eraser leave out doubled corner pixels. The P key or the button beside the tiles switches this off, and it only applies to brushes of one pixel. It's on at first, and the app remembers it.
- **Selection:** rectangles of the select tool. Holding Shift before dragging adds to the selection, and pressing it later makes a square. The selection stays when another tool is chosen, and all tools only draw inside of it. Selecting again or Escape removes it. Dragging moves the pixels of the active layer, the handles stretch them, and the round handle rotates them. Shift keeps the proportions or rotates in steps of 15°. Buttons above the tools turn by 90° and flip. All changes start from the original pixels, so stretching back and forth loses nothing while the selection stays. The arrow keys move them by one pixel, or by eight with Shift, and Delete erases them. Pixels that were covered come back when the selection is moved on, until something else is changed. Cmd+A selects the whole texture. Cmd+C, Cmd+X and Cmd+V copy, cut and paste its pixels, also between textures.
- **Eraser:** makes pixels transparent, which show up as holes in the map right away. Formats without transparency need a rule for this once saving is added.
- **Noise:** scatters pixels of the current colour, for dirt, rust and concrete. It has a density instead of an opacity, and each stroke adds to the ones before. A switch adds the next lighter and darker shade.
- **Shade:** makes each pixel one step lighter or darker per stroke. Pressing H again or holding Shift before drawing switches the direction. Colours of the ramp move along it. Others change a bit on their own, with shadows a bit bluer and lights a bit yellower, so they add new colours.
- **Blur:** mixes pixels with those up to two pixels away, also over the edges while the texture is repeated. It always adds new colours.
- **Ramp:** the button next to the colour, or K, opens a panel that makes 2 to 16 shades between two colours and can turn the hue in between. A click on a shade draws with it, and a button adds them all to the palette. The shade tool and the noise use this ramp.
- **Resize:** C, or the button beside the ramp, puts a frame around the texture. Drag its corners and sides, drag inside of it to move it, or type a size above the tools. Shift keeps the proportions of a corner. What is outside of the frame is cut off, and new pixels are transparent. Nothing is scaled. Return applies the size to all layers and frames in one undo step, and Escape, C or another tool cancels. The faces in the map keep their scale and offset, so the texture repeats at another distance, and cutting or adding pixels on the left or at the top shifts it on the wall. The size is limited to 4096 pixels, or less if an animation has many frames.
- **Palette:** up to 256 colours of the texture, and new colours at the end once they were used. More colours are merged. Saved palettes and the colour limit are still to come.
- **Layers:** the *Layers* button or L shows the panel. Strokes go to the selected layer, and a hidden layer refuses them. Drag a row to reorder it, double-click it to rename it. With the list focused: arrows select, Alt with arrows moves, Space hides, Return renames, Delete removes. Dragging the opacity slider is one undo step. *Merge down* needs both layers to be visible.
- **Frames:** the *Animate* button or A shows them. Drag a frame to move it, and use the left and right arrow keys to switch between frames while nothing is selected. Return plays and stops. A click on the canvas during playback only stops it, because the visible frame isn't the one that would change. Undo switches to the frame that it changes. All frames together can be at most 16384 pixels wide, a common limit of graphics cards. In the map views, only the texture that is open in the editor moves.
- **Import:** large images are scaled to 128 pixels, small ones keep their size and are scaled without blending. If the proportions differ, dragging the preview chooses the part that is used. Paste creates a texture only while the canvas has the focus and there is an image on the clipboard.
- **Tiles:** the view can be moved without an end. Turning the tiles off returns to the texture itself. The app remembers whether they were on, but not the mirroring, because that is easy to forget about.
- **Zoom:** mouse wheel, pinch, or plus and minus. 0 fits the texture. The pixel grid appears from 800%.
- **Pan:** scroll on a trackpad, drag with the middle button, or drag with Space held.
- **Keys:** while the canvas has the focus, keys without a modifier don’t reach the map. Cut, copy and paste act on the pixels, and duplicate still acts on the map. Redo is also Cmd+Y or Ctrl+Y.

### Notes on the vendored code

The source is LibreSprite commit `a5a7ca8`. An early test build used all of `doc` and `render`. Milestone 3 vendors much less, for two reasons:

- **Not everything is MIT.** `doc/object.h` includes `base/with_handle.h`, which is GPLv2 only, and so is `base/safe_ptr.h`. Neither may be copied, so `object.h` is patched to do without. `config.h` is GPLv2 only too and is replaced by a file of our own. `fixmath` states no license, only that it is based on Allegro, so rotation stays out until that is cleared up.
- **Most of it is not needed.** LibreSprite's sprites, cels, frames, documents and `render` module bring in animation, `pixman`, zlib and file system code. A flat list of layers over the same blend functions does the job.

In an optimised build on an M4 Mac, flattening five layers takes 0.45 ms for 256×256 pixels and 0.002 ms for the 16×16 area around a brush.

Colour matching and dithering are our own code in `ImportImage.cpp`, because they are short and LibreSprite's versions depend on its `render` module. Importing a photo with 12 megapixels at 128×128 takes about 50 ms in an optimised build. The slowest case, 4096×4096 with 256 colours and the dither pattern, takes about 9 seconds and blocks the window. If more files are added, check the license header of each, not just its folder.

## Risks

| Risk | What to do about it |
| --- | --- |
| Upstream moves fast and the fork falls behind | Put new code in its own library, keep edits to existing files small, and merge upstream's master around each TrenchBroom release |
| The built-in updater offers TrenchBroom releases and could replace the fork | Disable it in milestone 1 until Twite has its own releases; the repository name is hardcoded in `UpdateConfig.cpp` |
| Modify damages a texture other maps use | Backup, swap in the finished file, and warn when the file is outside the project |
| Imported images look poor in a small palette | Preview before import, optional dithering, and full colour as the default |
| The editor grows into a full Aseprite | Hold the first release to the listed tools; file exchange covers the rest |

Partial texture uploads, and later the WAD writer, could also be useful upstream. TrenchBroom’s [contribution guide](https://github.com/TrenchBroom/TrenchBroom/blob/master/CONTRIBUTING.md) asks for an issue before any pull request, and every accepted change shrinks the fork.

## Open decisions

None of these blocks milestones 1 to 3.

- [ ] Which engine are the maps for? Needed for milestone 4. Until then, test with the Generic game config and PNG textures.
- [ ] Is `.ora` the right source format, or would saving Aseprite files matter more? The plan uses `.ora` unless this changes.
- [ ] Are the trademark and domain checks for Twite done? Needed before the first public release.

## Sources

Licenses and code were checked in the repositories themselves on 29 December 2026.

- [TrenchBroom source](https://github.com/TrenchBroom/TrenchBroom), commit `8a938d8`
- [GPLv3 compatibility matrix, FSF](https://gplv3.fsf.org/dd3-faq), a 2007 draft-era version
- [Miptex format, Valve Developer Community](https://developer.valvesoftware.com/wiki/Miptex)
- [Quake palette, Quake Wiki](https://quakewiki.org/wiki/palette.lmp)
- [qthon project page](https://tunalad.github.io/projects/qthon)
