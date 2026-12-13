// Shape-shifters (変身), ported from UE APosterRainShapeShifter (PosterRain.cpp:4308-4480) and the manager's
// set-up in CollectOriginals (cpp:2526-2578, 2657-2703). Logic in UE units (cm, Z up).
//
// ======================================================================================== HOW TO INTEGRATE
//   import { ShapeShifter, findShiftNodes, SHIFT } from './shapeshift.js';
//   // in load(), after scene.add(root) and the model list exists (before the floor obstacles are built, so the
//   // three original nodes, which get hidden, are not also used as originals/obstacles):
//   const info = await (await fetch('assets_web/export_info.json')).json();   // already loaded in main.js
//   world.shifters = findShiftNodes(root, info).map(({ node, phaseOffset }) => new ShapeShifter({
//     node, scene, toGL,                                 // toGL from item.js
//     loadModel: (name) => { const m = models.find((x) => x.name === name);   // must be cached (main's loadModel is)
//                            return m ? loadModel(m).then(() => m.template ? m : null) : Promise.resolve(null); },
//     targetNames: SHIFT.targetNames, interval: SHIFT.interval, phaseOffset,
//     isOnScreen: (name, self) => modelNameOnScreen(name, self),   // see below
//   }));
//   // every frame, VIDEO time (UE uses min(dt, 0.1); the wobble inside uses dt x C.timeScale):
//   for (const s of world.shifters) s.update(dt);
//   // obstacles: add each s.circle (a live {x, y, r} object in UE cm; r covers the model's footprint) to the
//   // contacts/spacing logic as a FIXED disc (items touching it get knocked "pon", it never moves).
//
// isOnScreen(name, self) should be true when the model is visible anywhere else right now (UE GatherSceneMeshes,
// bUniqueModels): a rain item showing it, a visible floor original or grass node of that mesh, the globe, or
// ANOTHER shifter's currentModelName (skip `self`). Rain should likewise avoid every shifter's currentModelName.
// Only models whose GLB has finished loading are ever picked; with no free choice it pops back as the same model.
// The shifter trembles at random by itself (UE TickJiggle's shifter branch): the manager must not add that again.
// ===========================================================================================================
import * as THREE from 'three';
import { CONFIG } from './config.js';
import { softPresetFor, SoftWobble, shifterTrembleKick } from './soft.js';

// 変身先の候補 ShapeShiftTargetNames (PosterRain.h:1048-1060; not in settings_dump, so the 45-name C++ default).
export const SHAPE_SHIFT_TARGET_NAMES = [
  'SM_Mic_ArrowWorm', 'SM_Mic_ChrysanthemumDisc', 'SM_Mic_CombJelly', 'SM_Mic_CrabMegalopa',
  'SM_Mic_Cypris', 'SM_Mic_DiatomChain', 'SM_Mic_DiatomDisc', 'SM_Mic_DiatomPennate',
  'SM_Mic_DiatomStarColony', 'SM_Mic_Doliolid', 'SM_Mic_Euglena', 'SM_Mic_FishEgg',
  'SM_Mic_FuzzyCaterpillar', 'SM_Mic_GreenCrescent', 'SM_Mic_GreenCrescentGlow', 'SM_Mic_HydromedusaKnobs',
  'SM_Mic_JellyBellBlue', 'SM_Mic_JellyLantern', 'SM_Mic_JellyPinkCap', 'SM_Mic_Larvacean',
  'SM_Mic_ObeliaDisc', 'SM_Mic_OrangeBrain', 'SM_Mic_Paramecium', 'SM_Mic_Pluteus',
  'SM_Mic_PteropodBlue', 'SM_Mic_Pyrocystis', 'SM_Mic_RadiolarianStar', 'SM_Mic_RedAnemoneCell',
  'SM_Mic_Rotifer', 'SM_Mic_SalpChain', 'SM_Mic_SeaAngel', 'SM_Mic_Siphonophore',
  'SM_Mic_SpirocheteCoil', 'SM_Mic_Stentor', 'SM_Mic_SunOrb', 'SM_Mic_Tomopteris',
  'SM_Mic_Volvox', 'SM_Mic_Vorticella', 'SM_Ngt_FallingDrops', 'SM_Ngt_GlowBowlLamp',
  'SM_Ngt_GreenSprouts', 'SM_Ngt_OrangeBear', 'SM_Ngt_PlanetGreenOrange', 'SM_Ngt_RedFlyingDragon',
  'SM_Ngt_RedImp',
];

