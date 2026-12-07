// One falling thing: falls (bouncing, plain, or dancing like a feather), lands, gets up and walks about, can be
// bumped ("pon"), held still as the next one to be replaced, and pops when it is replaced.
// Ported from APosterRainItem (Source/MyProject4/PosterRain.cpp). Logic runs in Unreal units (cm, Z up); toGL() maps
// to the three.js scene (m, Y up), the same way the glTF export does. A UE heading h is rotation.y = -h.
import * as THREE from 'three';
import { CONFIG as C } from './config.js';
import { noise1, rand, randInt, clamp, smooth, deltaAngle, unwind, fInterp, v2Interp, newUid } from './util.js';
import { SOFT, softPresetFor, handMadeFactors, softIntensity, SoftWobble } from './soft.js';

export const toGL = (x, y, z) => new THREE.Vector3(x / 100, z / 100, y / 100);
export const S = { Falling: 0, Bouncing: 1, Waking: 2, Walking: 3, Removing: 4 };
const D2R = Math.PI / 180;

// UE VanishScale for the Pop style: swell to 1.3, then shrink away (t = 0..1 of PopDuration).
export const vanishScale = (t) => (t < 0.55 ? 1 + 0.3 * Math.sin(t / 0.55 * Math.PI / 2) : 1.3 * Math.pow(1 - (t - 0.55) / 0.45, 2));

// Scratch objects, so nothing is allocated per frame.
const _v = new THREE.Vector3();
const _q = new THREE.Quaternion();
const _q2 = new THREE.Quaternion();
const _e = new THREE.Euler();
const _probe = { x: 0, y: 0 };
const WAYS = new Float64Array(6);
const WAY_PTS = Array.from({ length: 6 }, () => ({ x: 0, y: 0 }));

