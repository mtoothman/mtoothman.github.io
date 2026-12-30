import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import test from 'node:test';

const [EMPTY, SAND, WATER, STONE] = [0, 1, 2, 3];
const module = await WebAssembly.compile(await readFile(new URL('sand.wasm', import.meta.url)));

async function world(w, h) {
  const { exports: sim } = await WebAssembly.instantiate(module);
  assert.equal(sim.init(w, h), 1);
  const cells = new Uint8Array(sim.memory.buffer, sim.cells_ptr(), w * h);
  return {
    sim, cells,
    at: (x, y) => cells[y * w + x] & 7,
    count: (m) => cells.reduce((n, c) => n + ((c & 7) === m), 0),
    run: (n) => { while (n--) sim.step(); },
  };
}

test('rejects unsupported sizes', async () => {
  const { sim } = await world(1, 1);
  assert.equal(sim.init(0, 10), 0);
  assert.equal(sim.init(513, 512), 0);
  assert.equal(sim.init(2 ** 30, 2 ** 30), 0);
});

test('a grain falls one cell per step and stops at the floor', async () => {
  const { cells, at, run } = await world(9, 9);
  cells[4] = SAND;
  run(1);
  assert.equal(at(4, 1), SAND);
  run(20);
  assert.equal(at(4, 8), SAND);
});

test('sand sinks through water', async () => {
  const { cells, at, run } = await world(1, 4);
  cells.set([SAND, WATER, WATER, WATER]);
  run(10);
  assert.deepEqual([0, 1, 2, 3].map((y) => at(0, y)), [WATER, WATER, WATER, SAND]);
});

test('water levels out', async () => {
  const { cells, at, run } = await world(20, 20);
  for (let y = 0; y < 20; y++) for (let x = 0; x < 3; x++) cells[y * 20 + x] = WATER;
  run(500);
  for (let y = 0; y < 16; y++) for (let x = 0; x < 20; x++) assert.equal(at(x, y), EMPTY);
});

test('a diagonal stone wall does not leak', async () => {
  const { cells, at, run } = await world(12, 12);
  for (let i = 0; i < 12; i++) cells[i * 12 + i] = STONE;
  for (let x = 4; x < 12; x++) cells[x] = WATER;
  run(300);
  for (let y = 0; y < 12; y++) for (let x = 0; x < y; x++) assert.equal(at(x, y), EMPTY);
});

test('steps conserve every material', async () => {
  const { sim, count, run } = await world(100, 100);
  sim.paint(10, 60, 80, 70, 2, STONE);
  sim.paint(-20, 10, 120, 10, 8, SAND);
  sim.paint(0, 35, 99, 35, 8, WATER);
  const before = [EMPTY, SAND, WATER, STONE].map(count);
  assert.ok(before.every((n) => n > 0));
  run(1000);
  assert.deepEqual([EMPTY, SAND, WATER, STONE].map(count), before);
});

// Down, then 45-degree steps towards the right, as in sand.c.
const DIRECTIONS = [[0, 1], [1, 1], [1, 0], [1, -1], [0, -1], [-1, -1], [-1, 0], [-1, 1]];

test('a grain follows gravity one cell per step in all eight directions', async () => {
  for (const [dir, [dx, dy]] of DIRECTIONS.entries()) {
    const { sim, cells, at, run } = await world(9, 9);
    sim.set_gravity(dir);
    cells[4 * 9 + 4] = SAND;
    run(1);
    assert.equal(at(4 + dx, 4 + dy), SAND, `direction ${dir}, first step`);
    run(3);
    assert.equal(at(4 + 4 * dx, 4 + 4 * dy), SAND, `direction ${dir}, at the edge`);
  }
});

test('water settles at the edge or corner that gravity points to', async () => {
  for (const [dir, [dx, dy]] of DIRECTIONS.entries()) {
    const { sim, count, cells, run } = await world(20, 20);
    sim.set_gravity(dir);
    for (let y = 8; y < 12; y++) for (let x = 5; x < 15; x++) cells[y * 20 + x] = WATER;
    run(1000);
    // Depth along gravity: 0 for a cell against the edge or corner.
    const reach = (19 / 2) * (Math.abs(dx) + Math.abs(dy));
    const deepest = Math.max(...[...cells.keys()].filter((i) => (cells[i] & 7) === WATER)
      .map((i) => reach - ((i % 20 - 9.5) * dx + (Math.floor(i / 20) - 9.5) * dy)));
    assert.equal(count(WATER), 40);
    assert.ok(deepest <= (dx && dy ? 10 : 3), `direction ${dir}: depth ${deepest}`);
  }
});

test('a diagonal stone wall does not leak in any direction', async () => {
  for (let dir = 0; dir < 8; dir++) {
    const { sim, cells, count, run } = await world(16, 16);
    for (let i = 0; i < 16; i++) cells[i * 16 + i] = STONE;
    for (let y = 0; y < 16; y++) for (let x = y + 6; x < 16; x++) cells[y * 16 + x] = x & 1 ? SAND : WATER;
    const before = count(SAND) + count(WATER);
    sim.set_gravity(dir);
    run(300);
    let above = 0;
    for (let y = 0; y < 16; y++) for (let x = y + 1; x < 16; x++) above += cells[y * 16 + x] !== EMPTY;
    assert.equal(above, before, `direction ${dir}`);
  }
});
