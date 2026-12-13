// Poster Rain (web): the picture's "look" after the 3D render, as the Unreal camera does it.
//   fog (もや) -> back blur (奥をぼかす, computers only) -> colour grade (色味をととのえる: 鮮やかさ, 色の濃さ, 黒の浮かせ)
//   -> tone mapping + sRGB -> hue unify (色数をまとめる). The white backdrop (Plane2) stays pure #ffffff.
// Spec: scratchpad/spec/spec_look_post.md. Values: Web/tools/settings_dump.json (manager / fog / camera_pp).
//
// ============================================================================ HOW TO USE IT FROM main.js
//   import { createPost, markPureWhite } from './post.js';
//
//   1. Renderer settings (top of main.js):
//        new THREE.WebGLRenderer({ canvas, antialias: false, ... })   // AA now comes from the post's own
//                                                                    //   4x MSAA target (computers); the canvas MSAA would be wasted
//        renderer.toneMapping = THREE.NoToneMapping;                 // the post tone-maps (ACES Filmic, as before)
//        renderer.outputColorSpace = THREE.SRGBColorSpace;           // keep (the post writes sRGB itself)
//        // delete renderer.toneMappingExposure (use post.config.exposure instead)
//      Do NOT set scene.fog: the fog is done here, from the depth buffer. scene.background may stay as it is
//      (pixels where nothing is drawn are treated like the backdrop: pure white; see `skyWhite`).
//
//   2. Create it once, after the camera exists:
//        const post = createPost(renderer, scene, camera, { blur: !isPhone });
//
//   3. Plane2 (the white unlit backdrop), in load() after `scene.add(root)`:
//        const backdrop = root.getObjectByName('Plane2');
//        if (backdrop) markPureWhite(backdrop);
//      This marks its pixels (alpha 0 in the HDR target); the post paints them exactly #ffffff after
//      everything else. The old `toneMapped = false` / `color.set(0xffffff)` loop can stay (it is harmless).
//      Then tell the post the poster's frame shape (used for the blur size):
//        post.config.ueAspect = ueAspect;
//
//   4. resize(): after renderer.setSize(...) add
//        post.setSize(w, h, renderer.getPixelRatio());
//      (render() also checks the drawing-buffer size every frame, so a missed call only costs a frame.)
//
//   5. frame(): replace `renderer.render(scene, camera)` with
//        post.render(dt);
//      Debug stats: renderer.info resets on every render() call, so with the post it would only show the last
//      full-screen pass. For real numbers set `renderer.info.autoReset = false` once and call
//      `renderer.info.reset()` at the start of frame().
//
//   Live tweaks: change post.config.* at any time (e.g. post.config.blackLift = 0.1); it is read every frame.
//
//   Shadows: three draws the sun's shadow map inside renderer.render(scene, camera) (pass 1 below) and restores
//   the scene target itself, so the shadows are part of the scene colour that the fog and grade see. The
//   full-screen passes render a lone quad with no lights, so no shadow work happens there.
//   Composition (js/layout.js): main.js sets config.cameraPullBack every frame (fog start and focus follow the
//   camera) and config.ueFovY once (the blur size follows the camera's zoom).
//
// Cost: one scene render into a HalfFloat target (+ DepthTexture), then
//   - phones (blur off): ONE full-screen pass (fog + grade + tone map + unify + white backdrop).
//   - computers: TWO passes (1: fog + back blur, 16 taps; 2: grade + tone map + unify + white backdrop),
//     plus three small mask passes (1/16, 1/256, 1/256 size) that let pass 1 skip the plain white areas
//     (config.blurMask).
// ============================================================================
import * as THREE from 'three';

// Defaults = the level's real values (settings_dump.json). C++ names of APosterRainManager in comments.
export const POST_DEFAULTS = {
  // ---- 10. 色味 (colour grade) ----
  colorGrade: true,             // bColorGrade 色味をととのえる
  gradeSaturation: 1.0,         // GradeSaturation 鮮やかさ (header default 0.88; the map has 1.0)
  gradeDensity: 0.94,           // GradeDensity 色の濃さ (UE ColorGamma = 1/density -> pow(c, density))
  colorUnifyStrength: 0.8,      // ColorUnifyStrength 色数をまとめる強さ
  colorUnifyCount: 6,           // ColorUnifyCount まとめる色の数
  blackLift: 0.15,              // BlackLift 黒の浮かせ (0..0.15)
  blackTint: [0.25, 0.45, 1.0], // BlackTint 黒の色 (linear; used as an ACES AP1 offset, like UE)
  gamutExpand: true,            // UE's LUT "ExpandGamut 1" (default, runs before the grade)

  // ---- 11. もや (fog) ----
  fogStrength: 0.4,             // FogStrength もやの強さ. UE is 1, but the web lights are not UE's physical units, so 1 here
                                //   washes the picture out. 0.4 was matched by eye to the UE preview (PosterRain_Preview.0300).
  fogStartDistance: 800,        // FogStartDistance もやが始まる距離 (cm)
  fogBaseDensity: 0.9,          // FogBaseDensity (UE fog density; /1000 per cm inside UE)
  fogBaseMaxOpacity: 0.75,      // FogBaseMaxOpacity
  fogInscattering: 1.8,         // fog actor: fog_inscattering_luminance (linear, before exposure)

  // ---- 9. ピント (back blur) ----
  backBlur: true,               // bBackBlur 奥をぼかす (only if createPost got blur: true)
  blurMask: true,               // web speed-up, no visible change: the blur skips 16x16 tiles with only white
                                //   backdrop / sky within its reach (false = blur every pixel, for comparing)
  blurFocusDistance: 1000,      // BlurFocusDistance ピントの距離 (cm)
  blurStrength: 1,              // BlurStrength 奥のぼけの強さ (f/0.7 at 1)
  cameraNormalAperture: 2.8,    // CameraNormalAperture. Documentation only: UE compensates exposure for the
                                //   aperture change, so brightness never depends on the blur (nor here).
  ueAspect: 0.7072,             // the poster camera's width/height (main.js ueAspect); sizes the blur
  ueFovY: 0.9307,               // the poster camera's vertical FOV (radians, main.js ueYFov); sizes the blur
  cameraPullBack: 0,            // web: cm the camera stands behind the poster's (js/layout.js composer.pullBack,
                                //   set every frame by main.js). The fog start and the focus move back with it,
                                //   so a phone's farther camera does not make the scene foggier or blurrier.

  // ---- tone mapping ----
  toneCurve: 'aces',            // 'aces' = three.js ACES Filmic, exactly what the renderer did before.
                                // 'ue'   = Unreal's Filmic curve (exact port); then use exposure 0.7383
                                //          and lights in UE units (spec §6/§7).
  exposure: 1.0,                // was renderer.toneMappingExposure (UE manual exposure is 0.7383)
  skyWhite: true,               // pixels with nothing drawn are painted white like the backdrop (UE would
                                //   show ~230/255 fog there; white avoids a seam against the pure-white Plane2)
};

