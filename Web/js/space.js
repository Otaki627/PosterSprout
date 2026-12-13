// Who stands where on the floor, and the rules that keep things apart (UE: GatherRoomOccupants, ScreenRoom,
// PickRoomiest, GatherPendingLandings, TickContacts in PosterRain.cpp), plus the web's own hard "no overlap" push.
//
// Everything on the floor is a "disc" with
//   kind   'item' (a fallen thing, js/item.js), 'orig' (the poster's own floor object, js/originals.js) or 'shift'
//          (a shape-shift spot)
//   fx, fy its floor centre (cm), r its UE footprint radius, sepR the footprint used for contacts and no-overlap,
//   uid    a number for the contact bookkeeping.
import * as THREE from 'three';
import { CONFIG as C } from './config.js';
import { rand, hypot2 } from './util.js';

const _v = new THREE.Vector3();
const _me = { sx: 0, sy: 0, rs: 0, lx: 0, ly: 0, lz: 0, nx: 0, ny: 0 };
const _ot = { sx: 0, sy: 0, rs: 0, lx: 0, ly: 0, lz: 0, nx: 0, ny: 0 };

export class Space {
  constructor(world) {
    this.world = world;
    this.discs = [];          // this frame: landed items, standing originals, shape-shift spots
    this.landings = [];       // pooled {x, y, r, item, victim}: where things in the air will come down
    this.nLandings = 0;
    this.room = [];           // pooled {x, y, r, owner}: occupants for the open-space choice
    this.nRoom = 0;
    this.roomDirty = true;
    this.touching = new Set();
    this.touchingNext = new Set();
    this.cooldown = new Map();          // pair key -> video time until which the pair does not bounce again
    this._now = 0;
    this._expire = (until, key) => { if (until <= this._now) this.cooldown.delete(key); };
    this._sd = 0; this._dx = 0; this._dy = 0;   // scratch for steer()
  }

  // ---------------------------------------------------------------- once per frame
  rebuild() {
    const w = this.world, d = this.discs;
    // Written over in place and cut to size at the end (emptying a list first makes the browser allocate its
    // storage again on the next push: twice a frame here).
    let k = 0;
    for (const it of w.items) if (it.landed && !it.removing && !it.disposed) d[k++] = it;
    for (const o of w.originals) if (o.active) d[k++] = o;
    for (const s of w.shapeShiftSpots) d[k++] = s;
    d.length = k;
    // GatherPendingLandings: the spot of everything still in the air, and the spot of every claimed victim.
    let n = 0;
    for (const it of w.items) {
      if (it.landed || it.removing || it.disposed) continue;
      const s = w.spots.get(it);
      const v = w.claims.get(it) || null;
      if (s) n = this._landing(n, s.x, s.y, it.halfFoot + C.landingReserve, it, v);
      if (v) {
        const vs = w.spots.get(v);
        if (vs && (vs !== s)) n = this._landing(n, vs.x, vs.y, it.halfFoot + C.landingReserve, it, v);
      }
    }
    this.nLandings = n;
    this.roomDirty = true;
  }

  _landing(n, x, y, r, item, victim) {
    let L = this.landings[n];
    if (!L) { L = { x: 0, y: 0, r: 0, item: null, victim: null }; this.landings[n] = L; }
    L.x = x; L.y = y; L.r = r; L.item = item; L.victim = victim;
    return n + 1;
  }

  // Radius two discs must keep between their centres: their whole footprints, for every pair (fallen things,
  // originals, shape-shift spots with the model they show now). Originals spin, so their long half sweeps all round.
  need(a, b) {
    return a.sepR + b.sepR;
  }

