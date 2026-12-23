// stage/3d: the parts of a three.js scene that are the same every time, done so a take replays exactly.
// A scene imports it, describes what is in the world, and draws from the frame Stage sends.
//   import { stage3d, THREE } from "stage/3d";
//   const s = stage3d({ camera: [0, 2, 8], bloom: 0.8 });
//   s.frame((f) => { mesh.scale.setScalar(1 + f.kick); });
import * as THREE from "three";
import { EffectComposer } from "three/addons/postprocessing/EffectComposer.js";
import { RenderPass } from "three/addons/postprocessing/RenderPass.js";
import { ShaderPass } from "three/addons/postprocessing/ShaderPass.js";
import { UnrealBloomPass } from "three/addons/postprocessing/UnrealBloomPass.js";
import { OutputPass } from "three/addons/postprocessing/OutputPass.js";
import { RoomEnvironment } from "three/addons/environments/RoomEnvironment.js";

export { THREE };

// The same numbers for the same seed, on every machine.
export function seeded(seed = 1) {
  let state = seed | 0;
  const next = () => {
    state = (state + 0x6d2b79f5) | 0;
    let t = Math.imul(state ^ (state >>> 15), 1 | state);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
  next.range = (low, high) => low + (high - low) * next();
  next.pick = (list) => list[Math.floor(next() * list.length)];
  return next;
}

// Bloom adds light where nothing was drawn. A transparent scene needs that light in its alpha too, or
// the layer below would not show it.
const LIGHT_TO_ALPHA = {
  uniforms: { tDiffuse: { value: null } },
  vertexShader: "varying vec2 vUv; void main() { vUv = uv; gl_Position = vec4(position.xy, 0.0, 1.0); }",
  fragmentShader: "uniform sampler2D tDiffuse; varying vec2 vUv; void main() { vec4 c = texture2D(tDiffuse, vUv); gl_FragColor = vec4(c.rgb, max(c.a, max(c.r, max(c.g, c.b)))); }",
};

export function stage3d({
  background = null, fog = null, camera: eye = [0, 0, 8], target = [0, 0, 0], fov = 50, near = 0.1, far = 400,
  exposure = 1, bloom = 0.6, bloomRadius = 0.5, bloomThreshold = 0.8, environment = 0.5, lights = true, shadows = false, seed = 1,
} = {}) {
  const canvas = document.createElement("canvas");
  canvas.style.cssText = "position:fixed;inset:0;width:100%;height:100%";
  document.body.prepend(canvas);
  const renderer = new THREE.WebGLRenderer({ canvas, alpha: true, antialias: false, powerPreference: "high-performance", preserveDrawingBuffer: true });
  renderer.setPixelRatio(1);
  renderer.toneMapping = THREE.ACESFilmicToneMapping;
  renderer.toneMappingExposure = exposure;
  renderer.shadowMap.enabled = shadows;
  renderer.setClearColor(0x000000, 0);

  const scene = new THREE.Scene();
  if (background !== null) scene.background = new THREE.Color(background);
  if (fog) scene.fog = new THREE.Fog(fog[0], fog[1], fog[2]);
  const camera = new THREE.PerspectiveCamera(fov, 16 / 9, near, far);
  camera.position.set(...eye);
  camera.lookAt(...target);
  if (environment > 0) {
    const studio = new THREE.PMREMGenerator(renderer);
    scene.environment = studio.fromScene(new RoomEnvironment(), 0.04).texture;
    scene.environmentIntensity = environment;
    studio.dispose();
  }
  const key = new THREE.DirectionalLight(0xffffff, 2.5), rim = new THREE.DirectionalLight(0xffffff, 1.5);
  key.position.set(4, 6, 5);
  rim.position.set(-5, 3, -6);
  key.castShadow = shadows;
  if (lights) scene.add(key, rim);

  const composer = new EffectComposer(renderer, new THREE.WebGLRenderTarget(2, 2, { type: THREE.HalfFloatType, samples: 4 }));
  const glow = new UnrealBloomPass(new THREE.Vector2(2, 2), bloom, bloomRadius, bloomThreshold);
  composer.addPass(new RenderPass(scene, camera));
  if (bloom > 0) composer.addPass(glow);
  composer.addPass(new OutputPass());
  if (background === null) composer.addPass(new ShaderPass(LIGHT_TO_ALPHA));

  const random = seeded(seed);
  const spare = new THREE.Object3D();
  let width = 0, height = 0;
  return {
    THREE, scene, camera, renderer, composer, bloom: glow, key, rim, random,

    // Your effect, between the bloom and the final colour.
    addPass(pass) { composer.insertPass(pass, composer.passes.findIndex((p) => p instanceof OutputPass)); return pass; },

    // Many copies of one shape in one draw. `place(object, i, f)` sets each copy's position, rotation and
    // scale; `tint(colour, i, f)` its colour. Call `update(f)` in the frame to move them.
    instances(geometry, material, count, place, tint) {
      const mesh = new THREE.InstancedMesh(geometry, material, count);
      const colour = new THREE.Color();
      mesh.frustumCulled = false;
      mesh.castShadow = mesh.receiveShadow = shadows;
      mesh.update = (f) => {
        for (let i = 0; i < count; i += 1) {
          spare.position.set(0, 0, 0); spare.rotation.set(0, 0, 0); spare.scale.set(1, 1, 1);
          place(spare, i, f);
          spare.updateMatrix();
          mesh.setMatrixAt(i, spare.matrix);
          if (tint) mesh.setColorAt(i, (tint(colour.set(0xffffff), i, f), colour));
        }
        mesh.instanceMatrix.needsUpdate = true;
        if (tint) mesh.instanceColor.needsUpdate = true;
      };
      scene.add(mesh);
      return mesh;
    },

    // Your function runs once for each frame Stage sends, then the world is drawn once.
    frame(draw) {
      addEventListener("frame", ({ detail: f }) => {
        if (f.width !== width || f.height !== height) {
          ({ width, height } = f);
          renderer.setSize(width, height, false);
          composer.setSize(width, height);
          camera.aspect = width / height;
          camera.updateProjectionMatrix();
        }
        draw(f);
        composer.render(f.dt);
      });
    },
  };
}
