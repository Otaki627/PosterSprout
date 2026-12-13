// Responsive layout for the 3D scene: device tier detection, the per-screen composition (camera distance, aim and
// FOV solved from framing points), smooth easing between compositions, the sun's shadow fit, and an FPS governor.
// Every number lives in js/layout-config.js (plain Japanese comments, for the user to tweak).
//
// ==================================================================== HOW main.js USES IT
//   const tier = detectTier(renderer);                    // { name, settings, touch, phone, ... } (once, at load)
//   const composer = new Composer(camera);
//   composer.resized(cssW, cssH, { bottomInset, textEdge, textLayout });
//                                                         // on every canvas size change (ResizeObserver): sets
//                                                         //   camera.aspect at once (never stretched) and asks for a
//                                                         //   new composition after LAYOUT.settleMs.
//                                                         //   bottomInset: share of the canvas height hidden under a
//                                                         //   phone's browser bar (0..0.3); textEdge: the text
//                                                         //   column's right edge (share of the width) measured for
//                                                         //   the text layout textLayout ('left' / 'side')
//   composer.setBase(pos, quat, fovYRad, posterAspect);   // the poster's UE camera (after load)
//   composer.setFramePoints({ floor, globe, originals, reach });
//                                                         // THREE.Vector3 arrays (GL metres). reach (optional): the
//                                                         //   originals' boxes grown by how far they wander; only for
//                                                         //   the edge guard
//   composer.layoutNow(true);                             // first composition, no easing
//   composer.tick(dt);                                    // every frame, before anything projects with the camera
//   composer.pullBack                                     // cm the camera stands behind the poster's (fog follows)
//   composer.landBox                                      // NDC box where rain may land {l, r, b, t}
//   composer.textLayout                                   // 'top' | 'left' | 'side' (style.css html[data-text])
// ====================================================================
import * as THREE from 'three';
import { LAYOUT } from './layout-config.js';

const D2R = Math.PI / 180;
const clamp = (v, a, b) => (v < a ? a : v > b ? b : v);
const smooth01 = (x) => { const t = clamp(x, 0, 1); return t * t * (3 - 2 * t); };

// ------------------------------------------------------------------ device tier
// Pointer type, screen size, CPU cores, memory (Chrome only) and the GPU name decide 'high' / 'mid' / 'low'.
// ?tier=high|mid|low forces one (testing). Touch devices always get the user's phone rules (LAYOUT.touch).
export function detectTier(renderer, cfg = LAYOUT) {
  const touch = typeof matchMedia === 'function' && matchMedia('(pointer: coarse)').matches;
  const sw = (typeof screen !== 'undefined' && screen.width) || window.innerWidth;
  const sh = (typeof screen !== 'undefined' && screen.height) || window.innerHeight;
  const phone = touch && Math.min(sw, sh) <= cfg.detect.phoneMaxShortSide;
  const cores = navigator.hardwareConcurrency || 0;   // 0 = unknown
  const mem = navigator.deviceMemory || 0;            // GB, Chrome/Edge only; 0 = unknown
  let gpu = '';
  try {
    const gl = renderer.getContext();
    const ext = gl.getExtension('WEBGL_debug_renderer_info');
    gpu = String(gl.getParameter(ext ? ext.UNMASKED_RENDERER_WEBGL : gl.RENDERER) || '');
  } catch (e) { /* no GPU name: decided without it */ }
  const weak = cfg.detect.weakGpu.test(gpu);
  const strong = cfg.detect.strongGpu.test(gpu);
  const apple = /Apple/i.test(gpu) || /iPhone|iPad|Macintosh/.test(navigator.userAgent || '');

  let name;
  if (touch) {
    // Phones and tablets: 'mid' when clearly capable, else 'low'. (iOS reports neither memory nor a real GPU name.)
    const good = !weak && (mem === 0 || mem >= 4) && (cores === 0 || cores >= 6 || apple);
    name = good ? 'mid' : 'low';
  } else {
    let score = 2;                                     // a computer starts at 'high'
    if (cores >= 8) score++; else if (cores > 0 && cores <= 4) score--;
    if (mem >= 8) score++; else if (mem > 0 && mem <= 4) score--;
    if (mem > 0 && mem <= 2) score--;
    if (weak) score -= 3;
    if (strong) score++;
    // Integrated graphics (most laptops) start at 'mid' at best (user's choice, 2026-12-13).
    if (!strong && cfg.detect.integratedGpu && cfg.detect.integratedGpu.test(gpu)) score = Math.min(score, 1);
    name = score >= 2 ? 'high' : score >= 0 ? 'mid' : 'low';
  }
  // Only the tiers' own names count (not inherited keys such as ?tier=toString or ?tier=__proto__).
  const forcedParam = new URLSearchParams(location.search).get('tier');
  const forced = !!forcedParam && Object.prototype.hasOwnProperty.call(cfg.tiers, forcedParam);
  if (forced) name = forcedParam;

  const settings = { ...cfg.tiers[name] };
  if (touch) {
    settings.floorTarget = Math.min(settings.floorTarget, cfg.touch.floorTargetMax);
    if (cfg.touch.blur === false) settings.blur = false;
    if (typeof cfg.touch.msaa === 'number') settings.msaa = Math.min(settings.msaa, cfg.touch.msaa);
    if (typeof cfg.touch.pixelRatioMax === 'number') {
      settings.pixelRatioMax = Math.min(settings.pixelRatioMax, cfg.touch.pixelRatioMax);
    }
    if (typeof cfg.touch.poolSpareMax === 'number' && typeof settings.poolSpare === 'number') {
      settings.poolSpare = Math.min(settings.poolSpare, cfg.touch.poolSpareMax);
    }
    if (typeof cfg.touch.shiftReserveMax === 'number' && typeof settings.shiftReserve === 'number') {
      settings.shiftReserve = Math.min(settings.shiftReserve, cfg.touch.shiftReserveMax);
    }
  }
  return { name, settings, touch, phone, cores, mem, gpu, weak, forced };
}