// Marks the white backdrop (Plane2, or any object passed in) so that the post leaves it pure #ffffff.
// How: its material writes alpha 0 into the HDR target. Normal opaque materials always write alpha 1
// (three forces it for opaque + NormalBlending); NoBlending keeps our alpha as written. Transparent things
// fading in front of the backdrop blend that alpha back up, so they still show. Materials are cloned so
// nothing else sharing them is affected.
export function markPureWhite(object) {
  object.traverse((o) => {
    if (!o.isMesh || !o.material) return;
    const fix = (m) => {
      const c = m.clone();
      c.transparent = false;
      c.blending = THREE.NoBlending;
      c.opacity = 0;            // = the "pure white" flag (alpha 0)
      c.alphaTest = 0;
      c.needsUpdate = true;
      return c;
    };
    o.material = Array.isArray(o.material) ? o.material.map(fix) : fix(o.material);
  });
  return object;
}

// ---------------------------------------------------------------------------- shaders
const VERT = /* glsl */`
varying vec2 vUv;
void main() {
  vUv = uv;
  gl_Position = vec4(position.xy, 0.0, 1.0);
}`;

// Shared by both passes: reading the scene, and UE's exponential height fog from the depth buffer.
const COMMON = /* glsl */`
uniform sampler2D tColor;
uniform sampler2D tDepth;
uniform vec2 uProj;        // camera projectionMatrix elements [10], [14] (to linearise depth)
uniform vec2 uTanHalf;     // tan(half fov) horizontally, vertically
uniform vec2 uProjOff;     // projectionMatrix elements [8], [9]: the frustum shift (camera.setViewOffset)
uniform float uFogK;      // fog extinction per metre  (= D * ln2^2, D = density/1000 per cm, x100)
uniform float uFogStart;   // metres
uniform float uFogMinT;    // 1 - max opacity
uniform vec3 uFogColor;    // inscattering, linear HDR
uniform float uSkyWhite;
varying vec2 vUv;

// The scene colour at uv with UE's fog mixed in (linear HDR). a = 1 normally, 0 = pure-white flag.
// viewZ returns the view-space depth in metres (huge where nothing was drawn).
vec4 prFogged(vec2 uv, out float viewZ) {
  vec4 src = texture2D(tColor, uv);
  float depth = texture2D(tDepth, uv).x;
  if (depth >= 1.0) {
    viewZ = 1.0e6;
    // Nothing drawn: UE fogs it fully (scene colour 0, so fog colour x max opacity).
    return uSkyWhite > 0.5 ? vec4(1.0, 1.0, 1.0, 0.0) : vec4(uFogColor * (1.0 - uFogMinT), 1.0);
  }
  viewZ = uProj.y / (depth * 2.0 - 1.0 + uProj.x);
  // UE uses the radial camera-to-point distance, not the view depth.
  vec2 ndc = uv * 2.0 - 1.0 + uProjOff;      // view direction x/-z = (ndc + P8) / P0 (shifted frustum)
  float radial = viewZ * length(vec3(ndc * uTanHalf, 1.0));
  // HeightFogCommon.ush with height falloff ~0 (0.001/1000 per cm: <0.1 % here):
  // T = max(exp(-k * max(0, dist - start)), 1 - MaxOpacity); out = scene * T + inscatter * (1 - T)
  float T = max(exp(-uFogK * max(0.0, radial - uFogStart)), uFogMinT);
  return vec4(src.rgb * T + uFogColor * (1.0 - T), src.a);
}
`;

// Pass 1 (computers): fog + back blur. Only things behind the focus are blurred (UE f/0.7 thin-lens CoC).
const BLUR_FRAG = COMMON + /* glsl */`
uniform vec2 uTexel;       // 1 / target size
uniform float uCocScale;   // CoC radius in pixels at infinity
uniform float uCocMax;     // UE r.DOF.Kernel.MaxBackgroundRadius = 0.025 x frame width
uniform float uFocus;      // focus distance, metres
uniform sampler2D tMask;   // 1 per 16x16 tile: something not white within the blur's reach (TILE + DILATE passes)
uniform float uMaskOn;
uniform vec4 uGlassRect[4];   // the glass cards (see LOOK_FRAG), drawing-buffer px, y up
uniform int uGlassN;
uniform float uGlassMargin;   // px around a card that its rim / centre blur may read from
#define TAPS 16

float prCoc(float viewZ) {
  // UE DiaphragmDOF: radius = R_inf * (1 - focus / z); in front of the focus it is 0 here (back blur only)
  return clamp(uCocScale * (1.0 - uFocus / viewZ), 0.0, uCocMax);
}

bool prNearGlass(vec2 p) {
  for (int i = 0; i < 4; i++) {
    if (i >= uGlassN) break;
    vec4 R = uGlassRect[i];
    if (p.x >= R.x - uGlassMargin && p.y >= R.y - uGlassMargin && p.x <= R.z + uGlassMargin && p.y <= R.w + uGlassMargin) return true;
  }
  return false;
}

void main() {
  float zc;
  vec4 center = prFogged(vUv, zc);
  // White backdrop / sky with only white within the blur's reach: every tap has alpha 0, so the blurred alpha is
  // exactly 0 and the last pass paints exactly white whatever the colour. Skip the taps. Not near a glass card
  // (the rim re-uses the colour of alpha-0 pixels next to coloured ones).
  if (uMaskOn > 0.5 && center.a <= 0.0 && texelFetch(tMask, ivec2(gl_FragCoord.xy) / 16, 0).r < 0.5
      && !prNearGlass(gl_FragCoord.xy)) { gl_FragColor = center; return; }
  float rc = prCoc(zc);
  if (rc < 0.3) { gl_FragColor = center; return; }   // in focus: nothing to do

  // Per-pixel rotation of the tap pattern (interleaved gradient noise) hides ring patterns at big radii.
  float rot = 6.2831853 * fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
  vec4 sum = center;
  float wsum = 1.0;
  for (int i = 0; i < TAPS; i++) {
    float fi = float(i);
    float rr = sqrt((fi + 0.5) / float(TAPS)) * rc;   // Vogel (golden-angle) disc
    float a = fi * 2.39996323 + rot;
    vec2 off = vec2(cos(a), sin(a)) * rr;
    float zt;
    vec4 t = prFogged(vUv + off * uTexel, zt);
    // "Does this tap's own blur reach me?" A sharp object in front (CoC 0) does not, so it never smears
    // over the blurred background.
    float w = smoothstep(0.0, 1.0, prCoc(zt) - rr + 0.5);
    sum += t * w;
    wsum += w;
  }
  gl_FragColor = sum / wsum;
}
`;

