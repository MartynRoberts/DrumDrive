const fs = require("node:fs");
const path = require("node:path");
const output = path.join(__dirname, "..", "assets");

function encodeDelta(value) {
  const bytes = [value & 127];
  while ((value >>= 7)) bytes.unshift(128 | (value & 127));
  return bytes;
}

function chunk(name, data) {
  const size = Buffer.alloc(4);
  size.writeUInt32BE(data.length);
  return Buffer.concat([Buffer.from(name), size, Buffer.from(data)]);
}

function track(name, events) {
  const title = Buffer.from(name);
  const bytes = [0, 255, 3, title.length, ...title];
  let previous = 0;
  for (const { tick, event } of events.sort((a, b) => a.tick - b.tick)) {
    bytes.push(...encodeDelta(tick - previous), ...event);
    previous = tick;
  }
  return chunk("MTrk", [...bytes, 0, 255, 47, 0]);
}

function notes(name, channel, phrase, interval, length) {
  return track(name, phrase.flatMap((step, index) => step.flatMap(pitch => [
    { tick: index * interval, event: [144 | channel, pitch, 96] },
    { tick: index * interval + length, event: [128 | channel, pitch, 0] },
  ])));
}

function song(file, tempo, melody, bass, harmony) {
  const header = chunk("MThd", [0, 1, 0, 4, 1, 224]);
  fs.writeFileSync(path.join(output, file), Buffer.concat([
    header,
    track("Tempo", [{ tick: 0, event: [255, 81, 3, tempo >> 16, (tempo >> 8) & 255, tempo & 255] }]),
    notes("Lead", 0, melody.map(note => [note]), 240, 180),
    notes("Bass", 1, bass.map(note => [note]), 480, 350),
    notes("Harmony", 2, harmony, 960, 760),
  ]));
}

fs.mkdirSync(output, { recursive: true });
song("night-circuit.mid", 500000, [67, 72, 75, 70, 74, 77, 72, 67],
  [36, 43, 39, 46], [[60, 63, 67], [63, 67, 70]]);
song("blue-shift.mid", 460000, [69, 71, 76, 74, 72, 67, 71, 64],
  [45, 40, 43, 47], [[57, 60, 64], [55, 59, 62]]);
