const fs = require("node:fs");
const path = require("node:path");
const zlib = require("node:zlib");

const root = path.join(__dirname, "..");
const fixtures = path.join(root, "tests", "fixtures");
fs.mkdirSync(fixtures, { recursive: true });

function u16(value) {
  const out = Buffer.alloc(2);
  out.writeUInt16LE(value & 0xffff);
  return out;
}
function u32(value) {
  const out = Buffer.alloc(4);
  out.writeUInt32LE(value);
  return out;
}
function name(value) {
  const out = Buffer.alloc(20);
  out.write(value, "ascii");
  return out;
}
function chunk(id, ...parts) {
  const data = Buffer.concat(parts);
  return Buffer.concat([Buffer.from(id), u32(data.length), data, Buffer.alloc(data.length % 2)]);
}
function list(id, ...parts) {
  return chunk("LIST", Buffer.from(id), ...parts);
}
const pcm = Buffer.alloc((512 + 46) * 2);
for (let i = 0; i < 512; i++) {
  pcm.writeInt16LE(Math.round(9000 * Math.sin(2 * Math.PI * i / 128)), i * 2);
}
const preset = (title, program, bag) => Buffer.concat([
  name(title), u16(program), u16(0), u16(bag), Buffer.alloc(12),
]);
const sample = Buffer.concat([
  name("Sine test tone"), u32(0), u32(512), u32(128), u32(384), u32(33536),
  Buffer.from([60, 0]), u16(0), u16(1),
]);
const sf2 = chunk("RIFF", Buffer.from("sfbk"),
  list("INFO", chunk("ifil", u16(2), u16(1)), chunk("INAM", Buffer.from("DrumDrive fixture\0"))),
  list("sdta", chunk("smpl", pcm)),
  list("pdta",
    chunk("phdr", preset("Sine test preset", 0, 0), preset("EOP", 0, 1)),
    chunk("pbag", u16(0), u16(0), u16(1), u16(0)),
    chunk("pmod", Buffer.alloc(10)),
    chunk("pgen", u16(41), u16(0), Buffer.alloc(4)),
    chunk("inst", name("Sine test instrument"), u16(0), name("EOI"), u16(1)),
    chunk("ibag", u16(0), u16(0), u16(3), u16(0)),
    chunk("imod", Buffer.alloc(10)),
    chunk("igen", u16(17), u16(-500), u16(54), u16(1), u16(53), u16(0), Buffer.alloc(4)),
    chunk("shdr", sample, name("EOS"), Buffer.alloc(26)),
  ),
);
fs.writeFileSync(path.join(fixtures, "original.sf2"), sf2);

const command = [];
const reg = (address, value) => command.push(0x52, address, value);
const psg = value => command.push(0x50, value);
const wait = frames => command.push(0x61, frames & 255, frames >> 8);
reg(0xb0, 7);
reg(0xb4, 0xc0);
for (let operator = 0; operator < 4; operator++) {
  const offset = operator * 4;
  reg(0x30 + offset, 1);
  reg(0x40 + offset, operator === 3 ? 4 : 127);
  reg(0x50 + offset, 31);
  reg(0x80 + offset, 8);
}
reg(0xa4, 0x22);
reg(0xa0, 0xc4);
reg(0x28, 0xf0);
psg(0x80 | 8);
psg(0x10);
psg(0x93);
wait(4410);
reg(0xa0, 0xd8);
wait(4410);
reg(0x28, 0);
psg(0x9f);
reg(0x2a, 0x80);
command.push(0x66);
const header = Buffer.alloc(0x40);
header.write("Vgm ");
header.writeUInt32LE(header.length + command.length - 4, 4);
header.writeUInt32LE(0x150, 8);
header.writeUInt32LE(3579545, 0x0c);
header.writeUInt32LE(8820, 0x18);
header.writeUInt32LE(7670454, 0x2c);
const vgm = Buffer.concat([header, Buffer.from(command)]);
fs.writeFileSync(path.join(fixtures, "original.vgm"), vgm);
fs.writeFileSync(path.join(fixtures, "original.vgz"), zlib.gzipSync(vgm));

const midi = Buffer.from([
  0, 0xc0, 40,
  0, 0xb0, 1, 100,
  0, 0x90, 60, 100,
  0x81, 0x70, 0xe0, 0, 96,
  0x81, 0x70, 0x80, 60, 0,
  0, 0xff, 0x2f, 0,
]);
const smfHeader = Buffer.from("4d546864000000060000000101e04d54726b00000000", "hex");
smfHeader.writeUInt32BE(midi.length, smfHeader.length - 4);
fs.writeFileSync(path.join(fixtures, "expression.mid"), Buffer.concat([smfHeader, midi]));
