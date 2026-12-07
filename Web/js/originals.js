// The poster's own objects that stand on the floor (元の物): they stroll around their home, tumble slowly, tremble now
// and then, get bumped by fallen things and drift back, and pop when the rain replaces them.
// Ported from APosterRainManager's FPosterPushedOriginal system (PosterRain.cpp: TickPushedOriginals 5025-5207,
// PickOriginalWanderGoal 4955-5023, PushOriginal 4610-4627, TickJiggle 4237-4263, RemoveOriginal/Vanisher 2784-2125).
// Logic in UE units (cm, Z up); the scene node from scene.glb is moved directly.
import * as THREE from 'three';
import { CONFIG as C } from './config.js';
import { rand, clamp, noise1, fInterp, fInterpConst, v2Interp, pathHits, newUid } from './util.js';
import { toGL, vanishScale } from './item.js';
import { softPresetFor, SoftWobble } from './soft.js';

const D2R = Math.PI / 180;
const _m = new THREE.Matrix4();
const _q = new THREE.Quaternion();
const _q2 = new THREE.Quaternion();
const _e = new THREE.Euler();
const _v = new THREE.Vector3();
const _axis = new THREE.Vector3();
const GOALS = Array.from({ length: 5 }, () => ({ x: 0, y: 0 }));
const POINTS = Array.from({ length: 5 }, () => ({ x: 0, y: 0 }));

// Half height of a turned box (UE BoxHalfZ), in GL axes (y is up); e = half sizes (cm) in GL axes.
function boxHalfZ(q, e) {
  return Math.abs(_v.set(e.x, 0, 0).applyQuaternion(q).y)
    + Math.abs(_v.set(0, e.y, 0).applyQuaternion(q).y)
    + Math.abs(_v.set(0, 0, e.z).applyQuaternion(q).y);
}

export class FloorOriginal {
  /**
   * @param world  the shared world (main.js)
   * @param node   its node in scene.glb (a direct child of the scene root)
   * @param data   its entry in assets_web/originals.json (UE centre, scaled extent, radius, ...)
   */
  constructor(world, node, data) {
    this.uid = newUid();
    this.kind = 'orig';
    this.world = world;
    this.node = node;
    this.data = data;
    this.name = data.mesh;            // model name (for "never rain a model that is on screen")
    this.label = data.label;
    this.soft = null;                 // SoftWobble, set by attachSoft() (UE AttachJiggle)

    // FPosterPushedOriginal (h:821-848, cpp:2614-2631).
    const e = data.ext;
    this.ext = e;
    this.home = { x: data.center[0], y: data.center[1] };     // footprint centre = mesh bounds centre
    this.r = data.radius;                                      // max(5, 0.45 * (Ext.X + Ext.Y))
    // Web: its whole footprint (it spins, so its long half sweeps all round) for contacts and no-overlap.
    this.sepR = Math.max(this.r, e[0], e[1]);
    this.halfFoot = Math.max(e[0], e[1]);
    this.halfH = e[2];
    // Web: how far in from the floor's edge it must stay (its footprint, or less when its home is nearer the edge).
    {
      const a = C.walkArea, yaw = a.yaw * D2R, c = Math.cos(yaw), s = Math.sin(yaw);
      const dx = this.home.x - a.x, dy = this.home.y - a.y;
      const edge = Math.min(a.ex - Math.abs(dx * c + dy * s), a.ey - Math.abs(-dx * s + dy * c));
      this.edgeInset = clamp(edge, 0, this.sepR);
    }
    this.wander = { x: 0, y: 0 };     // current stroll offset from home
    this.goal = { x: 0, y: 0 };       // stroll target (offset from home)
    this.wait = rand(0.2, 3);         // pause left (video s)
    this.offset = { x: 0, y: 0 };     // push displacement (drifts back to 0)
    this.vel = { x: 0, y: 0 };
    this.lift = 0; this.liftVel = 0;
    this.moving = 0;
    this.stepPhase = rand(0, 2 * Math.PI);
    this.tumbleYaw = 0; this.tumbleClock = 0; this.tumbleOn = 0;
    this.tumbleSeed = rand(0, 1000);
    this.tumbleDir = (Math.random() < 0.5 ? -1 : 1) * rand(0.8, 1.25);
    this.rollVec = { x: 0, y: 0 };

    // Trembling (AttachJiggle): first tremble soon, staggered. Without a soft hook a tiny swell spring stands in.
    this.jiggleTimer = rand(0, Math.max(0.1, C.originalJiggleInterval[1]));
    this.breathQ = 0; this.breathV = 0;
    this.breathIntensity = C.originalJiggleIntensity * clamp(25 / Math.max(1, e[0], e[1], e[2]), 1, 2);

    // Going away.
    this.popping = false; this.popAge = 0; this.popScale = 1; this.burst = false; this.gone = false;

    // three.js: the home transform, and the mesh bounds centre to turn about.
    this.homePos = node.position.clone();
    this.homeQuat = node.quaternion.clone();
    this.homeScale = node.scale.clone();
    this.centerOff = toGL(data.center[0], data.center[1], data.center[2]).sub(this.homePos);
    this.boxExt = new THREE.Vector3(e[0], e[2], e[1]);
    this.baseHalfZ = boxHalfZ(this.homeQuat, this.boxExt);
    this.crumbMaterial = null;
    node.traverse((m) => {
      if (!this.crumbMaterial && m.isMesh) this.crumbMaterial = Array.isArray(m.material) ? m.material[0] : m.material;
    });
    // The node's matrix is written by updatePose() (so the soft body can be multiplied in).
    node.matrixAutoUpdate = false;
    this.bottomZ = data.center[2] - e[2];   // UE cm: bottom of its bounds at home
    this.lastFx = this.home.x; this.lastFy = this.home.y;
  }