// ------------------------------------------------------------------ composition profiles
// Blends two plain profile objects: numbers are interpolated, strings switch half way.
function blend(a, b, t) {
  if (typeof a === 'number' && typeof b === 'number') return a + (b - a) * t;
  if (a && b && typeof a === 'object' && typeof b === 'object') {
    const o = {};
    for (const k of Object.keys(a)) o[k] = k in b ? blend(a[k], b[k], t) : a[k];
    for (const k of Object.keys(b)) if (!(k in a)) o[k] = t < 0.5 ? undefined : b[k];   // only one has it: half way
    return o;
  }
  return t < 0.5 ? a : b;
}

// The profile for this screen: the two aspect anchors around it (interpolated in log(aspect), so portrait and
// landscape steps feel alike), then "phone landscape" mixed in for short landscape screens.
export function profileFor(aspect, cssH, posterAspect, cfg = LAYOUT) {
  const list = cfg.profiles
    .map((p) => ({ p, a: p.aspect === 'poster' ? posterAspect : p.aspect }))
    .sort((x, y) => x.a - y.a);
  const la = Math.log(Math.max(0.05, aspect));
  let prof, mix;
  if (aspect <= list[0].a) { prof = list[0].p; mix = `${list[0].p.name}`; }
  else if (aspect >= list[list.length - 1].a) { prof = list[list.length - 1].p; mix = `${list[list.length - 1].p.name}`; }
  else {
    let i = 0;
    while (i < list.length - 2 && aspect > list[i + 1].a) i++;
    const A = list[i], B = list[i + 1];
    const t = (la - Math.log(A.a)) / (Math.log(B.a) - Math.log(A.a));
    prof = blend(A.p, B.p, t);
    mix = t < 0.02 ? A.p.name : t > 0.98 ? B.p.name : `${A.p.name} ${Math.round((1 - t) * 100)}% / ${B.p.name} ${Math.round(t * 100)}%`;
  }
  const pl = cfg.phoneLandscape;
  if (pl) {
    const fa = Math.max(0.01, pl.fadeAspect ?? 0.15);   // aspect range over which it fades in below minAspect
    const wA = smooth01((aspect - (pl.minAspect - fa)) / fa);
    const wH = 1 - smooth01((cssH - pl.maxHeight) / Math.max(1, pl.fadeHeight - pl.maxHeight));
    const w = wA * wH;
    if (w > 0.001) {
      prof = blend(prof, pl, w);
      mix = w > 0.98 ? pl.name : `${mix} + ${pl.name} ${Math.round(w * 100)}%`;
    }
  }
  return { ...prof, mix };
}

