// Grass sway (草のなびき), ported from UE APosterRainManager::AttachGrassSway / TickGrass (PosterRain.cpp:4176-4235)
// and the grass part of the soft-body vertex function MF_SoftBodyDeformation (Tools/SoftBody/setup_soft_body.py:42-49).
//
// ======================================================================================== HOW TO INTEGRATE
//   import { setupGrass } from './grass.js';
//   // in load(), after scene.add(root) (the scene.glb root; its children carry the UE actor labels):
//   const grass = setupGrass(root, {});      // or pass overrides: { strength, period, windYaw, excludes, enabled }
//   // in frame(), with VIDEO time (not the motion time scale; UE's grass soft body has TimeScale 1):
//   grass.update(world.clock);
//
// What it does:
// - Finds every node whose name contains 'Grass', 'RedWeed' or 'StemLeafy' (UE FloorExcludes; 21 nodes in this level),
//   with no floor test, as UE does.
// - Clones each of their materials (per node, so nothing else that shares the material is touched) and patches the
//   vertex shader with onBeforeCompile: the vertex is bent sideways by the node's sway vector, growing with the
//   square of the height between the bottom and top of the node's world bounds (the pivot need not be at the base),
//   and the tip drops a little as it leans, exactly like UE's HLSL. Normals are left as they are (as in UE).
// - The wind is computed on the CPU per clump each frame (21 clumps: trivial) like UE TickGrass: yaw 20°, one sway
//   every 2.6 s, amplitude 0.5 x the grass height, a gust rolling across the floor (700 cm per sway), and a per-clump
//   phase for the flutter and side wobble. Like UE, the shape follows the wind through the soft body's sway spring
//   (WaterBalloon: 11.3 rad/s, decay 3/s), so it lags and overshoots slightly. The shader then only reads one vec3
//   per clump: no trigonometry per vertex. The one shared clock is the time passed to update().
// - frustumCulled is turned off on grass meshes (the tips travel outside their bounds).
// If another module (fog, colour grade) also patches materials with onBeforeCompile, run setupGrass AFTER it:
// the previous onBeforeCompile and cache key are chained. The grass patch replaces <project_vertex>.
// Shadows: the depth pass is not bent (no shadows are used today).
// ===========================================================================================================
import * as THREE from 'three';
import { CONFIG } from './config.js';

export const GRASS_DEFAULTS = {
  enabled: true,                              // UE bGrassSway
  strength: 0.5,                              // 草の揺れ幅 GrassSwayStrength (level 0.5; C++ 0.3): fraction of the grass height
  period: 2.6,                                // 草のひと揺れの秒数 GrassSwayPeriod (clamped >= 0.2)
  windYaw: 20,                                // GrassWindYaw 風の吹いていく向き (UE world yaw, degrees)
  excludes: ['Grass', 'RedWeed', 'StemLeafy'],   // FloorExcludes (substring of the name)
  waveLength: 700,                            // cm of floor per sway: the gust rolls across (UE constant)
  wobbleFreq: 4,                              // WaterBalloon preset WobbleFrequency (Hz): sway spring 0.45 x 2PI x 4
  wobbleDamping: 5,                           // WaterBalloon preset WobbleDamping: sway decay 0.6 x 5 = 3 /s
  seed: 7 * 1 + 3,                            // per-clump phases (UE: JiggleRandom stream)
};

// Accept both the short keys above and the UE-style names (grassSwayStrength, grassSwayPeriod, grassWindYaw,
// grassSway, floorExcludes), from CONFIG.grass and then from the config argument.
function resolveConfig(arg) {
  const out = { ...GRASS_DEFAULTS };
  for (const src of [CONFIG.grass, arg]) {
    if (!src) continue;
    const pick = (keys, cur) => { for (const k of keys) if (src[k] !== undefined) return src[k]; return cur; };
    out.enabled = pick(['enabled', 'grassSway'], out.enabled);
    out.strength = pick(['strength', 'grassSwayStrength'], out.strength);
    out.period = pick(['period', 'grassSwayPeriod'], out.period);
    out.windYaw = pick(['windYaw', 'grassWindYaw'], out.windYaw);
    out.excludes = pick(['excludes', 'floorExcludes'], out.excludes);
    out.waveLength = pick(['waveLength'], out.waveLength);
    out.wobbleFreq = pick(['wobbleFreq'], out.wobbleFreq);
    out.wobbleDamping = pick(['wobbleDamping'], out.wobbleDamping);
    out.seed = pick(['seed'], out.seed);
  }
  return out;
}

