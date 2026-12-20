// Compares the names used by the code with a Dumper-7/Dumper-8 dump.
// node tests/check_sdk.mjs <dump folder> [file filter]
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const [dump, filter = ''] = process.argv.slice(2);
if (!dump) { console.log('usage: node check_sdk.mjs <dump folder> [file filter]'); process.exit(2); }
const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const load = name => JSON.parse(fs.readFileSync(path.join(dump, 'Dumpspace', name), 'utf8')).data;

const types = new Map();
for (const file of ['ClassesInfo.json', 'StructsInfo.json'])
    for (const entry of load(file))
        for (const [name, members] of Object.entries(entry)) {
            const type = { parents: [], props: new Map(), funcs: new Map() };
            for (const member of members)
                for (const [key, value] of Object.entries(member))
                    key === '__InheritInfo' ? (type.parents = value) : key !== '__MDKClassSize' && type.props.set(key.replace(/ : \d+$/, ''), value);
            types.set(name, type);
        }
for (const entry of load('FunctionsInfo.json'))
    for (const [name, funcs] of Object.entries(entry))
        for (const func of funcs)
            for (const [key, value] of Object.entries(func)) {
                if (!types.has(name)) types.set(name, { parents: [], props: new Map(), funcs: new Map() });
                types.get(name).funcs.set(key, value);
            }
const enums = new Set(load('EnumsInfo.json').flatMap(Object.keys));

const children = new Map();
for (const [name, type] of types) for (const parent of type.parents.slice(0, 1)) children.set(parent, [...(children.get(parent) ?? []), name]);
const find = (name, kind, member) => {
    const type = types.get(name);
    if (!type) return null;
    if (type[kind].has(member)) return { owner: name, value: type[kind].get(member) };
    for (const parent of type.parents) { const hit = types.get(parent)?.[kind].get(member); if (hit) return { owner: parent, value: hit }; }
    return null;
};
const below = (name, kind, member) => { for (const child of children.get(name) ?? []) { if (types.get(child)[kind].has(member)) return child; const hit = below(child, kind, member); if (hit) return hit; } return null; };
const anywhere = (kind, member) => [...types].filter(([, type]) => type[kind].has(member)).map(([name]) => name);

const files = [];
(function walk(dir) {
    for (const item of fs.readdirSync(dir, { withFileTypes: true })) {
        const full = path.join(dir, item.name);
        if (item.isDirectory()) { if (!/ImGui|libcurl|x64|Release/i.test(item.name)) walk(full); }
        else if (/\.(h|cpp)$/.test(item.name) && !/Memcury|hde64|Finders/i.test(item.name)) files.push(full);
    }
})(root);

let checked = 0;
const report = [];
for (const file of files) {
    if (file.includes(`${path.sep}tests${path.sep}`) || !file.toLowerCase().includes(filter.toLowerCase())) continue;
    let current = null, base = null;
    fs.readFileSync(file, 'latin1').split(/\r?\n/).forEach((text, index) => {
        const line = text.replace(/\/\/.*$/, '');
        const at = `${path.basename(file)}:${index + 1}`;
        const open = line.match(/^\s*(?:class|struct)\s+(\w+)(?:\s+final)?(?:\s*:\s*public\s+(\w+))?\s*\{?\s*$/);
        if (open) { current = open[1]; base = open[2]; }
        const common = line.match(/(?:UCLASS|USCRIPTSTRUCT)_COMMON_MEMBERS\((\w+)\)/);
        if (common) { checked++; if (!types.has(common[1])) report.push(`${at}  type ${common[1]} doesn't exist`); }
        const member = line.match(/DEFINE_(STRUCT_|STATIC_)?(BITFIELD_)?(PROP|FUNC)\((\w+)/);
        if (member && current) {
            checked++;
            const owner = types.has(current) ? current : base, kind = member[3] === 'PROP' ? 'props' : 'funcs';
            if (owner && types.has(owner) && !find(owner, kind, member[4])) {
                const child = below(owner, kind, member[4]);
                report.push(`${at}  ${owner}::${member[4]} (${kind === 'props' ? 'property' : 'function'}) ${child ? `only in ${child}` : 'missing'}`);
            }
        }
        for (const hit of line.matchAll(/Find(Class|Struct)\("(\w+)"\)/g)) { checked++; if (!['A', 'U', 'F', 'I'].some(prefix => types.has(prefix + hit[2]))) report.push(`${at}  FindClass ${hit[2]} doesn't exist`); }
        for (const hit of line.matchAll(/(GetFunction|GetOffset|GetProperty)\("(\w+)"/g)) { checked++; if (!anywhere(hit[1] === 'GetFunction' ? 'funcs' : 'props', hit[2]).length) report.push(`${at}  ${hit[1]}("${hit[2]}") isn't in any type`); }
    });
}
console.log(`${types.size} types and ${enums.size} enums in the dump, ${checked} lookups checked, ${report.length} not on this build\n`);
for (const line of report) console.log(line);
