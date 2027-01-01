// How the map looks: a picture through a microscope. Colours are light, not display values, until `show_f`. Sizes are in points, y down;
// angles and lighting are y up.
struct Frame { size: vec2f, scale: f32, srgb: f32, map: vec2f, zoom: f32, detail: f32,
  optics: f32, rims: f32, grown: f32,
  // 1 while drawing what's out of focus, and how wide a point gets there.
  below: f32, blur: f32,
  // How far the lamp's iris is still shut, and how much of the picture from before is left.
  shut: f32, left: f32,
  // The shape of the cells: round at 0, rectangles at -1 and a tissue at 1.
  form: f32,
  // Where the line under the pointer swells, and how much.
  probe: vec4f }
struct Cell { at: vec2f, r: f32, open: f32, phase: f32, turn: f32, base: f32, alpha: f32, fill: u32, flags: u32,
  port: u32, ports: u32, blob: u32, blobs: u32, heat: f32, git: u32,
  // Light in its wall: colour and strength, where it is, how much is done, and how many go around.
  work: u32, turned: f32, part: f32, many: f32,
  // Its straight sides in `kernels`, and its sockets and bumps after those, each with how many in the top byte. Then half of
  // how wide and high it is.
  side: u32, dents: u32, ext: vec2f }
struct Wire { a: vec2f, b: vec2f, c: vec2f, d: vec2f, bow: vec2f, width: f32, alpha: f32, tint0: u32, tint1: u32, glow: f32, grow: f32,
  // For a piece of a longer line: where on it that starts, how much of it that is, and how long all of it is.
  begin: f32, span: f32, whole: f32, pad: f32 }
struct Mark { at: vec2f, size: f32, alpha: f32, icon: u32, tint: u32, wide: f32, sunk: f32 }
struct Tile { low: vec2f, high: vec2f, mid: vec2f, span: vec2f, first: u32, count: u32, tint: u32, pad: u32 }
// How far the objective is turned away from focus, how far all of it is out of focus, and whether there are
// captions at the top and bottom. Then the width of each panel and how much of it is there.
// Then slips of glass: where one is and its size, how much of it is there and how round its corners are.
struct Glass { mix_: vec4f, side: vec4f, card: vec4f, card_: vec4f, sheet: vec4f, tip: vec4f, both: vec4f }
@group(0) @binding(0) var<uniform> frame: Frame;
@group(0) @binding(1) var<storage, read> cells: array<Cell>;
@group(0) @binding(2) var<storage, read> wires: array<Wire>;
@group(0) @binding(3) var<storage, read> marks: array<Mark>;
@group(0) @binding(4) var<storage, read> shapes: array<vec4f>;
@group(0) @binding(5) var<storage, read> kernels: array<vec4f>;
@group(0) @binding(6) var<storage, read> tiles: array<Tile>;
@group(0) @binding(7) var<storage, read> ids: array<u32>;
@group(0) @binding(8) var specimen: texture_2d<f32>;
@group(0) @binding(9) var tissue: texture_2d<f32>;
@group(0) @binding(10) var icons: texture_2d<f32>;
@group(0) @binding(11) var round_: sampler;
@group(0) @binding(12) var flat_: sampler;
@group(1) @binding(0) var scene: texture_2d<f32>;
@group(1) @binding(1) var soft_: texture_2d<f32>;
@group(1) @binding(2) var<uniform> glass: Glass;
@group(1) @binding(3) var rough: texture_2d<f32>;

fn light(v: vec3f) -> vec3f { return select(pow((v + 0.055) / 1.055, vec3f(2.4)), v / 12.92, v <= vec3f(0.04045)); }
fn shown(v: vec3f) -> vec3f { return select(1.055 * pow(max(v, vec3f(0.0)), vec3f(1.0 / 2.4)) - 0.055, v * 12.92, v <= vec3f(0.0031308)); }
fn hex(c: u32) -> vec3f { return light(vec3f(f32((c >> 16u) & 255u), f32((c >> 8u) & 255u), f32(c & 255u)) / 255.0); }
fn clip(p: vec2f) -> vec4f { return vec4f(p.x / frame.size.x * 2.0 - 1.0, 1.0 - p.y / frame.size.y * 2.0, 0.0, 1.0); }
fn corner(i: u32) -> vec2f { return vec2f(f32((0x32u >> i) & 1u), f32((0x2cu >> i) & 1u)) * 2.0 - 1.0; }
fn steps(a: f32, b: f32, x: f32) -> f32 { let t = clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3.0 - 2.0 * t); }
fn band(a: f32, b: f32, x: f32, soft: f32) -> f32 { return steps(a - soft, a + soft, x) * (1.0 - steps(b - soft, b + soft, x)); }

// Everything is in two planes at once, and what goes from one to the other gets fainter here as it
// appears there. `faint` is how little it matters now, and `dip` how far this part of it hangs down.
fn plane(alpha: f32, sunk: f32, faint: f32, dip: f32) -> f32 {
  if (frame.below > 0.5) { return alpha * (sunk * (1.0 - 0.73 * faint) + (1.0 - sunk) * dip * 0.66); }
  return alpha * (1.0 - sunk) * (1.0 - dip); }
fn top(v: u32) -> f32 { return f32(v >> 24u) / 255.0; }
fn cell_plane(c: Cell) -> f32 { return plane(c.alpha, top(c.flags), top(c.git), 0.0); }

@vertex fn full_v(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  return vec4f(f32((i << 1u) & 2u) * 2.0 - 1.0, f32(i & 2u) * 2.0 - 1.0, 0.0, 1.0); }

// The dish: soft pools of colour over a faint grid of dots.
fn pool(under: vec3f, q: vec2f, at: vec2f, near: vec4f, far: vec4f, end: f32) -> vec3f {
  let reach = max(at, 1.0 - at) * 1.41421356;
  let t = clamp(length((q - at) / reach) / end, 0.0, 1.0);
  let c = mix(vec4f(near.rgb * near.a, near.a), vec4f(far.rgb * far.a, far.a), t);
  return under * (1.0 - c.a) + c.rgb; }
@fragment fn ground_f(@builtin(position) at: vec4f) -> @location(0) vec4f {
  let p = at.xy / frame.scale; let q = p / frame.map;
  let dot_ = 1.0 - clamp((length(fract((p - frame.map * 0.5) / 20.0 + 0.5) * 20.0 - 10.0) - 1.0) / 0.15, 0.0, 1.0);
  var c = mix(vec3f(11.0, 15.0, 17.0), vec3f(119.0, 122.0, 155.0), dot_ * 0.045) / 255.0;
  c = pool(c, q, vec2f(0.48), vec4f(vec3f(36.0, 44.0, 64.0) / 255.0, 0.4), vec4f(vec3f(9.0, 14.0, 24.0) / 255.0, 1.0), 0.84);
  c = pool(c, q, vec2f(0.68, 0.71), vec4f(vec3f(66.0, 66.0, 92.0) / 255.0, 0.12), vec4f(0.0), 0.48);
  c = pool(c, q, vec2f(0.36, 0.24), vec4f(vec3f(56.0, 100.0, 108.0) / 255.0, 0.12), vec4f(0.0), 0.56);
  return vec4f(light(c), 1.0); }

