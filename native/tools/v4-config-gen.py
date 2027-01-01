#!/usr/bin/env python3
"""v4-config-gen.py CONFIG_DIR OUT_DIR: lc-sim's config structs (config_struct!, config_enum!, the tyres' req/opt macros)
as C++ structs and their JSON reader, v4/car_config.{hpp,cpp}. Member names are the Rust's in camelCase.
Run: python3 native/tools/v4-config-gen.py <upstream>/crates/lc-sim/src/config native/v4, then clang-format the two files."""
import re, sys, pathlib

src = pathlib.Path(sys.argv[1]); out = pathlib.Path(sys.argv[2])

def camel(s):
    parts = s.split('_')
    return parts[0] + ''.join(p[:1].upper() + p[1:] for p in parts[1:])

def json_camel(s):  # serde's rename_all = "camelCase"
    parts = s.split('_')
    return parts[0] + ''.join(p[:1].upper() + p[1:] for p in parts[1:])

enums = {}   # name -> [(variant, json)]
structs = {} # name -> [(member, json, ctype)]
order = []

def ctype(t):
    t = t.strip()
    m = re.fullmatch(r'Option<(.+)>', t)
    if m: return f'std::optional<{ctype(m.group(1))}>'
    m = re.fullmatch(r'Vec<(.+)>', t)
    if m: return f'std::vector<{ctype(m.group(1))}>'
    m = re.fullmatch(r'\[(.+);\s*(\d+)\]', t)
    if m: return f'std::array<{ctype(m.group(1))}, {m.group(2)}>'
    m = re.fullmatch(r'BTreeMap<(.+),\s*(.+)>', t)
    if m: return f'std::map<{ctype(m.group(1))}, {ctype(m.group(2))}>'
    t = t.replace('super::', '')
    return {'f64': 'double', 'bool': 'bool', 'String': 'std::string', 'LutPoints': 'LutPoints', 'SurfaceCooling': 'std::vector<double>'}.get(t, t)

def fields_of(body):
    res = []; rename = None
    for line in body.split('\n'):
        line = line.strip()
        m = re.match(r'#\[serde\((.*)\)\]', line)
        if m:
            r = re.search(r'rename = "([^"]+)"', m.group(1))
            if r: rename = r.group(1)
            continue
        if line.startswith('///') or not line: continue
        m = re.match(r'pub (\w+): (.+),$', line)
        if m:
            name, t = m.group(1), m.group(2)
            res.append((camel(name) if name != 'kind' else 'kind', rename or json_camel(name), ctype(t)))
            rename = None
    return res

for f in ['mod.rs', 'chassis.rs', 'powertrain.rs', 'aero.rs', 'tyres.rs']:
    text = (src / f).read_text()
    text = text.split('#[cfg(test)]')[0]
    for m in re.finditer(r'^config_enum! \{\s*(?:///[^\n]*\n\s*)*pub enum (\w+) \{(.*?)\n    \}\n\}', text, re.S | re.M):
        vs = re.findall(r'(\w+) = "([^"]+)",', m.group(2))
        enums[m.group(1)] = vs; order.append(('e', m.group(1)))
    for m in re.finditer(r'^config_struct! \{\s*(?:///[^\n]*\n\s*)*pub struct (\w+) \{(.*?)\n    \}\n\}', text, re.S | re.M):
        structs[m.group(1)] = fields_of(m.group(2)); order.append(('s', m.group(1)))
    # The tyres' req/opt macros: a struct and its Partial
    for m in re.finditer(r'^(tyres_\w+_data)! \{\n(.*?)\n\}', text, re.S | re.M):
        macro = m.group(1); body = m.group(2)
        name = {'tyres_model_data': 'TyresModelData', 'tyres_thermal_data': 'TyresThermalPatchData', 'tyres_pressure_data': 'TyresPressureData', 'tyres_camber_data': 'TyresCamberData'}[macro]
        full, part = [], []; rename = None
        for line in body.split('\n'):
            line = line.strip()
            r = re.match(r'#\[serde\(rename = "([^"]+)"\)\]', line)
            if r: rename = r.group(1); continue
            fm = re.match(r'(\w+): (req|opt|opt_omit_none_dbg) (.+),$', line)
            if fm:
                n, req, t = fm.groups(); j = rename or json_camel(n); rename = None
                c = ctype(t)
                full.append((camel(n), j, c if req == 'req' else f'std::optional<{c}>'))
                part.append((camel(n), j, f'std::optional<{c}>'))
        structs[name] = full; structs[name + 'Partial'] = part
        order.append(('s', name)); order.append(('s', name + 'Partial'))

