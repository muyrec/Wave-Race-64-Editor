# Wave Race 64 (USA Rev 1) course data notes

Found while building this editor. Addresses are for the USA v1.1 ROM.
RAM addresses in the static main segment map to ROM as `rom = ram - 0x80045800`.

## Course object lists ("segment 6")

- 11 blocks, uncompressed, described by 0x20-byte entries at RAM `0x800DC538`: `{u32 romStart, u32 romEnd, u32 6, ...}`.
- Course → block: pointer tables at `0x800DC698` (normal) and `0x800DC6BC` (alternate: courses 2 and 5 use blocks 9 and 10).
- A block is DMA'd to RAM `0x80306800`; the buffer is 0x10000 bytes.
- Per-mode list pointer tables (10 entries each, one per course, RAM pointers into the block):
  `0x800D6334, 635C, 6384` Championship Normal sets 1–3; `63AC/63D4/63FC` Hard; `6424/644C/6474` Expert;
  `649C/64C4/64EC` single race Normal/Hard/Expert; `6514` Stunt Mode; `653C` special;
  `6564/658C/65B4` alternate A; `65DC/6604/662C` alternate B (uses the alternate blocks).
- List record: 8 bytes `{s16 x, s16 z, s16 type, s16 headingDegrees}`. The list ends after the record
  that is followed by `{-1,-1,-1,-1}`.
- Type → category (game jump table at `0x800E9B70`): 0 red, 1 yellow, 2 checkpoint, 3 start line,
  4 marker; types 6–23 come in red/yellow/marker triples for 6 variants; 24–32 are stunt objects.

## Course models ("segment D" / "segment E")

- RAM `0x800DC4F0`: 18 pointers (1P courses 0–8, then 2P) to null-terminated groups of 0x10-byte entries
  `{u32 romStart, u32 romEnd, u32 kind, 0}`; kind 5 = MIO0 model data (segment 0x0D), kind 8 = MIO0 textures (segment 0x0E).
- Display lists use a Fast3D variant:
  - `G_VTX 0x04`: count `n = ((w0 & 0xFFFF) + 1) / 0x210`, address in w1.
  - `G_TRI1 0xBF` and `G_QUAD 0xB5`: vertex indices are stored multiplied by 5.
  - Vertex: 16 bytes `{s16 x, y, z, flag, s16 s, t, u8 r, g, b, a}` (rgb are normals when lighting is on).

## Collision

Two systems per course block, each with a lookup grid. Pointer tables (one entry per course, RAM pointers into the block):
`0x800D699C/69CC/69FC/6A2C` walls desc/segments/lists/cells, `0x800D6B1C/6B4C/6B7C/6BAC` ground desc/triangles/lists/cells.
Alternate sets (`0x800D6A5C…6AEC`, `0x800D6BDC…6C6C`) point into the alternate blocks for courses 2 and 5.

**Ground triangles** (64 bytes, floats): `A[3], N[3], E1[3], E2[3], E3[3], limit` with
`N = norm((B-A)x(C-A))`, `E1 = norm((B-A)xN)`, `E2 = norm(Nx(C-A))`, `E3 = norm((C-B)xN)`, `limit = E3·(A-B)`.
A rider point Q collides when `E1·(A-Q) >= 0`, `E2·(A-Q) >= 0`, `limit <= E3·(A-Q) < 0` and `0 <= N·(A-Q) <= 16`;
it is pushed out along N. Grid desc: `minX, minZ, maxX, maxZ, rangeX, rangeZ, cellsX, cellsZ, bitsX, bitsZ, cellSizeX,
cellSizeZ, shiftX, shiftZ` (s32) and a s16 layout flag. Cell = u16 offset (in u16 units) into the list array; lists are
sorted 1-based u16 triangle numbers ending in 0, and lists share tails. A grid with range 0 is switched off (Port Blue).

**Walls** (32 bytes, floats, entry 0 unused): `x0, z0, nx, nz, dx, dz, length, 0` with `n = (-dz, dx)` pointing to open water.
A point within 16–32 units behind a wall, between its ends, is pushed out along n. Grid desc: `minX, maxX, rangeX, minZ,
maxZ, rangeZ, cellsX, bitsX, cellsZ, bitsZ, cellSizeX, shiftX, cellSizeZ, shiftZ` (s32), `f32 20.0`, `s32 flag`.
Cell = s16 byte offset into u8 lists of wall numbers ending in 0 (so at most 255 walls).

Cell index: flag 0 → `((z>>shiftZ) << bitsX) | (x>>shiftX)`; flag 1 → `((x>>shiftX) << bitsZ) | (z>>shiftZ)`.

## Waves

- Wave strength per course: `s16[9]` at RAM `0x800EABEC` (1-player) and `0x800EAC00` (2-player). It scales the random
  swells the game puts into its 384x128 water grid when a race starts. Values above about 80 can overflow the grid.
- Time Trial options (code immediates): calm `0x80094974`, rough `0x80094918`, random = `min (0x8009499C) + rand % range (0x80094990)`.
- Tide (function at `0x80051238`): course number compared at `0x80051244`; on lap 2 the water level drops by 1 per frame
  until it reaches `imm-1` of `slti` at `0x80051290`, on lap 3 until `imm-1` at `0x800512B4`.
- Roaming swell maker: strength is the negated immediate at `0x800514A0` (`-50`); it runs in 1-player races except on course 6.

## Checksum

Standard CIC-6102 CRC over `0x1000–0x101000`, stored at `0x10`/`0x14`.
