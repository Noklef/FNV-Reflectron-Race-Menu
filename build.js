// Builds dist/Reflectron.zip (zip root = game Data folder). Run: node build.js
const fs = require('fs'), path = require('path'), assert = require('assert'), { execFileSync } = require('child_process');

// Device placement and camera, from FORenderedMenuRaceSex::Initialize (0x007fc970).
// The camera looks at the model along its +Y axis; model +X is screen right, model +Z is screen up.
// Reflectron.dll scales the model for other FOVs (ScreenScale in racemenu.cpp).
const DISTANCE = 80, FRUSTUM = 0.75, FOV = 75, TERMINAL_FOV = 0.15, MODEL_SCALE = 0.5;
const ASPECT = 9 / 16; // shortcut: 16:9 screens only, add a variant per aspect if another one is needed
const OVERSCAN = 1.005; // hides edge gaps at near-16:9 sizes such as 1176x664
// The menu draws in a 1280x960 space. Show only its middle 1280x720 so nothing is stretched.
const V_TOP = 120 / 960, V_BOTTOM = 840 / 960;

const HALF_VIEW = DISTANCE * FRUSTUM * Math.tan(FOV * Math.PI / 180 * TERMINAL_FOV); // half the visible width at the quad

const u8 = (...a) => Buffer.from(a);
const u16 = (...a) => Buffer.concat(a.map(v => { const b = Buffer.alloc(2); b.writeUInt16LE(v); return b; }));
const i32 = (...a) => Buffer.concat(a.map(v => { const b = Buffer.alloc(4); b.writeInt32LE(v | 0); return b; }));
const f32 = (...a) => Buffer.concat(a.map(v => { const b = Buffer.alloc(4); b.writeFloatLE(v); return b; }));
const cat = (...a) => Buffer.concat(a);
const str = s => cat(i32(s.length), Buffer.from(s, 'latin1'));
const object = (name, props, at = [0, 0, 0]) => cat(i32(name, 0, -1, 0x8000e), f32(...at, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1), i32(props.length, ...props, -1));
const node = (name, ...children) => cat(object(name, []), i32(children.length, ...children, 0));

function nif(strings, blocks) {
  const types = [...new Set(blocks.map(b => b[0]))];
  return cat(Buffer.from('Gamebryo File Format, Version 20.2.0.7\n'), i32(0x14020007), u8(1), i32(11, blocks.length, 34),
    u8(1, 0, 1, 0, 1, 0), u16(types.length), ...types.map(str), u16(...blocks.map(b => types.indexOf(b[0]))), i32(...blocks.map(b => b[1].length)),
    i32(strings.length, Math.max(...strings.map(s => s.length))), ...strings.map(str), i32(0), ...blocks.map(b => b[1]), i32(1, 0));
}

// The lights for the character. Reflectron.dll keeps them fixed to the camera: +X is screen right, -Y is towards the camera,
// +Z is up, and the feet are at 0. Their reach comes from the game: three times the size of the character.
function buildLights() {
  const light = (name, at, strength, colour) =>
    ['NiPointLight', cat(object(name, [], at), u8(1), i32(0), f32(strength, 0, 0, 0, ...colour, ...colour, 1, 0, 0))];
  return nif(['PlayerFaceLights01', 'Key', 'Fill', 'Rim'], [
    ['BSFadeNode', node(0, 1, 2, 3)],
    light(1, [-45, -70, 150], 1.2, [1, 0.957, 0.859]),
    light(2, [70, -60, 70], 0.5, [0.86, 0.9, 1]),
    light(3, [35, 60, 150], 1.5, [0.859, 0.859, 1]),
  ]);
}

// White lines that only differ in alpha. The menu stretches them over the screen and gives them the HUD colour.
function buildScanLines() {
  const width = 4, height = 1024, lines = 128, header = Buffer.alloc(128);
  header.write('DDS ');
  for (const [at, v] of [[4, 124], [8, 0x100f], [12, height], [16, width], [20, width * 4], [76, 32], [80, 0x41], [88, 32], [92, 0xff0000], [96, 0xff00], [100, 0xff], [104, 0xff000000], [108, 0x1000]]) header.writeUInt32LE(v, at);
  const alpha = y => Math.round(255 * (0.03 + 0.08 * (0.5 + 0.5 * Math.sin(2 * Math.PI * y * lines / height))));
  return cat(header, ...Array.from({ length: height }, (_, y) => Buffer.alloc(width * 4, u8(255, 255, 255, alpha(y)))));
}

