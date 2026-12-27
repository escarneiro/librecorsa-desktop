/**
 * Writes `native/tests/graphics_plan_reference.json`: what the web's graphics settings make of each preset, render
 * resolution and screen (adaptive-quality.ts `presetPlan`, `renderSizes`; golden-hour-environment.ts
 * `rcasSharpnessForRatio`, `POST_LOOK`), for `graphics_plan.cpp`. From the repository's root:
 *
 *     npx tsx native/tools/graphics-plan-reference.ts > native/tests/graphics_plan_reference.json
 */
import "./css-stub";
import { presetPlan, renderSizes, type RenderQuality } from "../../src/lib/render/adaptive-quality";
import { AO } from "../../src/lib/render/lighting-look";
import { POST_LOOK, rcasSharpnessForRatio } from "../../src/lib/render/golden-hour-environment";

const cases: unknown[] = [];
for (const quality of ["low", "medium", "high"] as RenderQuality[])
  for (const pixelRatio of [0.8, 1, 1.25, 1.5, 2, 3])
    for (const renderScale of [0.5, 0.65, 0.85, 0.95, 0.985, 0.995, 1, 1.2, 1.5])
      for (const sharpLow of [false, true])
        for (const sharpen of [false, true]) {
          const plan = presetPlan(quality, renderScale, { sharpLow, sharpen });
          const native = Math.max(1, pixelRatio);
          const sizes = renderSizes(plan, native, 1000, "spatial");
          const scale = sizes.effectiveRatio / native;
          cases.push({
            quality,
            pixelRatio,
            renderScale,
            sharpLow,
            sharpen,
            multisampled: POST_LOOK.postSamples(quality, plan.msaa, false) > 0,
            smoothed: POST_LOOK.postAntiAlias(quality, plan.msaa, false),
            shadows: plan.shadows === "off" ? "none" : plan.softShadows ? "soft" : "even",
            glows: plan.bloom,
            reflections: plan.reflections && quality !== "low" ? quality : "off",
            occlusionSamples: plan.ao ? (quality === "high" ? AO.samplesHigh : AO.samplesMedium) : 0,
            scale,
            // applyGraphicsQuality, off Ultra
            sharpness: plan.sharpen ? Math.max(0.4, rcasSharpnessForRatio(scale)) : 0,
          });
        }

console.log(`[\n${cases.map((c) => JSON.stringify(c)).join(",\n")}\n]`);