export class Item {
  /**
   * @param world      the shared world (main.js)
   * @param model      { name, template?, extent [x,y,z] cm, origin [x,y,z] cm, scale, allowBounce/Walk/Flutter }
   * @param motion     'bounce' | 'walk' | 'flutter'
   * @param sizeScale  size step (for the poster's floating ones: their placed scale)
   * @param o          { x, y, z: start of the bottom centre (cm);
   *                     yaw?: heading in radians (default random);
   *                     featherSeconds?: video seconds of feather dance (flutter only);
   *                     landX?, landY?: where it must come down (default straight below the start);
   *                     node?: an Object3D to use as the visual instead of a clone of model.template
   *                            (the poster's own scene node for its floating objects);
   *                     viewTop?: height (cm) above which it is still outside the picture;
   *                     original?: true for the poster's own floating objects }
   */
  constructor(world, model, motion, sizeScale, o) {
    this.uid = newUid();
    this.kind = 'item';
    this.world = world;
    this.model = model;
    this.motion = motion;
    this.state = S.Falling;
    this.seed = rand(0, 1000);
    this.age = 0;
    this.fromPoster = !!o.original;
    this.disposed = false;

    // Softness (柔らかさ): jelly / water balloon / rubber by name, dealt with the world's shared counters
    // (UE BalanceSoftPreset). The tune scales the hand-made squash and rocking (UE KeptSoftStrength/Speed/Duration).
    this.preset = softPresetFor(model.name, world.softCounters || null);
    this.tune = handMadeFactors(this.preset);
    this.jff = rand(0.85, 1.18);   // UE JiggleFreqFactor

    // Size: a step of the model's own size (as in UE). The poster's floaters keep their placed size.
    const s = sizeScale * (model.scale > 0 ? model.scale : 1);
    this.s = s;
    this.sizeScale = sizeScale;
    this.halfH = model.extent[2] * s;
    this.halfL = model.extent[0] * s;
    this.halfW = model.extent[1] * s;
    this.halfFoot = Math.max(1, this.halfL, this.halfW);            // UE HalfFoot
    this.radius = Math.hypot(this.halfL, this.halfW, this.halfH);    // UE Radius
    // Web: footprint disc for contacts and no-overlap = its whole half length. (UE's contact disc is 0.85 x this,
    // which lets long things poke 15% into each other as they turn.)
    this.sepR = this.halfFoot;
    this.small = world.isSmall(sizeScale);

    // Start point (InitializeItem: kept over the floor box and out of the globe).
    this.pos = { x: o.x, y: o.y, z: Math.max(o.z, C.groundZ + 1) };
    world.clampToFloor(this.pos, this.halfFoot);
    world.pushOut(this.pos, this.halfFoot);
    this.land = { x: o.landX ?? this.pos.x, y: o.landY ?? this.pos.y };
    world.clampToFloor(this.land, this.halfFoot);
    world.pushOut(this.land, this.halfFoot);
    this.vz = 0;
    this.heading = o.yaw ?? rand(-Math.PI, Math.PI);
    this.targetHeading = this.heading;
    this.spinRate = rand(-60, 60);
    this.turnVel = 0;
    this.speedFactor = rand(C.speedFactor[0], C.speedFactor[1]);
    this.stepFactor = rand(C.stepFactor[0], C.stepFactor[1]);
    this.ampFactor = rand(C.ampFactor[0], C.ampFactor[1]);
    this.restFactor = rand(C.restitutionFactor[0], C.restitutionFactor[1]);

    // Squash and wobble.
    this.jiggleAmp = 0; this.jiggleAge = 10;
    this.wobbleAmp = 0; this.wobbleAge = 10; this.wobbleAxis = 0;
    this.contactLeft = 0; this.contactDur = 0.08; this.contactAmp = 0; this.pendingVz = 0;
    this.drift = { x: 0, y: 0 };

    // Fluttering (cpp:722-763).
    this.flutterOrigin = { x: this.pos.x, y: this.pos.y };
    this.flutterDir = { x: Math.cos(this.heading), y: Math.sin(this.heading) };
    this.flutterPhase0 = rand(0, Math.PI * 2);
    this.flutterPhase = this.flutterPhase0;
    this.flutterPerp0 = 0;
    this.featherLeft = motion === 'flutter' ? (o.featherSeconds ?? rand(C.featherSeconds[0], C.featherSeconds[1])) * C.timeScale : 0;
    this.featherUsed = this.featherLeft > 0;
    this.featherHome = { x: this.land.x, y: this.land.y };
    this.featherVel = { x: 0, y: 0 };
    this.viewTop = o.viewTop ?? Infinity;
    {
      // FeatherTop = clamp(start height, FeatherHeight.X + 50, max(FeatherHeight.Y, FeatherHeight.X + 50)).
      // Web: rain starts above the picture, so it dances below the top edge instead of its (hidden) start height.
      const lo = C.featherHeight[0] + 50, hi = Math.max(C.featherHeight[1], lo);
      let up = this.pos.z - C.groundZ;
      if (Number.isFinite(this.viewTop)) up = Math.min(up, this.viewTop - C.groundZ - this.halfH * 2 - 40);
      this.featherTop = clamp(up, lo, hi);
    }
    if (motion === 'flutter') this.flutterPerp0 = this.noise(0, 23);

    // Walking (EnterWaking decides the plan once, at the first landing).
    this.wakeAge = 0;
    this.walkAge = 0;
    this.moveBlend = 0;
    this.paused = false;
    this.pauseLeft = 0;
    this.nextPauseIn = rand(Math.max(0.5, C.pauseInterval[0]), Math.max(0.5, C.pauseInterval[1]));
    this.turnIn = rand(C.turnInterval[0], C.turnInterval[1]);
    this.gaitPhase = rand(0, Math.PI * 2);
    this.gait = ['hop', 'waddle', 'scoot'][randInt(3)];
    this.walkPlanned = false;
    this.walkHome = { x: this.pos.x, y: this.pos.y };
    this.travelling = false;
    this.travelDest = { x: 0, y: 0 };
    this.travelAge = 0;
    this.hold = false;           // chosen as the next one to be replaced: stands still and waits (UE bHold)
    this.idleTimer = -1;         // idle tremble timer (video s), started when it first stands idle

    // Slow tumble while moving.
    this.tumble = motion === 'flutter' ? C.spinFlutter : C.spinWalkers;
    this.tumbleYaw = 0; this.tumbleClock = 0; this.tumbleOn = 0;
    this.tumbleDir = (Math.random() < 0.5 ? -1 : 1) * rand(0.8, 1.25);

    // Going away.
    this.removeAge = 0;
    this.burst = false;
    this.landed = false;
    this.landedAt = 0;

    // Soft body on top (UE USoftBodyComponent, scale-and-shear stand-in, js/soft.js). None when FallingWobble is 0.
    // A bouncer is a UE physics body until it starts to walk (stronger), then a walker like the others.
    this.soft = null;
    if (SOFT.fallingWobble > 0) {
      this.soft = new SoftWobble(this.preset, {
        role: motion === 'bounce' ? 'body' : 'walker',
        radius: Math.max(this.halfL, this.halfW, this.halfH),
        height: 2 * this.halfH,
      });
    }
    this.lastX = this.pos.x; this.lastY = this.pos.y;

    // three.js: root (bottom centre, heading) > softG (soft body, about the bottom) > visual (lean about the bottom,
    // squash) > spin (centre) > mesh
    this.root = new THREE.Group();
    this.softG = new THREE.Group();
    this.visual = new THREE.Group();
    this.spin = new THREE.Group();
    let mesh;
    if (o.node) {
      mesh = o.node;               // the poster's own object: detached from the scene and used as it is
      mesh.removeFromParent();
      mesh.quaternion.identity();  // its placed yaw becomes the heading; pitch and roll are dropped (as in UE)
      this.ownsMesh = true;
    } else {
      mesh = model.template.clone(true);
      this.ownsMesh = false;
    }
    mesh.scale.setScalar(s);
    const org = model.origin;
    mesh.position.set(-org[0] * s / 100, -org[2] * s / 100, -org[1] * s / 100);
    this.crumbMaterial = null;
    mesh.traverse((m) => {
      if (!this.crumbMaterial && m.isMesh) this.crumbMaterial = Array.isArray(m.material) ? m.material[0] : m.material;
    });
    this.spin.add(mesh);
    this.visual.add(this.spin);
    this.softG.add(this.visual);
    this.root.add(this.softG);
    world.scene.add(this.root);
    this.mesh = mesh;
    this.updatePose(0);
  }