function buildScreen() {
  const x = HALF_VIEW / MODEL_SCALE * OVERSCAN, z = x * ASPECT;
  const each = (...v) => cat(...[0, 1, 2, 3].map(() => f32(...v)));
  return nif(['NV_Reflectron', 'Screen', 'Screen:0'], [
    ['BSFadeNode', node(0, 1)],
    ['NiNode', node(1, 2)], // the engine looks for an object with the exact name "Screen"
    ['NiTriStrips', cat(object(2, [3, 4]), i32(5, -1, 0, 0), u8(0))],
    ['NiMaterialProperty', cat(i32(-1, 0, -1), f32(0, 0, 0, 0, 0, 0, 10, 1, 1))],
    ['BSShaderNoLightingProperty', cat(i32(-1, 0, -1), u16(1), i32(0x21, 0x82000000, 1), f32(1), i32(3), str('textures\\pipboy3000\\Screen.dds'), f32(1, 0, 1, 0))],
    ['NiTriStripsData', cat(i32(0), u16(4), u8(0, 0, 1),
      f32(x, 0, -z, x, 0, z, -x, 0, -z, -x, 0, z),
      u16(0x1001), u8(1), each(0, -1, 0), each(0, 0, -1), each(1, 0, 0),
      f32(0, 0, 0, Math.hypot(x, z)), u8(0),
      f32(1, V_BOTTOM, 1, V_TOP, 0, V_BOTTOM, 0, V_TOP),
      u16(0x4000), i32(-1), u16(2, 1, 4), u8(1), u16(0, 1, 2, 3))],
  ]);
}

// Self-check: read the vertices back from the file bytes and project them to the screen edges.
function check(screen) {
  const start = screen.indexOf(Buffer.from([0, 0, 0, 0, 4, 0, 0, 0, 1])) + 9; // vertex data follows group 0, 4 vertices, keep, compress, hasVertices
  for (const [i, [sx, sy]] of [[1, -1], [1, 1], [-1, -1], [-1, 1]].entries()) {
    const at = k => screen.readFloatLE(start + 12 * i + 4 * k) * MODEL_SCALE;
    assert(Math.abs(at(0) / HALF_VIEW / sx - OVERSCAN) < 1e-4 && Math.abs(at(2) / HALF_VIEW / ASPECT / sy - OVERSCAN) < 1e-4, `corner ${i} misses the screen corner`);
  }
}

const FXC = 'C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/x64/fxc.exe';
const root = __dirname, dist = path.join(root, 'dist');
fs.mkdirSync(dist, { recursive: true });
execFileSync('cmd.exe', ['/c', path.join(root, 'plugin', 'build.bat')], { stdio: 'inherit' });
const screen = buildScreen(), stage = path.join(root, 'build/stage'), zip = path.join(dist, 'Reflectron.zip');
check(screen);
fs.rmSync(stage, { recursive: true, force: true });
fs.cpSync(path.join(root, 'src'), stage, { recursive: true });
for (const dir of ['Textures/Interface/Reflectron', 'Meshes/Terminals', 'Shaders/Loose', 'NVSE/Plugins']) fs.mkdirSync(path.join(stage, dir), { recursive: true });
// TTW_ShowGeneProjector (Vault 101) opens the menu with RaceSexInterface01
for (const name of ['NV_reflectron_UI', 'BarberInterface01', 'PlasticSurgeryInterface01', 'RaceSexInterface01']) fs.writeFileSync(path.join(stage, `Meshes/Terminals/${name}.NIF`), screen);
fs.writeFileSync(path.join(stage, 'Meshes/Terminals/PlayerFaceLights01.NIF'), buildLights());
fs.writeFileSync(path.join(stage, 'Textures/Interface/Reflectron/projector.dds'), buildScanLines());
execFileSync(FXC, ['/nologo', '/T', 'ps_2_0', '/Fo', path.join(stage, 'Shaders/Loose/ISTV.pso'), path.join(root, 'shaders/ISTV.hlsl')]);
fs.copyFileSync(path.join(root, 'build/plugin/Reflectron.dll'), path.join(stage, 'NVSE/Plugins/Reflectron.dll'));
fs.rmSync(zip, { force: true });
execFileSync('C:/Windows/System32/tar.exe', ['-a', '-cf', zip, '-C', stage, 'MCM', 'Menus', 'Meshes', 'Textures', 'Shaders', 'NVSE']);
console.log(zip);