// The membrane around a cluster: every project adds to a field by how far away it is, in the shape it has now, and the
// skin is where that reaches one.
struct TileOut { @builtin(position) pos: vec4f, @location(0) p: vec2f, @location(1) @interpolate(flat) i: u32 }
@vertex fn tile_v(@builtin(vertex_index) v: u32, @builtin(instance_index) i: u32) -> TileOut {
  let t = tiles[i]; let p = mix(t.low, t.high, corner(v) * 0.5 + 0.5);
  return TileOut(clip(p), p, i); }
@fragment fn tile_f(in: TileOut) -> @location(0) vec4f {
  let t = tiles[in.i]; let reach = 18.0 * frame.zoom;
  var field = 0.0; var sunk = 0.0; let form = abs(frame.form);
  for (var k = 0u; k < t.count; k++) {
    let at = t.pad + ids[t.first + k] * 2u;
    let n = kernels[at]; let more = kernels[at + 1u]; let p = in.p - n.xy; let wide = n.z * more.w + max(more.z, 0.0) + reach;
    if (abs(p.x) > wide || abs(p.y) > wide) { continue; }
    let sides = u32(n.w); let own = (n.w - f32(sides)) / 0.999; var off = length(p) - n.z;
    if (sides > 0u && form > 0.0) {
      // How far beyond its sides. Round corners don't have to be exact this far out, but without any kink.
      let first = u32(more.x); let soft = more.y * n.z; var most = -1.0e6; var sum = 0.0;
      for (var i = 0u; i < sides; i++) {
        let s = kernels[first + i]; let d = dot(p, s.xy) - s.z * n.z + soft; most = max(most, d);
        let part = max(d, 0.0) / wide; sum += part * part * part * part;
      }
      off = mix(off, select(most, sqrt(sqrt(sum)) * wide, most > 0.0) - soft, form);
    }
    // This deep inside one, no other changes anything any more. That's most of the picture.
    if (more.z - off > 20.0) { field = pow(1.0 + 20.0 / reach, 3.0); sunk = field * own; break; }
    let d = max(0.0, 1.0 - (off - more.z) / reach);
    field += d * d * d; sunk += d * d * d * own;
  }
  sunk = sunk / max(field, 0.0001);
  let inset = (pow(field, 1.0 / 3.0) - 1.0) * reach;
  let slope = fwidth(inset);
  let soft = clamp(slope * 0.58, 0.26, 0.9);
  let at = (in.p - t.mid) / t.span;
  let lit = steps(0.0, 1.0, 0.53 - at.y * 0.7 - at.x * 0.3);
  let tint = hex(t.tint);
  let rim = mix(mix(hex(0x93a8bdu), hex(0xe5f1ffu), lit), tint, 0.24);
  // Where two skins are about to merge the field is flat and has no edge to light.
  let clear_ = steps(0.06, 0.23, slope);
  let bright = band(-0.54, 0.54, inset, soft) * (lit * 0.33 + 0.42) * (frame.detail * 0.3 + 0.7) * clear_;
  let detail = frame.detail * clear_ * frame.rims;
  let dark = band(0.65, 1.9, inset, soft) * 0.38 * detail;
  let back = band(2.05, 3.35, inset, soft) * (lit * 0.2 + 0.12) * detail;
  let sheen = steps(2.6, 5.0, inset) * (1.0 - steps(4.0, 19.0, inset)) * (lit * 0.095 + 0.11) * detail;
  let fill = steps(0.0, 1.0, inset) * (lit * 0.07 + 0.075);
  // A faint light around it, strongest right at the skin.
  let near = clamp(1.0 + inset / reach, 0.0, 1.0);
  let halo = near * near * near * 0.025 * (1.0 - steps(-1.0, 0.0, inset)) * clear_;
  let a = bright + dark + back + sheen + fill + halo;
  let c = rim * (bright + back * 0.64) + hex(0x080d15u) * dark + hex(0x8ba1b6u) * sheen + mix(hex(0x243447u), tint, 0.22) * fill + tint * halo;
  return vec4f(c / max(a, 0.0001), plane(clamp(a, 0.0, 1.0), sunk, sunk, 0.0)); }

// How far inside a cell with straight sides a point is, in units of its radius. `inside_by` in form.blood is the same.
// Further out than `beyond` nobody sees the corners, and then it's only about right.
fn sided(first: u32, n: u32, p: vec2f, soft: f32, beyond: f32) -> f32 {
  var most = -1.0e6; var o = vec2f(0.0);
  for (var k = 0u; k < n; k++) { let s = kernels[first + k]; let d = dot(p, vec2f(s.x, -s.y)) - s.z + soft; if (d > most) { most = d; o = s.xy; } }
  if (most <= 0.0 || most - soft > beyond) { return soft - most; }
  // The side it's furthest beyond is the nearest one, so what counts is how far along that it is from there.
  var low = -1.0e6; var high = 1.0e6;
  for (var k = 0u; k < n; k++) {
    let s = kernels[first + k]; let d = dot(p, vec2f(s.x, -s.y)) - s.z + soft;
    let across = s.y * o.x - s.x * o.y; let to = (most * dot(o, s.xy) - d) / select(across, 1.0, abs(across) < 0.0001);
    if (across > 0.0001) { high = min(high, to); } else if (across < -0.0001) { low = max(low, to); }
  }
  if (low <= high) { return soft - length(vec2f(most, clamp(0.0, low, high))); }
  // It's one that round corners leave out, which is rare. Then any two can have the corner that counts.
  var far = most;
  for (var i = 0u; i < n; i++) {
    let q = kernels[first + i]; let one = dot(p, vec2f(q.x, -q.y)) - q.z + soft;
    if (one <= 0.0) { continue; }
    for (var k = 0u; k < n; k++) {
      let s = kernels[first + k]; let d = dot(p, vec2f(s.x, -s.y)) - s.z + soft; let turn = dot(q.xy, s.xy);
      if (d > one * turn && one > d * turn && abs(turn) < 0.9999) { far = max(far, sqrt((one * one + d * d - 2.0 * one * d * turn) / (1.0 - turn * turn))); }
    }
  }
  return soft - far; }

// How far outside of a cell there can still be something of its line, with straight sides and round.
const OUTSIDE = 8.0;
const AROUND = 4.0;
// A round one is drawn as a fan of this many parts.
const PARTS = 12u;
// This far inside its outline a cell surely covers what's below it.
const INSIDE = 6.0;
struct CellOut { @builtin(position) pos: vec4f, @location(0) p: vec2f, @location(1) @interpolate(flat) i: u32 }
// Later cells are on top of earlier ones, and all of them on top of what has no depth.
fn placed(q: vec2f, i: u32) -> vec4f { return vec4f(clip(q).xy, f32(min(i, 65534u) + 1u) / 65536.0, 1.0); }
fn outline(c: Cell, angle: f32) -> f32 {
  let a = angle - c.turn;
  return c.r * (c.base + 0.045 * cos(3.0 * a + c.phase) + 0.026 * sin(2.0 * a - c.phase) + 0.012 * cos(5.0 * a + c.phase)); }