// ------------------------------------------------------------------ the composer (camera framing)
const UP = new THREE.Vector3(0, 1, 0);
const AXIS_X = new THREE.Vector3(1, 0, 0);
const _qa = new THREE.Quaternion();
const _qb = new THREE.Quaternion();
const _q = new THREE.Quaternion();
const _pos = new THREE.Vector3();
const _bx = new THREE.Vector3();
const _by = new THREE.Vector3();
const _bz = new THREE.Vector3();
const NEAR = 0.3;              // m: framing points closer than this to the camera do not count as "in view"
const AIM_LIMIT = 60 * D2R;    // the fully centred aim is searched within this (the profile's maxTurn limits the result)

export class Composer {
  constructor(camera, cfg = LAYOUT) {
    this.camera = camera;
    this.cfg = cfg;
    this.basePos = camera.position.clone();
    this.baseQuat = camera.quaternion.clone();
    this.baseFov = camera.fov * D2R;          // vertical, radians
    this.posterAspect = 0.7072;
    this.groups = { floor: [], globe: [], originals: [], reach: [] };
    this.bottomInset = 0;                     // share of the canvas height under a phone's browser bar (bottom)
    this.textEdge = 0;                        // the text column's right edge, share of the canvas width
    this.textEdgeFor = null;                  // the text layout that edge was measured for
    this.textBottom = 0;                      // 'top' text: the hero's bottom (share of the canvas height)
    this.centre = new THREE.Vector3();
    this.ready = false;                       // base camera and points known
    this.cssW = 0; this.cssH = 0; this.aspect = camera.aspect || 1;
    this.dirtyAt = -1;                        // performance.now() of the last size change still to be composed
    this.cur = { fov: camera.fov, yaw: 0, pitch: 0, dist: 0 };
    this.from = { ...this.cur };
    this.to = { ...this.cur };
    this.easeT = 1;                           // 0..1 progress of the current ease (1 = arrived)
    this.profile = null;
    this.landBox = { l: -0.85, r: 0.85, b: -0.9, t: 0.75 };
    this.textLayout = 'top';
    this.onLayout = null;                     // optional fn(composer) after every new target
  }

  /** cm the camera now stands behind (+) or in front of (-) the poster's camera, along its view. */
  get pullBack() { return this.cur.dist; }
  get moving() { return this.easeT < 1; }

  setBase(position, quaternion, fovYRad, posterAspect) {
    this.basePos.copy(position);
    this.baseQuat.copy(quaternion);
    this.baseFov = fovYRad;
    if (posterAspect > 0) this.posterAspect = posterAspect;
    this.cur = { fov: fovYRad / D2R, yaw: 0, pitch: 0, dist: 0 };
  }

  /** groups: { floor: Vector3[], globe: Vector3[], originals: Vector3[], reach?: Vector3[] } in GL metres. */
  setFramePoints(groups) {
    this.groups = {
      floor: groups.floor || [], globe: groups.globe || [], originals: groups.originals || [], reach: groups.reach || [],
      picture: groups.picture || [],
    };
    const must = [...this.groups.globe, ...this.groups.originals];
    const src = must.length ? must : this.groups.floor;
    this.centre.set(0, 0, 0);
    for (const p of src) this.centre.add(p);
    if (src.length) this.centre.multiplyScalar(1 / src.length);
    this.ready = true;
  }

