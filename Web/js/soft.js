// Softness types (柔らかさ) and a cheap soft-body wobble, ported from UE's USoftBodyComponent
// (Source/MyProject4/SoftBody.cpp) and the manager's softness rules (PosterRain.cpp:3963-4051, 4237-4283).
// Logic runs in UE units (cm, Z up). No three.js import: applyTo() only needs a THREE.Object3D passed in.
//
// ======================================================================================== HOW TO INTEGRATE
// Settings: every UE number is in SOFT_DEFAULTS below (level values from tools/settings_dump.json). To move them
// into config.js, add `soft: { ...same keys... }` to CONFIG; it is merged over the defaults at load time.
//
// 1. Which softness (once per object, at creation, in UE order):
//      world.softCounters = newSoftCounters();               // reset whenever the scene (re)starts (UE CollectOriginals)
//      const preset = softPresetFor(name, world.softCounters);  // floor originals first (shuffled), then dropped
//                                                               // floaters, then every rain item as it spawns
//      shape-shifters and grass use softPresetFor(name, null)   // raw name rule, no jelly/balloon balancing
//
// 2. Items (item.js). Hand-made squash/rocking (UE APosterRainItem, kept as it is today) gets the tune:
//      const f = handMadeFactors(preset); this.jff = rand(0.85, 1.18)          // JiggleFreqFactor
//      startJiggle(a):  jiggleAmp = clamp(a * f.strength, -0.5, 0.5)
//      startWobble(d):  wobbleAmp = clamp(d * f.strength, -35, 35)
//      jiggle():        ... * exp(-t * C.jiggleDamping * f.decayMul) * cos(t * 2PI * C.jiggleFrequency * this.jff * f.speedMul)
//      wobble W:        wobbleAmp * exp(-age * 2.8 * f.decayMul) * sin(age * 2PI * 1.6 * this.jff * f.speedMul)
//      contactAmp:      C.maxSquash * max(0.3, n) * f.contactCap
//    Soft body on top (only if SOFT.fallingWobble > 0):
//      this.soft = new SoftWobble(preset, { role: motion === 'bounce' ? 'body' : 'walker',
//                                           radius: max(halfL, halfW, halfH), height: 2 * halfH });
//      enterWaking(): this.soft.setIntensity(softIntensity('walker', preset))  // a bouncer becomes a walker
//      impact(speed): this.soft.kick(motion === 'flutter' ? Math.max(speed, 350) : speed)   // cm/s, item time
//      knock "pon":   this.soft.wobble(0.8) (plus today's jiggle/wobble);  physics-like bounce: wobble only
//      remove():      this.soft.enabled = false   (deformation goes back to identity)
//    Scene graph: put ONE new group between root and visual:
//      root (bottom centre, heading)  >  softG (this module)  >  visual (lift, tilt, existing squash)  >  spin  >  mesh
//    So the soft deformation is multiplied AFTER (outside) the existing squash: world = root * softG * visual * ...
//    It scales about the floor point under the item (the bottom, Z up) and shears the top sideways.
//    In updatePose(itemDt), after the existing code:
//      this.soft.setVelocity((pos.x - lastX) / itemDt, (pos.y - lastY) / itemDt)   // once per frame, cm/s item time
//      this.soft.step(itemDt);  this.soft.applyTo(this.softG, this.heading);
//    (Or, without a new group: visual.scale.set(fx * st.sx, sz * st.sz, fy * st.sy) and ignore the shear.)
//
// 3. Floor originals (static scene nodes): wrap each node in two groups, outer at its bottom centre (bounds) and
//    the node re-parented inside with its position offset by -bottom, then:
//      o.soft = new SoftWobble(preset, { role: 'original', size: maxScaledHalfExtentCm, radius: same, height });
//      every frame: o.soft.step(dtVideo * C.timeScale); o.soft.applyTo(o.softG, 0);
//      o.tremble = makeTremble('original'); every frame: const s = trembleKick(o.tremble, dtVideo); if (s) o.soft.wobble(s);
//      bumped (UE PushOriginal): o.soft.wobble(0.9)
//    Landing shake (every item's FIRST landing, dropped floaters too): shakeNear(item.pos.x, item.pos.y, floorOriginals)
//    where each entry has .soft and .pos {x, y} (or x, y) in UE cm.
//    Per the user's decision the originals drop and walk; spec §5.1 suggests keeping their tremble after they
//    land: give such items role 'original' intensity and a makeTremble('original') timer.
//
// 4. Resting items (UE TickIdleItems): only items that are landed and idle (UE: never true for walkers).
//      it.tremble ??= makeTremble('idle'); const s = trembleKick(it.tremble, dtVideo);
//      if (s) { it.startJiggle(0.34 * 0.3 * s); it.soft.wobble(s); }
//
// Time: step() takes SOFT-BODY time = video dt x the motion time scale (C.timeScale) for items, originals and
// shifters. The tremble timers take plain VIDEO dt.
// ===========================================================================================================
import { CONFIG } from './config.js';
import { rand, clamp } from './util.js';