fn softness(c: Cell) -> f32 { return select(mix(0.55, 0.19, c.open), mix(0.16, 0.10, c.open), frame.form < 0.0); }
// How deep the sockets in straight sides can get, and how high the bumps. Ones that overlap add up.
fn depths(c: Cell) -> vec2f {
  let n = c.dents >> 24u; let first = c.dents & 0xffffffu; var most = vec2f(0.0);
  for (var k = 0u; k < n; k++) {
    let s = kernels[first + k * 2u]; var sum = vec2f(0.0);
    for (var m = 0u; m < n; m++) {
      let o = kernels[first + m * 2u];
      if (n > 24u || distance(o.xy, s.xy) < (o.z + s.z) * 3.2) { sum += max(vec2f(o.w, -o.w), vec2f(0.0)); }
    }
    most = max(most, sum);
  }
  return most * c.r; }
// A corner of a round cell's fan, y up: past everything of its outline up to the next corners, or within all of it.
fn round_corner(c: Cell, v: u32, within: bool) -> vec2f {
  if (v % 3u == 0u) { return vec2f(0.0); }
  let angle = f32(v / 3u + v % 3u - 1u) / f32(PARTS) * 6.2831853;
  var high = 0.0; var low = 1.0e9;
  for (var k = 0; k < 9; k++) { let far = outline(c, angle + f32(k - 4) * 0.1308997); high = max(high, far); low = min(low, far); }
  var bump = 0.0; var socket = 0.0;
  for (var k = 0u; k < c.ports; k++) {
    let s = shapes[c.port + k]; let d = angle - s.x;
    if (abs(d - 6.2831853 * round(d / 6.2831853)) < 0.5236 + s.y * 1.07) { bump = max(bump, -s.z * c.r); socket = max(socket, s.z * c.r); }
  }
  // Between the places it looks at, the outline can go this much further.
  let between = 0.002 * c.r;
  let far = select((high + bump + between + AROUND) / cos(3.14159265 / f32(PARTS)), max(0.0, low - socket - between - INSIDE), within);
  return vec2f(cos(angle), sin(angle)) * far; }
// Where sides `k` and the next one meet when both are moved by `by`, y down and in units of the radius.
fn meeting(first: u32, n: u32, k: u32, by: f32) -> vec2f {
  let a = kernels[first + k]; let b = kernels[first + (k + 1u) % n]; let far = vec2f(a.z, b.z) + by; let across = a.x * b.y - b.x * a.y;
  return vec2f(far.x * b.y - far.y * a.y, a.x * far.y - b.x * far.x) / select(across, 1.0, abs(across) < 0.00001); }
@vertex fn cell_v(@builtin(vertex_index) v: u32, @builtin(instance_index) i: u32) -> CellOut {
  // Nothing to draw where it isn't in this plane at all.
  let c = cells[i]; let there = select(0.0, 1.0, cell_plane(c) > 0.003); let n = c.side >> 24u; var q = vec2f(0.0);
  // Drawn as what it is, as most of a box around it would be empty.
  if (abs(frame.form) >= 1.0 && n >= 3u) {
    let t = v / 3u; if (t + 2u >= n) { return CellOut(vec4f(0.0), vec2f(0.0), i); }
    // With room for its line, and for bumps.
    q = meeting(c.side & 0xffffffu, n, select(0u, t + v % 3u, v % 3u > 0u), (OUTSIDE + depths(c).y) / max(c.r, 0.001)) * c.r;
  } else if ((n == 0u || frame.form == 0.0) && c.r > 10.0) {
    if (v >= PARTS * 3u) { return CellOut(vec4f(0.0), vec2f(0.0), i); }
    q = round_corner(c, v, false) * vec2f(1.0, -1.0);
  } else { q = corner(min(v, 5u)) * (max(vec2f(c.r), c.ext) * 1.16 + 3.0); }
  q *= there;
  return CellOut(placed(c.at + q, i), vec2f(q.x, -q.y), i); }
// Only the part of a cell that hides all below it. Drawn first and without colour, so nothing is worked out that's covered later.
@vertex fn hide_v(@builtin(vertex_index) v: u32, @builtin(instance_index) i: u32) -> @builtin(position) vec4f {
  let c = cells[i]; let n = c.side >> 24u; let none = vec4f(0.0);
  if (cell_plane(c) < 0.999 || c.r < 16.0) { return none; }
  if (n == 0u || frame.form == 0.0) {
    if (v >= PARTS * 3u) { return none; }
    return placed(c.at + round_corner(c, v, true) * vec2f(1.0, -1.0), i);
  }
  let t = v / 3u; if (abs(frame.form) < 1.0 || n < 3u || t + 2u >= n) { return none; }
  // Every corner is within the outline, and that bulges outwards everywhere, so what's between them is as well.
  let first = c.side & 0xffffffu; let soft = softness(c); let less = (INSIDE + depths(c).x) / c.r; let in_ = max(soft, less);
  for (var k = 0u; k < n; k++) { if (kernels[first + k].z <= in_) { return none; } }
  let k = select(0u, t + v % 3u, v % 3u > 0u); var q = meeting(first, n, k, -in_);
  // Where round corners leave out a side, two others are what counts there.
  var part = 1.0;
  for (var m = 0u; m < n; m++) { let s = kernels[first + m]; let d = dot(q, s.xy); if (d > s.z - in_) { part = min(part, (s.z - in_) / d); } }
  q *= part;
  let out = kernels[first + k].xy + kernels[first + (k + 1u) % n].xy;
  q += out / max(length(out), 0.0001) * max(0.0, soft - less) * 0.98;
  return placed(c.at + q * c.r, i); }