export const SHIFT_DEFAULTS = {
  meshNames: ['SM_Mic_Pluteus', 'SM_Ngt_GreenSpiderCrab', 'SM_Mic_CopepodBlue'],   // 変身する物 ShapeShiftMeshNames
  targetNames: SHAPE_SHIFT_TARGET_NAMES,
  interval: 5,            // 変身の間隔（秒） ShapeShiftInterval (clamped >= 0.5)
  shrinkSeconds: 0.35,    // UE ShrinkTime
  growSeconds: 0.7,       // UE GrowTime
  discFactor: 0.35,       // UE contact disc radius = 0.35 x the longest side
  uniqueModels: true,     // 同じ物を同時に出さない bUniqueModels
};
export const SHIFT = { ...SHIFT_DEFAULTS, ...(CONFIG.shapeShift || {}) };

// ------------------------------------------------------------------ helpers

const _inv = new THREE.Matrix4(), _rel = new THREE.Matrix4(), _box = new THREE.Box3();
const _choices = [];

// Local mesh bounds of a node (its own frame, before its scale) in UE cm: { origin, extent } like export_info.
function localBoundsUE(node) {
  node.updateWorldMatrix(true, true);
  _inv.copy(node.matrixWorld).invert();
  const box = new THREE.Box3();
  node.traverse((o) => {
    if (!o.isMesh || !o.geometry) return;
    if (!o.geometry.boundingBox) o.geometry.computeBoundingBox();
    _rel.multiplyMatrices(_inv, o.matrixWorld);
    _box.copy(o.geometry.boundingBox).applyMatrix4(_rel);
    box.union(_box);
  });
  if (box.isEmpty()) return null;
  const c = box.getCenter(new THREE.Vector3()), s = box.getSize(new THREE.Vector3());
  // three.js (x, y, z) m -> UE (X, Y, Z) = (x, z, y) cm
  return { origin: [c.x * 100, c.z * 100, c.y * 100], extent: [s.x * 50, s.z * 50, s.y * 50] };
}

const fallbackToGL = (x, y, z) => new THREE.Vector3(x / 100, z / 100, y / 100);

/**
 * The shifter spots, as UE picks them: top-level nodes whose name equals one of the mesh names (one per name),
 * sorted by UE actor name, with the staggered first timer interval x (k+1) / N (1.67, 3.33, 5.0 s here).
 * @param exportInfo  export_info.json (for the label -> actor name sort); optional
 * @returns [{ node, k, phaseOffset }]
 */
export function findShiftNodes(sceneRoot, exportInfo = null, meshNames = SHIFT.meshNames, interval = SHIFT.interval) {
  const actorOf = new Map();
  if (exportInfo && exportInfo.actors) {
    for (const a of exportInfo.actors) if (!actorOf.has(a.label)) actorOf.set(a.label, a.name);
  }
  const taken = new Set();
  const found = [];
  for (const node of sceneRoot.children) {
    const name = node.name || '';
    if (!node.visible || taken.has(name) || !meshNames.includes(name)) continue;
    taken.add(name);
    found.push({ node, actor: actorOf.get(name) || name });
  }
  found.sort((a, b) => (a.actor < b.actor ? -1 : a.actor > b.actor ? 1 : 0));
  const iv = Math.max(0.5, interval);
  return found.map((f, k) => ({ node: f.node, k, phaseOffset: iv * (k + 1) / found.length }));
}

// ------------------------------------------------------------------ the shifter

