// emit IANA zone for each 240x100 map pixel centre (lon -180..180, lat 84..-66)
const tz = require('@photostructure/tz-lookup');
const W = 240, H = 100, out = [];
for (let y = 0; y < H; y++) {
  const lat = 84 - (y + 0.5) * 1.5;
  for (let x = 0; x < W; x++) {
    const lon = -180 + (x + 0.5) * 1.5;
    let z; try { z = tz(lat, lon); } catch (e) { z = 'Etc/UTC'; }
    out.push(z);
  }
}
process.stdout.write(JSON.stringify(out));