# Order structs so that each comes after what it holds
def deps(s):
    d = set()
    for _, _, t in structs[s]:
        for w in re.findall(r'\w+', t):
            if w in structs and w != s: d.add(w)
    return d
done, seq = set(), []
def visit(s):
    if s in done: return
    done.add(s)
    for d in sorted(deps(s)): visit(d)
    seq.append(s)
for k, n in order:
    if k == 's': visit(n)

h = ['#pragma once', '', '// Made by native/tools/v4-config-gen.py from upstream\'s lc-sim/src/config (revision 10): do not edit by hand', '',
     '#include <nlohmann/json_fwd.hpp>', '', '#include <array>', '#include <map>', '#include <optional>', '#include <string>', '#include <string_view>', '#include <vector>', '',
     '/// A car\'s physics as physics V4 reads it (upstream\'s `CarPhysicsConfig`, the TS\'s), field for field: an optional field',
     '/// is a `std::optional`, a string union an enum, `LutPoints` a list of `[x, y]`. Member names are the Rust\'s in camelCase.',
     'namespace lcd::v4 {', '', 'using LutPoints = std::vector<std::array<double, 2>>;', '']
for k, n in order:
    if k == 'e':
        h.append(f'enum class {n} {{ {", ".join(v for v, _ in enums[n])} }};')
        h.append(f'/// The name the TS uses')
        h.append(f'std::string_view nameOf({n} v);')
h.append('')
# Methods of the Rust's own impl blocks that the car uses
EXTRA = {'PerformanceModes': [
    '    const PerformanceModeData& get(PerformanceModeName m) const {',
    '        switch (m) {',
    '        case PerformanceModeName::Psh: return psh;',
    '        case PerformanceModeName::Rac: return rac;',
    '        case PerformanceModeName::Bal: return bal;',
    '        case PerformanceModeName::Lic: return lic;',
    '        case PerformanceModeName::Chr: return chr;',
    '        }',
    '        return rac;',
    '    }']}
for s in seq:
    h.append(f'struct {s} {{')
    for mem, j, t in structs[s]:
        init = '{}' if t in ('double', 'bool') else ''
        if t in enums: init = '{}'
        h.append(f'    {t} {mem}{init};')
    h.extend(EXTRA.get(s, []))
    h.append('};')
    h.append('')
for s_ in seq:
    if s_.endswith('Partial') and s_[:-7] in structs:
        h.append(f'/// `{{ ...base, ...over }}`: the fields `over` gives, over `base`\'s')
        h.append(f'{s_[:-7]} merged(const {s_[:-7]}& base, const {s_}* over);')
h.append('')
h.append('/// A config from its JSON (a registration envelope\'s `config`); throws on a wrong type or name')
h.append('CarPhysicsConfig readCarConfig(const nlohmann::json& j);')
h.append('')
h.append('} // namespace lcd::v4')
(out / 'car_config.hpp').write_text('\n'.join(h) + '\n')

c = ['// Made by native/tools/v4-config-gen.py from upstream\'s lc-sim/src/config (revision 10): do not edit by hand',
     '#include "v4/car_config.hpp"', '', '#include <nlohmann/json.hpp>', '', '#include <cmath>', '#include <limits>', '#include <stdexcept>', '',
     'namespace lcd::v4 {', '', 'namespace {', '', 'using Json = nlohmann::json;', '',
     '// A number: JSON\'s, or "Infinity", "-Infinity", "NaN" (the TS\'s lap energy without a cap)',
     'void read(const Json& j, double& v) {',
     '    if (j.is_string()) {',
     '        const std::string& s = j.get_ref<const std::string&>();',
     '        if (s == "Infinity")', '            v = std::numeric_limits<double>::infinity();',
     '        else if (s == "-Infinity")', '            v = -std::numeric_limits<double>::infinity();',
     '        else if (s == "NaN")', '            v = std::numeric_limits<double>::quiet_NaN();',
     '        else', '            throw std::runtime_error("not a number: " + s);', '        return;', '    }',
     '    v = j.get<double>();', '}',
     'void read(const Json& j, bool& v) {', '    v = j.get<bool>();', '}',
     'void read(const Json& j, std::string& v) {', '    v = j.get<std::string>();', '}']