export class ShapeShifter {
  /**
   * @param opts.node         the poster's original node at this spot (hidden; shown again by dispose())
   * @param opts.scene        THREE.Scene to add the shifter to
   * @param opts.loadModel    (name) => Promise<{ name?, template, extent, origin } | null>   (UE cm bounds, as export_info)
   * @param opts.candidates   optional (self) => iterable of loaded models { name, template, extent, origin } it may
   *                          turn into right now (already filtered for "not on screen"). When given, loadModel is not
   *                          used and nothing is downloaded here: the caller's loader decides what is loaded.
   * @param opts.targetNames  names it may turn into (default: the 45 UE targets)
   * @param opts.interval     seconds between changes (default 5)
   * @param opts.phaseOffset  seconds until the FIRST change (UE: interval x (k+1) / N); default = interval
   * @param opts.toGL         toGL from item.js
   * @param opts.isOnScreen   optional (name, self) => bool: skip models visible elsewhere (bUniqueModels)
   * @param opts.timeScale    motion time scale for the wobble (default C.timeScale)
   * @param opts.onChange     optional (name, self) => void after each change of model
   * @param opts.random       optional random () => [0, 1)
   * @param opts.modelName    the original's mesh name (default node.name)
   */
  constructor(opts) {
    const {
      node, scene, loadModel, toGL = fallbackToGL,
      targetNames = SHIFT.targetNames, interval = SHIFT.interval, phaseOffset,
      isOnScreen = null, timeScale = CONFIG.timeScale, onChange = null, random = Math.random,
      modelName = node.name, tremble = true, candidates = null,
    } = opts;
    this.node = node;
    this.candidates = candidates;
    this.scene = scene;
    this.toGL = toGL;
    this.isOnScreen = isOnScreen;
    this.onChange = onChange;
    this.random = random;
    this.timeScale = timeScale;
    this.tremble = tremble;
    this.interval = Math.max(0.5, interval);
    this.timer = phaseOffset ?? this.interval;
    this.step = 0;              // 0 showing, 1 shrinking, 2 growing
    this.phaseAge = 0;
    this.soft = null;
    this.mesh = null;
    this.model = null;
    this.pendingModel = null;   // web: the model it turns into, chosen when the shrink starts (counts as shown)

    // Where it stands and how big it is (UE StartShift): every model is fitted to that.
    node.updateWorldMatrix(true, true);
    const local = localBoundsUE(node) || { origin: [0, 0, 0], extent: [25, 25, 25] };
    const pos = new THREE.Vector3(), quat = new THREE.Quaternion(), scl = new THREE.Vector3();
    node.matrixWorld.decompose(pos, quat, scl);
    const ext = [local.extent[0] * Math.abs(scl.x), local.extent[1] * Math.abs(scl.z), local.extent[2] * Math.abs(scl.y)];
    const c = toGL(local.origin[0], local.origin[1], local.origin[2]).applyMatrix4(node.matrixWorld);   // world, m
    this.bottom = { x: c.x * 100, y: c.z * 100, z: c.y * 100 - ext[2] };            // BottomCenter (UE cm)
    this.targetLongest = 2 * Math.max(ext[0], ext[1], ext[2]);                     // TargetLongest
    this.yaw = -new THREE.Euler().setFromQuaternion(quat, 'YXZ').y;                // UE yaw (radians); pitch/roll dropped
    this.discRadius = SHIFT.discFactor * this.targetLongest;                       // UE contact disc
    this._circle = { x: this.bottom.x, y: this.bottom.y, r: this.discRadius };

    // three.js: root (bottom centre, yaw) > softG (wobble about the bottom) > popG (fit scale x pop) > mesh
    this.root = new THREE.Group();
    this.root.name = `ShapeShifter_${modelName}`;
    this.root.position.set(c.x, c.y - ext[2] / 100, c.z);
    this.root.rotation.set(0, -this.yaw, 0);
    this.softG = new THREE.Group();
    this.popG = new THREE.Group();
    this.softG.add(this.popG);
    this.root.add(this.softG);
    scene.add(this.root);

    // The original model, as the first thing shown (a copy of the node without its own transform).
    const template = node.clone(true);
    template.position.set(0, 0, 0);
    template.quaternion.identity();
    template.scale.set(1, 1, 1);
    template.visible = true;
    this.originalModel = { name: modelName, template, extent: local.extent, origin: local.origin };
    this.applyMesh(this.originalModel);
    this.applyPose(1);
    this.setupWobble();
    node.visible = false;

    // Targets load in the background; only loaded ones are ever picked.
    this.ready = new Map();
    if (!candidates && loadModel) for (const name of targetNames) {
      Promise.resolve()
        .then(() => loadModel(name))
        .then((m) => { if (m && m.template && m.extent && m.origin) this.ready.set(name, { ...m, name }); })
        .catch(() => {});
    }
  }

  get currentModelName() { return this.model ? this.model.name : ''; }

  /** Fixed obstacle disc in UE cm (reused object): the UE disc, widened to the current model's footprint. */
  get circle() { return this._circle; }

  /** A tremble from outside (e.g. a "pon"); UE does not do this, but it is harmless. */
  poke(s) { if (this.soft) this.soft.wobble(s); }

  /** Web (タップ): change now instead of waiting for the timer. false while it is already changing. */
  shiftNow() {
    if (this.step !== 0) return false;
    this.timer = 0;
    return true;
  }

  // UE ApplyMesh: same longest side for every model (uniform scale).
  applyMesh(model) {
    if (this.mesh) this.popG.remove(this.mesh);
    const m = model.template.clone(true);
    const o = model.origin, e = model.extent;
    // Its bounds-bottom centre sits on popG's origin (UE: BottomCenter - Yaw * (LocalBottom * K)).
    m.position.copy(this.toGL(-o[0], -o[1], -(o[2] - e[2])));
    this.popG.add(m);
    this.mesh = m;
    this.model = model;
    this.meshScale = this.targetLongest / Math.max(1, 2 * Math.max(e[0], e[1], e[2]));
    this.modelHeight = 2 * e[2] * this.meshScale;
    // Never visibly overlapped: the disc covers this model's footprint at full size.
    this._circle.r = this.footprint(model);
    if (this.onChange) this.onChange(model.name, this);
  }