// Small seeded random (mulberry32), so the clumps keep the same phases on every visit.
function seeded(seed) {
  let a = seed >>> 0;
  return () => {
    a = (a + 0x6D2B79F5) >>> 0;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

// ------------------------------------------------------------------ the vertex bend (three.js world space, metres)
const VERT_DECL = 'uniform vec3 uGrassSway;\nuniform vec3 uGrassCentre;\nuniform float uGrassHs;\n';
// Replaces <project_vertex>. h = 0 at the bottom of the node's bounds, 1 at the top (UE: r.up / Hs * 0.5 + 0.5).
const VERT_BEND = /* glsl */ `
	vec4 grassWorld = vec4( transformed, 1.0 );
	#ifdef USE_BATCHING
		grassWorld = batchingMatrix * grassWorld;
	#endif
	#ifdef USE_INSTANCING
		grassWorld = instanceMatrix * grassWorld;
	#endif
	grassWorld = modelMatrix * grassWorld;
	float grassH = clamp( ( grassWorld.y - uGrassCentre.y ) / uGrassHs * 0.5 + 0.5, 0.0, 1.0 );
	vec3 grassOff = uGrassSway * ( grassH * grassH );
	grassOff.y -= min( dot( uGrassSway.xz, uGrassSway.xz ) * grassH * grassH * grassH / ( 3.0 * uGrassHs ), 1.2 * uGrassHs * grassH );
	grassWorld.xyz += grassOff;
	vec4 mvPosition = viewMatrix * grassWorld;
	gl_Position = projectionMatrix * mvPosition;
`;

function patchMaterial(src, uniforms) {
  const m = src.clone();
  const prevCompile = src.onBeforeCompile;
  const prevKey = src.customProgramCacheKey();
  m.onBeforeCompile = (shader, renderer) => {
    prevCompile.call(m, shader, renderer);
    if (!shader.vertexShader.includes('#include <project_vertex>')) {
      console.warn('grass.js: no <project_vertex> in', src.type, '- left unbent');
      return;
    }
    shader.uniforms.uGrassSway = uniforms.uGrassSway;
    shader.uniforms.uGrassCentre = uniforms.uGrassCentre;
    shader.uniforms.uGrassHs = uniforms.uGrassHs;
    shader.vertexShader = VERT_DECL + shader.vertexShader.replace('#include <project_vertex>', VERT_BEND);
  };
  m.customProgramCacheKey = () => prevKey + '|posterGrassSway1';
  return m;
}

// Grass nodes: the highest node whose name contains an exclude string (its children are not searched again).
function findGrass(root, excludes) {
  const out = [];
  const visit = (o) => {
    const name = o.name || '';
    if (o !== root && o.visible && excludes.some((e) => name.includes(e))) { out.push(o); return; }
    for (const c of o.children) visit(c);
  };
  visit(root);
  return out;
}

/**
 * Make the grass sway in the wind.
 * @param sceneRoot  the loaded scene.glb root (already in the scene)
 * @param config     optional overrides (see GRASS_DEFAULTS)
 * @returns { update(timeSeconds), clumps, dispose() }  timeSeconds = a video-time clock (e.g. world.clock)
 */
export function setupGrass(sceneRoot, config = {}) {
  const cfg = resolveConfig(config);
  const clumps = [];
  const none = { update() {}, clumps, dispose() {} };
  if (!cfg.enabled || !sceneRoot) return none;

  sceneRoot.updateMatrixWorld(true);
  const rnd = seeded(cfg.seed);
  const box = new THREE.Box3(), size = new THREE.Vector3(), ctr = new THREE.Vector3();

  for (const node of findGrass(sceneRoot, cfg.excludes)) {
    box.setFromObject(node);
    if (box.isEmpty()) continue;
    box.getSize(size);
    box.getCenter(ctr);
    const uniforms = {
      uGrassSway: { value: new THREE.Vector3() },   // m, three.js axes
      uGrassCentre: { value: ctr.clone() },         // world bounds centre, m
      uGrassHs: { value: Math.max(0.005, size.y / 2) },   // HALF height, m (UE SwayHeight)
    };
    const swaps = [];
    const clones = new Map();
    const one = (mat) => {
      if (!clones.has(mat)) clones.set(mat, patchMaterial(mat, uniforms));
      return clones.get(mat);
    };
    node.traverse((o) => {
      if (!o.isMesh || !o.material) return;
      swaps.push([o, o.material]);
      o.material = Array.isArray(o.material) ? o.material.map(one) : one(o.material);
      o.frustumCulled = false;
    });
    clumps.push({
      node, uniforms, swaps, clones: [...clones.values()],
      bx: ctr.x * 100, by: ctr.z * 100,              // UE world X/Y of the bounds centre (cm)
      height: Math.max(1, size.y * 100),             // full height (cm)
      radius: Math.max(size.x, size.y, size.z) * 50, // max half-extent (cm)
      phase: rnd() * Math.PI * 2,
      qx: 0, qy: 0, vx: 0, vy: 0,                    // SwayQ / SwayV (UE cm, world X/Y)
    });
  }

  const yaw = cfg.windYaw * Math.PI / 180;
  const Dx = Math.cos(yaw), Dy = Math.sin(yaw);   // wind direction (UE X/Y)
  const Sx = -Dy, Sy = Dx;                        // its side
  const period = Math.max(0.2, cfg.period);
  const w = 0.45 * 2 * Math.PI * cfg.wobbleFreq, w2 = w * w;   // sway spring (11.31 rad/s)
  const c = 2 * 0.6 * cfg.wobbleDamping;                        // 2 x decay (3 /s)
  const TAU = Math.PI * 2;
  let t0 = null, last = 0;

  function update(timeSeconds) {
    if (!clumps.length) return;
    if (t0 === null) { t0 = timeSeconds; last = timeSeconds; }
    let dt = timeSeconds - last;
    last = timeSeconds;
    dt = dt < 0 ? 0 : dt > 0.1 ? 0.1 : dt;          // UE soft body: realDt clamped to 0.1
    const T = (timeSeconds - t0) / period;          // in sways
    const gust = 0.75 + 0.25 * Math.sin(TAU * 0.37 * T + 1.3);
    const n = dt > 0 ? Math.min(64, Math.ceil(dt * 240)) : 0;
    const h = n ? dt / n : 0;
    for (let i = 0; i < clumps.length; i++) {
      const g = clumps[i];
      if (!g.node.visible) continue;
      // UE TickGrass: the wind this clump wants.
      const wave = TAU * (T - (g.bx * Dx + g.by * Dy) / cfg.waveLength);
      const lean = gust * (0.2 + 0.8 * Math.sin(wave)) + 0.12 * Math.sin(TAU * 2.3 * T + g.phase);
      const amp = cfg.strength * g.height;
      const side = amp * 0.15 * Math.sin(TAU * 1.7 * T + 2 * g.phase);
      const wx = Dx * amp * lean + Sx * side;
      const wy = Dy * amp * lean + Sy * side;
      // UE soft body sway spring toward the wind (equilibrium = WindOffset).
      const maxQ = Math.max(0.6 * g.radius, 1.3 * Math.hypot(wx, wy));
      let qx = g.qx, qy = g.qy, vx = g.vx, vy = g.vy;
      for (let k = 0; k < n; k++) {
        vx += (-w2 * (qx - wx) - c * vx) * h; qx += vx * h;
        vy += (-w2 * (qy - wy) - c * vy) * h; qy += vy * h;
        const m2 = qx * qx + qy * qy;
        if (m2 > maxQ * maxQ) {
          const s = maxQ / Math.sqrt(m2);
          qx *= s; qy *= s; vx *= 0.5; vy *= 0.5;
        }
      }
      g.qx = qx; g.qy = qy; g.vx = vx; g.vy = vy;
      g.uniforms.uGrassSway.value.set(qx / 100, 0, qy / 100);   // UE (X, Y) -> three.js (x, z)
    }
  }

  function dispose() {
    for (const g of clumps) {
      for (const [o, mat] of g.swaps) o.material = mat;
      for (const m of g.clones) m.dispose();
    }
    clumps.length = 0;
  }

  return { update, clumps, dispose };
}
