const fs = require("node:fs");
const path = require("node:path");
const zlib = require("node:zlib");

const directory = path.join(__dirname, "..", "tests", "fixtures");
const commands = [];
const le = (n, bytes) => Array.from({ length: bytes }, (_, i) => (n >>> (8 * i)) & 255);
const command = (...bytes) => commands.push(...bytes);
const fm = (address, value, port = 0) => command(0x52 + port, address, value);
const wait = samples => command(0x61, ...le(samples, 2));
const block = values => command(0x67, 0x66, 0, ...le(values.length, 4), ...values);

const header = Buffer.alloc(0x40);
header.write("Vgm ");
header.writeUInt32LE(0x160, 8);
header.writeUInt32LE(4000000, 0x0c);
header.writeUInt32LE(8000000, 0x2c);
header.writeUInt16LE(9, 0x28);
header[0x2a] = 16;

const pcm = Array.from({ length: 128 }, (_, i) => 128 + Math.round(95 * Math.sin(i * Math.PI / 8)));
block(pcm);
block(pcm.slice().reverse());
const compressed = [0, ...le(4, 4), 8, 4, 0, 0, 0, 0x12, 0x34];
command(0x67, 0x66, 0x40, ...le(compressed.length, 4), ...compressed);
fm(0xb6, 0x40, 1);
fm(0x2a, 64);
fm(0x2b, 0x80);
fm(0x2a, 240);
wait(20);
command(0xe0, ...le(8, 4));
for (let i = 0; i < 64; i++) command(0x84);

command(0x90, 1, 2, 0, 0x2a);
command(0x91, 1, 0, 2, 1);
command(0x92, 1, ...le(11025, 4));
command(0x93, 1, ...le(0, 4), 1, ...le(16, 4));
wait(64);
command(0x94, 1);
command(0x95, 1, ...le(1, 2), 0x11);
wait(128);
command(0x94, 0xff);
fm(0x2b, 0);
fm(0xb0, 7);
fm(0xb4, 0x80);
for (const operator of [0, 4, 8, 12]) {
  fm(0x30 + operator, 1);
  fm(0x40 + operator, operator === 0 ? 0 : 127);
  fm(0x50 + operator, 31);
  fm(0x80 + operator, 15);
}
fm(0xa4, 0x22);
fm(0xa0, 0x8e);
fm(0x28, 0x10);
wait(1000);
fm(0x40, 20);
fm(0xa4, 0x22);
fm(0xa0, 0xff);
wait(1000);
fm(0x28, 0);
wait(200);
const loopByte = header.length + commands.length;
command(0x4f, 0x90);
command(0x50, 0x80, 0x50, 0x10, 0x50, 0x90);
command(0x50, 0xe4, 0x50, 0xf2);
wait(1300);
command(0x50, 0x95, 0x50, 0xf5);
wait(1000);
command(0x50, 0x9f, 0x50, 0xff); // a data byte writes the attenuation latch
command(0x51, 0, 0);
command(0x66);

header.writeUInt32LE(header.length + commands.length - 4, 4);
header.writeUInt32LE(loopByte - 0x1c, 0x1c);
header.writeUInt32LE(2300, 0x20);
const blob = Buffer.concat([header, Buffer.from(commands)]);
fs.writeFileSync(path.join(directory, "native.vgm"), blob);
fs.writeFileSync(path.join(directory, "native.vgz"), zlib.gzipSync(blob));