  /** The canvas changed size (CSS pixels). The aspect follows at once; the composition after settleMs.
   *  opts.bottomInset: share of the height hidden under a phone's browser bar; opts.textEdge / opts.textLayout: the
   *  text column's right edge (share of the width) and the text layout it was measured in. */
  resized(cssW, cssH, opts = {}) {
    if (cssW < 1 || cssH < 1) return;
    const inset = clamp(Number(opts.bottomInset) || 0, 0, 0.3);
    const edge = clamp(Number(opts.textEdge) || 0, 0, 0.9);
    const edgeFor = opts.textLayout || null;
    const tb = clamp(Number(opts.textBottom) || 0, 0, 0.7);
    const changed = cssW !== this.cssW || cssH !== this.cssH || Math.abs(inset - this.bottomInset) > 1e-3
      || Math.abs(edge - this.textEdge) > 1e-3 || edgeFor !== this.textEdgeFor || Math.abs(tb - this.textBottom) > 1e-3;
    this.bottomInset = inset; this.textEdge = edge; this.textEdgeFor = edgeFor; this.textBottom = tb;
    this.cssW = cssW; this.cssH = cssH;
    this.aspect = cssW / cssH;
    this.camera.aspect = this.aspect;          // never stretched: the projection always has the canvas's shape
    this.camera.updateProjectionMatrix();
    if (changed) this.dirtyAt = performance.now();
  }

  /** Compose for the current size now. snap = jump there (first layout); else ease over LAYOUT.easeSeconds. */
  layoutNow(snap = false) {
    this.dirtyAt = -1;
    if (!this.ready || this.cssW < 1) return;
    const target = this.solve();
    if (snap || !(this.cfg.easeSeconds > 0)) {
      this.cur = { ...target };
      this.to = { ...target };
      this.easeT = 1;
    } else {
      this.from = { ...this.cur };
      this.to = target;
      this.easeT = 0;
    }
    this.apply(this.cur);
    if (this.onLayout) this.onLayout(this);
  }

  /** Every frame (video seconds). Starts a new composition once the size has settled, and eases toward it. */
  tick(dt) {
    if (this.dirtyAt >= 0 && performance.now() - this.dirtyAt >= this.cfg.settleMs) this.layoutNow(false);
    if (this.easeT >= 1) return false;
    this.easeT = Math.min(1, this.easeT + dt / Math.max(0.01, this.cfg.easeSeconds));
    const u = this.easeT, k = u * u * u * (u * (u * 6 - 15) + 10);   // smootherstep: gentle start and stop
    const f = this.from, t = this.to, c = this.cur;
    c.fov = f.fov + (t.fov - f.fov) * k;
    c.yaw = f.yaw + (t.yaw - f.yaw) * k;
    c.pitch = f.pitch + (t.pitch - f.pitch) * k;
    c.dist = f.dist + (t.dist - f.dist) * k;
    this.apply(c);
    return true;
  }

  // Camera = the poster's camera turned by yaw (about the world's up) and pitch (about its own right axis), moved
  // back along its view by dist (cm), with this vertical FOV (degrees). Only shape-preserving changes: the aspect
  // is always the canvas's.
  apply(p) {
    const cam = this.camera;
    this.orient(p.yaw, p.pitch, p.dist, cam.quaternion, cam.position);
    cam.fov = p.fov;
    cam.aspect = this.aspect;
    cam.updateProjectionMatrix();
    cam.updateMatrixWorld(true);
  }

  orient(yaw, pitch, dist, outQuat, outPos) {
    _qa.setFromAxisAngle(UP, yaw);
    _qb.setFromAxisAngle(AXIS_X, pitch);
    outQuat.copy(_qa).multiply(this.baseQuat).multiply(_qb);
    _bz.set(0, 0, 1).applyQuaternion(outQuat);   // the camera's "backwards"
    outPos.copy(this.basePos).addScaledVector(_bz, dist / 100);
  }

  // Camera basis for a candidate (scratch _pos, _bx, _by, _bz).
  basis(yaw, pitch, dist) {
    this.orient(yaw, pitch, dist, _q, _pos);
    _bx.set(1, 0, 0).applyQuaternion(_q);
    _by.set(0, 1, 0).applyQuaternion(_q);
    _bz.set(0, 0, 1).applyQuaternion(_q);
  }