  noise(t, off) { return noise1(t + this.seed + off); }

  get fx() { return this.pos.x; }
  get fy() { return this.pos.y; }
  get removing() { return this.state === S.Removing; }
  get onFloor() { return this.landed && this.state !== S.Removing; }
  get isIdle() { return this.state === S.Walking && this.moveBlend < 0.1; }

  // ---------------------------------------------------------------- motion (item time)
  step(dt) {
    this.age += dt;
    this.jiggleAge += dt;
    this.wobbleAge += dt;
    switch (this.state) {
      case S.Falling: this.stepFall(dt); break;
      case S.Bouncing: this.stepBounce(dt); break;
      case S.Waking: this.stepWake(dt); break;
      case S.Walking: this.stepWalk(dt); break;
      default: break;
    }
  }

  stepFall(dt) {
    const p = this.pos;
    if (this.motion === 'flutter') {
      const irr = C.flutterIrregularity;
      const w = 2 * Math.PI * C.flutterFrequency * (0.5 + 0.5 * this.speedFactor);
      this.flutterPhase += w * (1 + 0.35 * irr * this.noise(this.age * 0.45, 7)) * dt;
      const amp = C.flutterAmplitude * this.ampFactor;
      const swing = amp * (1 + 0.3 * irr * this.noise(this.age * 0.3, 11)) * (Math.sin(this.flutterPhase) - Math.sin(this.flutterPhase0));
      const side = amp * 0.6 * irr * (this.noise(this.age * 0.22, 23) - this.flutterPerp0);
      const d = this.flutterDir;
      let offX = d.x * swing - d.y * side;
      let offY = d.y * swing + d.x * side;
      const c = Math.cos(this.flutterPhase);
      const sink = Math.max(8, C.flutterSpeed * this.speedFactor * (0.5 + 0.9 * c * c) * (1 + 0.2 * irr * this.noise(this.age * 0.6, 31)));
      const fo = this.flutterOrigin;
      if (p.z > this.viewTop) {
        // Web: still above the picture: come into view first, then dance.
        this.vz = -C.flutterSpeed * this.speedFactor;
      } else if (this.featherLeft > 0) {
        // Like a feather: carried about by a soft wind around the place it will come down on (cpp:1303-1350).
        this.featherLeft -= dt;
        const calm = clamp(this.featherLeft / 1.2, 0, 1), sf = this.speedFactor, home = this.featherHome;
        const wantX = this.noise(this.age * 0.11, 101) * 1.6 * C.featherDrift * sf * calm + (home.x - fo.x) * (0.15 + 0.85 * (1 - calm));
        const wantY = this.noise(this.age * 0.11, 131) * 1.6 * C.featherDrift * sf * calm + (home.y - fo.y) * (0.15 + 0.85 * (1 - calm));
        v2Interp(this.featherVel, wantX, wantY, dt, 0.8 + 1.2 * (1 - calm));
        fo.x += this.featherVel.x * dt;
        fo.y += this.featherVel.y * dt;
        this.world.clampToFloor(fo, this.halfFoot);
        this.world.pushOut(fo, this.halfFoot);
        const up = p.z - C.groundZ;
        let want = 20 * Math.sin(this.age * 1.1 + this.seed) + 45 * this.noise(this.age * 0.23, 151) - 4;
        if (up > this.featherTop) want = Math.min(want, -20);
        else if (up < C.featherHeight[0]) want = Math.max(want, 28);   // an updraft keeps it up while it dances
        this.vz = fInterp(this.vz, want * sf, dt, 1.5);
      } else {
        this.vz = this.featherUsed ? fInterp(this.vz, -sink, dt, 3) : -sink;
        // Web: home in on its reserved landing spot as it sinks, so it comes down where nothing else is.
        const left = (p.z - C.groundZ) / Math.max(8, -this.vz);
        const k = left > dt ? dt / left : 1;
        fo.x += (this.land.x - fo.x) * k;
        fo.y += (this.land.y - fo.y) * k;
      }
      // Settle the swing near the ground so it lands on its spot (UE bAimLanding; the web always settles).
      const hh = clamp((p.z - C.groundZ) / 300, 0, 1);
      const settle = hh * hh * (3 - 2 * hh);
      offX *= settle; offY *= settle;
      p.x = fo.x + offX;
      p.y = fo.y + offY;
      p.z += this.vz * dt;
      this.world.clampToFloor(p, this.halfFoot);
      this.world.pushOut(p, this.halfFoot);
    } else {
      this.vz -= C.gravity * dt;
      p.z += this.vz * dt;
      this.heading += this.spinRate * D2R * dt;
      // Web: a poster floater nudged off something below it drifts to its free landing spot on the way down.
      const dx = this.land.x - p.x, dy = this.land.y - p.y;
      if (dx * dx + dy * dy > 0.01) {
        const left = this.timeToLand();
        const k = left > dt ? dt / left : 1;
        p.x += dx * k; p.y += dy * k;
      }
    }
    if (p.z <= C.groundZ) this.impact(-this.vz);
  }

