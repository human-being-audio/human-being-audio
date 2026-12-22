// The room the sculpture stands in: the lights, the softboxes it reflects, the sky that shades it
// and the floor it throws its shadow on.

import type {
  DirectionalLight,
  Group,
  Node,
  RenderTarget,
  Scene,
  UniformNode,
  WebGPURenderer,
} from "three/webgpu";

import type {
  StageUniforms,
  ThreeTslModule,
  ThreeWebGpuModule,
} from "./forms/index.ts";
import { CASTER_LAYER, createCasterMaterial, isScalar } from "./materials.ts";

export const FLOOR_Y = -1.6;
// The floor's grid and shadow fade out before this radius.
export const FLOOR_REACH = 2.3;
// Half the width of the square the sky's shadow map covers, and its side in texels: soft enough
// at this size that finer texels would only cost blur.
const SKY_REACH = 2.4;
const SKY_TEXELS = 256;
// How much of the softboxes still reaches a surface with the whole sculpture over it.
const SHELTERED = 0.34;

// One softbox as the sculpture sees it: which way it hangs, its half-size (as tangents of the
// angle), how soft its edge is, its power, and how far that falls off towards its bottom.
interface Softbox {
  readonly towards: readonly [number, number, number];
  readonly size: readonly [number, number];
  readonly soft: number;
  readonly power: number;
  readonly falloff: number;
}

// Tall strips for long highlights, a broad overhead bank, and dark air between them: a polished
// surface reads by the edges it reflects.
const SOFTBOXES: readonly Softbox[] = [
  {
    falloff: 0.5,
    power: 5,
    size: [0.75, 0.3],
    soft: 0.22,
    towards: [0.2, 1, -0.25],
  },
  {
    falloff: 0.6,
    power: 11,
    size: [0.12, 1],
    soft: 0.04,
    towards: [-1, 0.22, 0.5],
  },
  {
    falloff: 0.75,
    power: 5,
    size: [0.34, 0.8],
    soft: 0.14,
    towards: [1, 0.35, 0.8],
  },
  {
    falloff: 0.4,
    power: 9,
    size: [0.08, 0.9],
    soft: 0.03,
    towards: [0.8, 0.2, -1],
  },
  {
    falloff: 0.4,
    power: 6,
    size: [0.2, 0.6],
    soft: 0.08,
    towards: [-0.8, 0.15, -1],
  },
  {
    falloff: 0.1,
    power: 1.4,
    size: [0.6, 0.12],
    soft: 0.1,
    towards: [0.05, -0.7, 1],
  },
];

// The studio as light from every direction, painted once into the reflection map every material
// samples.
const paintStudio = (
  THREE: ThreeWebGpuModule,
  TSL: ThreeTslModule,
  renderer: WebGPURenderer
): RenderTarget => {
  const { abs, float, mix, positionLocal, smoothstep, step, vec3 } = TSL;
  const d = positionLocal.normalize();
  // A dusk gradient: a dark horizon, a cool ceiling, and the bright page under the floor.
  const ceiling = mix(
    vec3(0.03, 0.032, 0.045),
    vec3(0.15, 0.16, 0.21),
    smoothstep(-0.05, 1, d.y)
  );
  let light: Node<"vec3"> = mix(
    ceiling,
    vec3(0.2, 0.195, 0.22),
    smoothstep(0.08, 0.85, d.y.negate())
  );
  for (const { towards, size, soft, power, falloff } of SOFTBOXES) {
    const axis = new THREE.Vector3(...towards).normalize();
    const right = new THREE.Vector3(0, 1, 0).cross(axis);
    if (right.lengthSq() < 0.05) {
      right.set(1, 0, 0);
    }
    right.normalize();
    const up = axis.clone().cross(right);
    const facing = d.dot(TSL.uniform(axis));
    const x = d.dot(TSL.uniform(right)).div(facing.max(1e-3));
    const y = d.dot(TSL.uniform(up)).div(facing.max(1e-3));
    const [w, h] = size;
    const inside = smoothstep(w + soft, w - soft, abs(x))
      .mul(smoothstep(h + soft, h - soft, abs(y)))
      .mul(step(1e-3, facing));
    const fall = mix(float(1 - falloff), float(1), smoothstep(-h, h, y));
    light = light.add(vec3(power).mul(inside).mul(fall));
  }
  const material = new THREE.MeshBasicNodeMaterial({ side: THREE.BackSide });
  material.colorNode = light;
  const dome = new THREE.Mesh(new THREE.SphereGeometry(10, 32, 16), material);
  const room = new THREE.Scene();
  room.add(dome);
  const pmrem = new THREE.PMREMGenerator(renderer);
  const target = pmrem.fromScene(room);
  pmrem.dispose();
  dome.geometry.dispose();
  material.dispose();
  return target;
};