  // Nothing (landed thing, original, shape-shift spot, reserved landing, the globe) within r of (x, y)?
  // `ignore` (optional): an occupant that does not count, nor the landings reserved for replacing it.
  isFreeFor(x, y, r, self, ignore = null) {
    for (const o of this.discs) {
      if (o === self || o === ignore) continue;
      const dx = x - o.fx, dy = y - o.fy, need = r + o.sepR;
      if (dx * dx + dy * dy < need * need) return false;
    }
    for (let i = 0; i < this.nLandings; i++) {
      const L = this.landings[i];
      if (L.item === self || (ignore && L.victim === ignore)) continue;
      const dx = x - L.x, dy = y - L.y, need = r + L.r;
      if (dx * dx + dy * dy < need * need) return false;
    }
    for (const o of this.world.obstacles) {
      const dx = x - o.x, dy = y - o.y, need = r + o.r;
      if (dx * dx + dy * dy < need * need) return false;
    }
    return true;
  }

  // ---------------------------------------------------------------- web: walkers steer round their neighbours
  // Same rule UE uses for the globe (tangent heading when within reach and heading towards it), applied to the
  // nearest thing ahead: other fallen things, originals, shape-shift spots and spots something is landing on.
  // Returns the new target heading, or NaN when nothing is in the way.
  steer(it) {
    const fx = Math.cos(it.heading), fy = Math.sin(it.heading);
    this._sd = Infinity;
    for (const o of this.discs) {
      if (o === it) continue;
      this._ahead(it, fx, fy, o.fx, o.fy, o.sepR);
    }
    for (let i = 0; i < this.nLandings; i++) {
      const L = this.landings[i];
      if (L.victim === it || L.item === it) continue;
      this._ahead(it, fx, fy, L.x, L.y, L.r);
    }
    if (this._sd === Infinity) return NaN;
    let tx = -this._dy, ty = this._dx;
    if (tx * fx + ty * fy < 0) { tx = -tx; ty = -ty; }
    return Math.atan2(ty, tx);
  }

  _ahead(it, fx, fy, ox, oy, or) {
    const dx = it.pos.x - ox, dy = it.pos.y - oy;
    if (fx * dx + fy * dy >= 0) return;                     // behind it
    const reach = or + it.sepR + C.steerAhead, d2 = dx * dx + dy * dy;
    if (d2 >= reach * reach) return;                        // too far (cheap test first)
    const gap = Math.sqrt(d2) - (or + it.sepR);
    if (gap < this._sd) { this._sd = gap; this._dx = dx; this._dy = dy; }
  }

  // ---------------------------------------------------------------- 跳ね返る: bounce on first touch (TickContacts)
  tickContacts(now) {
    if (!C.bounceOnContact || C.bounceOnContactSpeed <= 0) { this.touching.clear(); this.cooldown.clear(); return; }
    this._now = now;
    this.cooldown.forEach(this._expire);
    const next = this.touchingNext;
    if (next.size) next.clear();          // (clear() allocates even on an empty set)
    const d = this.discs, n = d.length, speed = C.bounceOnContactSpeed;
    const cool = Math.max(1.5, C.originalReturnSeconds + 1);
    for (let i = 0; i < n; i++) {
      const a = d[i];
      if (a.kind === 'item' && a.pos.z > C.groundZ + 4 * a.halfFoot + 60) continue;   // high in a hop
      for (let j = i + 1; j < n; j++) {
        const b = d[j];
        if (a.kind !== 'item' && b.kind !== 'item') continue;   // originals and shape-shift spots never bump each other
        if (b.kind === 'item' && b.pos.z > C.groundZ + 4 * b.halfFoot + 60) continue;
        const dx = b.fx - a.fx, dy = b.fy - a.fy, d2 = dx * dx + dy * dy;
        const touch = this.need(a, b), release = touch + Math.max(8, 0.25 * touch);
        if (d2 >= release * release) continue;
        const dist = Math.sqrt(d2);
        const key = a.uid < b.uid ? a.uid * 1e6 + b.uid : b.uid * 1e6 + a.uid;
        if (this.touching.has(key)) { next.add(key); continue; }   // still touching: no new "pon"
        if (dist >= touch) continue;
        next.add(key);
        const until = this.cooldown.get(key);
        if (until !== undefined && until > now) continue;
        this.cooldown.set(key, now + cool);
        let nx, ny;
        if (dist > 1) { nx = dx / dist; ny = dy / dist; } else { const ang = rand(0, 2 * Math.PI); nx = Math.cos(ang); ny = Math.sin(ang); }
        this._hit(a, -nx, -ny, speed);
        this._hit(b, nx, ny, speed);
      }
    }
    this.touchingNext = this.touching;
    this.touching = next;
  }