  // ---------------------------------------------------------------- the solve
  // 1. FOV: the poster's width is kept on screens narrower than the poster, its height on wider ones (that is
  //    the UE framing), then clamped to the profile's FOV range (the distance makes up for the clamp).
  // 2. A few rounds of: turn the camera (yaw / pitch) so the weighted framing points are centred in the margin
  //    box, then find the camera distance at which they just lie inside it. The profile's centre strength then
  //    scales that fully centred turn (linearly, limited by maxTurn) and the distance is found once more.
  // 3. Guard: the globe and the originals are never cut by the screen edge (pull back until they are inside).
  // At the poster's aspect the poster profile has no margins, centring or zoom: the result is the UE camera.
  solve() {
    const asp = this.aspect;
    const P = profileFor(asp, this.cssH, this.posterAspect, this.cfg);
    this.profile = P;
    const a0 = this.posterAspect, t0 = Math.tan(this.baseFov / 2);
    let fov = asp < a0 ? 2 * Math.atan(t0 * a0 / asp) : this.baseFov;
    fov = clamp(fov, Math.min(P.fov.min, P.fov.max) * D2R, Math.max(P.fov.min, P.fov.max) * D2R);
    const tv = Math.tan(fov / 2), th = tv * asp;

    // Margin box in NDC (-1..1), shifted by the look offset. The bottom margin also covers the part of the canvas
    // hidden under a phone's browser bar (bottomInset), and the left side never reaches under the text column that
    // style.css actually draws (measured in main.js: one source for the text and the camera).
    const m = P.margin;
    const inset = this.bottomInset;
    let L = -1 + 2 * clamp(m.left, 0, 0.45), R = 1 - 2 * clamp(m.right, 0, 0.45);
    let B = -1 + 2 * clamp(clamp(m.bottom, 0, 0.45) + inset, 0, 0.6), T = 1 - 2 * clamp(m.top, 0, 0.45);
    const ox = 2 * (P.lookOffset?.x || 0), oy = 2 * (P.lookOffset?.y || 0);
    L += ox; R += ox; B += oy; T += oy;
    const besideText = (P.text === 'left' || P.text === 'side') && P.text === this.textEdgeFor && this.textEdge > 0;
    const Ltext = besideText ? -1 + 2 * clamp(this.textEdge + (this.cfg.textGap ?? 0.02), 0, 0.7) : -Infinity;
    if (Ltext > L) L = Ltext;
    // 'top' text with belowText: the scene goes under the title block (its measured bottom, plus the gap).
    const belowText = P.belowText === true && P.text === 'top' && this.textEdgeFor === 'top' && this.textBottom > 0;
    const Ttext = belowText ? 1 - 2 * clamp(this.textBottom + (this.cfg.textGap ?? 0.02), 0, 0.6) : Infinity;
    if (Ttext < T) T = Ttext;
    if (R - L < 0.2) { const mid = (L + R) / 2; L = mid - 0.1; R = mid + 0.1; }
    if (T - B < 0.2) { const mid = (B + T) / 2; B = mid - 0.1; T = mid + 0.1; }

    // Weighted framing points: each group pulled toward the scene's centre by (1 - weight).
    const W = [];
    const c = this.centre;
    for (const key of ['floor', 'globe', 'originals']) {
      const w = clamp(P.weight?.[key] ?? 1, 0, 1);
      if (w <= 0) continue;
      for (const p of this.groups[key]) W.push(new THREE.Vector3().copy(p).sub(c).multiplyScalar(w).add(c));
    }
    // The edge guard's points: the globe, the originals' boxes grown by how far they wander (reach), the shape-shift
    // spots (in originals).
    const must = [...this.groups.globe, ...this.groups.originals, ...this.groups.reach];
    if (!W.length) return { fov: fov / D2R, yaw: 0, pitch: 0, dist: 0 };

    const maxTurn = Math.max(0, P.maxTurn) * D2R;
    const maxPull = Math.max(0, this.cfg.maxPullCm ?? 3000);   // cm: the camera never goes farther back than this
    const cx = clamp(P.center.x, 0, 1), cy = clamp(P.center.y, 0, 1);
    const closer = Math.max(0, P.closer);
    const fitK = clamp(P.fit ?? 1, 0, 1);
    let yaw = 0, pitch = 0, dist = 0;
    const midTx = (Math.atan(L * th) + Math.atan(R * th)) / 2;
    const midTy = (Math.atan(B * tv) + Math.atan(T * tv)) / 2;

    // The weighted points' screen extent (NDC) with the camera at (yaw, pitch, d); false if one is behind it.
    let ex0 = 0, ex1 = 0, ey0 = 0, ey1 = 0;
    const extent = (d) => {
      this.basis(yaw, pitch, d);
      ex0 = Infinity; ex1 = -Infinity; ey0 = Infinity; ey1 = -Infinity;
      for (const p of W) {
        const dx = p.x - _pos.x, dy = p.y - _pos.y, dz = p.z - _pos.z;
        const f = -(dx * _bz.x + dy * _bz.y + dz * _bz.z);
        if (f < NEAR) return false;
        const xn = (dx * _bx.x + dy * _bx.y + dz * _bx.z) / f / th;
        const yn = (dx * _by.x + dy * _by.y + dz * _by.z) / f / tv;
        if (xn < ex0) ex0 = xn; if (xn > ex1) ex1 = xn;
        if (yn < ey0) ey0 = yn; if (yn > ey1) ey1 = yn;
      }
      return true;
    };
    // Inside the margin box (what the margins promise) / only as big as it (the fallback when the aim cannot turn
    // far enough for "inside" at any distance).
    const fitsIn = (d) => extent(d) && ex0 >= L && ex1 <= R && ey0 >= B && ey1 <= T;
    const fitsSize = (d) => extent(d) && ex1 - ex0 <= R - L && ey1 - ey0 <= T - B;
    const search = (ok, lo, hi) => {
      if (ok(lo)) return lo;
      if (!ok(hi)) return hi;
      for (let k = 0; k < 32; k++) { const mid = (lo + hi) / 2; if (ok(mid)) hi = mid; else lo = mid; }
      return hi;
    };
    // The nearest distance (no closer than `closer` in front of the poster's camera) where the points lie inside the
    // margin box. "Inside" needs at least the size fit, so the search starts there and steps back until they are
    // inside (pulling back also slides them toward the screen centre, so "inside" may hold only over a range).
    // Never inside: the size fit.
    const fitDist = () => {
      const d0 = search(fitsSize, -closer, maxPull);
      if (fitsIn(d0)) return d0;
      let prev = d0;
      for (let k = 1; k <= 24; k++) {
        const d = d0 + (maxPull - d0) * (k / 24) * (k / 24);
        if (fitsIn(d)) return search(fitsIn, prev, d);
        prev = d;
      }
      return d0;
    };

    // Aim. First the fully centred aim (yawC, pitchC): a few rounds of turning so the points' angular extent is
    // centred on the margin box, with the distance re-fitted each round (it changes the angles). Then the profile's
    // centre strengths are applied once, so they act linearly: 0 = the UE direction, 0.5 = half way, 1 = centred.
    let yawC = 0, pitchC = 0;
    if (cx > 0 || cy > 0) {
      for (let round = 0; round < 5; round++) {
        this.basis(yawC, pitchC, dist);
        let a0x = Infinity, a1x = -Infinity, a0y = Infinity, a1y = -Infinity;
        for (const p of W) {
          const dx = p.x - _pos.x, dy = p.y - _pos.y, dz = p.z - _pos.z;
          const f = -(dx * _bz.x + dy * _bz.y + dz * _bz.z);
          if (f < NEAR) continue;
          const ax = Math.atan((dx * _bx.x + dy * _bx.y + dz * _bx.z) / f);
          const ay = Math.atan((dx * _by.x + dy * _by.y + dz * _by.z) / f);
          if (ax < a0x) a0x = ax; if (ax > a1x) a1x = ax;
          if (ay < a0y) a0y = ay; if (ay > a1y) a1y = ay;
        }
        if (a1x >= a0x) {
          if (cx > 0) yawC = clamp(yawC + (midTx - (a0x + a1x) / 2), -AIM_LIMIT, AIM_LIMIT);     // + = look left: scene moves right
          if (cy > 0) pitchC = clamp(pitchC + ((a0y + a1y) / 2 - midTy), -AIM_LIMIT, AIM_LIMIT);  // - = look down: scene moves up
        }
        yaw = yawC; pitch = pitchC;
        dist = fitK * fitDist();
      }
    }
    yaw = clamp(yawC * cx, -maxTurn, maxTurn);
    pitch = clamp(pitchC * cy, -maxTurn, maxTurn);
    // Distance with that aim, times the profile's fit strength (0 at the poster's shape: the UE camera stays put).
    dist = fitK * fitDist();
    dist += P.extraDistance || 0;

    // Guard: the globe and the originals (with their wander reach) inside the visible screen, edgeGuard from every
    // edge, the bottom one above a phone's browser bar (0 = no guard: the poster's own shape, where the UE framing is
    // kept exactly as it is).
    const guard = clamp(P.edgeGuard || 0, 0, 0.2);
    const g = 1 - 2 * guard, gB = Math.max(0.2, g - 2 * inset);
    const inside = (d) => {
      this.basis(yaw, pitch, d);
      for (const p of must) {
        const dx = p.x - _pos.x, dy = p.y - _pos.y, dz = p.z - _pos.z;
        const f = -(dx * _bz.x + dy * _bz.y + dz * _bz.z);
        if (f < NEAR) return false;
        if (Math.abs((dx * _bx.x + dy * _bx.y + dz * _bx.z) / f / th) > g) return false;
        const yn = (dx * _by.x + dy * _by.y + dz * _by.z) / f / tv;
        if (yn > g || yn < -gB) return false;
      }
      return true;
    };
    if (guard > 1e-4 && must.length && !inside(dist)) dist = search(inside, dist, Math.max(dist, maxPull));

    // Where rain may land: the margin box (a little wider), inside the general landing limits; never under the text
    // column (no slack on that side) nor under a phone's browser bar.
    const Lc = this.cfg.landing, s = Lc.slack;
    const lbBottom = -Lc.bottom + 2 * inset;
    const lb = {
      l: Math.max(-Lc.side, L - s, Ltext), r: Math.min(Lc.side, R + s),
      b: Math.max(lbBottom, B - s), t: Math.min(Lc.top, belowText ? T : T + s),
    };
    if (lb.r - lb.l < 0.3) { lb.l = Math.max(-Lc.side, Ltext); lb.r = Lc.side; }
    if (lb.t - lb.b < 0.3) { lb.b = lbBottom; lb.t = Lc.top; }
    this.landBox = lb;
    this.textLayout = P.text || 'top';
    return { fov: fov / D2R, yaw, pitch, dist };
  }