@fragment fn hide_f() {}
@fragment fn cell_f(in: CellOut) -> @location(0) vec4f {
  let c = cells[in.i]; let r = c.r; let p = in.p; let far = length(p); let seed = c.phase / 6.2831853;
  let angle = atan2(p.y, p.x);
  var hull = outline(c, angle);
  // Sockets where wires leave, bumps where they arrive.
  var deep = 0.0; var gate = 0.0; var gate_tint = vec3f(0.0); var mouth = 1.0;
  for (var k = 0u; k < c.ports; k++) {
    let s = shapes[c.port + k]; let d = angle - s.x; let off = d - 6.2831853 * round(d / 6.2831853);
    let side = select(select(1.05, 0.98, off < 0.0), 1.07, s.w > 0.5);
    let t = abs(off) / (s.y * side);
    if (t < 1.0) {
      let shoulder = min(1.0, (1.0 - t) / 0.2);
      let inset = s.z * r * (sqrt(1.0 - 0.64 * t * t) - 0.6) / 0.4 * shoulder * shoulder * (3.0 - 2.0 * shoulder);
      if (abs(inset) > abs(deep)) { deep = inset; }
      if (t < 0.86) { gate = 1.0; gate_tint = select(hex(0xa8caffu), hex(0xa4ead2u), s.w > 0.5); }
      if (t < 0.135) { mouth = 0.0; }
    }
  }
  hull -= deep;
  // Between round and straight sides, which have sockets of their own.
  let much = select(0.0, abs(frame.form), (c.side >> 24u) > 0u);
  var d = hull - far;
  if (much > 0.0) {
    let u = p / max(r, 0.001);
    var flat = sided(c.side & 0xffffffu, c.side >> 24u, u, softness(c), OUTSIDE / max(r, 0.001) + select(0.0, 0.1, (c.dents >> 24u) > 0u)) * r;
    if (much > 0.5) { gate = 0.0; mouth = 1.0; }
    var cut = 0.0; let first = c.dents & 0xffffffu;
    for (var k = 0u; k < (c.dents >> 24u); k++) {
      // Further in than that it changes nothing, and that's most of a cell.
      let s = kernels[first + k * 2u]; if (abs(flat) > s.z * r * 3.0) { continue; }
      let n = kernels[first + k * 2u + 1u]; let o = u - s.xy;
      let t = abs(dot(o, vec2f(-n.y, n.x))) / (s.z * 1.05);
      // Only right at the edge, so nothing else changes further in. Ones that overlap add up, as anything else has a step.
      let here = 1.0 - steps(1.5, 3.0, abs(dot(o, n.xy)) / s.z);
      if (t < 1.0 && here > 0.0) {
        let shoulder = min(1.0, (1.0 - t) / 0.2);
        cut += s.w * r * here * (sqrt(1.0 - 0.64 * t * t) - 0.6) / 0.4 * shoulder * shoulder * (3.0 - 2.0 * shoulder);
        if (much > 0.5 && abs(dot(o, n.xy)) < s.z * 2.0) {
          if (t < 0.86) { gate = 1.0; gate_tint = select(hex(0xa8caffu), hex(0xa4ead2u), n.z > 0.5); }
          if (t < 0.135) { mouth = 0.0; }
        }
      }
    }
    flat -= cut * max(0.0, much * 2.0 - 1.0);
    d = mix(d, flat, much);
  }
  let g = vec2f(dpdx(d), -dpdy(d)); let steep = max(length(g) * frame.scale, 0.5);
  let near = d / steep;
  let cover = clamp(near * frame.scale + 0.5, 0.0, 1.0);
  let soft = clamp(fwidth(d) * 0.58, 0.26, 0.9);
  // No line is wider than that, so further out there's nothing to see.
  if (d < 1.0 - OUTSIDE) { return vec4f(0.0); }
  // Pigment is thin in a real specimen.
  let full = hex(c.fill); let tint_ = mix(vec3f(dot(full, vec3f(0.2126, 0.7152, 0.0722))) * vec3f(0.94, 1.02, 1.10), full, 0.66);
  let picked = f32((c.flags >> 16u) & 255u) / 255.0; let hot = f32((c.flags >> 8u) & 255u) / 255.0; let mine = f32((c.flags >> 2u) & 1u);
  let closed = 1.0 - c.open;
  let tint = mix(tint_, hex(0xfff0bbu), 0.035 * picked);
  let pale = hex(0xbdeafbu);
  let q = p / max(r, 0.001);
  // The same for what goes by the whole cell, however long it is.
  let whole = mix(q, p / max(max(c.ext, vec2f(r)), vec2f(0.001)), much);

  // One nucleus per checkout, seen through the body.
  var inner = vec4f(0.0);
  for (var k = 0u; k < c.blobs; k++) {
    let b = shapes[c.blob + k]; let u = (p / r - b.xy) / (b.z * 1.16) / vec2f(1.0, 0.92);
    if (dot(u, u) < 2.0) {
      let grain = textureSampleLevel(specimen, round_, u * 0.18 + seed * 37.0 * 0.37, max(0.0, log2(256.0 * 0.18 / max(b.z * r * 1.16 * frame.scale, 1.0)))).rgb - 0.502;
      let away = length(u) + u.x * u.y * 0.24 + grain.y * 0.4;
      let edge = 1.0 - steps(0.67, 0.91, away); let sheen = steps(0.56, 0.84, away) * edge;
      let body = mix(tint_, pale, select(0.29, 0.38, c.blobs > 1u));
      let col = mix(body * (grain.x * 2.0 + 0.58), pale, clamp(sheen * 0.88, 0.0, 1.0));
      let al = edge * 0.43 * steps(3.0, 10.0, b.z * r) * closed;
      inner = vec4f(col * al + inner.rgb * (1.0 - al), al + inner.a * (1.0 - al));
    }
  }
  let detail = frame.detail * frame.rims;
  let lit = steps(-34.0, 34.0, dot(whole * 32.0, vec2f(-0.56, 0.83)));
  let fall = (1.0 - steps(0.0, 18.0, d)) * detail;
  let surface = mix(tint * mix(0.81, 1.15, lit), pale, fall * (lit * 0.07 + 0.026));
  var col = surface * (1.0 - inner.a) + inner.rgb;
  col = mix(col * (1.0 - band(0.65, 1.9, d, soft) * detail * 0.42), mix(tint, pale, 0.4), band(2.05, 3.35, d, soft) * detail * 0.53);

  // Relief as in phase contrast: grain in the body, one light for the whole outline.
  let power = frame.optics / 0.75 * steps(4.0, 15.0, r) * (1.0 - 0.6 * c.open);
  let gu = q * 0.38 + vec2f(0.38197, 0.75488) * seed * 97.0;
  let level = max(0.0, log2(256.0 * 0.38 / max(r * frame.scale, 1.0)));
  let grain = textureSampleLevel(specimen, round_, gu, level).rgb - 0.502;
  let resolved = steps(5.0, 28.0, r);
  let gain = resolved * (1.0 - steps(740.0, 1800.0, r)) * (1.0 - steps(0.14, 0.64, d / max(r, 1.0)) * 0.68) * power * 0.55;
  let density = grain.x * 0.94 + grain.y * 0.48 - grain.z * 0.33;
  let body = col * (density * gain + 1.0) + vec3f(0.14, 0.26, 0.27) * max(grain.x, 0.0) * gain;
  col = body;
  if (d < 42.0 && d > -1.0) {
    let shear = clamp(dot(g, vec2f(0.606, -0.795)) / max(length(g), 0.0001), -1.0, 1.0);
    let edge = 1.0 - steps(0.0, 14.0, d); let lip = steps(0.0, 1.8, d) * (1.0 - steps(2.0, 4.5, d));
    let shoulder = 1.0 - steps(0.0, 3.8, abs(d - 5.4));
    let up = max(shear, 0.0); let down = max(-shear, 0.0);
    let relief = lip * (up * 0.47 + steps(0.84, 1.0, up) * 0.24 + 0.045) + edge * up * 0.17;
    let trough = edge * down * 0.64 + shoulder * up * 0.42;
    let answer = vec3f(0.58, 0.91, 1.0) * relief + vec3f(0.96, 0.56, 0.28) * shoulder * down * 0.16 * resolved - body * trough;
    col = body + answer * power * (resolved * 0.78 + 0.22);
  }
  // Git, as fluorescent spots: uncommitted, ahead and behind. Close up they turn into signs.
  let marks_ = vec3f(f32(c.git & 255u), f32((c.git >> 8u) & 255u), f32((c.git >> 16u) & 255u)) / 255.0 * closed;
  if ((c.git & 0xffffffu) != 0u) {
    col = spot(col, q - vec2f(-0.54, 0.48), marks_.x, hex(0xf4a8bau), 0.0, r);
    col = spot(col, q - vec2f(0.54, 0.48), marks_.y, hex(0xf7d17fu), 1.0, r);
    col = spot(col, q - vec2f(0.54, -0.48), marks_.z, hex(0x86cee5u), -1.0, r);
  }
  // How near the edge it is: 1 right there.
  let rimward = mix(length(q), 1.0 - d / max(r, 0.001), much);
  // The user's own projects glow green at the bottom.
  if (mine > 0.0) {
    let limb = steps(0.64, 0.94, rimward);
    col = mix(col, vec3f(0.46, 0.94, 0.14), steps(0.13, 0.78, -whole.y) * (limb * 0.30 + 0.05) * closed);
  }
  // Growth is a colony spreading from one side, shrinking a glow at the rim.
  if (c.heat != 0.0) {
    let mask = steps(0.0, 2.0, d) * steps(0.22, 0.60, length(whole)) * mix(0.8, 0.20, c.open);
    if (c.heat > 0.0) {
      let axis = vec2f(cos(seed * 240.0), sin(seed * 240.0));
      let u = vec2f(dot(whole, axis), dot(whole, vec2f(-axis.y, axis.x)));
      let plate = textureSampleLevel(tissue, flat_, u * 0.5 + 0.5, max(0.0, log2(160.0 / max(r * frame.scale, 1.0))));
      let front = steps(0.2, 0.65, u.x + plate.a * 0.22);
      let pigment = mix(vec3f(0.48, 0.035, 0.029), vec3f(1.0, 0.43, 0.072), plate.a * 0.72 + front * 0.26);
      let stain = mix(pigment, vec3f(0.065, 0.006, 0.046), plate.b * 0.92) + vec3f(0.34, 0.17, 0.088) * plate.g;
      col = mix(col, stain, front * mask * sqrt(c.heat));
    } else {
      col = mix(col, hex(0x93c7ffu) * (steps(0.38, 1.0, rimward) * 0.40 + 0.12), mask * -c.heat * 0.82);
    }
  }
  // An open cell is a darker floor for what's in it.
  col = mix(col, col * 0.62, c.open) + hot * vec3f(0.022, 0.03, 0.034);
  // The outline, brighter where the light falls on it.
  // Never below 0: right across from the light, some graphics chips round the cosine to a bit less than -1, and that has no power.
  let glint = pow(max(cos(angle - 2.17) * 0.5 + 0.5, 0.0), 1.35);
  let stroke = mix(mix(tint_, hex(0xc7d4e4u), 0.3), hex(0xfff0bbu), picked);
  var rim = mix(mix(mix(stroke, hex(0x52728du), (1.0 - glint) * 0.26), pale, glint * 0.59), mix(stroke, pale, glint * 0.16), picked);
  rim = mix(rim, mix(gate_tint, pale, glint * 0.16), gate);
  var half_ = mix(0.56, 0.72, picked) + hot * 0.2;
  if ((c.git & 0xffffffu) != 0u) {
    for (var k = 0u; k < 3u; k++) {
      let to = select(select(0.76, 0.24, k == 1u), -0.24, k == 2u) * 3.14159265;
      let off = angle - to; let turn_ = off - 6.2831853 * round(off / 6.2831853);
      let on = marks_[k] * (1.0 - steps(0.56, 0.76, abs(turn_)));
      rim = mix(rim, select(select(hex(0xf4a8bau), hex(0xf7d17fu), k == 1u), hex(0x86cee5u), k == 2u) * 1.25, min(1.0, on * 1.6));
      half_ += on * 0.9;
    }
  }
  // Something runs in there: light that goes around in the wall, or fills it as far as it has come.
  var toil = vec3f(0.0);
  if (c.work > 0x00ffffffu) {
    let ink = hex(c.work & 0xffffffu); let much = f32(c.work >> 24u) / 255.0;
    // From the top, clockwise.
    let way = fract((1.5707963 - angle) / 6.2831853);
    var on = 0.0;
    if (c.part >= 0.0) { on = 1.0 - steps(c.part - 0.004, c.part + 0.004, way); on = max(on, f32(c.part >= 1.0)); }
    let many = clamp(c.many, 1.0, 3.0);
    let run = fract((way - c.turned / 6.2831853) * many);
    // Bright in front, with a tail behind it.
    if (c.part < 1.0) { on = max(on * 0.62, pow(steps(0.45, 0.985, run) * (1.0 - steps(0.985, 1.0, run)), 1.6)); }
    let thin = 1.0 - steps(0.0, 1.0, max(d, 0.0) / clamp(r * 0.16, 5.0, 26.0));
    toil = ink * on * much;
    col += toil * thin * thin * mix(0.16, 0.42, steps(14.0, 70.0, r));
    rim = mix(rim, ink * 1.15 + 0.06, on * much * 0.92);
    half_ += on * much * mix(0.5, 1.2, steps(14.0, 70.0, r));
  }
  let line = clamp((half_ - abs(near)) * frame.scale + 0.5, 0.0, 1.0) * mouth * steps(0.8, 4.0, r);
  let al = max(cover, line);
  return vec4f(mix(col, rim, line), al * cell_plane(c)); }