  // UE AttachJiggle: its softness (in the shuffled queue order, sharing the counters with the rain) and a soft body
  // with the original's intensity (OriginalJiggleIntensity x Even x Strength).
  attachSoft(counters) {
    const e = this.ext;
    const size = Math.max(1, e[0], e[1], e[2]);
    this.preset = softPresetFor(this.name, counters || null);
    this.soft = new SoftWobble(this.preset, { role: 'original', size, radius: size, height: 2 * e[2] });
  }

  // Where it stands now: HomeXY + Wander + Offset.
  get fx() { return this.home.x + this.wander.x + this.offset.x; }
  get fy() { return this.home.y + this.wander.y + this.offset.y; }
  get active() { return !this.popping && !this.gone; }

  // PushOriginal: bumped by a fallen thing.
  push(nx, ny, speed) {
    const d = Math.hypot(nx, ny) || 1;
    this.vel.x += nx / d * speed;
    this.vel.y += ny / d * speed;
    this.liftVel = Math.max(this.liftVel, 0.45 * speed);
    if (C.originalsWander) {
      this.goal.x = this.wander.x; this.goal.y = this.wander.y;
      this.wait = rand(0.5, 1.5);
    }
    this.wobble(0.9);
  }

  // Web no-overlap push: moves where it strolls to and makes it stop and think again.
  nudge(dx, dy) {
    this.wander.x += dx; this.wander.y += dy;
    constrainSpot(this.world, this, this.fx, this.fy);      // web: never pushed off the floor or into the globe
    this.wander.x += _cp.x; this.wander.y += _cp.y;
    if (C.originalsWander) {
      this.goal.x = this.wander.x; this.goal.y = this.wander.y;
      this.wait = Math.max(this.wait, 0.3);
    }
  }

  // SoftBody AddWobble: given to the soft hook if there is one, else to the small swell spring.
  wobble(s) {
    if (this.popping || this.gone) return;
    if (this.soft) { this.soft.wobble(s); return; }
    // WaterBalloon defaults: amplitude 0.1, 4 Hz.
    this.breathV += clamp(s, 0, 1) * this.breathIntensity * 0.1 * 2 * Math.PI * 4;
  }

  stepBreath(dt) {
    if (this.soft) return;
    const t = clamp(dt, 1e-4, 0.1) * Math.max(0.01, C.timeScale);
    const n = clamp(Math.ceil(t * 240), 1, 64), h = t / n;
    const w = 2 * Math.PI * 4, D = 5;
    for (let i = 0; i < n; i++) {
      this.breathV += (-(w * w) * this.breathQ - 2 * D * this.breathV) * h;
      this.breathQ = clamp(this.breathQ + this.breathV * h, -0.3, 0.3);
    }
  }