  /** Where the picture's lowest point (groups.picture: the road's drawn parts and the globe) ends up on screen in the composition
   *  being eased to: share of the canvas height from the top (0 = top edge, 1 = bottom edge). null before the first
   *  composition. Used by main.js to put the first card right under the picture (web, 2026-12-13). */
  sceneBottom() {
    if (!this.ready || this.cssW < 1) return null;
    const t = this.to;
    const tv = Math.tan((t.fov * D2R) / 2);
    this.basis(t.yaw, t.pitch, t.dist);
    let yMin = Infinity;
    const keys = this.groups.picture.length ? ['picture'] : ['floor', 'globe', 'originals'];
    for (const key of keys) {
      for (const p of this.groups[key]) {
        const dx = p.x - _pos.x, dy = p.y - _pos.y, dz = p.z - _pos.z;
        const f = -(dx * _bz.x + dy * _bz.y + dz * _bz.z);
        if (f < NEAR) continue;
        const yn = (dx * _by.x + dy * _by.y + dz * _by.z) / f / tv;
        if (yn < yMin) yMin = yn;
      }
    }
    if (!Number.isFinite(yMin)) return null;
    return (1 - yMin) / 2;
  }

  describe() {
    const c = this.cur;
    return `${this.profile ? this.profile.mix : '-'}\n`
      + `aspect ${this.aspect.toFixed(2)} fov ${c.fov.toFixed(1)} dist ${c.dist.toFixed(0)}cm `
      + `yaw ${(c.yaw / D2R).toFixed(1)} pitch ${(c.pitch / D2R).toFixed(1)}${this.moving ? ' (easing)' : ''}`;
  }
}