fn spot(under: vec3f, o: vec2f, strength: f32, tint: vec3f, way: f32, r: f32) -> vec3f {
  if (strength <= 0.001) { return under; }
  let d = length(o); let detail = steps(25.0, 45.0, r); let q = o * max(r, 44.0);
  let line = select(max(abs(q.y - q.x) * 0.707, abs(q.y + q.x) * 0.707 - 3.6), max(abs(q.y * way - 2.5 + abs(q.x)) * 0.707, abs(q.x) - 3.6), way != 0.0);
  let c = under + tint * ((1.0 - steps(0.0, 0.62, d)) * 0.53 + (1.0 - steps(0.0, 0.12, d - strength * 0.25)) * mix(0.95, 0.22, detail)) * strength * mix(0.30, 0.8, detail);
  return mix(c, tint * 1.3, detail * (1.0 - steps(0.65, 1.65, line)) * min(1.0, strength * 4.0)); }

struct WireOut { @builtin(position) pos: vec4f, @location(0) side: vec2f, @location(1) t: f32, @location(2) @interpolate(flat) i: u32 }
fn on_curve(w: Wire, t: f32) -> vec2f {
  let u = 1.0 - t; let k = u * t;
  return u * u * u * w.a + 3.0 * u * u * t * w.b + 3.0 * u * t * t * w.c + t * t * t * w.d + w.bow * 16.0 * k * k; }
@vertex fn wire_v(@builtin(vertex_index) v: u32, @builtin(instance_index) i: u32) -> WireOut {
  let w = wires[i];
  if (w.pad > 1.5) { return WireOut(vec4f(2.0, 2.0, 0.0, 1.0), vec2f(0.0), 0.0, i); }
  if (w.pad > 0.5) { return WireOut(clip(mix(w.a, w.d, vec2f(f32(min(v / 2u, 1u)), f32(v & 1u)))), vec2f(0.0), 0.0, i); }
  let half_ = (w.width * 0.5 + 2.0 + select(0.0, 6.0, w.pad < -0.5)) * select(0.0, 1.0, plane(1.0, top(w.tint0), top(w.tint0), top(w.tint1) * frame.below) > 0.003);
  if (all(w.a == w.d)) {
    // A dot: the strip's first four corners, then nothing.
    let q = vec2f(f32(min(v / 2u, 1u)) * 2.0 - 1.0, f32(v & 1u) * 2.0 - 1.0) * half_;
    return WireOut(clip(w.a + q), q, 0.0, i);
  }
  let t = f32(v / 2u) / 40.0; let s = f32(v & 1u) * 2.0 - 1.0;
  let d = on_curve(w, min(1.0, t + 0.01)) - on_curve(w, max(0.0, t - 0.01));
  let n = vec2f(-d.y, d.x) / max(length(d), 0.0001);
  return WireOut(clip(on_curve(w, t) + n * s * half_), vec2f(s * half_, 0.0), t, i); }
