# Poster Rain web port: brief for every implementer

## The project
- **Unreal original:** UE 5.6 C++ in `<project>/Source/MyProject4/PosterRain.h` / `PosterRain.cpp`. Clay models rain onto a floor, bounce or flutter, land and walk; the poster's own objects wander, shape-shift and so on.
- **Web port:** `<project>/Web`.
  - Plain ES modules, with no build step and no Node: three@0.170.0 from jsDelivr through an importmap in index.html (`three`, `three/addons/`).
  - The files are `js/main.js`, `js/item.js`, `js/config.js` and `js/util.js`.
  - Logic runs in UE units (cm, Z up). `toGL(x, y, z)` in item.js maps to three.js: gl = (X, Z, Y) / 100. A UE heading h maps to `rotation.y = -h`.
- **Port specs:** `Web/tools/spec/`. Each spec says what UE does, with file:line citations; each has verification notes at the end, which override the body.
  - `spec_start_drop_replace.md`
  - `spec_floor_originals.md`
  - `spec_items_no_overlap.md`
  - `spec_softness_shift_grass.md`
  - `spec_look_post.md`
- **The level's real settings:** `Web/tools/settings_dump.json`. These are the values saved in the map and win over C++ defaults.
  - `manager` = every APosterRainManager property, by C++ name.
  - `fog` = the PosterRainFog component.
  - `camera_pp` = the CineCamera's overridden post-process settings, aperture and focus.
- **Scene layout:** `Web/tools/scene_dump.json` has every actor with UE location, rotation, scale and mesh bounds. `Web/assets/export_info.json` has the actor name→label map, the model list with bounds, and the globe actor.
- **Assets:** the site must now load the slimmed copies in `Web/assets_web/`. They contain `scene.glb`, `models/<name>.glb` and `export_info.json`, with Draco meshes and WebP textures.
  - GLTFLoader needs a DRACOLoader with decoder path `https://cdn.jsdelivr.net/npm/three@0.170.0/examples/jsm/libs/draco/gltf/`.
  - The scene root children keep the UE actor labels as node names, e.g. `SM_Dia_PleurosigmaS`, `Plane2` (the white unlit backdrop) and `Plane8` (the floor).

## Decisions the user made (they win over the UE behaviour)
1. **Start:** when the site opens (as the loading overlay fades), the poster's floating originals drop at once and walk after landing, as in UE.
2. **Floor originals:** the poster's originals on the floor wander around their homes, as in UE. This includes tumble, tremble, being bumped and returning, and seeking open space.
3. **No overlap:** objects must never visibly overlap each other on the floor (items, originals, shape-shifters, the globe).
4. **Everything else is the same as UE:** replacement (入れ替え, keep the floor count), shape-shift, softness and wobble, bounce on contact, colour grade, fog, back blur, grass sway, globe spin.
5. **Rain only on tap or scroll:** after the start there is no automatic rain. A tap drops one; scrolling drops a stream.
   - Things fall from a wide area across the whole sky, straight down above where they will land, starting just above the top edge of the picture.
   - They do NOT come from UE's spawn point arc.
6. **Globe and scroll:** the globe spins faster with scroll speed (「くるーっと」). It speeds up with scroll velocity (direction follows the scroll), then eases back to the UE base speed of 8 °/s.
7. **Web-specific changes the user accepted:**
   - Motion speed 1/2, not UE's 1/3 (`CONFIG.timeScale = 0.5`).
   - Phones (`matchMedia('(pointer: coarse)')`) get fewer objects: a floor target of 25 instead of UE's 37.
   - No back blur on phones; fog and the rest stay.
   - On phones the scene is framed in the middle of the screen. Today the scene sits low with empty sky above.
   - Lighter data (`assets_web`).
8. **Text:** headings say 「タイトル」 and body text is 「仮の文章です。」 repeated. This is already done in index.html; don't touch it.

## Rules for implementers
- Write clear, commented, plain JavaScript (ES2020 modules). Keep the existing style.
- Node is not installed and you must not use the browser pane. Re-read your code carefully for syntax errors, undefined names, wrong three.js r170 API and import paths, because the lead will test it in the browser.
- Keep UE numbers in `CONFIG` (`js/config.js`), with a comment naming the UE setting.
- Only edit the files your task names.
- Performance must suit phones: avoid per-frame allocation in hot loops and O(n²) beyond about 80 objects. Shaders should be cheap.