// ------------------------------------------------------------------ the sun's shadow
// The light keeps its UE direction (light.position - target), moved to look at the centre of the fit points; the
// orthographic shadow camera is fitted around them in light space (the receivers: the walk area, its edge raised
// by LAYOUT.shadow.liftCm, the globe). Its near plane leaves room toward the sun for things high in the air.
const _dir = new THREE.Vector3();
const _ctr = new THREE.Vector3();
const _lp = new THREE.Vector3();
export function fitSunShadow(sun, points, cfg = LAYOUT) {
  if (!points.length) return;
  _dir.copy(sun.position).sub(sun.target.position).normalize();   // towards the sun
  _ctr.set(0, 0, 0);
  for (const p of points) _ctr.add(p);
  _ctr.multiplyScalar(1 / points.length);
  const away = 40;                                  // m from the scene to the light
  sun.target.position.copy(_ctr);
  sun.position.copy(_ctr).addScaledVector(_dir, away);
  sun.updateMatrixWorld(true);
  sun.target.updateMatrixWorld(true);
  const cam = sun.shadow.camera;
  // Same placement as three's DirectionalLightShadow.updateMatrices.
  cam.position.copy(sun.position);
  cam.lookAt(sun.target.position);
  cam.updateMatrixWorld(true);
  let x0 = Infinity, x1 = -Infinity, y0 = Infinity, y1 = -Infinity, z0 = Infinity, z1 = -Infinity;
  for (const p of points) {
    _lp.copy(p).applyMatrix4(cam.matrixWorldInverse);
    if (_lp.x < x0) x0 = _lp.x; if (_lp.x > x1) x1 = _lp.x;
    if (_lp.y < y0) y0 = _lp.y; if (_lp.y > y1) y1 = _lp.y;
    if (-_lp.z < z0) z0 = -_lp.z; if (-_lp.z > z1) z1 = -_lp.z;
  }
  const pad = (cfg.shadow.paddingCm || 0) / 100;
  cam.left = x0 - pad; cam.right = x1 + pad;
  cam.bottom = y0 - pad; cam.top = y1 + pad;
  cam.near = Math.max(0.5, z0 - 25);                // 25 m toward the sun: rain falling from high up still casts
  cam.far = z1 + 2;
  cam.updateProjectionMatrix();
}