// Two shapes that flow into each other when they're closer than k.
fn joined(a: f32, b: f32, k: f32) -> f32 { let h = max(k - abs(a - b), 0.0) / k; return min(a, b) - h * h * h * k / 6.0; }
// Drops: dark inside, with a rim, a bit of light around them and a bright core, all of them flowing together.
fn drops(w: Wire, first: u32, p: vec2f) -> vec4f {
  var edge = 1000.0; var core = 1000.0;
  for (var k = 0u; k < u32(w.span); k++) {
    let o = wires[first + k]; let far = distance(p, o.a);
    edge = joined(edge, far - o.b.x, 26.0); core = joined(core, far - o.b.y, 9.0);
  }
  let s = frame.scale;
  let rim = clamp((0.9 - abs(edge)) * s + 0.5, 0.0, 1.0);
  let inside = clamp(-edge * s + 0.5, 0.0, 1.0);
  let white = clamp(-core * s + 0.5, 0.0, 1.0);
  let near = (1.0 - steps(0.0, 9.0, edge)) * 0.2 * (1.0 - inside);
  let dark = max(inside, 1.0 - steps(0.0, 2.5, edge)) * 0.6;
  var c = hex(0x071013u); var a = dark;
  c = mix(c, hex(w.tint0), near / max(near + a * (1.0 - near), 0.001)); a = near + a * (1.0 - near);
  c = mix(c, hex(w.tint0), rim / max(rim + a * (1.0 - rim), 0.001)); a = rim + a * (1.0 - rim);
  c = mix(c, vec3f(1.0), white / max(white + a * (1.0 - white), 0.001)); a = white + a * (1.0 - white);
  return vec4f(c, a); }
@fragment fn wire_f(in: WireOut) -> @location(0) vec4f {
  let w = wires[in.i];
  if (w.pad > 0.5) { let c = drops(w, in.i + 1u, in.pos.xy / frame.scale); return vec4f(c.rgb, plane(c.a * w.alpha, 0.0, 0.0, 0.0)); }
  var there = 1.0; var tip = 0.0;
  let at = select(in.t, (w.begin + in.t * w.span) / max(w.whole, 0.001), w.whole > 0.0);
  if (w.grow >= 0.0 && frame.grown < 1.0) {
    // Growing lines cross about one screen in the first half of their time and speed up after that,
    // with a bright tip in front.
    let back = w.grow >= 2.0; let delay = select(w.grow, w.grow - 2.0, back);
    let part = clamp((frame.grown - delay) / (1.0 - delay), 0.0, 1.0);
    let far = select((length(w.d - w.a) + length(w.b - w.a) + length(w.c - w.b) + length(w.d - w.c)) * 0.5, w.whole, w.whole > 0.0);
    let travel = part / (part + (1.0 - part) * max(1.0, far / 460.0));
    let left = (travel - select(at, 1.0 - at, back)) * far;
    there = steps(-1.0, 1.0, left) * steps(0.0, 0.07, part);
    tip = there * (1.0 - steps(2.0, 13.0, left)) * (1.0 - steps(0.8, 1.0, travel));
    there *= mix(0.52, 1.0, steps(0.08, 0.7, part));
  }
  let swell = select(0.0, (1.0 - steps(0.0, 34.0, distance(in.pos.xy / frame.scale, frame.probe.xy))) * frame.probe.z, w.pad < -0.5);
  let a = clamp((mix(w.width * 0.5, 5.0, swell) + tip * 0.95 - length(in.side)) * frame.scale + 0.5, 0.0, 1.0);
  // Away from its ends it may hang below the plane that's in focus.
  let here = in.pos.xy / frame.scale;
  let ends = select(min(distance(here, w.a), distance(here, w.d)), min(at, 1.0 - at) * w.whole, w.whole > 0.0);
  let dip = steps(10.0, 46.0, ends) * top(w.tint1) * 0.94;
  let c = mix(mix(hex(w.tint0), hex(w.tint1), in.t), hex(0xbdeafbu), w.glow);
  return vec4f(mix(c, vec3f(1.0), tip * 0.55) + vec3f(0.16, 0.61, 0.76) * frame.optics * max(tip, swell), plane(a * mix(w.alpha, 1.0, swell) * there, top(w.tint0), top(w.tint0), dip)); }

struct MarkOut { @builtin(position) pos: vec4f, @location(0) uv: vec2f, @location(1) @interpolate(flat) i: u32 }
@vertex fn mark_v(@builtin(vertex_index) v: u32, @builtin(instance_index) i: u32) -> MarkOut {
  let m = marks[i]; let q = corner(v); let n = f32(textureDimensions(icons).x / textureDimensions(icons).y);
  if (m.icon == 255u) { return MarkOut(clip(m.at + q * vec2f(m.wide, m.size) * 0.5), q * 0.5 + 0.5, i); }
  return MarkOut(clip(m.at + q * m.size * 0.5), vec2f((f32(m.icon) + q.x * 0.5 + 0.5) / n, q.y * 0.5 + 0.5), i); }
@fragment fn mark_f(in: MarkOut) -> @location(0) vec4f {
  let m = marks[in.i]; let icon = textureSample(icons, flat_, in.uv).r;
  if (m.icon == 255u) {
    // A name nobody can read from here: strokes and gaps where its letters were.
    let n = floor(in.uv.x * m.wide / 6.5);
    let ink = 0.15 + 0.85 * fract(sin(n * 12.9898 + m.wide * 7.1) * 43758.547);
    let part = plane(m.alpha * ink * (1.0 - steps(0.3 + ink * 0.2, 0.5, abs(in.uv.y - 0.5))), m.sunk, m.sunk * 0.5, 0.0);
    return vec4f(hex(m.tint), part * frame.below);
  }
  return vec4f(hex(m.tint), plane(icon * m.alpha, m.sunk, m.sunk, 0.0)); }

// A small, soft copy of the picture, for what lies under glass and for the glow of bright spots.
@fragment fn down_f(@builtin(position) at: vec4f) -> @location(0) vec4f {
  let size = vec2f(textureDimensions(scene)); let p = at.xy * 4.0;
  var c = vec3f(0.0);
  for (var k = 0u; k < 4u; k++) { c += textureSampleLevel(scene, flat_, (p + vec2f(f32(k & 1u), f32(k >> 1u)) * 2.0 - 1.0) / size, 0.0).rgb; }
  return vec4f(c * 0.25, 1.0); }
// What's left of the picture from before, over the one that takes its place. Everything after this step
// sees both, so they go out of focus as one.
@fragment fn left_f(@builtin(position) at: vec4f) -> @location(0) vec4f {
  return vec4f(textureLoad(scene, vec2i(at.xy), 0).rgb, frame.left); }
