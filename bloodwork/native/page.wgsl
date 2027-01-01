
// Files as pages in their cells. A page's bars and letters stay on the GPU. `nums` says where they go:
// first the lanes they run in, three rows each, then from 512 on the plates under them, two rows each.
struct Stroke { row: u32, at: u32, slot: u32, tint: u32 }
@group(1) @binding(0) var<uniform> nums: array<vec4f, 1024>;
@group(1) @binding(1) var<storage, read> strokes: array<Stroke>;
@group(1) @binding(2) var letters: texture_2d<f32>;
@group(1) @binding(3) var picture: texture_2d<f32>;

struct StrokeOut { @builtin(position) pos: vec4f, @location(0) uv: vec2f, @location(1) @interpolate(flat) tint: u32,
  @location(2) @interpolate(flat) alpha: f32, // Below 0 for a bar.
  @location(3) @interpolate(flat) blur: f32,
  @location(4) @interpolate(flat) reach: vec2f, // Half a bar, in pixels. For a bar, `uv` is where in it, in pixels too.
  @location(5) @interpolate(flat) fine: f32 }
// How much of a filter one pixel wide, or a softer one two pixels wide, lies before `x`.
fn before(x: vec2f, fine: f32) -> vec2f {
  let t = clamp(x, vec2f(-1.0), vec2f(1.0));
  let soft = select(1.0 - (1.0 - t) * (1.0 - t) * 0.5, (1.0 + t) * (1.0 + t) * 0.5, t < vec2f(0.0));
  return mix(clamp(x + 0.5, vec2f(0.0), vec2f(1.0)), soft, fine); }
@vertex fn stroke_v(@builtin(vertex_index) v: u32, @builtin(instance_index) i: u32) -> StrokeOut {
  let s = strokes[i]; let k = v / 6u * 3u; let q = corner(v % 6u) * 0.5 + 0.5;
  // Where the lane starts and the size of a letter; rows in a column, how far apart columns are, how much
  // bars have turned into letters, and how much of it is there.
  let a = nums[k]; let b = nums[k + 1u]; let c = nums[k + 2u];
  let rows = u32(b.x); let wide = f32(s.at >> 16u);
  let at = a.xy + vec2f(f32(s.row / rows) * b.y + (f32(s.at & 65535u) - 16.0) * a.z, f32(s.row % rows) * a.w);
  if (s.slot == 0xffffffffu) {
    // The bar with a pixel around it. How much of each pixel it covers is worked out exactly, because rows
    // thinner than a pixel would make patterns otherwise.
    let half_ = vec2f(wide * a.z, a.w * 0.68) * 0.5; let room = half_ + 1.0 / frame.scale;
    let o = (q * 2.0 - 1.0) * room;
    return StrokeOut(clip(at + vec2f(0.0, a.w * 0.16) + half_ + o), o * frame.scale, s.tint, 0.62 * pow(1.0 - b.z, 4.0) * b.w, -1.0,
      half_ * frame.scale, 1.0 - steps(2.0, 5.0, a.w * frame.scale)); }
  // A place in the atlas is half as wide as it's high, with room around the letter.
  let size = vec2f(a.w * 0.5 * wide, a.w); let from_ = at - vec2f((size.x - a.z * wide) * 0.5, 0.0);
  let place = vec2f(f32(s.slot % 32u), f32(s.slot / 32u));
  return StrokeOut(clip(from_ + q * size), (place + q * vec2f(wide, 1.0)) / 32.0, s.tint, b.z * b.w, c.x, vec2f(0.0), 0.0); }
// On the card beside the steps, pages go right onto the screen instead of under the microscope.
fn on_screen(c: vec4f) -> vec4f { return vec4f(select(shown(c.rgb), c.rgb, frame.srgb > 0.5), c.a); }
@fragment fn stroke_f(in: StrokeOut) -> @location(0) vec4f { return stroke_ink(in); }
@fragment fn stroke_card_f(in: StrokeOut) -> @location(0) vec4f { return on_screen(stroke_ink(in)); }
fn stroke_ink(in: StrokeOut) -> vec4f {
  let ink = textureSampleBias(letters, flat_, in.uv, max(in.blur, 0.0) - 0.35).r;
  let part = before(in.uv + in.reach, in.fine) - before(in.uv - in.reach, in.fine);
  return vec4f(hex(in.tint), in.alpha * select(ink, part.x * part.y, in.blur < 0.0)); }