  // RemoveOriginal: replaced by the rain. It pops like a fallen thing (Vanisher) and is gone.
  beginPop() {
    if (this.popping || this.gone) return;
    this.popping = true;
    this.popAge = 0;
    this.burst = false;
    this.soft = null;                 // its soft body stops (the pop scale takes over)
    this.breathQ = this.breathV = 0;
  }

  stepPop(dt) {
    this.popAge += Math.min(dt, 0.25) * C.timeScale;
    const t = clamp(this.popAge / C.popDuration, 0, 1);
    this.popScale = Math.max(0.001, vanishScale(t));
    if (t >= 0.55 && !this.burst) {
      this.burst = true;
      _v.copy(this.homePos).add(this.centerOff);
      this.world.spawnCrumbs(this.fx, this.fy, _v.y * 100, this.halfFoot, this.crumbMaterial);
    }
    if (t >= 1) {
      this.gone = true;
      this.node.visible = false;
      this.node.removeFromParent();
      this.node.traverse((m) => { if (m.isMesh && m.geometry) m.geometry.dispose(); });
    }
  }

  // Pose (cpp:5176-5219): slow tumble, a waddle roll while it walks, a little hop, lifted so no corner sinks.
  updatePose(dt) {
    if (this.gone) return;
    const vdt = Math.min(dt, 0.1);
    const hop = this.moving * Math.min(4, 0.12 * this.r) * Math.abs(Math.sin(this.stepPhase));
    let hx = this.goal.x - this.wander.x, hy = this.goal.y - this.wander.y;
    const hl = Math.hypot(hx, hy);
    if (hl > 1e-4) { hx /= hl; hy /= hl; } else { hx = 0; hy = 0; }
    const roll = this.moving * 5 * D2R * Math.sin(this.stepPhase);
    v2Interp(this.rollVec, hx * roll, hy * roll, vdt, 12);
    const ang = Math.hypot(this.rollVec.x, this.rollVec.y);

    // TumbleRotation: yaw first, then a world-fixed tilt (GL Euler order 'ZXY').
    const tilt = Math.max(0, C.spinTiltDegrees) * this.tumbleOn;
    const P = tilt * clamp(1.6 * noise1(this.tumbleClock * 0.21 + this.tumbleSeed), -1, 1);
    const R = tilt * clamp(1.6 * noise1(this.tumbleClock * 0.17 + this.tumbleSeed + 37.7), -1, 1);
    _e.set(R * D2R, -this.tumbleYaw * D2R, P * D2R, 'ZXY');
    _q.setFromEuler(_e);
    if (ang >= 1e-4) {
      // The waddle: a rock about the walking direction, after the tumble. UE axis (x, y, 0) = GL (x, 0, y), angle negated.
      _axis.set(this.rollVec.x / ang, 0, this.rollVec.y / ang);
      _q2.setFromAxisAngle(_axis, -ang);
      _q.premultiply(_q2);
    }
    _q2.copy(_q).multiply(this.homeQuat);                       // FullQ * HomeRot
    const floorLift = Math.max(0, boxHalfZ(_q2, this.boxExt) - this.baseHalfZ);

    // Turn (and swell / pop) about the mesh bounds centre.
    const k = (this.soft ? 1 : 1 + this.breathQ) * (this.popping ? this.popScale : 1);
    _v.copy(this.centerOff).applyQuaternion(_q);
    const node = this.node;
    node.position.copy(this.homePos).add(this.centerOff).addScaledVector(_v, -k);
    node.position.x += (this.wander.x + this.offset.x) / 100;
    node.position.z += (this.wander.y + this.offset.y) / 100;
    node.position.y += (this.lift + hop + floorLift) / 100;
    node.quaternion.copy(_q2);
    node.scale.copy(this.homeScale).multiplyScalar(k);
    node.matrix.compose(node.position, node.quaternion, node.scale);

    // Soft body (soft time = video x motion time scale): fed with its walking velocity, shown as a scale + shear
    // about the bottom centre under it (world axes; the scene root is not transformed).
    const sb = this.soft;
    if (sb) {
      if (vdt > 0) {
        const it = vdt * Math.max(0.01, C.timeScale);
        sb.setVelocity((this.fx - this.lastFx) / it, (this.fy - this.lastFy) / it);
        sb.step(it);
      }
      if (sb.active) {
        const st = sb.state;
        const bx = this.fx / 100, by = (this.bottomZ + this.lift + hop + floorLift) / 100, bz = this.fy / 100;
        // M = T(B) * D * T(-B), D: x' = sx*x + shearX*y; y' = sz*y; z' = shearY*y + sy*z (y = up).
        _m.set(
          st.sx, st.shearX, 0, bx - (st.sx * bx + st.shearX * by),
          0, st.sz, 0, by - st.sz * by,
          0, st.shearY, st.sy, bz - (st.shearY * by + st.sy * bz),
          0, 0, 0, 1,
        );
        node.matrix.premultiply(_m);
      }
    }
    this.lastFx = this.fx; this.lastFy = this.fy;
    node.matrixWorldNeedsUpdate = true;
  }
}