  _hit(o, nx, ny, speed) {
    if (o.kind === 'item') o.knock(nx, ny, speed, 1.1 * speed);
    else if (o.kind === 'orig') o.push(nx, ny, 0.8 * speed);
    // shape-shift spots stand firm
  }

  // ---------------------------------------------------------------- web: hard no-overlap push (after moving)
  // Free fallen things give way to everything; a held victim and an original share; shape-shift spots never move.
  // dt = video seconds of this frame (the push is a speed, so slow phones clear space just as fast).
  separate(dt = 1 / 60) {
    const d = this.discs, n = d.length, maxStep = C.separateSpeed * Math.max(0, dt);
    for (let i = 0; i < n; i++) {
      const a = d[i];
      for (let j = i + 1; j < n; j++) {
        const b = d[j];
        const pa = rank(a), pb = rank(b);
        if (pa === 0 && pb === 0) continue;
        const need = this.need(a, b);
        let dx = b.fx - a.fx, dy = b.fy - a.fy;
        const d2 = dx * dx + dy * dy;
        if (d2 >= need * need) continue;
        let dist = Math.sqrt(d2);
        if (dist < 1e-3) { const ang = rand(0, 2 * Math.PI); dx = Math.cos(ang); dy = Math.sin(ang); dist = 1; }
        const push = Math.min(need - dist, maxStep), nx = dx / dist, ny = dy / dist;
        const wa = pa > pb ? 1 : pa < pb ? 0 : 0.5;
        if (wa > 0) this._move(a, -nx * push * wa, -ny * push * wa);
        if (wa < 1) this._move(b, nx * push * (1 - wa), ny * push * (1 - wa));
      }
    }
    // A spot something is about to land on is kept clear (except for the victim waiting there).
    for (let i = 0; i < this.nLandings; i++) {
      const L = this.landings[i], it = L.item;
      if (it.pos.z > C.groundZ + 2 * it.halfH + 250) continue;   // still high up: walkers only steer round it
      for (const o of d) {
        if (o === L.victim || rank(o) === 0) continue;   // (another faller's victim is moved too: it must not overlap)
        let dx = o.fx - L.x, dy = o.fy - L.y;
        const need = it.sepR + o.sepR, d2 = dx * dx + dy * dy;
        if (d2 >= need * need) continue;
        let dist = Math.sqrt(d2);
        if (dist < 1e-3) { dx = 1; dy = 0; dist = 1; }
        const push = Math.min(need - dist, maxStep);
        this._move(o, dx / dist * push, dy / dist * push);
      }
    }
  }

  _move(o, dx, dy) {
    if (o.kind === 'item') {
      const p = o.pos;
      p.x += dx; p.y += dy;
      this.world.clampToFloor(p, o.halfFoot);
      this.world.pushOut(p, o.halfFoot);
    } else if (o.kind === 'orig') {
      o.nudge(dx, dy);
    }
  }

  // ---------------------------------------------------------------- カメラから見て空いている方 (open space)
  roomCount() {
    if (!this.roomDirty) return this.nRoom;
    const w = this.world;
    let n = 0;
    for (const it of w.items) {
      if (it.removing || it.disposed) continue;
      if (it.landed) n = this._room(n, it.pos.x, it.pos.y, it.halfFoot, it);
      else {
        const s = w.spots.get(it);
        if (s) n = this._room(n, s.x, s.y, it.halfFoot, it);
      }
      if (it.travelling) n = this._room(n, it.travelDest.x, it.travelDest.y, it.halfFoot, it);
    }
    for (const o of w.originals) {
      if (o.gone) continue;
      if (o.popping) { n = this._room(n, o.fx, o.fy, o.r, o); continue; }   // still visible while it pops
      n = this._room(n, o.fx, o.fy, o.r, o);
      if (Math.abs(o.goal.x - o.wander.x) > 1 || Math.abs(o.goal.y - o.wander.y) > 1) {
        n = this._room(n, o.home.x + o.goal.x, o.home.y + o.goal.y, o.r, o);
      }
    }
    for (const s of w.shapeShiftSpots) n = this._room(n, s.fx, s.fy, s.r, s);
    for (const o of w.obstacles) n = this._room(n, o.x, o.y, o.r, null);
    this.nRoom = n;
    this.roomDirty = false;
    return n;
  }