  // Item seconds until it touches the floor (Infinity while it still dances).
  timeToLand() {
    if (this.landed || this.state !== S.Falling) return 0;
    const h = Math.max(0, this.pos.z - C.groundZ);
    if (this.motion !== 'flutter') {
      const v = this.vz;
      return (v + Math.sqrt(v * v + 2 * C.gravity * h)) / C.gravity;
    }
    if (this.pos.z > this.viewTop || this.featherLeft > 0) return Infinity;
    return h / Math.max(8, -this.vz);
  }

  stepBounce(dt) {
    const p = this.pos;
    if (this.contactLeft > 0) {
      p.z = C.groundZ;
      this.contactLeft -= dt;
      if (this.contactLeft <= 0) {
        this.contactLeft = 0;
        this.vz = this.pendingVz;
        this.startJiggle(-this.contactAmp * 0.5);
      }
      return;
    }
    this.vz -= C.gravity * dt;
    p.z += this.vz * dt;
    p.x += this.drift.x * dt;
    p.y += this.drift.y * dt;
    const f = Math.exp(-0.8 * dt);
    this.drift.x *= f; this.drift.y *= f;
    this.world.clampToFloor(p, this.halfFoot);
    this.world.pushOut(p, this.halfFoot);
    this.heading += this.spinRate * D2R * dt * 0.5;
    if (p.z <= C.groundZ) this.impact(-this.vz);
  }

  // HandleImpact (cpp:916-987).
  impact(speed) {
    const p = this.pos;
    p.z = C.groundZ;
    this.world.pushOut(p, this.halfFoot);
    const n = clamp(speed / Math.max(1, C.maxBounceSpeed), 0, 1);
    this.drift.x = this.drift.y = 0;
    // SB.AddImpact with the impact speed (cm/s, item time); flutterers at least 350 (cpp:978-983).
    if (this.soft) this.soft.kick(this.motion === 'flutter' ? Math.max(speed, 350) : speed);
    if (this.motion === 'bounce') {
      const next = Math.min(speed * clamp(C.restitution * this.restFactor, 0, 0.95), C.maxBounceSpeed);
      this.vz = 0;
      this.startWobble(C.landingWobble * Math.max(0.25, n));
      if (next < C.restSpeed) {
        this.enterWaking(n);
      } else {
        this.state = S.Bouncing;
        this.contactDur = 0.05 + (0.11 - 0.05) * n;
        this.contactLeft = this.contactDur;
        this.contactAmp = C.maxSquash * Math.max(0.3, n) * this.tune.contactCap;
        this.pendingVz = next;
        this.jiggleAmp = 0;
        const da = rand(-Math.PI, Math.PI);
        const ds = C.bounceDrift * rand(0.3, 1) * n;
        this.drift.x = Math.cos(da) * ds;
        this.drift.y = Math.sin(da) * ds;
        this.spinRate *= rand(0.4, 0.8) * (Math.random() < 0.5 ? -1 : 1);
      }
    } else if (this.motion === 'walk') {
      this.enterWaking(n);
    } else {
      this.enterWaking(Math.max(n, 0.35));
      this.startWobble(C.landingWobble * 0.8);
    }
    if (!this.landed) {
      this.landed = true;
      this.landedAt = this.world.clock;
      this.world.onLanded(this);   // NotifyLanded: the manager's HandleLanding (replacement, floor count)
    }
  }

  // EnterWaking (cpp:989-1009): the walk plan is decided once, at the first landing.
  enterWaking(n) {
    this.vz = 0;
    this.state = S.Waking;
    this.wakeAge = 0;
    this.wakeHopLanded = false;
    this.heading = unwind(this.heading);
    this.targetHeading = this.heading + rand(-1.2, 1.2);
    this.startJiggle(C.maxSquash * Math.max(0.35, n));
    this.startWobble(C.landingWobble * 0.7);
    // From now on it is a walker: the walker's (smaller) soft intensity.
    if (this.soft) this.soft.setIntensity(softIntensity('walker', this.preset));
    if (!this.walkPlanned) {
      this.walkPlanned = true;
      this.walkHome.x = this.pos.x;
      this.walkHome.y = this.pos.y;
      this.travelling = C.travelShare > 0 && Math.random() < C.travelShare && this.pickTravelDest();
      this.travelAge = 0;
    }
  }

