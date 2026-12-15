# Trace recorder

Runs the web game's physics and saves every step, for the native port to be compared with. From the repository's root,
after `npm ci`:

```sh
npx tsx native/tools/trace-recorder/record.ts                 # all of them, into native/traces/
npx tsx native/tools/trace-recorder/record.ts launch corner   # some of them
npx tsx native/tools/trace-recorder/record.ts --check         # record again, compare with the files, write nothing
```

`--check` compares byte for byte and names the first step and value that differ. Recording is deterministic, so a
difference means that the physics, the recorder or Node changed.

`native/traces/` is not in git: the files are about 250 MB and take seconds to make. Record again after the web physics
changes, or Node does (its maths is part of the result).

| Scenario | What runs | What it shows |
| :-- | :-- | :-- |
| `drop` | Bare vehicle, flat ground | The body let go 50 mm too high: springs, dampers, tyres |
| `launch` | Bare vehicle, flat ground | Full throttle from rest, automatic gearbox |
| `braking` | Bare vehicle, flat ground | 120 km/h to rest, part pedal, then locked wheels |
| `corner` | Bare vehicle, flat ground | A steady right-hander at 70 km/h |
| `test-pad-lap` | Whole car with its autopilot, Test Pad | A standing start and a full timed lap |

All drive the 1958 Bonneville from `test-content/`.

## Comparing two traces

```sh
npx tsx native/tools/trace-recorder/compare.ts native/traces/launch.lctrace port.lctrace
npx tsx native/tools/trace-recorder/compare.ts --only wheel.LF. native/traces/launch.lctrace port.lctrace
```

Lists the fields that differ, earliest first: the row, both values, how far apart they are (and in ulp, the steps between
neighbouring doubles), and the largest difference later on. `--only` takes the start of a field's name and may be
repeated; `--limit` is how many fields to list (20). It exits with 0 when the values are the same, 1 when not, and 2 when
the two can't be compared.

Fields that only one trace has are listed but don't count as a difference, so a port that records only part of the car
can be compared. Read that list: a misspelt field ends up there too.

## File layout

Little-endian, no padding beyond what is listed.

| Bytes | Content |
| :-- | :-- |
| 8 | `LCTRACE1` |
| 4 | Length of the header, unsigned |
| that many | Header: JSON in UTF-8, spaces at the end so that the next part starts on a multiple of 8 |
| 8 × `constants` | The value of each column that never changes |
| 8 × `rows` × `columns` | The rows, one double per column |

- **Row 0** is the car as placed, before any step, with no inputs (NaN). Row *n* is the state after step *n*, with the
  inputs that step was given. Rows are `tickS` apart: 2 ms, one physics step.
- **`kind`** of a column: `number`; `bool`, 0 or 1; `string`, an index into the header's `strings`.
- **NaN** also stands for a value that is absent (`null` or `undefined` in the web code), so NaN equals NaN here.
- **Names** follow the web code's fields, private ones included: `vehicle.*` (`VehiclePhysics`), `wheel.LF.*`
  (`WheelState`), `telemetry.*`, `input.*` (`VehicleInputs`) and, in the lap, `sim.*` (`F12026CarSim`).
- **In the lap**, `vehicle.*` and `wheel.*` are read straight after the vehicle's step and `sim.*` at the end of the car's.
- **Left out:** the tyres' 16-sector temperature and wear grids, lists longer than 16, and the force feedback's queue.