// ------------------------------------------------------------------ FPS governor
// Measures the real frame rate; when the average over LAYOUT.fpsGovernor.seconds stays below minFps, calls
// stepDown() (which lowers one thing and returns a short label, or null when nothing is left to lower).
// Every step is checked: if the next measurement is not at least minGain faster, the slowness does not come from
// drawing (a frame-rate cap: iOS Low Power Mode, a browser's energy saver on battery, a 30/48/50 Hz screen), so the
// step is undone (undo()) and the governor stops: lowering more would only blur the picture.
export class FpsGovernor {
  constructor(stepDown, cfg = LAYOUT.fpsGovernor, undo = null) {
    this.cfg = cfg;
    this.stepDown = stepDown;
    this.undo = undo;
    this.wait = cfg.waitSeconds;
    this.t = 0; this.n = 0;
    this.fps = 0;
    this.fpsBeforeStep = 0;                   // > 0: the last step's effect is being measured
    this.steps = [];
    this.done = !cfg.enabled;
  }
  reset(wait = this.cfg.waitSeconds) { this.t = 0; this.n = 0; this.wait = wait; }
  tick(realDt) {
    if (this.done) return;
    if (realDt > 0.5 || (typeof document !== 'undefined' && document.hidden)) { this.reset(1); return; }   // tab was away
    if (this.wait > 0) { this.wait -= realDt; return; }
    this.t += realDt; this.n++;
    if (this.t < this.cfg.seconds) return;
    this.fps = this.n / this.t;
    this.t = 0; this.n = 0;
    if (this.fpsBeforeStep > 0) {
      const before = this.fpsBeforeStep;
      this.fpsBeforeStep = 0;
      if (this.fps < before * (1 + Math.max(0, this.cfg.minGain ?? 0.1))) {
        if (this.undo) this.undo();
        this.steps.push('undone (no gain: capped)');
        this.done = true;
        return;
      }
    }
    if (this.fps >= (this.minFps ?? this.cfg.minFps)) return;   // minFps: set by main.js under a frame-rate cap
    const what = this.stepDown();
    if (what) { this.steps.push(what); this.wait = this.cfg.waitSeconds; this.fpsBeforeStep = this.fps; }
    else this.done = true;
  }
}