  // PickTravelDest (cpp:1011-1054): beside one of the poster's places, 150-350 cm away, preferring open space.
  // Web: a destination inside something else is never chosen.
  pickTravelDest() {
    const w = this.world, spots = w.defaultSpots;
    if (!spots.length) return false;
    const here = this.pos, good = [];
    let far = null, farD = Infinity;
    for (let t = 0; t < 24 && good.length < 6; t++) {
      const sp = spots[randInt(spots.length)];
      const a = rand(0, 2 * Math.PI), r = this.halfFoot + rand(35, 65);
      const q = { x: sp.x + Math.cos(a) * r, y: sp.y + Math.sin(a) * r };
      w.clampToFloor(q, this.halfFoot);
      w.pushOut(q, this.halfFoot);
      if (!w.space.isFreeFor(q.x, q.y, this.sepR + 10, this)) continue;
      const d = Math.hypot(q.x - here.x, q.y - here.y);
      if (d >= C.travelRange[0] && d <= C.travelRange[1]) { good.push(q); continue; }
      if (d >= C.travelRange[0] && d < farD) { far = q; farD = d; }
    }
    const pick = good.length ? good[w.space.pickRoomiest(good, this.halfFoot, this)] : far;
    if (!pick) return false;
    this.travelDest.x = pick.x;
    this.travelDest.y = pick.y;
    return true;
  }

  stepWake(dt) {
    this.wakeAge += dt;
    this.turnToward(dt, 0, 1);
    const u = this.wakeAge / C.wakeDuration;
    if (!this.wakeHopLanded && u >= 0.65) { this.wakeHopLanded = true; this.startJiggle(0.16); }
    if (this.wakeAge >= C.wakeDuration) this.state = S.Walking;
  }

  // StepWalk (cpp:1130-1277), in the same order; the neighbour steering is the web's addition.
  stepWalk(dt) {
    const w = this.world, p = this.pos;
    this.walkAge += dt;
    if (this.hold) { this.paused = true; this.pauseLeft = 1; }
    if (this.paused) {
      this.pauseLeft -= dt;
      if (this.pauseLeft <= 0) {
        this.paused = false;
        this.nextPauseIn = rand(Math.max(0.5, C.pauseInterval[0]), Math.max(0.5, C.pauseInterval[1]));
        this.targetHeading = this.heading + rand(-1.4, 1.4);
      }
    } else {
      this.nextPauseIn -= dt;
      if (this.nextPauseIn <= 0) {
        this.paused = true;
        this.pauseLeft = rand(Math.max(0.1, C.pauseDuration[0]), Math.max(0.1, C.pauseDuration[1]));
      }
      this.turnIn -= dt;
      if (this.turnIn <= 0) {
        this.targetHeading = this.heading + rand(-1.2, 1.2);
        this.chooseWay();
        this.turnIn = rand(C.turnInterval[0], C.turnInterval[1]);
      }
    }
    if (this.walkPlanned && !this.hold) {
      if (this.travelling) {
        this.travelAge += dt;
        const tx = this.travelDest.x - p.x, ty = this.travelDest.y - p.y;
        if (Math.hypot(tx, ty) < Math.max(25, this.halfFoot) + 20 || this.travelAge > C.travelGiveUp) {
          this.travelling = false;           // arrived: this is its new home
          this.walkHome.x = p.x; this.walkHome.y = p.y;
        } else {
          this.targetHeading = this.heading + deltaAngle(this.heading, Math.atan2(ty, tx));
          if (this.paused && this.pauseLeft > 0.6) this.pauseLeft = 0.6;
        }
      } else {
        const hx = this.walkHome.x - p.x, hy = this.walkHome.y - p.y;
        if (Math.hypot(hx, hy) > C.wanderRadius) this.targetHeading = this.heading + deltaAngle(this.heading, Math.atan2(hy, hx));
      }
    }
    this.moveBlend = fInterp(this.moveBlend, this.paused ? 0 : 1, dt, this.paused ? 3.5 : 1.8);
    // Steer round the globe before touching it (UE), and round neighbours and landing spots (web).
    const fx = Math.cos(this.heading), fy = Math.sin(this.heading);
    for (const o of w.obstacles) {
      const dx = p.x - o.x, dy = p.y - o.y;
      if (Math.hypot(dx, dy) < o.r + this.halfFoot + C.steerAhead && fx * dx + fy * dy < 0) {
        let tx = -dy, ty = dx;
        if (tx * fx + ty * fy < 0) { tx = -tx; ty = -ty; }
        this.targetHeading = Math.atan2(ty, tx);
      }
    }
    if (!this.hold) {
      const h = w.space.steer(this);
      if (!Number.isNaN(h)) this.targetHeading = h;
    }
    this.turnToward(dt, this.noise(this.walkAge * 0.22, 17) * C.wander, 0.3 + 0.7 * this.moveBlend);
    this.gaitPhase += dt * 2 * Math.PI * C.stepFrequency * this.stepFactor * this.speedFactor * (0.35 + 0.65 * this.moveBlend);
    const sv = Math.sin(this.gaitPhase);
    let mod = 1;
    if (this.gait === 'hop') mod = 0.2 + 1.25 * Math.abs(sv);
    else if (this.gait === 'scoot') mod = 0.3 + 2.2 * Math.max(0, sv);
    const gust = 1 + 0.25 * this.noise(this.walkAge * 0.5, 3);
    const v = C.walkSpeed * this.speedFactor * mod * this.moveBlend * gust;
    p.x += Math.cos(this.heading) * v * dt;
    p.y += Math.sin(this.heading) * v * dt;
    // Bounce the goal off the floor edge, and look 40 cm ahead (cpp:1263-1274).
    if (w.clampToFloor(p, this.halfFoot, this.targetHeading)) this.targetHeading = w.clampedHeading;
    _probe.x = p.x + Math.cos(this.targetHeading) * 40;
    _probe.y = p.y + Math.sin(this.targetHeading) * 40;
    if (w.clampToFloor(_probe, this.halfFoot, this.targetHeading)) this.targetHeading = w.clampedHeading;
    w.pushOut(p, this.halfFoot);
    p.z = C.groundZ;
  }