const TWO_PI = Math.PI * 2;

export const SOFT_DEFAULTS = {
  // SoftPresetRules (first matching prefix wins) and DefaultSoftPreset WaterBalloon (PosterRain.cpp:2177-2180).
  presetRules: [
    { prefix: 'SM_Mic_', kind: 'jelly' },     // ゼリー
    { prefix: 'SM_Dia_', kind: 'rubber' },    // ゴム
    { prefix: 'SM_Ngt_', kind: 'balloon' },   // 水風船
  ],
  defaultPreset: 'balloon',
  waterBalloonPerJelly: 3,      // 水風船タイプの数（ゼリー1に対して） level 3.0 (C++ 0.25): Jelly, Balloon, Balloon, Balloon...
  tunes: {                      // FPosterSoftTune: 揺れの強さ / 揺れの速さ / 揺れが続く長さ
    jelly: { strength: 0.4, speed: 1, duration: 1 },       // JellyTune (level; C++ strength 1)
    balloon: { strength: 1 / 3, speed: 1, duration: 1 },   // WaterBalloonTune
    rubber: { strength: 1, speed: 1, duration: 1 },        // RubberTune
  },
  softIntensityForOthers: 0.45, // SoftIntensityForOthers
  fallingWobble: 0.3,           // 降ってくる物の揺らめき FallingWobble (level; C++ 1)
  originalJiggleIntensity: 0.3, // 元の物の揺らめき OriginalJiggleIntensity (level; C++ 1)
  originalJiggleInterval: [0.7, 1.8],   // 揺らめきの間隔（秒） OriginalJiggleInterval
  landingShakeRadius: 300,      // LandingShakeRadius (cm), linear falloff
  restSeconds: 0.2,             // soft-time stillness before a body sleeps (UE: 0.5 s real at its time scale)
};
export const SOFT = { ...SOFT_DEFAULTS, ...(CONFIG.soft || {}) };

// The 揺らめき interval as UE reads it: Lo = max(0.05, min), Hi = max(Lo, max).
const JIG_LO = Math.max(0.05, Math.min(SOFT.originalJiggleInterval[0], SOFT.originalJiggleInterval[1]));
const JIG_HI = Math.max(JIG_LO, Math.max(SOFT.originalJiggleInterval[0], SOFT.originalJiggleInterval[1]));

// Soft-body presets used in this scene (SoftBody.cpp:64-106). 'other' has no tune and uses the balloon body.
const PHYS = {
  balloon: { softness: 0.6, squash: 0.35, maxCompression: 0.5, maxStretch: 1.5, wobbleAmp: 0.10, wobbleFreq: 4, wobbleDamping: 5, inertia: 0.22, springK: 40, springC: 8 },
  jelly: { softness: 0.8, squash: 0.40, maxCompression: 0.45, maxStretch: 1.5, wobbleAmp: 0.12, wobbleFreq: 5, wobbleDamping: 1.6, inertia: 0.20, springK: 60, springC: 2.6 },
  rubber: { softness: 0.3, squash: 0.28, maxCompression: 0.35, maxStretch: 1.35, wobbleAmp: 0.04, wobbleFreq: 6, wobbleDamping: 8, inertia: 0.06, springK: 140, springC: 9 },
};
PHYS.other = PHYS.balloon;

// ------------------------------------------------------------------ which softness

/** Counters shared by floor originals and rain items for the jelly/balloon deal (UE BalancedJelly/Balloon). */
export function newSoftCounters() { return { jelly: 0, balloon: 0 }; }

/**
 * The softness of a model (UE ResolveSoftPresetByName + BalanceSoftPreset, PosterRain.cpp:3988-4027).
 * @param modelName  mesh name, e.g. 'SM_Mic_Pluteus'
 * @param counters   from newSoftCounters() to balance jelly against water balloon (items, floor originals);
 *                   null for the raw name rule (shape-shifters, grass)
 * @returns { kind: 'jelly'|'balloon'|'rubber'|'other', rule, strength, speed, duration }
 *          With the level settings 'other' never happens: unknown names get the default preset (balloon).
 */