// ---------------------------------------------------------------- per frame (dt = video seconds)
export function tickOriginals(world, dt) {
  const list = world.originals, space = world.space, awaited = world.awaited;
  const Ts = Math.max(0.05, C.timeScale);
  const vdt = Math.min(dt, 0.1);
  const Dt = vdt * Ts;                                   // item time
  const speed = Math.max(1, C.originalWanderSpeed);
  const pz = C.originalWanderPause;
  const pLo = Math.max(0, Math.min(pz[0], pz[1])), pHi = Math.max(pLo, pz[0], pz[1]);
  const ji = C.originalJiggleInterval;
  const jLo = Math.max(0.05, Math.min(ji[0], ji[1])), jHi = Math.max(jLo, ji[0], ji[1]);

  for (let i = 0; i < list.length; i++) {
    const P = list[i];
    if (P.gone) continue;
    if (P.popping) { P.stepPop(dt); continue; }
    const bumped = Math.abs(P.vel.x) > 5 || Math.abs(P.vel.y) > 5 || P.lift > 0;
    let wantMoving = 0;
    if (!C.originalsWander) { P.goal.x = 0; P.goal.y = 0; }
    if (!awaited.has(P) && !bumped) {
      // Stop short when something is about to come down on the way.
      if (C.originalsWander && Math.hypot(P.goal.x - P.wander.x, P.goal.y - P.wander.y) > 1) {
        const ax = P.home.x + P.wander.x, ay = P.home.y + P.wander.y, bx = P.home.x + P.goal.x, by = P.home.y + P.goal.y;
        for (let k = 0; k < space.nLandings; k++) {
          const L = space.landings[k];
          if (pathHits(ax, ay, bx, by, L.x, L.y, P.sepR + L.r)) {
            P.goal.x = P.wander.x; P.goal.y = P.wander.y;
            P.wait = rand(pLo, pHi);
            break;
          }
        }
      }
      const tx = P.goal.x - P.wander.x, ty = P.goal.y - P.wander.y, dist = Math.hypot(tx, ty);
      if (dist > 1) {
        const step = Math.min(dist, speed * (0.35 + 0.65 * P.moving) * Dt);
        const dx = tx / dist, dy = ty / dist, cx = P.fx, cy = P.fy;
        if (!blocked(list, P, cx, cy, cx + dx * step, cy + dy * step)) {
          P.wander.x += dx * step; P.wander.y += dy * step; wantMoving = 1;
        } else if (C.originalsWander) {
          P.goal.x = P.wander.x; P.goal.y = P.wander.y;
          P.wait = rand(pLo, pHi);
        } else if (!blocked(list, P, cx, cy, cx - dy * step, cy + dx * step)) {
          P.wander.x -= dy * step; P.wander.y += dx * step; wantMoving = 1;   // going home: side-step
        }
      } else if (C.originalsWander) {
        P.wait -= Dt / Ts;
        if (P.wait <= 0) {
          pickGoal(world, P);
          P.wait = rand(pLo, pHi);
        }
      }
    }
    P.moving = fInterp(P.moving, wantMoving, Dt, 4);
    P.stepPhase += Dt * 2 * Math.PI * 1.6 * P.moving;

    // Tumble clock (video seconds): it turns all the time, standing or walking.
    const VDt = Dt / Ts;
    P.tumbleOn = fInterpConst(P.tumbleOn, C.spinOriginals ? 1 : 0, VDt, 0.5);
    P.tumbleClock += VDt * P.tumbleOn;
    P.tumbleYaw = (P.tumbleYaw + P.tumbleDir * 360 / Math.max(1, C.spinSecondsPerTurn) * VDt * P.tumbleOn) % 360;

    // 揺らめき: a tremble every 0.7-1.8 s (video time).
    P.jiggleTimer -= dt;
    if (P.jiggleTimer <= 0) { P.wobble(rand(0.35, 0.75)); P.jiggleTimer = rand(jLo, jHi); }
    P.stepBreath(dt);
  }

  // Bumped: slide, hop, and drift back home (sub-steps of 1/120 item s).
  const returnRate = 3 / Math.max(0.1, C.originalReturnSeconds * Ts);
  let left = Dt;
  while (left > 1e-4) {
    const h = Math.min(left, 1 / 120);
    left -= h;
    for (const P of list) {
      if (P.gone || P.popping) continue;
      const v = P.vel, o = P.offset;
      if (Math.abs(v.x) <= 0.5 && Math.abs(v.y) <= 0.5 && Math.abs(o.x) <= 0.05 && Math.abs(o.y) <= 0.05 && P.lift <= 0 && P.liftVel <= 0) {
        v.x = v.y = o.x = o.y = 0;
        continue;
      }
      o.x += v.x * h; o.y += v.y * h;
      const f = Math.exp(-6 * h);
      v.x *= f; v.y *= f;
      const settle = 1 - clamp(Math.hypot(v.x, v.y) / 20, 0, 1);
      const back = Math.exp(-returnRate * settle * h);
      o.x *= back; o.y *= back;
      const maxOff = Math.max(40, 3 * P.r), ol = Math.hypot(o.x, o.y);
      if (ol > maxOff) { o.x *= maxOff / ol; o.y *= maxOff / ol; }
      // Web: a bump never carries it off the floor or into the globe; the speed into the wall is dropped.
      constrainSpot(world, P, P.fx, P.fy);
      if (_cp.x !== 0 || _cp.y !== 0) {
        o.x += _cp.x; o.y += _cp.y;
        const cl = Math.hypot(_cp.x, _cp.y), nx = _cp.x / cl, ny = _cp.y / cl, vn = v.x * nx + v.y * ny;
        if (vn < 0) { v.x -= vn * nx; v.y -= vn * ny; }
      }
      P.liftVel -= 980 * h;
      P.lift += P.liftVel * h;
      if (P.lift <= 0) { P.lift = 0; P.liftVel = 0; }
    }
  }
}