  // Six ways to turn; the one with the most open picture wins (seek open space, cpp:1163-1183).
  chooseWay() {
    const look = clamp(0.6 * C.wanderRadius, 30, 80), p = this.pos;
    let n = 0;
    for (let k = 0; k < 6; k++) {
      const h = k === 0 ? this.targetHeading : this.heading + rand(-1.2, 1.2);
      const x = p.x + Math.cos(h) * look, y = p.y + Math.sin(h) * look;
      if (k > 0 && this.walkPlanned && Math.hypot(x - this.walkHome.x, y - this.walkHome.y) > C.wanderRadius) continue;
      WAYS[n] = h; WAY_PTS[n].x = x; WAY_PTS[n].y = y; n++;
    }
    this.targetHeading = WAYS[this.world.space.pickRoomiest(WAY_PTS, this.halfFoot, this, n)];
  }

  turnToward(dt, extra, rateScale) {
    const before = this.heading;
    const delta = deltaAngle(this.heading, this.targetHeading + extra);
    const maxTurn = C.turnRate * D2R * rateScale * dt;
    this.heading = unwind(this.heading + clamp(delta, -maxTurn, maxTurn));
    this.targetHeading = this.heading + deltaAngle(this.heading, this.targetHeading);
    if (dt > 1e-5) this.turnVel = fInterp(this.turnVel, deltaAngle(before, this.heading) / dt, dt, 4);
  }

  // ---------------------------------------------------------------- the manager's calls
  // HoldStill: chosen as the next one to be replaced; stands and waits.
  holdStill() { this.hold = true; this.moveBlend = 0; }

  // Knock (cpp:356-400): a "pon" from touching something; hops away in that direction.
  knock(dx, dy, speed, up) {
    if (!this.landed || this.removing) return;
    if (this.hold) { this.startJiggle(-C.maxSquash * 0.3); this.startWobble(C.landingWobble * 0.6); return; }
    if (this.travelling && Math.hypot(this.travelDest.x - this.pos.x, this.travelDest.y - this.pos.y) < 150 + this.halfFoot) {
      this.travelling = false;
      this.walkHome.x = this.pos.x; this.walkHome.y = this.pos.y;
    }
    const d = Math.hypot(dx, dy) || 1;
    this.state = S.Bouncing;
    this.contactLeft = 0;
    this.vz = up;
    this.drift.x = dx / d * speed;
    this.drift.y = dy / d * speed;
    this.startJiggle(-C.maxSquash * 0.4);
    this.startWobble(C.landingWobble);
    if (this.soft) this.soft.wobble(0.8);
  }

  // Poke (cpp:429-448): a small idle tremble.
  poke(s) {
    if (this.removing || s <= 0) return;
    this.startJiggle(C.maxSquash * 0.3 * s);
    if (this.soft) this.soft.wobble(s);
  }

  // TickIdleItems (cpp:4571-4603): fallen things standing idle tremble now and then (video time).
  tickIdle(dt) {
    if (!this.landed || this.removing || C.fallingWobble <= 0 || !this.isIdle) return;
    const lo = Math.max(0.05, Math.min(C.originalJiggleInterval[0], C.originalJiggleInterval[1]));
    const hi = Math.max(lo, C.originalJiggleInterval[0], C.originalJiggleInterval[1]);
    if (this.idleTimer < 0) this.idleTimer = rand(0, hi);
    this.idleTimer -= dt;
    if (this.idleTimer <= 0) {
      this.poke(Math.min(1, rand(0.35, 0.75) * C.fallingWobble));
      this.idleTimer = rand(lo, hi);
    }
  }