  _room(n, x, y, r, owner) {
    let o = this.room[n];
    if (!o) { o = { x: 0, y: 0, r: 0, owner: null }; this.room[n] = o; }
    o.x = x; o.y = y; o.r = r; o.owner = owner;
    return n + 1;
  }

  // Camera-local projection of a floor point raised by R (UE ScreenRoom's Project), with the live camera
  // (js/layout.js moves, turns and zooms it per screen; read every call, never cached).
  // Read from the projection matrix itself, so it stays right for any frustum, also an off-centre one
  // (setViewOffset): NDC x = P0 * (x / -z) - P8, NDC y = P5 * (y / -z) - P9. sx / sy / rs are in units of half the
  // screen WIDTH on both axes (UE ScreenRoom divides both by tan(half horizontal FOV)), so distances are round.
  _project(x, y, R, out) {
    const cam = this.world.camera, P = cam.projectionMatrix.elements;
    _v.set(x / 100, (C.groundZ + R) / 100, y / 100).applyMatrix4(cam.matrixWorldInverse);
    const lx = -_v.z * 100, ly = _v.x * 100, lz = _v.y * 100;
    if (lx < 10) return false;
    const k = P[0];                                   // 1 / tan(half horizontal FOV)
    out.lx = lx; out.ly = ly; out.lz = lz;
    out.sx = (ly / lx) * k - P[8];                    // = NDC x
    out.sy = (lz / lx - P[9] / P[5]) * k;             // NDC y, rescaled to width units
    out.rs = R / lx * k;
    out.nx = out.sx;
    out.ny = (lz / lx) * P[5] - P[9];                 // NDC y
    return true;
  }

  // How much free picture is around a floor point (UE ScreenRoom). Above 1 counts as plenty.
  screenRoom(x, y, selfR, self) {
    if (!this._project(x, y, Math.max(5, selfR), _me)) return -10;
    const outX = Math.abs(_me.nx) - 0.9, outY = Math.abs(_me.ny) - 0.9;
    if (outX > 0 || outY > 0) return -1 - Math.max(outX, outY);
    let room = 1;
    const n = this.roomCount();
    for (let i = 0; i < n; i++) {
      const o = this.room[i];
      if (o.owner === self && self) continue;
      if (!this._project(o.x, o.y, o.r, _ot)) continue;
      room = Math.min(room, hypot2(_ot.sx - _me.sx, _ot.sy - _me.sy) - _ot.rs - _me.rs);
    }
    return room;
  }

  // Index of the candidate with the most free picture around it (UE PickRoomiest); 0 = the plain random one.
  pickRoomiest(points, selfR, self, n = points.length) {
    if (n <= 1 || !C.seekOpenSpace || C.seekOpenSpaceStrength <= 0 || Math.random() >= C.seekOpenSpaceStrength) return 0;
    let best = 0, bestRoom = -Infinity;
    for (let k = 0; k < n; k++) {
      const r = this.screenRoom(points[k].x, points[k].y, selfR, self);
      if (r > bestRoom) { bestRoom = r; best = k; }
    }
    this.roomDirty = true;   // the next chooser this frame sees the new goal
    return best;
  }
}

// Who gives way in the no-overlap push: 2 = a free fallen thing, 1 = a held victim or an original, 0 = fixed.
function rank(o) {
  if (o.kind === 'item') return o.hold ? 1 : 2;
  if (o.kind === 'orig') return 1;
  return 0;
}