fn smear(at: vec2f, way: vec2f) -> vec4f { return vec4f(smear_all(at, way).rgb, 1.0); }
fn smear_all(at: vec2f, way: vec2f) -> vec4f {
  let size = vec2f(textureDimensions(scene));
  var c = vec4f(0.0); var sum = 0.0;
  for (var k = -7; k <= 7; k++) {
    let w = exp(-f32(k * k) / 20.0); sum += w;
    c += textureSampleLevel(scene, flat_, (at + way * f32(k) * 1.8) / size, 0.0) * w;
  }
  return c / sum; }
@fragment fn across_f(@builtin(position) at: vec4f) -> @location(0) vec4f { return smear(at.xy, vec2f(1.0, 0.0)); }
@fragment fn along_f(@builtin(position) at: vec4f) -> @location(0) vec4f { return smear(at.xy, vec2f(0.0, 1.0)); }

// The same for a layer of the ui, which is only there in places. Its light is premultiplied.
@fragment fn thin_down_f(@builtin(position) at: vec4f) -> @location(0) vec4f {
  let size = vec2f(textureDimensions(scene)); let p = at.xy * 4.0;
  var c = vec4f(0.0);
  for (var k = 0u; k < 4u; k++) { c += textureSampleLevel(scene, flat_, (p + vec2f(f32(k & 1u), f32(k >> 1u)) * 2.0 - 1.0) / size, 0.0); }
  return c * 0.25; }
@fragment fn thin_across_f(@builtin(position) at: vec4f) -> @location(0) vec4f { return smear_all(at.xy, vec2f(1.0, 0.0)); }
@fragment fn thin_along_f(@builtin(position) at: vec4f) -> @location(0) vec4f { return smear_all(at.xy, vec2f(0.0, 1.0)); }

// How much light lands `x` of the way from the middle of the disc a point turns into: more at its rim,
// as in a real objective, and nothing past it. The disc is widest in red and smallest in blue, which
// gives edges their coloured fringes.
fn ring(t: f32) -> vec3f {
  let x = t / vec3f(1.0, 0.91, 0.82);
  return (0.55 + 1.05 * smoothstep(vec3f(0.5), vec3f(0.94), x)) * (1.0 - smoothstep(vec3f(0.95), vec3f(1.05), x)); }

// The plane that's out of focus. Its light is premultiplied.
@fragment fn bokeh_f(@builtin(position) at: vec4f) -> @location(0) vec4f {
  let size = vec2f(textureDimensions(scene)); let reach = frame.blur * frame.scale;
  var c = vec4f(0.0); var sum = vec3f(0.0);
  for (var k = 0; k < 48; k++) {
    let t = sqrt((f32(k) + 0.5) / 48.0); let a = f32(k) * 2.39996323;
    let s = textureSampleLevel(scene, flat_, (at.xy + vec2f(cos(a), sin(a)) * t * reach) / size, 0.0);
    let w = ring(t); sum += w;
    c += s * vec4f(w, w.g);
  }
  return c / vec4f(sum, sum.g); }
@fragment fn below_f(@builtin(position) at: vec4f) -> @location(0) vec4f {
  let c = textureSampleLevel(scene, flat_, at.xy / (frame.size * frame.scale), 0.0);
  return vec4f(c.rgb * vec3f(0.92, 1.0, 1.05), c.a); }

// The picture out of focus: every point spreads into a disc `r` points wide, a little brighter at its
// rim, as in a real lens. `rough` is the quarter-size copy.
fn defocused(at: vec2f, r: f32) -> vec3f {
  let size = vec2f(textureDimensions(scene)); let reach = r * frame.scale;
  let start = fract(52.9829189 * fract(dot(floor(at), vec2f(0.06711056, 0.00583715)))) * 0.7;
  // A wide disc needs more points, or they show as rings.
  let n = i32(clamp(r * r * 0.13, 36.0, 110.0)); let even = 0.45 * steps(17.0, 28.0, r);
  var c = vec3f(0.0); var sum = vec3f(0.0);
  for (var k = 0; k < n; k++) {
    let t = sqrt((f32(k) + 0.5) / f32(n)); let a = f32(k) * 2.39996323 + start;
    let p = (at + vec2f(cos(a), sin(a)) * t * reach) / size;
    let s = mix(textureSampleLevel(rough, flat_, p, 0.0).rgb, textureSampleLevel(soft_, flat_, p, 0.0).rgb, even);
    let w = ring(t) * (1.0 + 3.0 * dot(s, vec3f(0.2126, 0.7152, 0.0722)));
    c += s * w; sum += w;
  }
  return c / sum; }

// The same from the softer copy, which has no grain however wide the disc is.
fn milky(at: vec2f, r: f32) -> vec3f {
  let size = vec2f(textureDimensions(scene)); let reach = r * frame.scale;
  var c = vec3f(0.0); var sum = 0.0;
  for (var k = 0; k < 40; k++) {
    let t = sqrt((f32(k) + 0.5) / 40.0); let a = f32(k) * 2.39996323; let w = 1.0 - 0.6 * t; sum += w;
    c += textureSampleLevel(soft_, flat_, (at + vec2f(cos(a), sin(a)) * t * reach) / size, 0.0).rgb * w;
  }
  return c / sum; }

// How far a point is from the edge of a slip with round corners, below 0 inside of it.
fn off_slip(p: vec2f, slip: vec4f, round: f32) -> f32 {
  let half_ = slip.zw * 0.5; let from_ = abs(p - slip.xy - half_) - half_ + round;
  return length(max(from_, vec2f(0.0))) + min(max(from_.x, from_.y), 0.0) - round; }

// What lies over a point of the window.
struct Cover { side: f32, ends: f32, away: f32, sheet: f32, sheet_edge: f32, tip: f32, tip_edge: f32, slip: f32, edge: f32 }
fn cover(p: vec2f) -> Cover {
  var o: Cover;
  // Panels and captions are in another plane than the specimen. The closer to them, the further it is
  // out of focus, and the less light it gets.
  let chrome = glass.mix_.z;
  o.side = max(glass.side.y * (1.0 - steps(glass.side.x * 0.45, glass.side.x * 1.45, p.x)), glass.side.w * (1.0 - steps(glass.side.z * 0.45, glass.side.z * 1.45, frame.map.x - p.x)));
  let below = frame.map.y - p.y;
  // With a question over the controls it reaches higher.
  let tall = 84.0 * max(glass.mix_.w - 1.0, 0.0);
  o.ends = max(chrome * max(0.62 * (1.0 - steps(16.0, 62.0, p.y)), 0.52 * (1.0 - steps(14.0, 58.0, below))), 0.86 * min(glass.mix_.w, 1.0) * (1.0 - steps(62.0 + tall * 0.7, 128.0 + tall, below)));
  o.away = max(max(o.side, o.ends), max(glass.mix_.x, glass.mix_.y));
  o.sheet_edge = off_slip(p, glass.sheet, glass.both.y); o.tip_edge = off_slip(p, glass.tip, glass.both.w); o.edge = off_slip(p, glass.card, glass.card_.y);
  o.sheet = glass.both.x * (1.0 - smoothstep(-0.6, 0.6, o.sheet_edge));
  o.tip = glass.both.z * (1.0 - smoothstep(-0.6, 0.6, o.tip_edge));
  o.slip = glass.card_.x * (1.0 - smoothstep(-0.6, 0.6, o.edge));
  return o; }