  // Hand-made squash and rocking, scaled by the softness tune (cpp:878-903).
  startJiggle(a) { this.jiggleAmp = clamp(a * this.tune.strength, -0.5, 0.5); this.jiggleAge = 0; }
  startWobble(deg) { this.wobbleAmp = clamp(deg * this.tune.strength, -35, 35); this.wobbleAge = 0; this.wobbleAxis = rand(-Math.PI, Math.PI); }
  jiggle() {
    if (Math.abs(this.jiggleAmp) < 1e-4) return 0;
    const t = this.jiggleAge, f = this.tune;
    return this.jiggleAmp * (1 - Math.exp(-t * 60)) * Math.exp(-t * C.jiggleDamping * f.decayMul)
      * Math.cos(t * 2 * Math.PI * C.jiggleFrequency * this.jff * f.speedMul);
  }

  // ---------------------------------------------------------------- pose (squash, lean, flutter tilt, tumble)
  updatePose(dt) {
    let sz = 1 - this.jiggle(), sx = 1, lift = 0;
    let tiltP = 0, tiltR = 0, tiltY = 0;           // degrees, about the bottom
    let spinP = 0, spinY = 0, spinR = 0;           // degrees, about the centre
    const airN = clamp(Math.abs(this.vz) / C.maxBounceSpeed, 0, 1);

    if (Math.abs(this.wobbleAmp) > 1e-4) {
      const f = this.tune;
      const wv = this.wobbleAmp * Math.exp(-this.wobbleAge * 2.8 * f.decayMul) * Math.sin(this.wobbleAge * 2 * Math.PI * 1.6 * this.jff * f.speedMul);
      tiltP += wv * Math.cos(this.wobbleAxis);
      tiltR += wv * Math.sin(this.wobbleAxis);
    }
    switch (this.state) {
      case S.Falling:
        if (this.motion === 'flutter') {
          const blend = clamp((this.pos.z - C.groundZ) / Math.max(40, 2 * this.halfFoot), 0, 1);
          const irr = C.flutterIrregularity;
          spinP = -Math.cos(this.flutterPhase) * C.flutterTilt * blend;
          spinY = this.noise(this.age * 0.15, 61) * 45 * (0.3 + irr) * blend;
          spinR = (Math.sin(this.flutterPhase) * C.flutterTilt * 0.35 + this.noise(this.age * 0.5, 41) * C.flutterTilt * 0.6 * irr) * blend;
          sz += 0.05 * Math.sin(this.age * 4.1 + this.seed);
        } else {
          sz += C.airStretch * airN;
          spinP = Math.sin(this.age * 2.1 + this.seed) * 6 * airN;
          spinR = Math.cos(this.age * 1.7 + this.seed) * 6 * airN;
        }
        break;
      case S.Bouncing:
        if (this.contactLeft > 0) {
          const u = 1 - this.contactLeft / Math.max(0.001, this.contactDur);
          sz -= this.contactAmp * Math.sin(Math.PI * u);
        } else {
          sz += C.airStretch * airN;
        }
        break;
      case S.Waking: {
        const u = clamp(this.wakeAge / C.wakeDuration, 0, 1);
        tiltR += Math.sin(this.wakeAge * 38) * 5 * (1 - u);
        if (u > 0.3 && u < 0.65) {
          const h = Math.sin(Math.PI * (u - 0.3) / 0.35);
          lift = h * this.halfH * 0.35;
          sz += 0.14 * h;
        }
        break;
      }
      case S.Walking: {
        const gaitIn = smooth(0, 0.35, this.walkAge) * this.moveBlend;
        const s = Math.sin(this.gaitPhase) * gaitIn;
        const a = Math.abs(s);
        if (this.gait === 'hop') {
          lift = (1 - (1 - a) * (1 - a)) * Math.min(this.halfH * 0.22, 9);
          sz += 0.10 * a - 0.16 * Math.pow(1 - a, 6) * gaitIn;
          tiltP += -6 * a;
        } else if (this.gait === 'waddle') {
          tiltR += s * 10;
          tiltY += s * 5;
          lift = this.halfW * Math.sin((10 * a) * D2R);
          sz += 0.04 * Math.sin(2 * this.gaitPhase) * gaitIn;
        } else {
          sz += 0.12 * s;
          sx = 1 - 0.10 * s;
          tiltP += 4 * Math.cos(this.gaitPhase) * gaitIn;
          lift = Math.max(0, s) * Math.min(this.halfH, 3);
        }
        const still = (1 - this.moveBlend) * smooth(0, 0.6, this.walkAge);
        sz += 0.035 * Math.sin(this.age * 1.9 + this.seed) * still;
        tiltY += this.noise(this.age * 0.35, 51) * 28 * still;
        tiltR += clamp(this.turnVel / D2R * 0.15, -C.bankAngle, C.bankAngle) * this.moveBlend;
        break;
      }
      default: break;
    }

    // Slow tumble while it moves (walking, or dancing in the air for a fluttering one). Kept when it stops.
    if (this.tumble && dt > 0) {
      const active = this.state === S.Walking || (this.state === S.Falling && this.motion === 'flutter');
      const vdt = dt / C.timeScale;
      this.tumbleOn = active ? Math.min(1, this.tumbleOn + vdt * 0.5) : Math.max(0, this.tumbleOn - vdt * 0.5);
      this.tumbleClock += vdt * this.tumbleOn;
      this.tumbleYaw = (this.tumbleYaw + this.tumbleDir * 360 / C.spinSecondsPerTurn * vdt * this.tumbleOn) % 360;
    }

    sz = clamp(sz, 0.45, 1.6);
    sx = clamp(sx, 0.6, 1.5);
    const fy = 1 / Math.sqrt(sz * sx), fx = sx * fy;
    const edge = this.halfL * fx * Math.abs(Math.sin(tiltP * D2R)) + this.halfW * fy * Math.abs(Math.sin(tiltR * D2R));
    lift = Math.max(lift, edge);

    // three.js frames: forward = +x, side = +z, up = +y.
    this.root.position.set(this.pos.x / 100, this.pos.z / 100, this.pos.y / 100);
    this.root.rotation.set(0, -this.heading, 0);
    this.visual.position.set(0, lift / 100, 0);
    this.visual.rotation.set(tiltR * D2R, -tiltY * D2R, tiltP * D2R, 'YXZ');
    this.visual.scale.set(fx, sz, fy);

    // Tumble = world-fixed tilt after the yaw (UE TumbleRotation, GL order 'ZXY'), then the flutter tilt.
    const tilt = C.spinTiltDegrees * this.tumbleOn;
    const tp = tilt * clamp(1.6 * noise1(this.tumbleClock * 0.21 + this.seed + 211), -1, 1);
    const tr = tilt * clamp(1.6 * noise1(this.tumbleClock * 0.17 + this.seed + 248.7), -1, 1);
    _e.set(tr * D2R, -this.tumbleYaw * D2R, tp * D2R, 'ZXY');
    _q.setFromEuler(_e);
    _e.set(spinR * D2R, -spinY * D2R, spinP * D2R, 'YXZ');
    _q2.setFromEuler(_e);
    this.spin.quaternion.copy(_q).multiply(_q2);
    // Turned about its centre: keep the lowest corner off the floor.
    this.spin.position.set(0, Math.max(this.halfH, this.rotatedHalfHeight(this.spin.quaternion)) / 100, 0);

    // Soft body (item time): fed with the floor velocity (liquid lag), then shown as a scale + shear about the
    // bottom, outside the hand-made squash.
    if (this.soft) {
      if (dt > 0) {
        this.soft.setVelocity((this.pos.x - this.lastX) / dt, (this.pos.y - this.lastY) / dt);
        this.soft.step(dt);
      }
      this.soft.applyTo(this.softG, this.heading);
    }
    this.lastX = this.pos.x; this.lastY = this.pos.y;
  }

