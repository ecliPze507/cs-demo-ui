// Uniforms and shader pieces shared across the scene's materials.
import * as THREE from "three";

/** Values every part reads each frame. */
export interface Frame {
  /** Scene time in seconds. */
  time: number;
  dt: number;
  realTime: number;
  realDt: number;
  /** 0 intro, 1 the full reveal. */
  reveal: number;
  /** The opening card menu fades away during the demo. */
  landing: number;
  /** Fraction of monitors powered on. */
  power: number;
  chaos: number;
  reduced: boolean;
  camera: THREE.PerspectiveCamera;
}

export function fogUniforms(): Record<string, THREE.IUniform> {
  return THREE.UniformsUtils.clone(THREE.UniformsLib.fog);
}

/** Fades an additive colour to nothing in the fog instead of toward the fog colour. */
export const FOG_ADDITIVE = /* glsl */ `
#ifdef USE_FOG
#ifdef FOG_EXP2
  gl_FragColor.rgb *= exp(-fogDensity * fogDensity * vFogDepth * vFogDepth);
#endif
#endif
`;

export interface Part {
  update(f: Frame): void;
}
