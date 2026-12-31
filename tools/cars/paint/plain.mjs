// plain.mjs in.glb out.glb : the same model without mesh compression (for Blender)
import { NodeIO } from '../../../node_modules/@gltf-transform/core/dist/index.js';
import { ALL_EXTENSIONS } from '../../../node_modules/@gltf-transform/extensions/dist/index.js';
import { MeshoptDecoder } from '../../../node_modules/meshoptimizer/meshopt_decoder.module.js';
import { dequantize } from '../../../node_modules/@gltf-transform/functions/dist/index.js';
await MeshoptDecoder.ready;
const io = new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({ 'meshopt.decoder': MeshoptDecoder });
const d = await io.read(process.argv[2]);
for (const e of d.getRoot().listExtensionsUsed()) if (/meshopt/.test(e.extensionName)) e.dispose();
await d.transform(dequantize());
await io.write(process.argv[3], d);
