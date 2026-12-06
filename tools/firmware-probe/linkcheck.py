#!/usr/bin/env python3
"""Static linkage check of HMI+ module JARs against a factory MOI3 HMI.

For every class/method/field reference in the module JARs that points outside
the modules and outside java.*/javax.*, verify that it resolves (including
inherited members) in the supplied factory JARs.  Also lists reflective string
constants that name factory classes.

Usage: linkcheck.py MODULE_DIR_OR_JARS... -- FACTORY_JARS...
"""
import struct
import sys
import zipfile
from collections import defaultdict


def parse(data):
    """Return (name, super, interfaces, methods, fields, refs, strings)."""
    if data[:4] != b'\xca\xfe\xba\xbe':
        return None
    pos = 10
    count = struct.unpack('>H', data[8:10])[0]
    cp = [None] * count
    i = 1
    while i < count:
        tag = data[pos]
        if tag == 1:
            n = struct.unpack('>H', data[pos + 1:pos + 3])[0]
            cp[i] = ('utf8', data[pos + 3:pos + 3 + n].decode('utf-8', 'replace'))
            pos += 3 + n
        elif tag in (3, 4):
            pos += 5
        elif tag in (5, 6):
            pos += 9
            i += 1
        elif tag == 7:
            cp[i] = ('class', struct.unpack('>H', data[pos + 1:pos + 3])[0]); pos += 3
        elif tag == 8:
            cp[i] = ('string', struct.unpack('>H', data[pos + 1:pos + 3])[0]); pos += 3
        elif tag in (9, 10, 11):
            a, b = struct.unpack('>HH', data[pos + 1:pos + 5])
            cp[i] = ({9: 'field', 10: 'method', 11: 'imethod'}[tag], a, b); pos += 5
        elif tag == 12:
            cp[i] = ('nat',) + struct.unpack('>HH', data[pos + 1:pos + 5]); pos += 5
        elif tag == 15:
            pos += 4
        elif tag == 16:
            pos += 3
        elif tag == 18:
            pos += 5
        else:
            raise ValueError('bad constant tag %d' % tag)
        i += 1

    def utf(k):
        return cp[k][1]

    def cls(k):
        return utf(cp[k][1])

    access, this, sup = struct.unpack('>HHH', data[pos:pos + 6]); pos += 6
    name = cls(this)
    superclass = cls(sup) if sup else None
    n = struct.unpack('>H', data[pos:pos + 2])[0]; pos += 2
    interfaces = [cls(struct.unpack('>H', data[pos + 2 * j:pos + 2 * j + 2])[0]) for j in range(n)]
    pos += 2 * n
    members = []
    for _ in range(2):
        n = struct.unpack('>H', data[pos:pos + 2])[0]; pos += 2
        found = set()
        for _ in range(n):
            _, nm, desc, attrs = struct.unpack('>HHHH', data[pos:pos + 8]); pos += 8
            found.add((utf(nm), utf(desc)))
            for _ in range(attrs):
                length = struct.unpack('>I', data[pos + 2:pos + 6])[0]
                pos += 6 + length
        members.append(found)
    fields, methods = members
    refs, strings = set(), set()
    for entry in cp:
        if not entry:
            continue
        if entry[0] == 'class':
            refs.add(('class', utf(entry[1]), None, None))
        elif entry[0] in ('field', 'method', 'imethod'):
            owner = cls(entry[1])
            nat = cp[entry[2]]
            refs.add((entry[0], owner, utf(nat[1]), utf(nat[2])))
        elif entry[0] == 'string':
            strings.add(utf(entry[1]))
    return name, superclass, interfaces, methods, fields, refs, strings


def load(paths):
    classes = {}
    for path in paths:
        with zipfile.ZipFile(path) as archive:
            for item in archive.namelist():
                if item.endswith('.class'):
                    parsed = parse(archive.read(item))
                    if parsed:
                        classes.setdefault(parsed[0], parsed + (path,))
    return classes


def main():
    split = sys.argv.index('--')
    modules = load(sys.argv[1:split])
    factory = load(sys.argv[split + 1:])
    own = set(modules)
    external = lambda n: not n.startswith('[') and n not in own and not n.startswith(('java/', 'javax/', 'sun/', 'jdk/'))

    def lookup(owner, kind, name, desc, seen=None):
        seen = seen or set()
        if owner in seen:
            return None
        seen.add(owner)
        info = factory.get(owner) or modules.get(owner)
        if info is None:
            return 'unknown' if owner.startswith(('java/', 'javax/')) else None
        table = info[4] if kind == 'field' else info[3]
        if (name, desc) in table:
            return True
        for parent in ([info[1]] if info[1] else []) + info[2]:
            result = lookup(parent, kind, name, desc, seen)
            if result:
                return result
        return None

    missing_classes, missing_members = defaultdict(set), defaultdict(set)
    checked = 0
    users = defaultdict(set)
    for module_name, info in modules.items():
        jar = info[7].split('/')[-1]
        for kind, owner, name, desc in info[5]:
            if not external(owner):
                continue
            checked += 1
            if owner not in factory:
                missing_classes[owner].add(jar)
                continue
            if kind != 'class' and not lookup(owner, kind, name, desc):
                missing_members['%s.%s %s' % (owner, name, desc)].add(jar)
        for s in info[6]:
            if s.startswith(('de.vw.', 'org.dsi.', 'generated.', 'com.lge.')):
                users[s].add(jar)

    print('module classes: %d, factory classes: %d, external references checked: %d'
          % (len(modules), len(factory), checked))
    prefixes = defaultdict(int)
    for owner in missing_classes:
        prefixes['/'.join(owner.split('/')[:2])] += 1
    print('\nMISSING CLASSES: %d  by package prefix: %s' % (len(missing_classes), dict(prefixes)))
    for owner in sorted(missing_classes):
        print('  %s  <- %s' % (owner, ', '.join(sorted(missing_classes[owner]))))
    print('\nMISSING MEMBERS: %d' % len(missing_members))
    for member in sorted(missing_members):
        print('  %s  <- %s' % (member, ', '.join(sorted(missing_members[member]))))
    reflective_missing = sorted(s for s in users if s.replace('.', '/').split('$')[0] not in factory
                                and s.replace('.', '/') not in factory)
    print('\nREFLECTIVE FACTORY CLASS NAMES: %d, unresolved: %d' % (len(users), len(reflective_missing)))
    for s in reflective_missing:
        print('  %s  <- %s' % (s, ', '.join(sorted(users[s]))))


if __name__ == '__main__':
    main()