// After the no-overlap push: put every standing original where it now is.
export function poseOriginals(world, dt) {
  for (const P of world.originals) P.updatePose(dt);
  // Drop the ones that have popped away.
  const list = world.originals;
  for (let i = list.length - 1; i >= 0; i--) if (list[i].gone) list.splice(i, 1);
}

// Something landed nearby: originals within LandingShakeRadius tremble (ShakeNear).
export function shakeNear(world, x, y, strength) {
  const R = C.landingShakeRadius;
  if (R <= 0) return;
  for (const P of world.originals) {
    if (!P.active) continue;
    const d = Math.hypot(P.fx - x, P.fy - y);
    if (d < R) P.wobble(strength * (1 - d / R));
  }
}

// Web: keeps a standing original on the floor (inset by its footprint, or as near the edge as its home is) and out
// of the globe (by its footprint, or as near as its home is). (x, y) = where it would stand; the correction (cm) to
// add is left in _cp (0, 0 when it is fine). Allocation-free.
const _cp = { x: 0, y: 0 };
function constrainSpot(world, P, x, y) {
  _cp.x = x; _cp.y = y;
  world.clampToFloor(_cp, P.edgeInset);
  for (const O of world.obstacles) {
    const hx = P.home.x - O.x, hy = P.home.y - O.y, hd = Math.hypot(hx, hy);
    const lim = Math.min(O.r + P.sepR, hd);
    const dx = _cp.x - O.x, dy = _cp.y - O.y, d = Math.hypot(dx, dy);
    if (d >= lim) continue;
    if (d > 1e-3) { _cp.x = O.x + dx / d * lim; _cp.y = O.y + dy / d * lim; }
    else if (hd > 1e-3) { _cp.x = O.x + hx / hd * lim; _cp.y = O.y + hy / hd * lim; }
    else { _cp.x = O.x + lim; _cp.y = O.y; }
  }
  _cp.x -= x; _cp.y -= y;
}