  rotatedHalfHeight(q) {
    return Math.abs(_v.set(this.halfL, 0, 0).applyQuaternion(q).y)
      + Math.abs(_v.set(0, 0, this.halfW).applyQuaternion(q).y)
      + Math.abs(_v.set(0, this.halfH, 0).applyQuaternion(q).y);
  }

  // ---------------------------------------------------------------- going away (a small pop with crumbs)
  remove() {
    if (this.state === S.Removing) return;
    this.state = S.Removing;
    this.removeAge = 0;
    this.burst = false;
    // The soft body is switched off: its deformation goes back to none.
    if (this.soft) { this.soft.enabled = false; this.soft.applyTo(this.softG, this.heading); }
  }

  // TickRemoval (cpp:1799-1831): removed in the air it drops down while it pops.
  stepRemove(dt) {
    const p = this.pos;
    if (p.z > C.groundZ) {
      this.vz = Math.min(this.vz, 0) - C.gravity * dt;
      p.z = Math.max(C.groundZ, p.z + this.vz * dt);
      this.root.position.y = p.z / 100;
    }
    this.removeAge += dt;
    const t = clamp(this.removeAge / C.popDuration, 0, 1);
    this.visual.scale.setScalar(Math.max(0.001, vanishScale(t)));
    if (t >= 0.55 && !this.burst) {
      this.burst = true;
      this.world.spawnCrumbs(p.x, p.y, p.z + this.halfH, this.halfFoot, this.crumbMaterial);
    }
    return t >= 1;
  }

  dispose() {
    this.disposed = true;
    this.world.scene.remove(this.root);
    this.soft = null;
    if (this.ownsMesh) this.mesh.traverse((m) => { if (m.isMesh && m.geometry) m.geometry.dispose(); });
  }
}