const createFloor = (
  THREE: ThreeWebGpuModule,
  TSL: ThreeTslModule,
  U: StageUniforms,
  gridColor: UniformNode<"color">,
  shadowStrength: UniformNode<"float">
): Group => {
  const { abs, float, fwidth, positionGeometry, smoothstep } = TSL;
  const radius = positionGeometry.xz.length();
  const floor = new THREE.Group();
  floor.position.y = FLOOR_Y;
  const disc = new THREE.CircleGeometry(2.6, 96).rotateX(-Math.PI / 2);

  // Five rings and 24 spokes, drawn as hairlines at any distance.
  const hairline = (at: Node<"float">): Node<"float"> =>
    float(1).sub(
      smoothstep(
        0.5,
        1.5,
        abs(at.fract().sub(0.5)).oneMinus().sub(0.5).div(fwidth(at))
      )
    );
  const spoke = positionGeometry.z
    .atan(positionGeometry.x)
    .div(Math.PI * 2)
    .add(0.5)
    .mul(24);
  const grid = new THREE.MeshBasicNodeMaterial({
    depthWrite: false,
    transparent: true,
  });
  grid.colorNode = gridColor;
  grid.opacityNode = TSL.max(
    hairline(radius.mul(2)).mul(smoothstep(0.3, 0.5, radius)),
    hairline(spoke).mul(smoothstep(0.49, 0.51, radius))
  )
    .mul(float(0.2).add(U.swell.mul(0.06)).add(U.hit.mul(0.12)))
    .mul(float(1).sub(smoothstep(0.4, FLOOR_REACH, radius)));

  const shade = new THREE.ShadowNodeMaterial({
    color: 0x07_06_0d,
    depthWrite: false,
  });
  shade.opacityNode = shadowStrength.mul(
    float(1).sub(smoothstep(0.9, FLOOR_REACH, radius))
  );
  const shadow = new THREE.Mesh(disc, shade);
  shadow.receiveShadow = true;
  shadow.position.y = -0.002;
  // The floor is in the map too, so the blur's edge falls on it and not on empty sky.
  const ground = new THREE.Mesh(disc, createCasterMaterial(THREE, TSL, shade));
  ground.castShadow = true;
  ground.layers.set(CASTER_LAYER);
  shadow.add(ground);
  floor.add(shadow, new THREE.Mesh(disc, grid));
  return floor;
};

export interface Studio {
  // The lights the frame loop colours and moves.
  readonly rim: DirectionalLight;
  readonly crown: DirectionalLight;
  readonly gridColor: UniformNode<"color">;
  readonly shadowStrength: UniformNode<"float">;
  // How much of the sky each point of the sculpture sees, for its materials' ambient occlusion.
  readonly openness: Node<"float">;
  readonly dispose: () => void;
}

export const createStudio = (
  THREE: ThreeWebGpuModule,
  TSL: ThreeTslModule,
  U: StageUniforms,
  renderer: WebGPURenderer,
  scene: Scene
): Studio => {
  const studio = paintStudio(THREE, TSL, renderer);
  scene.environment = studio.texture;

  const key = new THREE.DirectionalLight(0xff_ff_ff, 1.4);
  key.position.set(3.2, 4.2, 5);
  const rim = new THREE.DirectionalLight(0xff_ff_ff, 1.75);
  rim.position.set(-4, 1.6, -3);
  const fill = new THREE.DirectionalLight(0xff_ff_ff, 0.28);
  fill.position.set(-2.2, -3, 4);

  // The crown stands overhead and casts the one shadow map, blurred wide. The floor takes it as
  // the sculpture's shadow; the sculpture takes it as how much of the sky each point sees, because
  // polished metal has no diffuse light for an ordinary shadow to take away.
  renderer.shadowMap.enabled = true;
  renderer.shadowMap.type = THREE.VSMShadowMap;
  const crown = new THREE.DirectionalLight(0xe4_e8_ff, 0.9);
  crown.position.set(0.7, 5, 0.9);
  crown.castShadow = true;
  const { shadow } = crown;
  shadow.camera.layers.set(CASTER_LAYER);
  Object.assign(shadow.camera, {
    bottom: -SKY_REACH,
    far: 8,
    left: -SKY_REACH,
    near: 1,
    right: SKY_REACH,
    top: SKY_REACH,
  });
  shadow.mapSize.set(SKY_TEXELS, SKY_TEXELS);
  shadow.radius = 7;
  shadow.blurSamples = 9;
  shadow.normalBias = 0.04;
  shadow.bias = -0.002;
  // oxlint-disable-next-line typescript/no-unsafe-class-instance-assignment -- three types its ShadowNode apart from the Node its slots take
  const seen: Node = TSL.shadow(crown);
  shadow.shadowNode = seen;
  // Three keeps one list of lights a scene, and compiling for a camera leaves it holding what that
  // camera saw: the shadow camera sees them too, or the form's materials would be built unlit.
  for (const light of [key, rim, crown, fill]) {
    light.layers.enable(CASTER_LAYER);
    scene.add(light);
  }

  const gridColor = TSL.uniform(new THREE.Color());
  const shadowStrength = TSL.uniform(0.3);
  scene.add(createFloor(THREE, TSL, U, gridColor, shadowStrength));

  return {
    crown,
    dispose: () => {
      studio.dispose();
      shadow.dispose();
    },
    gridColor,
    openness: isScalar(seen) ? TSL.mix(SHELTERED, 1, seen) : TSL.float(1),
    rim,
    shadowStrength,
  };
};
