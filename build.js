// Builds dist/*.zip (zip root = game Data folder). Run: node build.js
const fs = require('fs'), path = require('path'), assert = require('assert'), { execFileSync } = require('child_process');

// Device placement and camera, from FORenderedMenuRaceSex::Initialize (0x007fc970).
// The camera looks at the model along its +Y axis; model +X is screen right, model +Z is screen up.
const DISTANCE = 80, FRUSTUM = 0.75, TERMINAL_FOV = 0.15, MODEL_SCALE = 0.5;
const ASPECT = 9 / 16; // shortcut: 16:9 screens only, add a variant per aspect if another one is needed
const OVERSCAN = 1.005; // hides edge gaps at near-16:9 sizes such as 1176x664
// The menu draws in a 1280x960 space. Show only its middle 1280x720 so nothing is stretched.
const V_TOP = 120 / 960, V_BOTTOM = 840 / 960;

const halfView = fov => DISTANCE * FRUSTUM * Math.tan(fov * Math.PI / 180 * TERMINAL_FOV); // half the visible width at the quad

function buildNif(fov) {
  const x = halfView(fov) / MODEL_SCALE * OVERSCAN, z = x * ASPECT;
  const u8 = (...a) => Buffer.from(a);
  const u16 = (...a) => Buffer.concat(a.map(v => { const b = Buffer.alloc(2); b.writeUInt16LE(v); return b; }));
  const i32 = (...a) => Buffer.concat(a.map(v => { const b = Buffer.alloc(4); b.writeInt32LE(v | 0); return b; }));
  const f32 = (...a) => Buffer.concat(a.map(v => { const b = Buffer.alloc(4); b.writeFloatLE(v); return b; }));
  const str = s => Buffer.concat([i32(s.length), Buffer.from(s, 'latin1')]);
  const cat = (...a) => Buffer.concat(a);
  const strings = ['NV_Reflectron', 'Screen', 'Screen:0'];
  const object = (name, props) => cat(i32(name, 0, -1, 0x8000e), f32(0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1), i32(props.length, ...props, -1));
  const node = (name, child) => cat(object(name, []), i32(1, child, 0));
  const each = (...v) => cat(...[0, 1, 2, 3].map(() => f32(...v)));
  const blocks = [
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
  ];
  return cat(Buffer.from('Gamebryo File Format, Version 20.2.0.7\n'), i32(0x14020007), u8(1), i32(11, blocks.length, 34),
    u8(1, 0, 1, 0, 1, 0), u16(blocks.length), ...blocks.map(b => str(b[0])), u16(...blocks.keys()), i32(...blocks.map(b => b[1].length)),
    i32(strings.length, Math.max(...strings.map(s => s.length))), ...strings.map(str), i32(0), ...blocks.map(b => b[1]), i32(1, 0));
}

// Self-check: read the vertices back from the file bytes and project them to the screen edges.
function check(nif, fov) {
  const start = nif.indexOf(Buffer.from([0, 0, 0, 0, 4, 0, 0, 0, 1])) + 9; // vertex data follows group 0, 4 vertices, keep, compress, hasVertices
  for (const [i, [sx, sy]] of [[1, -1], [1, 1], [-1, -1], [-1, 1]].entries()) {
    const at = k => nif.readFloatLE(start + 12 * i + 4 * k) * MODEL_SCALE;
    assert(Math.abs(at(0) / halfView(fov) / sx - OVERSCAN) < 1e-4 && Math.abs(at(2) / halfView(fov) / ASPECT / sy - OVERSCAN) < 1e-4, `corner ${i} misses the screen corner`);
  }
}

const FXC = 'C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/x64/fxc.exe';
const root = __dirname, dist = path.join(root, 'dist');
fs.mkdirSync(dist, { recursive: true });
execFileSync('cmd.exe', ['/c', path.join(root, 'plugin', 'build.bat')], { stdio: 'inherit' });
for (const fov of [75, 95]) { // fDefaultFOV of the Debug Mode and Begin Again - Plus profiles
  const nif = buildNif(fov), stage = path.join(root, 'build', `fov${fov}`), zip = path.join(dist, `RaceMenuTest-FOV${fov}.zip`);
  check(nif, fov);
  fs.rmSync(stage, { recursive: true, force: true });
  fs.cpSync(path.join(root, 'src'), stage, { recursive: true });
  fs.mkdirSync(path.join(stage, 'Meshes/Terminals'), { recursive: true });
  fs.writeFileSync(path.join(stage, 'Meshes/Terminals/NV_reflectron_UI.NIF'), nif);
  fs.mkdirSync(path.join(stage, 'Shaders/Loose'), { recursive: true });
  execFileSync(FXC, ['/nologo', '/T', 'ps_2_0', '/Fo', path.join(stage, 'Shaders/Loose/ISTV.pso'), path.join(root, 'shaders/ISTV.hlsl')]);
  fs.mkdirSync(path.join(stage, 'NVSE/Plugins'), { recursive: true });
  fs.copyFileSync(path.join(root, 'build/plugin/RaceMenu.dll'), path.join(stage, 'NVSE/Plugins/RaceMenu.dll'));
  fs.rmSync(zip, { force: true });
  execFileSync('C:/Windows/System32/tar.exe', ['-a', '-cf', zip, '-C', stage, 'Menus', 'Meshes', 'Shaders', 'NVSE']);
  console.log(zip);
}