// Blur mask, pass 1 (one pixel per 4x4 block): what is in the block? r = a drawn texel with alpha > 0, g = a sky
// texel (cleared with alpha 1) with alpha > 0, b = a drawn texel, a = a sky texel. Every scene texel is read once.
const BLOCK_FRAG = /* glsl */`
uniform sampler2D tColor;
uniform sampler2D tDepth;
uniform ivec2 uSize;       // scene target size
void main() {
  ivec2 base = ivec2(gl_FragCoord.xy) * 4;
  ivec2 hi = uSize - 1;
  bool drawn = false, drawnA = false, sky = false, skyA = false;
  for (int y = 0; y < 4; y++) {
    for (int x = 0; x < 4; x++) {
      ivec2 q = clamp(base + ivec2(x, y), ivec2(0), hi);
      float d = texelFetch(tDepth, q, 0).x;
      bool a = !(texelFetch(tColor, q, 0).a <= 0.0);
      if (d >= 1.0) { sky = true; skyA = skyA || a; }
      else { drawn = true; drawnA = drawnA || a; }
    }
  }
  gl_FragColor = vec4(drawnA ? 1.0 : 0.0, skyA ? 1.0 : 0.0, drawn ? 1.0 : 0.0, sky ? 1.0 : 0.0);
}
`;

// Blur mask, pass 2 (one pixel per 16x16 tile): its 4x4 blocks plus one ring of blocks around (the blur's colour
// reads are bilinear, so a 1 px border is needed; 4 px is simply more careful). Is anything there not white for the
// blur? Hot if a drawn texel has alpha > 0, if the sky is not white, or if sky with alpha and drawn texels meet (a
// bilinear read there mixes the sky's alpha in).
const TILE_FRAG = /* glsl */`
uniform sampler2D tBlocks;
uniform float uSkyWhite;
uniform ivec2 uSize;       // block target size
void main() {
  ivec2 base = ivec2(gl_FragCoord.xy) * 4 - 1;
  ivec2 hi = uSize - 1;
  vec4 f = vec4(0.0);
  for (int y = 0; y < 6; y++) {
    for (int x = 0; x < 6; x++) f = max(f, texelFetch(tBlocks, clamp(base + ivec2(x, y), ivec2(0), hi), 0));
  }
  bool hot = f.r > 0.5 || (f.g > 0.5 && f.b > 0.5) || (f.a > 0.5 && uSkyWhite < 0.5);
  gl_FragColor = vec4(hot ? 1.0 : 0.0, 0.0, 0.0, 1.0);
}
`;

// Blur mask, pass 3: grow the hot tiles by the blur's reach (uR tiles, at most 8).
const DILATE_FRAG = /* glsl */`
uniform sampler2D tMask;
uniform int uR;
uniform ivec2 uTiles;
void main() {
  ivec2 c = ivec2(gl_FragCoord.xy);
  float hot = 0.0;
  for (int y = -8; y <= 8; y++) {
    if (y < -uR || y > uR) continue;
    for (int x = -8; x <= 8; x++) {
      if (x < -uR || x > uR) continue;
      ivec2 q = c + ivec2(x, y);
      if (q.x < 0 || q.y < 0 || q.x >= uTiles.x || q.y >= uTiles.y) continue;
      hot = max(hot, texelFetch(tMask, q, 0).r);
    }
  }
  gl_FragColor = vec4(hot, 0.0, 0.0, 1.0);
}
`;