export function softPresetFor(modelName, counters = null) {
  const name = modelName || '';
  let rule = SOFT.defaultPreset;
  for (const r of SOFT.presetRules) {
    if (name.startsWith(r.prefix)) { rule = r.kind; break; }
  }
  let kind = rule;
  // Jelly and balloon objects are re-dealt so balloon : jelly = WaterBalloonPerJelly, whatever their names.
  // Rubber stays rubber. Level 3.0 -> Jelly, Balloon, Balloon, Balloon, Jelly, ...
  if (counters && (rule === 'jelly' || rule === 'balloon')) {
    const R = Math.max(0, SOFT.waterBalloonPerJelly);
    const share = R / (1 + R);
    const n = counters.jelly + counters.balloon + 1;
    if (Math.floor(share * n + 0.001) > counters.balloon) { counters.balloon++; kind = 'balloon'; }
    else { counters.jelly++; kind = 'jelly'; }
  }
  const tune = SOFT.tunes[kind];
  return {
    kind,
    rule,
    strength: tune ? Math.max(0, tune.strength) : 1,
    speed: tune ? tune.speed : 1,
    duration: tune ? tune.duration : 1,
  };
}

/** Tune factors for the hand-made squash and rocking on items (PosterRain.cpp:878-903, 947-949). */
export function handMadeFactors(preset) {
  const sp = clamp(preset.speed ?? 1, 0.1, 10), du = clamp(preset.duration ?? 1, 0.1, 10);
  const strength = Math.max(0, preset.strength ?? 1);
  return { strength, speedMul: sp, decayMul: sp / du, contactCap: Math.min(strength, 1.5) };
}

/**
 * Soft-body Intensity for each kind of object (spec §1.4).
 * @param role  'walker' (rain item walking/fluttering; also hand-made bounce in UE's fallback),
 *              'body' (a bouncer while it is a UE Chaos body), 'original' (floor original),
 *              'shifter', 'grass'
 * @param sizeCm  'original' only: max scaled half-extent of the mesh bounds (cm)
 */
export function softIntensity(role, preset, sizeCm = 25) {
  const st = Math.max(0, preset.strength ?? 1);
  switch (role) {
    case 'body': return SOFT.fallingWobble * st;                                   // level 0.12 / 0.1 / 0.3
    case 'original': {
      const amp = (PHYS[preset.kind] || PHYS.balloon).wobbleAmp;
      const even = clamp(0.12 / Math.max(0.02, amp), 1, 3) * clamp(25 / Math.max(1, sizeCm), 1, 2);
      return SOFT.originalJiggleIntensity * even * st;                             // level 0.12 / 0.12 / 0.9 x sizeF
    }
    case 'shifter': return 0.9 * st;                                               // 0.36 / 0.3 / 0.9
    case 'grass': return 1;
    default: return SOFT.softIntensityForOthers * SOFT.fallingWobble * st;         // walker: 0.054 / 0.045 / 0.135
  }
}

/** The preset's spring constants with the Speed/Duration tune applied (UE PosterApplySoftTune, cpp:297-324). */
export function softPhysics(preset) {
  const p = { ...(PHYS[preset.kind] || PHYS.balloon) };
  if (preset.kind === 'other') return p;           // no tune for 'other'
  const sp = preset.speed ?? 1, du = preset.duration ?? 1;
  if (Math.abs(sp - 1) < 1e-4 && Math.abs(du - 1) < 1e-4) return p;
  const Sp = clamp(sp, 0.1, 10), Du = clamp(du, 0.1, 10);
  const K0 = Math.max(1, p.springK), F0 = Math.max(0.1, p.wobbleFreq);
  const K = clamp(K0 * Sp * Sp, 1, 1000), F = clamp(F0 * Sp, 0.1, 20);
  const SpK = Math.sqrt(K / K0), SpF = F / F0;
  const springCap = Math.max(0.9 * 2 * Math.sqrt(K), p.springC * SpK);
  const wobbleCap = Math.max(0.9 * (0.45 / 0.6) * TWO_PI * F, p.wobbleDamping * SpF);
  p.springK = K;
  p.wobbleFreq = F;
  p.springC = Math.min(p.springC * SpK / Du, springCap);
  p.wobbleDamping = Math.min(p.wobbleDamping * SpF / Du, wobbleCap);
  return p;
}

