#!/usr/bin/env python3
"""Writes v4/world/ggv_tables.cpp from upstream's lc-ai `ggv_tables.rs` (V3's tables) and `ggv_tables_v4.rs`
(V4's), number for number: each table, and the lookups by model id as their `match`es have them.

    python3 native/tools/v4-ggv-gen.py UPSTREAM/crates/lc-ai/src > native/v4/world/ggv_tables.cpp
"""
import re
import sys

src = sys.argv[1]
FIELDS = ["speeds_ms", "lat_g", "brake_g", "accel_g", "compression_gain", "lock_road_deg", "wheelbase_m"]


def tables(text):
    out = []
    for m in re.finditer(r"pub const (\w+): GgvTable = GgvTable \{(.*?)\n\};", text, re.S):
        body = m.group(2)
        vals = {}
        for f in FIELDS:
            fm = re.search(rf"\b{f}: (&\[[^\]]*\]|[^,\n]+),", body)
            if not fm:
                raise SystemExit(f"{m.group(1)}: no {f}")
            vals[f] = fm.group(1).strip()
        out.append((m.group(1), vals))
    return out


def matches(text, fn):
    m = re.search(rf"pub fn {fn}\(model_id: &str\)[^{{]*\{{(.*?)\n\}}", text, re.S)
    return re.findall(r'"([^"]+)" => &(\w+),', m.group(1))


def cname(rust):
    return "k" + "".join(p.capitalize() for p in rust.lower().split("_"))


v3 = open(f"{src}/ggv_tables.rs").read()
v4 = open(f"{src}/ggv_tables_v4.rs").read()
print("// Written by tools/v4-ggv-gen.py from upstream's lc-ai `ggv_tables.rs` and `ggv_tables_v4.rs`: don't edit")
print('#include "v4/world/ggv_tables.hpp"\n')
print("#include <array>\n")
print("namespace lcd::v4 {\n\nnamespace {\n")
for name, vals in tables(v3) + tables(v4):
    c = cname(name)
    arrays = {}
    for f in FIELDS[:4]:
        items = vals[f][2:-1]
        n = len([x for x in items.split(",") if x.strip()])
        print(f"constexpr std::array<double, {n}> {c}_{f}{{{items}}};")
        arrays[f] = f"{c}_{f}"
    print(f"constexpr GgvTable {c}{{{arrays['speeds_ms']}, {arrays['lat_g']}, {arrays['brake_g']}, "
          f"{arrays['accel_g']}, {vals['compression_gain']}, {vals['lock_road_deg']}, {vals['wheelbase_m']}}};\n")
print("} // namespace\n")
print("const GgvTable* ggvTableV3(std::string_view modelId) {")
for k, v in matches(v3, "ggv_table"):
    print(f'    if (modelId == "{k}")\n        return &{cname(v)};')
print("    return nullptr;\n}\n")
print("const GgvTable* ggvTableV4(std::string_view modelId) {")
for k, v in matches(v4, "ggv_table_v4"):
    print(f'    if (modelId == "{k}")\n        return &{cname(v)};')
print("    return nullptr;\n}\n")
print("const GgvTable& ggvTableOrDefault(std::string_view modelId) {")
print("    const GgvTable* t = ggvTableV3(modelId);")
print(f"    return t != nullptr ? *t : {cname('GGV_F12026_CAR')};")
print("}\n\n} // namespace lcd::v4")