// Last pass: [fog] + exposure + UE colour grade + tone map + sRGB + hue unify + white backdrop.
const LOOK_FRAG = COMMON + /* glsl */`
uniform float uExposure;
uniform float uSat;          // ColorSaturation
uniform float uDensity;      // 1 / ColorGamma
uniform vec3 uOffset;        // ColorOffsetShadows (AP1)
uniform float uShadowsMax;   // ColorCorrectionShadowsMax
uniform float uExpand;       // gamut expand amount (0 or 1)
uniform float uUnifyStrength;
uniform float uUnifyCount;

// UE ACES/ACESCommon.ush matrices (GLSL mat3 is column-major, so these read transposed).
const mat3 PR_SRGB_TO_AP1 = mat3(0.6130974, 0.0701937, 0.0206156,
                                 0.3395231, 0.9163539, 0.1095698,
                                 0.0473795, 0.0134524, 0.8698146);
const mat3 PR_AP1_TO_SRGB = mat3( 1.7050510, -0.1302564, -0.0240034,
                                 -0.6217921,  1.1408047, -0.1289690,
                                 -0.0832589, -0.0105483,  1.1529723);
const vec3 PR_AP1_Y = vec3(0.2722287168, 0.6740817658, 0.0536895174);
// UE PostProcessCombineLUTs.usf ExpandMat = XYZ_2_AP1 * Wide_2_XYZ * AP1_2_sRGB
const mat3 PR_EXPAND = mat3( 1.3704124, -0.0834335, -0.0257933,
                            -0.3292922,  1.0970927, -0.0986258,
                            -0.0636831, -0.0108614,  1.2036950);

#if TONE_UE
// UE FilmToneMap (TonemapCommon.ush) at its defaults: Slope 0.88, Toe 0.55, Shoulder 0.26, BlackClip 0,
// WhiteClip 0.04. AP1 in, AP1 out.
vec3 prUeFilmic(vec3 c) {
  const float SLOPE = 0.88;
  const float TOE_SCALE = 0.45;
  const float SHOULDER_SCALE = 0.78;
  const float WHITE_CLIP = 0.04;
  const float TOE_MATCH = -0.3902772;
  const float STRAIGHT_MATCH = 0.9016409;
  const float SHOULDER_MATCH = -0.6061863;
  c = max(c, 0.0);
  c = mix(vec3(dot(c, PR_AP1_Y)), c, 0.96);                 // pre-desaturate
  vec3 L = log2(max(c, 1e-10)) * 0.30102999566;             // log10
  vec3 straight = SLOPE * (L + STRAIGHT_MATCH);
  vec3 toe = (2.0 * TOE_SCALE) / (1.0 + exp((-2.0 * SLOPE / TOE_SCALE) * (L - TOE_MATCH)));
  vec3 sh = (1.0 + WHITE_CLIP) - (2.0 * SHOULDER_SCALE) / (1.0 + exp((2.0 * SLOPE / SHOULDER_SCALE) * (L - SHOULDER_MATCH)));
  toe = mix(straight, toe, vec3(lessThan(L, vec3(TOE_MATCH))));
  sh = mix(straight, sh, vec3(greaterThan(L, vec3(SHOULDER_MATCH))));
  vec3 t = clamp((L - TOE_MATCH) / (SHOULDER_MATCH - TOE_MATCH), 0.0, 1.0);
  t = 1.0 - t;                                              // ShoulderMatch < ToeMatch at these defaults
  t = (3.0 - 2.0 * t) * t * t;
  vec3 o = mix(toe, sh, t);
  o = mix(vec3(dot(o, PR_AP1_Y)), o, 0.93);                 // post-desaturate
  return max(o, 0.0);
}
#else
// three.js r170 ACESFilmicToneMapping (copied, exposure 1 -> the /0.6 is three's own), linear sRGB in.
vec3 prRRTAndODTFit(vec3 v) {
  vec3 a = v * (v + 0.0245786) - 0.000090537;
  vec3 b = v * (0.983729 * v + 0.4329510) + 0.238081;
  return a / b;
}
vec3 prAcesFilmic(vec3 color) {
  const mat3 ACESInputMat = mat3(
    vec3(0.59719, 0.07600, 0.02840),
    vec3(0.35458, 0.90834, 0.13383),
    vec3(0.04823, 0.01566, 0.83777));
  const mat3 ACESOutputMat = mat3(
    vec3( 1.60475, -0.10208, -0.00327),
    vec3(-0.53108,  1.10813, -0.07276),
    vec3(-0.07367, -0.00605,  1.07602));
  color *= 1.0 / 0.6;
  color = ACESInputMat * color;
  color = prRRTAndODTFit(color);
  color = ACESOutputMat * color;
  return clamp(color, 0.0, 1.0);
}
#endif

vec3 prSRGBEncode(vec3 c) {
  return mix(pow(c, vec3(0.41666)) * 1.055 - vec3(0.055), c * 12.92, vec3(lessThanEqual(c, vec3(0.0031308))));
}

// M_PosterColorUnify Custom node (exact port). Display-encoded 0..1 in. Keeps HSV value and saturation and
// pulls the hue toward Count evenly spaced hues (fixed points h = m/n, slope 1-k there).
vec3 prUnify(vec3 c) {
  float mx = max(c.r, max(c.g, c.b));
  float mn = min(c.r, min(c.g, c.b));
  float d = mx - mn;
  if (d < 1e-4 || uUnifyStrength <= 0.0) return c;
  float s = d / max(mx, 1e-4);
  float h;
  if (mx == c.r) h = (c.g - c.b) / d;
  else if (mx == c.g) h = 2.0 + (c.b - c.r) / d;
  else h = 4.0 + (c.r - c.g) / d;
  h = fract(h / 6.0);
  float n = max(2.0, uUnifyCount);
  float k = clamp(uUnifyStrength, 0.0, 1.0) * clamp(s * 2.0, 0.0, 1.0);
  float h2 = fract(h - k * sin(6.2831853 * h * n) / (6.2831853 * n));
  vec3 rgb = clamp(abs(fract(h2 + vec3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0) - 1.0, 0.0, 1.0);
  return mx * mix(vec3(1.0), rgb, s);
}

#if GLASS
// Glass cards (default on computers): each card is a thick, clear glass plate, flat in the middle and rounded like a lens along its rim.
// Inside the rim band (uGlassA.x px from the edge) the 3D behind is re-sampled along the edge's normal: a wider
// strip of background is squeezed into the band (compression), optionally mirrored (flip), and the red / green /
// blue channels are read a few px apart (dispersion), so colour appears only where the background has edges or
// contrast. Along the edge (tangent) nothing moves. The middle of the plate is untouched (or lightly blurred).
// Cards are rounded boxes in drawing-buffer pixels (y up); everything stops exactly at the card's edge.
uniform vec4 uGlassRect[4];   // x0, y0, x1, y1
uniform int uGlassN;
uniform vec2 uGlassPx;        // drawing-buffer size
uniform vec4 uGlassA;         // band width px, card corner radius px, strength 0..1, falloff exponent
uniform vec4 uGlassB;         // compression (source strip / band), flip 0..1, RGB split px, centre blur px
uniform vec4 uGlassC;         // x: where in the rim the centre blur starts (0 = edge .. 1 = rim's inner side); yzw unused

// In a card? Returns 1 and the three sample positions (and how deep in the band: 0 = edge, 1 = band's inner side).
float prGlass(vec2 uv, out vec2 uvR, out vec2 uvG, out vec2 uvB, out float depth) {
  vec2 p = uv * uGlassPx;
  uvR = uv; uvG = uv; uvB = uv; depth = 1.0;
  float B = max(uGlassA.x, 1.0);
  for (int i = 0; i < 4; i++) {
    if (i >= uGlassN) break;
    vec4 R = uGlassRect[i];
    if (p.x < R.x || p.y < R.y || p.x > R.z || p.y > R.w) continue;   // outside the card's box: cheap test first
    vec2 c = 0.5 * (R.xy + R.zw), h = 0.5 * (R.zw - R.xy);
    vec2 q = p - c;
    // the card's real outline: stop exactly at its edge
    float r0 = min(uGlassA.y, min(h.x, h.y));
    vec2 d0 = abs(q) - h + r0;
    if (length(max(d0, 0.0)) + min(max(d0.x, d0.y), 0.0) - r0 >= 0.0) continue;
    // distance and normal from a rounder copy (corner radius >= the band), so the normal turns smoothly
    // round the corners instead of creasing along the diagonal
    float r = min(max(uGlassA.y, B), min(h.x, h.y));
    vec2 dd = abs(q) - h + r;
    float sd = length(max(dd, 0.0)) + min(max(dd.x, dd.y), 0.0) - r;
    float d = max(-sd, 0.0);                                         // px in from the edge
    if (d >= B) return 1.0;                                          // the flat middle
    vec2 m = max(dd, 0.0);
    vec2 n = (m.x > 0.0 || m.y > 0.0) ? normalize(m + 1e-6) : (dd.x > dd.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0));
    n *= sign(q + 1e-4);                                             // outward normal
    float u = d / B;                                                 // 0 at the edge .. 1 at the band's inner side
    // Where each band pixel reads the background from (distance in from the edge). w falls from 1 at the edge to 0
    // at the band's inner side, so the bend is largest at the edge and fades smoothly; both mappings are monotonic
    // (no strip is shown twice) and meet the untouched middle at D = B.
    float w = pow(1.0 - u, max(uGlassA.w, 1.0));
    float S = uGlassB.x * B;                                         // the strip squeezed into the band
    float plain = B - S * w;                                         // same order, reaching beyond the edge
    float flipped = B + S * w;                                       // mirrored, from further inside
    float D = mix(d, mix(plain, flipped, uGlassB.y), uGlassA.z);
    // RGB split: a fixed gap in SCREEN px (uGlassB.z) whatever the squeeze, so the source gap is scaled by the local
    // squeeze (dD/dd). Fades out towards the band's inner side; never in the middle.
    float dw = max(uGlassA.w, 1.0) * pow(1.0 - u, max(uGlassA.w, 1.0) - 1.0) / B;   // -dw/dd
    float slope = mix(1.0, mix(S * dw, -S * dw, uGlassB.y), uGlassA.z);
    float k = 0.5 * uGlassB.z * max(abs(slope), 1.0) * min(1.0, w * 4.0);
    uvG = (p - n * (D - d)) / uGlassPx;
    uvR = (p - n * (D - k - d)) / uGlassPx;
    uvB = (p - n * (D + k - d)) / uGlassPx;
    depth = u;
    return 1.0;
  }
  return 0.0;
}
#endif

void main() {
#if GLASS
  vec2 uvR, uvG, uvB;
  float gDepth;
  float inGlass = prGlass(vUv, uvR, uvG, uvB, gDepth);
#else
  vec2 uvG = vUv;
#endif
#if FOG_HERE
  float z;
  vec4 src = prFogged(uvG, z);
#else
  vec4 src = texture2D(tColor, uvG);      // already fogged (and blurred) by pass 1
#endif
  vec3 aRGB = vec3(src.a);
  // Pure white backdrop or empty sky (most of the screen): the result is exactly white, so skip the grade
  // (with glass: outside the cards only, where nothing is re-sampled).
#if GLASS
  if (inGlass < 0.5 && src.a <= 0.0) { gl_FragColor = vec4(1.0); return; }
#else
  if (src.a <= 0.0) { gl_FragColor = vec4(1.0); return; }
#endif
#if GLASS
  if (inGlass > 0.5) {
    if (gDepth < 1.0) {
      // Red and blue from their own places. Each keeps its own backdrop flag, so a fringe against the white sky
      // stays a coloured fringe instead of a grey one.
  #if FOG_HERE
      float z2;
      vec4 sR = prFogged(uvR, z2), sB = prFogged(uvB, z2);
  #else
      vec4 sR = texture2D(tColor, uvR), sB = texture2D(tColor, uvB);
  #endif
      if (sR.a > 0.001) src.r = sR.r;
      if (sB.a > 0.001) src.b = sB.b;
      aRGB = vec3(sR.a, src.a, sB.a);
    }
    // the plate's middle: an optional light blur (13 taps). Across the rim it grows from nothing (uGlassC.x of the
    // way in) to full at the rim's inner side, in radius and in weight together, so the sharp rim melts into the
    // blurred middle with no line between them.
    float bw = uGlassB.w > 0.0 ? smoothstep(uGlassC.x, 1.0, gDepth) : 0.0;
    if (bw > 0.0) {
      vec2 px = uGlassB.w * bw / uGlassPx;
      vec4 acc = src;
      for (int j = 0; j < 6; j++) {
        float a = float(j) * 1.0471976;
        vec2 o1 = vec2(cos(a), sin(a)) * px, o2 = vec2(cos(a + 0.5236), sin(a + 0.5236)) * px * 0.5;
  #if FOG_HERE
        float z3;
        acc += prFogged(uvG + o1, z3) + prFogged(uvG + o2, z3);
  #else
        acc += texture2D(tColor, uvG + o1) + texture2D(tColor, uvG + o2);
  #endif
      }
      acc /= 13.0;
      src = mix(src, acc, bw);
      aRGB = mix(aRGB, vec3(acc.a), bw);
    }
  }
#endif
  // UE: manual exposure, then the combined LUT (sRGB -> AP1, gamut expand, ColorCorrectAll, tone curve).
  vec3 c = max(src.rgb, 0.0) * uExposure;
  vec3 ap1 = PR_SRGB_TO_AP1 * c;

  // Gamut expand (CombineLUTs.usf:224-249, ExpandGamut 1)
  float l = dot(ap1, PR_AP1_Y);
  vec3 chroma = ap1 / max(l, 1e-6);
  float d2 = dot(chroma - 1.0, chroma - 1.0);
  float amt = uExpand * (1.0 - exp2(-4.0 * d2)) * (1.0 - exp2(-4.0 * l * l));
  ap1 = mix(ap1, PR_EXPAND * ap1, amt);

  // ColorCorrectAll with equal sat/gamma in all ranges reduces to:
  //   CC(c) + (1 - smoothstep(0, ShadowsMax, luma_in)) * ColorOffsetShadows
  float luma = dot(ap1, PR_AP1_Y);
  vec3 g = max(mix(vec3(luma), ap1, uSat), 0.0);            // saturation
  g = pow(g, vec3(uDensity));                               // gamma (色の濃さ)
  g += (1.0 - smoothstep(0.0, uShadowsMax, luma)) * uOffset; // black lift (黒の浮かせ)

#if TONE_UE
  vec3 lin = clamp(PR_AP1_TO_SRGB * prUeFilmic(g), 0.0, 1.0);
#else
  vec3 lin = prAcesFilmic(max(PR_AP1_TO_SRGB * g, 0.0));
#endif
  vec3 enc = prUnify(prSRGBEncode(lin));                    // unify runs after tone mapping (UE blendable)

  // The backdrop flag (alpha 0) -> exactly white; partial alpha at its edges blends smoothly.
  gl_FragColor = vec4(mix(vec3(1.0), enc, clamp(aRGB, 0.0, 1.0)), 1.0);
}
`;