// ------------------------------------------------------------------ the wobble

/**
 * A cheap stand-in for UE's USoftBodyComponent (SoftBody.cpp:562-947) using UE's own scale fallback
 * (cpp:902-917): a squash spring about the bottom that keeps volume, a "breath" swell, and a lean (sway)
 * spring shown as a shear of the top. UE's surface ripple becomes a small lean in a random direction.
 * Frequencies and damping come from the preset + Speed/Duration; the size of everything from Intensity
 * (which carries the tune Strength).
 */
export class SoftWobble {
  /**
   * @param preset  from softPresetFor()
   * @param opts    { role, intensity (overrides role), size (cm, for 'original'),
   *                  radius (cm, max half-extent; default 25), height (cm, full height; default 2*radius), random }
   */
  constructor(preset, opts = {}) {
    this.preset = preset;
    this.p = softPhysics(preset);
    this.radius = Math.max(1, opts.radius ?? 25);
    this.height = Math.max(1, opts.height ?? 2 * this.radius);
    this.intensity = Math.max(0, opts.intensity ?? softIntensity(opts.role || 'walker', preset, opts.size ?? this.radius));
    this.random = opts.random || Math.random;
    this.enabled = true;
    this.wq = Math.sqrt(this.p.springK);           // squash spring (rad/s)
    this.wb = TWO_PI * this.p.wobbleFreq;          // breath
    this.ws = 0.45 * this.wb;                      // sway (the top's lag)
    this._state = { sx: 1, sy: 1, sz: 1, shearX: 0, shearY: 0 };   // reused: do not keep a reference across frames
    this.vx = 0; this.vy = 0;
    this.reset();
  }

  /** Back to rest (identity), e.g. when a shape-shifter changes model. */
  reset() {
    this.sq = 0; this.sqV = 0;        // SquashQ: compression fraction along up (negative = stretch)
    this.br = 0; this.brV = 0;        // BreathQ: radial swell fraction
    this.swX = 0; this.swY = 0;       // SwayQ: top displacement (UE cm, world X/Y)
    this.swVX = 0; this.swVY = 0;
    this.lpX = 0; this.lpY = 0;       // AccelLowPass
    this.pvx = this.vx; this.pvy = this.vy;
    this.hasPrev = false;
    this.contactAge = 100;
    this.restTimer = 0;
    this.resting = true;              // sleeps until something kicks it
  }

  get gain() { return this.intensity * (0.35 + 0.65 * this.p.softness) / 0.74; }
  get active() { return this.enabled && !this.resting; }

  setIntensity(v) { this.intensity = Math.max(0, v); }

  /** Current velocity of the body (UE cm/s in soft time, i.e. item time). Call once per frame before step(). */
  setVelocity(vx, vy) { this.vx = vx; this.vy = vy; }

  /**
   * An impact (UE AddImpact + ProcessImpact with the floor normal): amount = impact speed in cm/s.
   * Below 50 cm/s nothing squashes; 800 cm/s is full strength. If (dirX, dirY) is given (UE X/Y, any length),
   * it is also a sudden push of the body that way: the top lags the other way (UE's liquid inertia).
   */
  kick(amount, dirX = 0, dirY = 0) {
    if (!this.enabled) return;
    const p = this.p, g = this.gain;
    this.contactAge = 0;
    this.wake();
    const N = clamp((amount - 50) / 750, 0, 1);
    if (N > 0) {
      this.sqV += N * p.squash * g * this.wq * 1.5;
      this.brV += N * p.wobbleAmp * g * this.wb * 0.6;
      this.rippleLean(N * p.wobbleAmp * g);
    }
    const len = Math.hypot(dirX, dirY);
    if (len > 1e-6 && amount > 0) {
      const k = -(amount / 800) * p.inertia * g * this.radius * this.ws / len;
      this.swVX += dirX * k;
      this.swVY += dirY * k;
    }
  }

  /** UE AddWobble(s): a tremble of strength s (0..1), scaled by Intensity. */
  wobble(s) {
    if (!this.enabled) return;
    const S = clamp(s, 0, 1) * this.intensity;
    if (S <= 0) return;
    this.wake();
    this.brV += S * this.p.wobbleAmp * this.wb;
    this.rippleLean(S * this.p.wobbleAmp);
  }

