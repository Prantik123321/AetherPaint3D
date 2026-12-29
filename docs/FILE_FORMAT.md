# File formats (version 1, little-endian)

## Container (`.apx` project, `.apmat` material)

| Field | Type |
|---|---|
| magic | 4 bytes: `APX3` project, `APM3` material |
| version | u32 = 1 |
| body size | u64 |
| CRC-32 of body | u32 |
| body | bytes |

`str` is u32 length + UTF-8. `vec<T>` is u32 count + raw elements.

**Project body:** author str, notes str, vertices vec (48 bytes: position 3f, normal 3f,
uv 2f, tangent 4f), indices vec<u32>, triangle materials vec<u32>, hasUV u8, material
names, mesh parts (name, first triangle u32, count u32), texture sets, camera struct,
lights vec, environment (preset i32, HDRI path str, rotation f32, intensity f32,
visible u8), node graph str.

**Texture set** (also the whole material body): name str, size i32, next layer id u64, layers.

**Layer:** id u64, name, type u8, flags u8 (visible 1, locked 2, mask 4, inverted 8),
opacity f32, blend u8, channel bits u32, 8 RGBA8 fill values, mask base u8, mask
opacity f32, 8 channel images, mask image, child layers.

**Image:** tile count u32, then per 64×64 tile: index u32, zlib-compressed RGBA8 vec.

Files are written to `*.tmp` and renamed, so a failed save keeps the old file.
The mesh is embedded. An imported HDRI is referenced by path, not embedded.

## Text formats

`.apbrush` starts with `APBRUSH 1`; alpha and texture images are not stored.
`.apgraph` starts with `APGRAPH 1`; image nodes reference files by path.
