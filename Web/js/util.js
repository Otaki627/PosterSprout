// Small helpers shared by the web version.
export const rand = (a, b) => a + Math.random() * (b - a);
export const randInt = (n) => Math.floor(Math.random() * n);           // 0 .. n-1
export const clamp = (v, a, b) => (v < a ? a : v > b ? b : v);
export const smooth = (a, b, x) => { const t = clamp((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); };
export const unwind = (a) => { while (a > Math.PI) a -= 2 * Math.PI; while (a < -Math.PI) a += 2 * Math.PI; return a; };
export const deltaAngle = (from, to) => unwind(to - from);
// Math.hypot(x, y) without the garbage: the browser's own makes a small throw-away array on every call (Chrome: 36
// bytes), and the motion calls it a few hundred times a frame. Same arithmetic as Chrome's (both scaled by the
// larger, squared, summed, root, scaled back), so there the result is the same to the last bit.
export function hypot2(x, y) {
  if (x < 0) x = -x;
  if (y < 0) y = -y;
  const m = x > y ? x : y;
  if (m > 0 && m < Infinity) { x /= m; y /= m; return Math.sqrt(x * x + y * y) * m; }
  // Both zero, or an infinity or a NaN among them: as Math.hypot answers.
  return x === Infinity || y === Infinity ? Infinity : x !== x || y !== y ? NaN : 0;
}
let uidCounter = 1;
export const newUid = () => uidCounter++;                             // ids for contact pairs
export const shuffle = (a) => { for (let i = a.length - 1; i > 0; i--) { const j = randInt(i + 1); [a[i], a[j]] = [a[j], a[i]]; } return a; };

// UE FMath::FInterpTo: moves part of the way, linear in dt (clamped), snaps when very close.
export function fInterp(cur, target, dt, speed) {
  if (speed <= 0) return target;
  const d = target - cur;
  if (d * d < 1e-8) return target;
  return cur + d * clamp(dt * speed, 0, 1);
}
// UE FMath::FInterpConstantTo: moves at most speed*dt, never past the target.
export function fInterpConst(cur, target, dt, speed) {
  const d = target - cur, step = speed * dt;
  return Math.abs(d) <= step ? target : cur + Math.sign(d) * step;
}
// UE FMath::Vector2DInterpTo, in place on {x, y}.
export function v2Interp(v, tx, ty, dt, speed) {
  if (speed <= 0) { v.x = tx; v.y = ty; return v; }
  const dx = tx - v.x, dy = ty - v.y;
  if (dx * dx + dy * dy < 1e-4) { v.x = tx; v.y = ty; return v; }
  const k = clamp(dt * speed, 0, 1);
  v.x += dx * k; v.y += dy * k;
  return v;
}

// Squared distance from point C to the segment A-B (2D), as UE SegDistSq2D.
export function segDistSq(ax, ay, bx, by, cx, cy) {
  const abx = bx - ax, aby = by - ay, L = abx * abx + aby * aby;
  const t = L > 1e-4 ? clamp(((cx - ax) * abx + (cy - ay) * aby) / L, 0, 1) : 0;
  const px = ax + abx * t - cx, py = ay + aby * t - cy;
  return px * px + py * py;
}
// UE PathHits: walking A->B comes within Need of C (walking out of a circle you already stand in is allowed).
export function pathHits(ax, ay, bx, by, cx, cy, need) {
  const n2 = need * need;
  if (segDistSq(ax, ay, bx, by, cx, cy) >= n2) return false;
  const startInside = (ax - cx) * (ax - cx) + (ay - cy) * (ay - cy) < n2;
  return !(startInside && (bx - ax) * (cx - ax) + (by - ay) * (cy - ay) <= 0);
}

// 1D gradient (Perlin) noise, roughly -1..1, smooth; like FMath::PerlinNoise1D.
const PERM = new Uint8Array(512);
{
  const p = Array.from({ length: 256 }, (_, i) => i);
  let s = 1234567;
  for (let i = 255; i > 0; i--) {
    s = (s * 16807) % 2147483647;
    const j = s % (i + 1);
    [p[i], p[j]] = [p[j], p[i]];
  }
  for (let i = 0; i < 512; i++) PERM[i] = p[i & 255];
}
const grad = (h, x) => ((h & 1) ? -x : x) * (1 + (h & 7) / 7);
export function noise1(x) {
  const i = Math.floor(x);
  const f = x - i;
  const u = f * f * f * (f * (f * 6 - 15) + 10);
  const a = grad(PERM[i & 255], f);
  const b = grad(PERM[(i + 1) & 255], f - 1);
  return (a + (b - a) * u) * 0.9;
}