  // UE's surface ripple (amplitude a x radius, capped at 0.3) shown as a lean in a random direction.
  rippleLean(a) {
    const v = Math.min(0.3, a) * this.radius * this.ws;
    const ang = this.random() * TWO_PI;
    this.swVX += Math.cos(ang) * v;
    this.swVY += Math.sin(ang) * v;
  }

  wake() { this.resting = false; this.restTimer = 0; }

  /** Advance by dt seconds of soft-body time (video dt x motion time scale). */
  step(dt) {
    if (!this.enabled) return;
    const Dt = dt > 0.1 ? 0.1 : dt;
    if (!(Dt > 0)) return;
    const p = this.p;
    const speed = Math.hypot(this.vx, this.vy);
    if (this.resting) {
      // A sleeping body wakes when it starts to move (UE: |Vel| > 5).
      if (speed <= 5) { this.pvx = this.vx; this.pvy = this.vy; this.hasPrev = true; return; }
      this.wake();
    }
    // Liquid lag: a change of velocity pushes the top the other way (slow drifts are filtered out).
    if (this.hasPrev) {
      const ax = (this.vx - this.pvx) / Dt, ay = (this.vy - this.pvy) / Dt;
      const k = 1 - Math.exp(-Dt / 0.3);
      this.lpX += (ax - this.lpX) * k;
      this.lpY += (ay - this.lpY) * k;
      const f = -Dt / 800 * p.inertia * this.gain * this.radius * this.ws;
      this.swVX += (ax - this.lpX) * f;
      this.swVY += (ay - this.lpY) * f;
    }
    this.pvx = this.vx; this.pvy = this.vy; this.hasPrev = true;

    // Springs, semi-implicit, sub-steps of at most 1/240 s (UE StepSprings).
    const n = Math.min(64, Math.max(1, Math.ceil(Dt * 240)));
    const h = Dt / n;
    const eq = this.contactAge < 0.2 ? 0.06 * p.softness * this.intensity : 0;   // sag while touching
    const wq2 = this.wq * this.wq, cq = p.springC;                // 2 x (SpringDamping / 2)
    const wb2 = this.wb * this.wb, cb = 2 * p.wobbleDamping;
    const ws2 = this.ws * this.ws, cs = 2 * 0.6 * p.wobbleDamping;
    const sqMin = 1 - p.maxStretch, sqMax = p.maxCompression;
    const swMax = 0.6 * this.radius;
    let sq = this.sq, sqV = this.sqV, br = this.br, brV = this.brV;
    let swX = this.swX, swY = this.swY, swVX = this.swVX, swVY = this.swVY;
    for (let i = 0; i < n; i++) {
      sqV += (-wq2 * (sq - eq) - cq * sqV) * h; sq += sqV * h;
      if (sq > sqMax) { sq = sqMax; if (sqV > 0) sqV = 0; } else if (sq < sqMin) { sq = sqMin; if (sqV < 0) sqV = 0; }
      brV += (-wb2 * br - cb * brV) * h; br += brV * h;
      if (br > 0.3) { br = 0.3; if (brV > 0) brV = 0; } else if (br < -0.3) { br = -0.3; if (brV < 0) brV = 0; }
      swVX += (-ws2 * swX - cs * swVX) * h; swX += swVX * h;
      swVY += (-ws2 * swY - cs * swVY) * h; swY += swVY * h;
      const m2 = swX * swX + swY * swY;
      if (m2 > swMax * swMax) {
        const k = swMax / Math.sqrt(m2);
        swX *= k; swY *= k; swVX *= 0.5; swVY *= 0.5;
      }
    }
    this.sq = sq; this.sqV = sqV; this.br = br; this.brV = brV;
    this.swX = swX; this.swY = swY; this.swVX = swVX; this.swVY = swVY;
    this.contactAge += Dt;

    // Sleep when it has stopped (UE rest rule: Energy < 0.003 and still).
    const R = Math.max(1, this.radius);
    const energy = Math.abs(sq - eq) + Math.abs(sqV) / this.wq + Math.abs(br) + Math.abs(brV) / this.wb
      + (Math.hypot(swX, swY) + Math.hypot(swVX, swVY) / this.ws) / R;
    if (energy < 0.003 && speed < 2) {
      this.restTimer += Dt;
      if (this.restTimer > SOFT.restSeconds) {
        const vx = this.vx, vy = this.vy;
        this.reset();
        this.vx = vx; this.vy = vy; this.pvx = vx; this.pvy = vy; this.hasPrev = true;
      }
    } else {
      this.restTimer = 0;
    }
  }