// Would stepping to (nx, ny) bring it closer into another original it already touches? (Blocked, cpp:5078-5095)
function blocked(list, P, cx, cy, nx, ny) {
  for (const O of list) {
    if (O === P || !O.active) continue;
    const ox = O.fx, oy = O.fy, need = P.sepR + O.sepR + 5;   // web: whole footprints (UE: P.r + O.r + 5)
    const dn = (nx - ox) * (nx - ox) + (ny - oy) * (ny - oy);
    if (dn < need * need && dn < (cx - ox) * (cx - ox) + (cy - oy) * (cy - oy)) return true;
  }
  return false;
}

// PickOriginalWanderGoal (cpp:4955-5023): up to 5 free goals around home; the roomiest on screen usually wins.
function pickGoal(world, P) {
  const R = Math.max(5, C.originalWanderRadius);
  const fromX = P.home.x + P.wander.x, fromY = P.home.y + P.wander.y;
  let n = 0;
  for (let t = 0; t < 14 && n < 5; t++) {
    let gx = rand(-1, 1), gy = rand(-1, 1);
    const l = Math.hypot(gx, gy);
    if (l > 1) { gx /= l; gy /= l; }
    gx *= R; gy *= R;
    const wx = P.home.x + gx, wy = P.home.y + gy;
    if (!world.insideFloor(wx, wy, P.edgeInset)) continue;
    if (!goalFree(world, P, fromX, fromY, wx, wy)) continue;
    GOALS[n].x = gx; GOALS[n].y = gy;
    POINTS[n].x = wx; POINTS[n].y = wy;
    n++;
  }
  if (n) {
    const k = world.space.pickRoomiest(POINTS, P.r, P, n);
    P.goal.x = GOALS[k].x; P.goal.y = GOALS[k].y;
  } else {
    P.goal.x = P.wander.x; P.goal.y = P.wander.y;   // nowhere free: stay this time
  }
}

function goalFree(world, P, ax, ay, wx, wy) {
  // Web: whole footprints (sepR) throughout, so a goal never ends inside a neighbour (UE uses the r discs).
  for (const O of world.obstacles) if (pathHits(ax, ay, wx, wy, O.x, O.y, O.r + P.sepR)) return false;
  for (const O of world.originals) {
    if (O === P || !O.active) continue;
    const need = P.sepR + O.sepR + 10;
    if (pathHits(ax, ay, wx, wy, O.fx, O.fy, need)) return false;
    const gx = O.home.x + O.goal.x - wx, gy = O.home.y + O.goal.y - wy;
    if (gx * gx + gy * gy <= need * need) return false;
  }
  for (const S of world.shapeShiftSpots) if (pathHits(ax, ay, wx, wy, S.fx, S.fy, P.sepR + S.sepR + 10)) return false;
  for (const it of world.items) {
    if (!it.landed || it.removing || it.disposed) continue;
    const need = P.sepR + it.sepR + 10;
    const dx = wx - it.pos.x, dy = wy - it.pos.y;
    if (dx * dx + dy * dy <= need * need) return false;
  }
  const space = world.space;
  for (let k = 0; k < space.nLandings; k++) {
    const L = space.landings[k];
    if (L.victim === P) continue;
    if (pathHits(ax, ay, wx, wy, L.x, L.y, P.sepR + L.r)) return false;
  }
  return true;
}