for k, n in order:
    if k == 'e':
        c.append(f'void read(const Json& j, {n}& v) {{')
        c.append('    const std::string& s = j.get_ref<const std::string&>();')
        for var, js in enums[n]:
            c.append(f'    if (s == "{js}") {{')
            c.append(f'        v = {n}::{var};')
            c.append('        return;')
            c.append('    }')
        c.append(f'    throw std::runtime_error("not a {n}: " + s);')
        c.append('}')
for s in seq:
    c.append(f'void read(const Json& j, {s}& v);')
c += ['template <typename T> void read(const Json& j, std::optional<T>& v);', 'template <typename T> void read(const Json& j, std::vector<T>& v);', 'template <typename T, std::size_t N> void read(const Json& j, std::array<T, N>& v);', 'template <typename K, typename T> void read(const Json& j, std::map<K, T>& v);',
      'template <typename T> void read(const Json& j, std::optional<T>& v) {', '    if (j.is_null()) {', '        v.reset();', '        return;', '    }', '    v.emplace();', '    read(j, *v);', '}',
      'template <typename T> void read(const Json& j, std::vector<T>& v) {', '    v.clear();', '    for (const Json& x : j) {', '        v.emplace_back();', '        read(x, v.back());', '    }', '}',
      'template <typename T, std::size_t N> void read(const Json& j, std::array<T, N>& v) {', '    if (j.size() != N)', '        throw std::runtime_error("a list of the wrong length");', '    for (std::size_t i = 0; i < N; ++i)', '        read(j[i], v[i]);', '}',
      'template <typename K, typename T> void read(const Json& j, std::map<K, T>& v) {', '    v.clear();', '    for (const auto& [key, x] : j.items()) {', '        K k{};', '        read(Json(key), k);', '        read(x, v[k]);', '    }', '}',
      '/// A field of an object: an optional one may be missing', 'template <typename T> void field(const Json& j, const char* name, T& v) {', '    const auto at = j.find(name);', '    if (at == j.end())', '        throw std::runtime_error(std::string("missing: ") + name);', '    read(*at, v);', '}',
      'template <typename T> void field(const Json& j, const char* name, std::optional<T>& v) {', '    const auto at = j.find(name);', '    if (at == j.end()) {', '        v.reset();', '        return;', '    }', '    read(*at, v);', '}',
      '/// No field the struct doesn\'t know (serde\'s `deny_unknown_fields`)', 'void known(const Json& j, std::initializer_list<const char*> names) {', '    for (const auto& [key, x] : j.items()) {', '        bool found = false;', '        for (const char* n : names)', '            found = found || key == n;', '        if (!found)', '            throw std::runtime_error("unknown field: " + key);', '    }', '}']
for s in seq:
    c.append(f'void read(const Json& j, {s}& v) {{')
    c.append('    known(j, {' + ', '.join(f'"{js}"' for _, js, _ in structs[s]) + '});')
    for mem, js, t in structs[s]:
        c.append(f'    field(j, "{js}", v.{mem});')
    c.append('}')
c.append('')
c.append('} // namespace')
c.append('')
for k, n in order:
    if k == 'e':
        c.append(f'std::string_view nameOf({n} v) {{')
        c.append('    switch (v) {')
        for var, js in enums[n]:
            c.append(f'    case {n}::{var}:')
            c.append(f'        return "{js}";')
        c.append('    }')
        c.append('    return "";')
        c.append('}')
for s_ in seq:
    if s_.endswith('Partial') and s_[:-7] in structs:
        b = s_[:-7]
        c.append(f'{b} merged(const {b}& base, const {s_}* over) {{')
        c.append(f'    {b} v = base;')
        c.append('    if (!over)')
        c.append('        return v;')
        for mem, js, t in structs[s_]:
            full_t = dict((m, tt) for m, _, tt in structs[b])[mem]
            c.append(f'    if (over->{mem})')
            c.append(f'        v.{mem} = ' + (f'*over->{mem};' if not full_t.startswith('std::optional') else f'over->{mem};'))
        c.append('    return v;')
        c.append('}')
c += ['', 'CarPhysicsConfig readCarConfig(const nlohmann::json& j) {', '    CarPhysicsConfig c;', '    read(j, c);', '    return c;', '}', '', '} // namespace lcd::v4']
(out / 'car_config.cpp').write_text('\n'.join(c) + '\n')
print(len(enums), 'enums', len(structs), 'structs')