  /**
   * The deformation now: sx, sy, sz = scale about the bottom along UE X, Y, Z (Z up; volume kept);
   * shearX, shearY = sideways offset of the top per unit height, in UE WORLD X/Y.
   * The returned object is reused on every call.
   */
  get state() {
    const st = this._state;
    if (!this.enabled) { st.sx = st.sy = st.sz = 1; st.shearX = st.shearY = 0; return st; }
    const S = 1 - this.sq;
    const P = 1 / Math.sqrt(Math.max(0.05, S));
    const b = 1 + this.br;
    st.sz = clamp(S * b, 0.3, 2);
    st.sx = st.sy = clamp(P * b, 0.3, 2);
    st.shearX = this.swX / this.height;
    st.shearY = this.swY / this.height;
    return st;
  }

  /**
   * Write the deformation into a THREE.Object3D (its position/rotation/scale are then ignored).
   * The group's origin must be the bottom centre of the object. heading = the UE yaw (radians) of the group's
   * parent frame (item.heading for items, 0 for an unrotated parent), so the world-space lean is turned into it.
   */
  applyTo(group, heading = 0) {
    const st = this.state;
    const c = Math.cos(heading), s = Math.sin(heading);
    const lx = c * st.shearX + s * st.shearY;      // UE local X
    const ly = -s * st.shearX + c * st.shearY;     // UE local Y (= three.js z)
    group.matrixAutoUpdate = false;
    // three.js axes: x = UE X, y = up (UE Z), z = UE Y. Row-major: x' = sx*x + lx*y; y' = sz*y; z' = ly*y + sy*z.
    group.matrix.set(
      st.sx, lx, 0, 0,
      0, st.sz, 0, 0,
      0, ly, st.sy, 0,
      0, 0, 0, 1,
    );
    group.matrixWorldNeedsUpdate = true;
  }
}

// ------------------------------------------------------------------ 揺らめき timers and the landing shake (video time)

/**
 * A tremble timer. 'original' = a floor original (UE TickJiggle: first fire at rand(0, max(0.1, Interval.Y)));
 * 'idle' = a resting fallen item (UE TickIdleItems: first fire at rand(0, Hi)).
 */
export function makeTremble(kind = 'original') {
  const first = kind === 'idle' ? rand(0, JIG_HI) : rand(0, Math.max(0.1, SOFT.originalJiggleInterval[1]));
  return { kind, left: first };
}

/**
 * Advance a tremble timer by video dt. Returns 0, or the wobble strength to pass to SoftWobble.wobble()
 * when it fires (then it re-arms at rand(0.7, 1.8) s). Originals: rand(0.35, 0.75).
 * Idle items: min(1, rand(0.35, 0.75) x FallingWobble) (level 0.105-0.225); 0 when FallingWobble is 0.
 */
export function trembleKick(timer, dtVideo) {
  timer.left -= dtVideo;
  if (timer.left > 0) return 0;
  timer.left = rand(JIG_LO, JIG_HI);
  const s = rand(0.35, 0.75);
  if (timer.kind === 'idle') return SOFT.fallingWobble > 0 ? Math.min(1, s * SOFT.fallingWobble) : 0;
  return s;
}

/** Shape-shifters tremble at random: each frame with probability dt / 1.25 (UE TickJiggle, cpp:4255-4262). */
export function shifterTrembleKick(dtVideo) {
  const mean = Math.max(0.1, 0.5 * (JIG_LO + JIG_HI));
  return Math.random() < dtVideo / mean ? rand(0.35, 0.75) : 0;
}

/** Landing shake strength at a 2D distance (UE ShakeNear): 1 at the landing point, 0 at 300 cm. */
export function landingShakeStrength(dx, dy, radius = SOFT.landingShakeRadius) {
  const d = Math.hypot(dx, dy);
  return d < radius ? 1 - d / radius : 0;
}

/**
 * UE ShakeNear: every target within the radius gets wobble(1 - d/radius). Targets: objects with .soft
 * (a SoftWobble) and a position .pos {x, y} or x, y (UE cm). In UE only floor originals are shaken
 * (not items, shifters or grass), on every item's first landing.
 */
export function shakeNear(x, y, targets, radius = SOFT.landingShakeRadius) {
  for (let i = 0; i < targets.length; i++) {
    const t = targets[i];
    const sb = t.soft;
    if (!sb) continue;
    const p = t.pos || t;
    const s = landingShakeStrength(p.x - x, p.y - y, radius);
    if (s > 0) sb.wobble(s);
  }
}