// ---------------------------------------------------------------------------- the post itself
const LN2_SQ = Math.LN2 * Math.LN2;
const FOCAL_CM = 3.5845;          // the poster camera's focal length (35.845 mm)
const SENSOR_W_CM = 2.546;        // filmback width 25.46 mm (portrait)
const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));

export function createPost(renderer, scene, camera, opts = {}) {
  const config = Object.assign({}, POST_DEFAULTS, opts.config || {});
  const blurAllowed = !!opts.blur;
  const samples = opts.samples ?? (blurAllowed ? 4 : 0);   // MSAA in the scene target (computers)

  // HDR target if the GPU can render to half floats (nearly all WebGL2 GPUs); else 8-bit (clips the fog
  // colour at 1, but still works).
  const ext = renderer.extensions;
  const hdr = ext.has('EXT_color_buffer_float') || ext.has('EXT_color_buffer_half_float');
  const colorType = hdr ? THREE.HalfFloatType : THREE.UnsignedByteType;

  let width = 0, height = 0;      // drawing-buffer pixels
  let sceneRT = null, blurRT = null;
  let blockRT = null, tileRT = null, dilRT = null;  // the blur mask (computers): per 4x4 block, per 16x16 tile

  // ---- uniforms (shared objects, so both passes see the same values) ----
  const common = {
    tDepth: { value: null },
    uProj: { value: new THREE.Vector2() },
    uTanHalf: { value: new THREE.Vector2(1, 1) },
    uProjOff: { value: new THREE.Vector2() },
    uFogK: { value: 0 },
    uFogStart: { value: 8 },
    uFogMinT: { value: 0.25 },
    uFogColor: { value: new THREE.Color() },
    uSkyWhite: { value: 1 },
  };
  const blurUniforms = {
    ...common,
    tColor: { value: null },
    uTexel: { value: new THREE.Vector2() },
    uCocScale: { value: 0 },
    uCocMax: { value: 0 },
    uFocus: { value: 10 },
    tMask: { value: null },
    uMaskOn: { value: 0 },
    uGlassMargin: { value: 0 },
  };
  const blockUniforms = { tColor: { value: null }, tDepth: common.tDepth, uSize: { value: new THREE.Vector2() } };
  const tileUniforms = { tBlocks: { value: null }, uSkyWhite: common.uSkyWhite, uSize: { value: new THREE.Vector2() } };
  const dilUniforms = { tMask: { value: null }, uR: { value: 1 }, uTiles: { value: new THREE.Vector2() } };
  const lookShared = {
    uExposure: { value: 1 },
    uSat: { value: 1 },
    uDensity: { value: 1 },
    uOffset: { value: new THREE.Vector3() },
    uShadowsMax: { value: 0.09 },
    uExpand: { value: 1 },
    uUnifyStrength: { value: 0 },
    uUnifyCount: { value: 6 },
  };

  const makeMat = (frag, uniforms, defines) => new THREE.ShaderMaterial({
    vertexShader: VERT, fragmentShader: frag, uniforms, defines,
    depthTest: false, depthWrite: false, toneMapped: false,
  });
  let toneUe = config.toneCurve === 'ue' ? 1 : 0;
  // The glass cards' rim refraction (setGlass): compiled in only while it is on, so it costs nothing otherwise.
  let glassOn = 0;
  const glassUniforms = {
    uGlassRect: { value: [0, 1, 2, 3].map(() => new THREE.Vector4()) },
    uGlassN: { value: 0 },
    uGlassPx: { value: new THREE.Vector2(1, 1) },
    uGlassA: { value: new THREE.Vector4(32, 16, 1, 1.5) },
    uGlassB: { value: new THREE.Vector4(3, 1, 4, 0) },
    uGlassC: { value: new THREE.Vector4(0.8, 0, 0, 0) },
  };
  // Last pass with fog inside (phones, or blur switched off) and without (after the blur pass).
  const lookFog = makeMat(LOOK_FRAG, { ...common, ...lookShared, ...glassUniforms, tColor: { value: null } }, { FOG_HERE: 1, TONE_UE: toneUe, GLASS: glassOn });
  let lookNoFog = null, blurMat = null, blockMat = null, tileMat = null, dilMat = null;
  const ensureBlurMats = () => {
    if (blurMat) return;
    blurMat = makeMat(BLUR_FRAG, { ...blurUniforms, uGlassRect: glassUniforms.uGlassRect, uGlassN: glassUniforms.uGlassN }, {});
    blockMat = makeMat(BLOCK_FRAG, blockUniforms, {});
    tileMat = makeMat(TILE_FRAG, tileUniforms, {});
    dilMat = makeMat(DILATE_FRAG, dilUniforms, {});
    lookNoFog = makeMat(LOOK_FRAG, { ...common, ...lookShared, ...glassUniforms, tColor: { value: null } }, { FOG_HERE: 0, TONE_UE: toneUe, GLASS: glassOn });
  };

  // ---- full-screen triangle ----
  const quadGeo = new THREE.BufferGeometry();
  quadGeo.setAttribute('position', new THREE.Float32BufferAttribute([-1, -1, 0, 3, -1, 0, -1, 3, 0], 3));
  quadGeo.setAttribute('uv', new THREE.Float32BufferAttribute([0, 0, 2, 0, 0, 2], 2));
  const quad = new THREE.Mesh(quadGeo, lookFog);
  quad.frustumCulled = false;
  const quadCam = new THREE.OrthographicCamera(-1, 1, 1, -1, 0, 1);

  // ---- render targets (re-created on resize: simplest and safe with MSAA + DepthTexture) ----
  function freeTargets() {
    if (sceneRT) { sceneRT.depthTexture.dispose(); sceneRT.dispose(); sceneRT = null; }
    if (blurRT) { blurRT.dispose(); blurRT = null; }
    if (blockRT) { blockRT.dispose(); blockRT = null; }
    if (tileRT) { tileRT.dispose(); tileRT = null; }
    if (dilRT) { dilRT.dispose(); dilRT = null; }
  }
  function allocate(w, h) {
    freeTargets();
    width = w; height = h;
    if (w < 1 || h < 1) return;
    sceneRT = new THREE.WebGLRenderTarget(w, h, {
      type: colorType,
      samples,
      depthBuffer: true,
      stencilBuffer: false,
      depthTexture: new THREE.DepthTexture(w, h),
    });
    sceneRT.texture.name = 'PosterPost.scene';
    if (blurAllowed) {
      blurRT = new THREE.WebGLRenderTarget(w, h, { type: colorType, depthBuffer: false, stencilBuffer: false });
      blurRT.texture.name = 'PosterPost.blur';
      const tw = Math.ceil(w / 16), th = Math.ceil(h / 16);
      const maskOpts = { type: THREE.UnsignedByteType, minFilter: THREE.NearestFilter, magFilter: THREE.NearestFilter,
        generateMipmaps: false, depthBuffer: false, stencilBuffer: false };
      const bw = Math.ceil(w / 4), bh = Math.ceil(h / 4);
      blockRT = new THREE.WebGLRenderTarget(bw, bh, maskOpts);
      blockRT.texture.name = 'PosterPost.blurBlocks';
      tileRT = new THREE.WebGLRenderTarget(tw, th, maskOpts);
      tileRT.texture.name = 'PosterPost.blurTiles';
      dilRT = new THREE.WebGLRenderTarget(tw, th, maskOpts);
      dilRT.texture.name = 'PosterPost.blurMask';
      blockUniforms.uSize.value.set(w, h);
      tileUniforms.uSize.value.set(bw, bh);
      dilUniforms.uTiles.value.set(tw, th);
    }
    common.tDepth.value = sceneRT.depthTexture;
    blurUniforms.uTexel.value.set(1 / w, 1 / h);
  }

  // ---- values from config, every frame (the C++ ApplyFog / ApplyColorGrade / ApplyCameraFocus maths) ----
  function update() {
    const P = camera.projectionMatrix.elements;
    common.uProj.value.set(P[10], P[14]);
    common.uTanHalf.value.set(1 / P[0], 1 / P[5]);
    common.uProjOff.value.set(P[8], P[9]);

    // ApplyFog (CPP:2404-2425) + HeightFogCommon: k = D * ln2^2, D = density/1000 per cm; scene units are metres.
    const S = Math.max(0, config.fogStrength);
    const maxOpacity = 1 - Math.pow(1 - clamp(config.fogBaseMaxOpacity, 0, 0.999), S);
    common.uFogK.value = Math.max(0, config.fogBaseDensity) * S / 1000 * LN2_SQ * 100;
    const pull = Number.isFinite(config.cameraPullBack) ? config.cameraPullBack : 0;
    common.uFogStart.value = Math.max(0, config.fogStartDistance + pull) / 100;
    common.uFogMinT.value = 1 - maxOpacity;
    common.uFogColor.value.setRGB(config.fogInscattering, config.fogInscattering, config.fogInscattering);
    common.uSkyWhite.value = config.skyWhite ? 1 : 0;

    // ApplyColorGrade (CPP:2321-2381)
    const on = !!config.colorGrade;
    lookShared.uExposure.value = config.exposure;
    lookShared.uSat.value = on ? Math.max(0, config.gradeSaturation) : 1;
    lookShared.uDensity.value = on ? clamp(config.gradeDensity, 0.5, 1.5) : 1;
    const lift = on ? clamp(config.blackLift, 0, 0.15) : 0;
    const tint = config.blackTint;
    lookShared.uOffset.value.set(tint[0] * lift, tint[1] * lift, tint[2] * lift);
    lookShared.uShadowsMax.value = Math.max(0.09, 0.09 + 2 * lift * Math.max(0, tint[0], tint[1], tint[2]));
    lookShared.uExpand.value = config.gamutExpand ? 1 : 0;
    lookShared.uUnifyStrength.value = on ? clamp(config.colorUnifyStrength, 0, 1) : 0;
    lookShared.uUnifyCount.value = clamp(Math.round(config.colorUnifyCount), 2, 24);

    // ApplyCameraFocus (CPP:2427-2468) + DiaphragmDOFUtils: thin-lens CoC radius at infinity, in pixels of
    // the poster's frame. That frame's height in pixels follows the live camera's zoom (js/layout.js may widen or
    // narrow the FOV per screen): height x tan(UE half FOV) / tan(this half FOV); P[5] = 1 / tan(half FOV).
    const ueAspect = config.ueAspect > 0 ? config.ueAspect : 0.7072;
    const N = clamp(0.7 / Math.max(1e-3, config.blurStrength), 0.05, 32);
    const sCm = Math.max(100, config.blurFocusDistance + pull);
    const sensorH = SENSOR_W_CM / ueAspect;
    const rInf = FOCAL_CM * FOCAL_CM / (N * (sCm - FOCAL_CM)) * 0.5 / sensorH;   // fraction of frame height
    const ueFovY = config.ueFovY > 0 ? config.ueFovY : 0.9307;
    const hUePx = height * Math.tan(ueFovY / 2) * P[5];
    blurUniforms.uCocScale.value = hUePx * rInf;
    blurUniforms.uCocMax.value = 0.025 * hUePx * ueAspect;
    blurUniforms.uFocus.value = sCm / 100;

    // Switching the tone curve needs a recompile (rare).
    const want = config.toneCurve === 'ue' ? 1 : 0;
    if (want !== toneUe) {
      toneUe = want;
      for (const m of [lookFog, lookNoFog]) {
        if (!m) continue;
        m.defines.TONE_UE = toneUe;
        m.needsUpdate = true;
      }
    }
  }

  const bufSize = new THREE.Vector2();

  // How far (px) OUTSIDE a glass card's box the last pass may read the blurred picture (inside the box is never
  // skipped). LOOK_FRAG prGlass reads at depth D (px in from the edge) +- the RGB split k, and the centre blur reads
  // up to blur px around depth D. D = (1 - s) d + s M with d in [0, band] and M = band + S w (2 flip - 1), w in
  // [0, 1]: affine in (d, M), so its extremes are at the corners of that box. k <= split/2 x the steepest squeeze.
  // Near side: out by at most max(k, blur) - D. Far side (a read that crosses a thin card): D + max(k, blur) - the
  // card's smaller half size (the rim's rounder copy has radius <= that half size). + 3 px for bilinear reads and
  // rounding. A bound for any setting, not a fit to the current one.
  function glassMargin() {
    const n = glassOn ? glassUniforms.uGlassN.value : 0;
    if (!n) return 0;
    const A = glassUniforms.uGlassA.value, Bv = glassUniforms.uGlassB.value;
    const band = Math.max(A.x, 1), s = A.z, f = Math.max(A.w, 1);
    const c = (2 * Bv.y - 1) * Bv.x * band;            // S x (2 flip - 1)
    let dMin = Infinity, dMax = -Infinity;
    for (const d of [0, band]) {
      for (const M of [band + Math.min(0, c), band + Math.max(0, c)]) {
        const D = (1 - s) * d + s * M;
        dMin = Math.min(dMin, D); dMax = Math.max(dMax, D);
      }
    }
    const kmax = 0.5 * Math.abs(Bv.z) * Math.max(1, Math.abs(1 - s) + Math.abs(s) * Math.abs(2 * Bv.y - 1) * Math.abs(Bv.x) * f);
    const spread = Math.max(kmax, Math.abs(Bv.w));
    let hMin = Infinity;
    for (let i = 0; i < n; i++) {
      const R = glassUniforms.uGlassRect.value[i];
      hMin = Math.min(hMin, 0.5 * (R.z - R.x), 0.5 * (R.w - R.y));
    }
    const m = Math.max(0, spread - dMin, dMax + spread - hMin) + 3;
    return Number.isFinite(m) ? m : 1e9;
  }

  function render(/* dtSeconds: nothing here is animated */) {
    renderer.getDrawingBufferSize(bufSize);
    if (bufSize.x !== width || bufSize.y !== height || !sceneRT) allocate(bufSize.x, bufSize.y);
    if (!sceneRT) return;
    update();

    // 1. the scene, linear HDR (three skips in-material tone mapping and sRGB when drawing into a target)
    renderer.setRenderTarget(sceneRT);
    renderer.render(scene, camera);

    const blurOn = blurAllowed && config.backBlur && config.blurStrength > 0;
    let look = lookFog;
    if (blurOn) {
      // 2a. fog + back blur -> blurRT
      ensureBlurMats();
      // The mask: tiles whose blur can only see alpha-0 texels skip the taps (exact: see BLUR_FRAG). Its reach in
      // tiles follows this frame's CoC limit (update() above; it changes with the pull-back and the size).
      const R = Math.ceil((blurUniforms.uCocMax.value + 2) / 16);
      const maskOn = config.blurMask !== false && R <= 8 && !!dilRT;
      blurUniforms.uMaskOn.value = maskOn ? 1 : 0;
      if (maskOn) {
        blockUniforms.tColor.value = sceneRT.texture;
        quad.material = blockMat;
        renderer.setRenderTarget(blockRT);
        renderer.render(quad, quadCam);
        tileUniforms.tBlocks.value = blockRT.texture;
        quad.material = tileMat;
        renderer.setRenderTarget(tileRT);
        renderer.render(quad, quadCam);
        dilUniforms.tMask.value = tileRT.texture;
        dilUniforms.uR.value = R;
        quad.material = dilMat;
        renderer.setRenderTarget(dilRT);
        renderer.render(quad, quadCam);
        blurUniforms.tMask.value = dilRT.texture;
        blurUniforms.uGlassMargin.value = glassMargin();
      }
      blurUniforms.tColor.value = sceneRT.texture;
      quad.material = blurMat;
      renderer.setRenderTarget(blurRT);
      renderer.render(quad, quadCam);
      look = lookNoFog;
      look.uniforms.tColor.value = blurRT.texture;
    } else {
      look.uniforms.tColor.value = sceneRT.texture;
    }

    // 2b / 3. grade + tone map + sRGB + unify -> screen
    quad.material = look;
    renderer.setRenderTarget(null);
    renderer.render(quad, quadCam);
  }

  // The glass cards' rim refraction. rects: up to 4 [x0, y0, x1, y1] in drawing-buffer pixels with y UP (an empty
  // list keeps it compiled with nothing to bend; null switches it off and drops the code from the shader). o (drawing-buffer pixels where it says px):
  //   band px, radius px, strength 0..1, falloff, compress, flip 0..1, split px, blur px
  function setGlass(rects, o) {
    const on = rects ? 1 : 0;                    // [] = on, nothing on screen (no recompile)
    if (on !== glassOn) {
      glassOn = on;
      for (const m of [lookFog, lookNoFog]) {
        if (!m) continue;
        m.defines.GLASS = glassOn;
        m.needsUpdate = true;
      }
    }
    const n = on ? Math.min(4, rects.length) : 0;
    glassUniforms.uGlassN.value = n;
    if (!n) return;
    for (let i = 0; i < n; i++) glassUniforms.uGlassRect.value[i].set(rects[i][0], rects[i][1], rects[i][2], rects[i][3]);
    glassUniforms.uGlassPx.value.set(Math.max(1, width), Math.max(1, height));
    if (o) {
      glassUniforms.uGlassA.value.set(o.band, o.radius, o.strength, o.falloff);
      glassUniforms.uGlassB.value.set(o.compress, o.flip, o.split, o.blur);
      glassUniforms.uGlassC.value.x = Math.min(0.99, Math.max(0, o.blurFrom ?? 0.8));
    }
  }

  function setSize(w, h, pixelRatio = renderer.getPixelRatio()) {
    // Same rounding as WebGLRenderer's drawing buffer.
    const bw = Math.floor(w * pixelRatio), bh = Math.floor(h * pixelRatio);
    if (bw !== width || bh !== height || !sceneRT) allocate(bw, bh);
  }

  function dispose() {
    freeTargets();
    quadGeo.dispose();
    lookFog.dispose();
    if (lookNoFog) lookNoFog.dispose();
    if (blurMat) blurMat.dispose();
    if (blockMat) blockMat.dispose();
    if (tileMat) tileMat.dispose();
    if (dilMat) dilMat.dispose();
  }

  // Compile the scene's shaders ahead of the first frames (main.js, behind the loading cover): in parallel where the
  // GPU driver can (KHR_parallel_shader_compile), so the page stays responsive. three picks the shader variant from
  // the bound target (linear output into sceneRT, as render() draws it), so sceneRT is bound while compiling.
  // The passes after the scene are compiled the same way, each for the target it draws into (as render() uses them
  // now: with or without the blur and its mask).
  // obj (optional): only this object, which is not in the scene yet (a model that has just loaded), compiled as if it
  // stood there.
  // Resolves when all are ready (at most ~5 s; a later first use would finish anything left).
  async function warm(obj = null) {
    renderer.getDrawingBufferSize(bufSize);
    if (bufSize.x !== width || bufSize.y !== height || !sceneRT) allocate(bufSize.x, bufSize.y);
    if (!sceneRT) return;
    const prev = renderer.getRenderTarget();
    const ready = [];
    renderer.setRenderTarget(sceneRT);
    try {
      ready.push(obj ? renderer.compileAsync(obj, camera, scene) : renderer.compileAsync(scene, camera));
      if (!obj) {
        update();
        const passes = [];
        if (blurAllowed && config.backBlur && config.blurStrength > 0) {
          ensureBlurMats();
          if (config.blurMask !== false && Math.ceil((blurUniforms.uCocMax.value + 2) / 16) <= 8 && dilRT) {
            passes.push([blockMat, blockRT], [tileMat, tileRT], [dilMat, dilRT]);
          }
          passes.push([blurMat, blurRT], [lookNoFog, null]);
        } else passes.push([lookFog, null]);
        for (const [mat, target] of passes) {
          quad.material = mat;
          renderer.setRenderTarget(target);
          ready.push(renderer.compileAsync(quad, quadCam));
        }
      }
    } finally { renderer.setRenderTarget(prev); }
    let timer = 0;
    await Promise.race([Promise.all(ready), new Promise((r) => { timer = setTimeout(r, 5000); })]);
    clearTimeout(timer);
  }

  // Draws the scene alone into the scene target, cut down to one pixel: nothing of it is seen or kept, but three.js
  // sends what the objects drawn need to the GPU (shapes, images). main.js prepares the scene with it behind the
  // loading cover, a few objects at a time.
  function drawHidden() {
    if (!sceneRT) return;
    const prev = renderer.getRenderTarget();
    sceneRT.scissor.set(0, 0, 1, 1);
    sceneRT.scissorTest = true;
    renderer.setRenderTarget(sceneRT);
    try { renderer.render(scene, camera); } finally {
      sceneRT.scissorTest = false;
      sceneRT.scissor.set(0, 0, sceneRT.width, sceneRT.height);
      renderer.setRenderTarget(prev);
    }
  }

  return { render, setSize, setGlass, dispose, warm, drawHidden, config };
}