// A layer of the ui out of focus. A wide disc takes the softer copy, or its points show.
fn spread_out(at: vec2f, r: f32) -> vec4f {
  let size = vec2f(textureDimensions(scene)); let even = steps(5.0, 14.0, r);
  var c = vec4f(0.0); var sum = 0.0;
  for (var k = 0; k < 40; k++) {
    let t = sqrt((f32(k) + 0.5) / 40.0); let a = f32(k) * 2.39996323; let w = 1.0 - 0.4 * t; sum += w;
    let p = (at + vec2f(cos(a), sin(a)) * t * r * frame.scale) / size;
    c += mix(textureSampleLevel(rough, flat_, p, 0.0), textureSampleLevel(soft_, flat_, p, 0.0), even) * w;
  }
  return c / sum; }
// The tint of the glass above it, in display values as in the picture. Only where the layer is.
fn tinted(c: vec4f, tint: vec3f, much: f32) -> vec4f {
  if (c.a < 0.002 || much < 0.002) { return c; }
  let own = min(c.rgb / c.a, vec3f(1.0));
  let to = mix(select(own, shown(own), frame.srgb > 0.5), tint, much);
  return vec4f(select(to, light(to), frame.srgb > 0.5) * c.a, c.a); }

// Names on the map, below all glass. They stay readable a little closer to a panel than cells stay sharp.
@fragment fn names_f(@builtin(position) at: vec4f) -> @location(0) vec4f {
  let over = cover(at.xy / frame.scale);
  var c = textureLoad(scene, vec2i(at.xy), 0);
  if (over.away > 0.002 && over.sheet < 0.998) { c = mix(c, spread_out(at.xy, over.away * over.away * 26.0 + over.away * 4.0), steps(0.14, 0.40, over.away)); }
  if (over.sheet > 0.002) { c = mix(c, spread_out(at.xy, 46.0), over.sheet); }
  if (over.tip > 0.002) { c = mix(c, spread_out(at.xy, 15.0), over.tip); }
  if (over.slip > 0.002) { c = mix(c, spread_out(at.xy, 17.0), over.slip); }
  c = tinted(c, vec3f(0.018, 0.026, 0.032), 1.0 - (1.0 - 0.74 * over.side) * (1.0 - 0.62 * over.ends) * (1.0 - 0.45 * glass.mix_.y));
  return tinted(c, vec3f(0.027, 0.039, 0.050), max(max(0.46 * over.slip, 0.52 * over.sheet), 0.30 * over.tip)); }

// Panels, below the card at the pointer and a tooltip.
@fragment fn panels_f(@builtin(position) at: vec4f) -> @location(0) vec4f {
  let over = cover(at.xy / frame.scale); let slip = over.slip * glass.card_.w;
  var c = textureLoad(scene, vec2i(at.xy), 0);
  if (slip > 0.002) { c = mix(c, spread_out(at.xy, 17.0), slip); }
  if (over.tip > 0.002) { c = mix(c, spread_out(at.xy, 15.0), over.tip); }
  return tinted(c, vec3f(0.027, 0.039, 0.050), max(0.46 * slip, 0.30 * over.tip)); }

// The finished picture, darkening towards the edge of the eyepiece.
@fragment fn show_f(@builtin(position) at: vec4f) -> @location(0) vec4f {
  let spread = textureSampleLevel(soft_, flat_, at.xy / vec2f(textureDimensions(scene)), 0.0).rgb;
  var raw = textureLoad(scene, vec2i(at.xy), 0).rgb;
  let p = at.xy / frame.scale; let over = cover(p);
  let side = over.side; let ends = over.ends; let away = over.away;
  let sheet = over.sheet; let sheet_edge = over.sheet_edge; let tip = over.tip; let tip_edge = over.tip_edge;
  // One blur, a stronger one where a sheet lies on top.
  if (away > 0.002 && sheet < 0.998) { raw = mix(raw, defocused(at.xy, away * away * 26.0 + away * 4.0), steps(0.0, 0.16, away)); }
  if (sheet > 0.002) { raw = mix(raw, milky(at.xy, 46.0), sheet); }
  if (tip > 0.002) { raw = mix(raw, defocused(at.xy, 15.0), tip); }
  // The card at the pointer is a cover slip: what's below it is out of focus.
  let edge = over.edge; let slip = over.slip;
  if (slip > 0.002) { raw = mix(raw, defocused(at.xy, 17.0), slip); }
  // Bright spots spill a little light, as they do in a real eyepiece.
  var c = shown(raw + max(spread - 0.12, vec3f(0.0)) * 0.16 * (1.0 - away) * (1.0 - glass.card_.z));
  let t = length((p / frame.map - vec2f(0.5, 0.49)) / vec2f(0.75, 0.79));
  let a = select(mix(0.10, 0.50, clamp((t - 0.78) / 0.22, 0.0, 1.0)), 0.10 * clamp((t - 0.52) / 0.26, 0.0, 1.0), t < 0.78);
  c = mix(c, vec3f(0.0, 7.0, 14.0) / 255.0, a);
  c = mix(c, vec3f(0.018, 0.026, 0.032), 1.0 - (1.0 - 0.74 * side) * (1.0 - 0.62 * ends) * (1.0 - 0.45 * glass.mix_.y));
  if (glass.card_.x > 0.002) {
    c *= 1.0 - 0.34 * glass.card_.x * (1.0 - slip) * exp(-max(edge, 0.0) / 9.0);
    c = mix(c, vec3f(0.024, 0.036, 0.046), 0.46 * slip);
    // Light catches its rim, most of it at the top.
    c += vec3f(0.62, 0.78, 0.84) * slip * smoothstep(-1.3, -0.3, edge) * mix(0.30, 0.10, clamp((p.y - glass.card.y) / glass.card.w, 0.0, 1.0));
  }
  for (var k = 0; k < 2; k++) {
    let slab = select(glass.tip, glass.sheet, k == 0); let much = select(tip, sheet, k == 0);
    let off = select(tip_edge, sheet_edge, k == 0); let there = select(glass.both.z, glass.both.x, k == 0);
    if (there < 0.002) { continue; }
    c *= 1.0 - select(0.30, 0.42, k == 0) * there * (1.0 - much) * exp(-max(off, 0.0) / select(7.0, 26.0, k == 0));
    c = mix(c, vec3f(0.030, 0.043, 0.054), select(0.30, 0.52, k == 0) * much);
    c += vec3f(0.62, 0.78, 0.84) * much * smoothstep(-1.3, -0.3, off) * mix(0.26, 0.07, clamp((p.y - slab.y) / slab.w, 0.0, 1.0));
  }
  if (frame.shut > 0.0) {
    // The iris opens from the middle, out of focus itself, while the lamp warms up.
    let open = 1.0 - frame.shut; let far = length(p - frame.map * 0.5) / length(frame.map * 0.5);
    c *= mix(1.0, (1.0 - steps(open * 1.5 - 0.4, open * 1.5 + 0.12, far)) * mix(open, 1.0, open), min(1.0, frame.shut * 3.0));
  }
  // Just enough noise to keep the dark gradients from showing steps.
  c += (fract(sin(dot(at.xy, vec2f(12.9898, 78.233))) * 43758.547) - 0.5) / 255.0;
  return vec4f(select(c, light(clamp(c, vec3f(0.0), vec3f(1.0))), frame.srgb > 0.5), 1.0); }