struct PlateOut { @builtin(position) pos: vec4f, @location(0) p: vec2f, @location(1) @interpolate(flat) k: u32 }
@vertex fn plate_v(@builtin(vertex_index) v: u32) -> PlateOut {
  let k = 512u + v / 6u * 2u; let q = corner(v % 6u);
  let box = nums[k]; let half_ = (box.zw - box.xy) * 0.5;
  if (nums[k + 1u].w > 7.5) {
    // A letter that's turned: its middle, the way it goes and how high it is.
    let o = q * box.w * vec2f(0.25, 0.5); let c = cos(box.z); let s = sin(box.z);
    return PlateOut(clip(box.xy + vec2f(o.x * c - o.y * s, o.x * s + o.y * c)), q, k); }
  return PlateOut(clip((box.xy + box.zw) * 0.5 + q * half_), q * half_, k); }
@fragment fn plate_f(in: PlateOut) -> @location(0) vec4f { return plate_ink(in); }
@fragment fn plate_card_f(in: PlateOut) -> @location(0) vec4f { return on_screen(plate_ink(in)); }
fn plate_ink(in: PlateOut) -> vec4f {
  let box = nums[in.k]; let about = nums[in.k + 1u]; let half_ = (box.zw - box.xy) * 0.5;
  let uv = in.p / (half_ * 2.0) + 0.5;
  let shot = textureSampleBias(picture, flat_, uv, about.z);
  let slot = u32(about.z); let letter = textureSampleBias(letters, flat_, (vec2f(f32(slot % 32u), f32(slot / 32u)) + in.p * 0.5 + 0.5) / 32.0, -0.35).r;
  let tint = hex(u32(about.x)); let kind = u32(about.w);
  if (kind == 8u) { return vec4f(tint, about.y * letter); }
  // In a rectangle the same goes up to its sides: 0 in the middle, 1 at the nearest side.
  let inset = min(half_.x - abs(in.p.x), half_.y - abs(in.p.y)) / min(half_.x, half_.y); let boxed = steps(0.025, 0.12, inset);
  if (kind == 0u || kind == 5u) {
    // A stain that takes in the middle of the cell, with a little of its grain.
    let far = select(length(in.p) / half_.x, 1.0 - inset, kind == 5u);
    let grain = textureSampleLevel(specimen, round_, uv * 1.7, 1.0).r - 0.502;
    return vec4f(tint * (1.0 + grain * 0.10 - 0.16 * far * far), about.y * select(1.0 - steps(0.845, 0.975, far), boxed, kind == 5u)); }
  if (kind == 4u || kind == 6u) {
    // The picture once more, over all of the cell and far out of focus.
    let size = vec2f(textureDimensions(picture)); let way = size / min(size.x, size.y);
    let lod = f32(textureNumLevels(picture)) - 4.0; let at = in.p / (half_ * 2.0) / way * vec2f(0.9) * select(vec2f(1.0), half_ / max(half_.x, half_.y), kind == 6u) + 0.5; let step = 0.09 / way;
    var sum = vec4f(0.0);
    for (var i = 0u; i < 9u; i++) { sum += textureSampleLevel(picture, flat_, at + (vec2f(f32(i % 3u), f32(i / 3u)) - 1.0) * step, max(lod, 0.0)); }
    let far = select(length(in.p) / half_.x, 1.0 - inset, kind == 6u); let c = sum.rgb / max(sum.a, 0.004);
    return vec4f(light(min(c, vec3f(1.0))) * (0.42 - 0.14 * far * far), sum.a / 9.0 * about.y * select(1.0 - steps(0.86, 0.965, far), boxed, kind == 6u)); }
  if (kind == 1u) {
    let round = min(half_.x, half_.y) * 0.035; let from_c = abs(in.p) - half_ + round;
    let edge = round - length(max(from_c, vec2f(0.0))) - min(max(from_c.x, from_c.y), 0.0);
    let c = shot.rgb / max(shot.a, 0.004);
    return vec4f(light(min(c, vec3f(1.0))), shot.a * about.y * clamp(edge * frame.scale + 0.5, 0.0, 1.0)); }
  let from_ = abs(in.p) - half_ + about.z; let edge = length(max(from_, vec2f(0.0))) + min(max(from_.x, from_.y), 0.0) - about.z;
  let cover = clamp(0.5 - edge * frame.scale, 0.0, 1.0);
  if (kind == 2u) { return vec4f(tint, about.y * cover); }
  // What's in view: a faint light with a thin rim.
  return vec4f(tint, about.y * cover * mix(0.16, 0.85, clamp(edge * frame.scale + 2.2, 0.0, 1.0))); }