  // Footprint radius (UE cm) of a model fitted to this spot at full size (at least the UE disc).
  footprint(model) {
    const e = model.extent;
    const k = this.targetLongest / Math.max(1, 2 * Math.max(e[0], e[1], e[2]));
    return Math.max(this.discRadius, Math.max(e[0], e[1]) * k);
  }

  // UE ApplyPose: scaled about the bottom centre so it always stands on the same spot.
  applyPose(s) {
    this.popG.scale.setScalar(this.meshScale * Math.max(0.001, s));
  }

  // UE SetupWobble: softness from the NEW model's name (no balancing), Intensity 0.9 x Strength.
  setupWobble() {
    const preset = softPresetFor(this.currentModelName, null);
    this.soft = new SoftWobble(preset, {
      role: 'shifter',
      radius: this.targetLongest / 2,
      height: Math.max(1, this.modelHeight),
      random: this.random,
    });
  }

  chooseNext() {
    // (One list, written over in place and cut to size: with nothing to turn into it looks 4 times a second.)
    const choices = _choices;
    let n = 0;
    const cur = this.currentModelName;
    const pool = this.candidates ? this.candidates(this) : this.ready.values();
    for (const m of pool) {
      const name = m.name;
      if (name === cur || !m.template) continue;
      if (SHIFT.uniqueModels && this.isOnScreen && this.isOnScreen(name, this)) continue;
      choices[n++] = m;
    }
    choices.length = n;
    return choices.length ? choices[Math.min(choices.length - 1, Math.floor(this.random() * choices.length))] : null;
  }

  /** Advance by VIDEO seconds (UE: min(dt, 0.1)). */
  update(dtVideo) {
    const dt = Math.min(Math.max(0, dtVideo), 0.1);
    switch (this.step) {
      case 0:
        this.timer -= dt;
        if (this.timer <= 0 && (this.candidates || this.ready.size > 0)) {
          // Web: the next model is chosen as the shrink starts, so its footprint (and the grow's 1.29 overshoot) is
          // cleared of neighbours during the shrink. With nothing free to turn into, it waits a moment and looks
          // again rather than popping back as the same model (UE has all 45 targets; here they load on demand).
          const next = this.chooseNext();
          if (!next && this.candidates) { this.timer = 0.25; break; }
          this.pendingModel = next;
          if (next) this._circle.r = 1.3 * Math.max(this._circle.r, this.footprint(next));
          if (this.soft) this.soft.enabled = false;   // UE: soft body off while it changes (deformation zeroed)
          this.step = 1;
          this.phaseAge = 0;
        }
        break;
      case 1: {
        this.phaseAge += dt;
        const u = Math.min(1, this.phaseAge / SHIFT.shrinkSeconds);
        this.applyPose((1 - u) * (1 - u) * (1 + 0.8 * u));        // falls 1 -> 0
        if (u >= 1) {
          const next = this.pendingModel;
          this.pendingModel = null;
          if (next && next.template) {                           // (none: it pops back as the same model)
            this.applyMesh(next);
            this._circle.r *= 1.3;                               // the grow's overshoot (1.29) is covered too
          }
          this.step = 2;
          this.phaseAge = 0;
        }
        break;
      }
      case 2: {
        this.phaseAge += dt;
        const u = Math.min(1, this.phaseAge / SHIFT.growSeconds);
        this.applyPose(1 - Math.exp(-6 * u) * Math.cos(4.5 * Math.PI * u));   // pops out: 1.29 overshoot, "ぽよん"
        if (u >= 1) {
          this.applyPose(1);
          this._circle.r = this.footprint(this.model);            // back to the model's own footprint
          this.setupWobble();
          this.soft.wobble(1);                                   // the landing "ぷるん" after the grow
          this.step = 0;
          this.timer = this.interval;
        }
        break;
      }
      default: break;
    }
    // Wobble (soft time = video x motion time scale), plus the random tremble every ~1.25 s on average.
    const sb = this.soft;
    if (sb) {
      if (sb.enabled) {
        if (this.tremble) { const s = shifterTrembleKick(dt); if (s > 0) sb.wobble(s); }
        sb.step(dt * this.timeScale);
      }
      sb.applyTo(this.softG, this.yaw);
    }
  }

  /** Remove the shifter and show the original again (UE Finish). */
  dispose() {
    this.scene.remove(this.root);
    this.node.visible = true;
    this.ready.clear();
  }
}
