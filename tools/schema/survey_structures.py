"""Report aggregate grammar and value statistics for local Equator presets."""

import argparse
from collections import Counter, defaultdict
from decimal import Decimal
import json
from pathlib import Path
import re


TAG = re.compile(r'<!--.*?-->|<\?.*?\?>|<(/?)([\w.:-]+)((?:"[^"]*"|[^"<>])*)>', re.S)
ATTRIBUTE = re.compile(r'\s+([\w.:-]+)\s*=\s*"([^"]*)"')
NUMBER = re.compile(r'[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?')
VERSION = re.compile(r'[0-9]+\.[0-9]+\.[0-9]+')
SLOT = re.compile(r'Effect (1[0-2]|[1-9]) (.+)')
SOURCE = re.compile(r'Source ([1-6]) (.+)')
KEY = re.compile(r'KEYTRACKING[1-4]')


def elements(data):
    stack = []
    end = 0
    for match in TAG.finditer(data):
        if '<' in data[end:match.start()]:
            raise ValueError
        end = match.end()
        close, name, body = match.groups()
        if name is None:
            continue
        if close:
            if body.strip() or not stack or stack.pop() != name:
                raise ValueError
            continue
        empty = body.rstrip().endswith('/')
        if empty:
            body = body.rstrip()[:-1]
        attrs = dict(ATTRIBUTE.findall(body))
        if ATTRIBUTE.sub('', body).strip():
            raise ValueError
        yield tuple(stack), name, attrs, empty
        if not empty:
            stack.append(name)
    if stack or '<' in data[end:]:
        raise ValueError


def form(value):
    if not value:
        return 'empty'
    if NUMBER.fullmatch(value):
        return 'exponent' if 'e' in value.lower() else 'decimal' if '.' in value else 'integer'
    if ':' in value:
        return 'colon-delimited text'
    if re.fullmatch(r'[0-9a-fA-F]{32}|[0-9a-fA-F]{8}(?:-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12}', value):
        return 'hex identifier'
    return 'text'


def new_report():
    return {
        'files': 0,
        'grammar': Counter(),
        'value forms': defaultdict(Counter),
        'numeric ranges': {},
        'effect types': Counter(),
        'effect slot order': Counter(),
        'effect fields by active type': defaultdict(dict),
        'source types': Counter(),
        'source fields by active type': defaultdict(Counter),
        'wavetable id/name presence': Counter(),
        'connection counts': Counter(),
        'connection node counts': Counter(),
        'repeated source/destination pairs': Counter(),
        'keytracking point counts': Counter(),
        'keytracking pitch order': Counter(),
    }


def stats(table, key, value):
    record = table.setdefault(key, {'count': 0, 'forms': Counter(), 'min': None, 'max': None})
    kind = form(value)
    record['count'] += 1
    record['forms'][kind] += 1
    if kind in ('integer', 'decimal', 'exponent'):
        number = Decimal(value)
        record['min'] = number if record['min'] is None else min(record['min'], number)
        record['max'] = number if record['max'] is None else max(record['max'], number)


def type_key(value):
    if NUMBER.fullmatch(value):
        number = Decimal(value)
        if 0 <= number <= 16 and number == number.to_integral_value():
            return str(int(number))
    return 'other'


def summarize(report, nodes):
    report['files'] += 1
    params = {}
    effect_order = []
    waves = []
    pairs = Counter()
    connection_nodes = []
    pitches = {}
    for parents, name, attrs, empty in nodes:
        path = '/'.join((*parents, name))
        report['grammar'][f'{path} ({", ".join(sorted(attrs))}) {"self-closing" if empty else "paired"}'] += 1
        for key, value in attrs.items():
            label = f'{path}@{key}'
            report['value forms'][label][form(value)] += 1
            if (
                ('MODMATRIX' in parents and key in ('weight', 'x', 'y', 'coef'))
                or (len(parents) == 2 and KEY.fullmatch(parents[-1]) and key in ('pitch', 'amount'))
                or (KEY.fullmatch(name) and key == 'mode')
            ):
                stats(report['numeric ranges'], label, value)
        if parents == ('EQUATOR_PRESET',) and name == 'PARAM':
            params[attrs.get('id', '')] = attrs.get('value', '')
        elif parents[-1:] == ('EFFECT_CHAIN',):
            effect_order.append(name)
        elif parents[-1:] == ('WAVETABlE',) and re.fullmatch(r'SLOT[0-5]', name):
            shape = '/'.join('absent' if key not in attrs else 'set' if attrs[key] else 'empty'
                             for key in ('id', 'name'))
            waves.append((int(name[-1]) + 1, shape, form(attrs.get('id', ''))))
        elif parents == ('EQUATOR_PRESET', 'MODMATRIX') and name == 'CONNECTION':
            pairs[attrs.get('source'), attrs.get('dest')] += 1
            connection_nodes.append(0)
        elif parents == ('EQUATOR_PRESET', 'MODMATRIX', 'CONNECTION', 'CURVE_STATE') and name == 'NODE':
            connection_nodes[-1] += 1
        elif KEY.fullmatch(name) and parents == ('EQUATOR_PRESET',):
            pitches[name] = []
        elif name == 'NODE' and len(parents) == 2 and parents[-1] in pitches:
            pitch = attrs.get('pitch', '')
            pitches[parents[-1]].append(Decimal(pitch) if NUMBER.fullmatch(pitch) else None)

    if effect_order:
        report['effect slot order'][' '.join(effect_order)] += 1
    for slot, shape, kind in waves:
        source = type_key(params.get(f'Source {slot} Type', ''))
        report['wavetable id/name presence'][f'{source}: {shape} ({kind} id)'] += 1
    report['connection counts'][str(sum(pairs.values()))] += 1
    report['connection node counts'].update(map(str, connection_nodes))
    report['repeated source/destination pairs'][str(sum(count > 1 for count in pairs.values()))] += 1
    for name, points in pitches.items():
        report['keytracking point counts'][str(len(points))] += 1
        if None in points:
            order = 'nonnumeric'
        elif points != sorted(points):
            order = 'decreasing step'
        elif len(points) != len(set(points)):
            order = 'repeated pitch'
        else:
            order = 'increasing'
        report['keytracking pitch order'][f'{name}: {order}'] += 1
    for key, value in params.items():
        source = SOURCE.fullmatch(key)
        if source:
            slot, field = source.groups()
            if field == 'Type':
                report['source types'][type_key(value)] += 1
            else:
                active = type_key(params.get(f'Source {slot} Type', ''))
                report['source fields by active type'][active][field] += 1
        match = SLOT.fullmatch(key)
        if not match:
            continue
        slot, field = match.groups()
        if field == 'Type':
            report['effect types'][type_key(value)] += 1
        elif field != 'Enabled' and not field.endswith('Mixer Gain'):
            active = type_key(params.get(f'Effect {slot} Type', ''))
            stats(report['effect fields by active type'][active], field, value)


def survey(root):
    versions = defaultdict(new_report)
    rejected = 0
    for path in root.rglob('*.equatorpreset'):
        try:
            nodes = list(elements(path.read_text(encoding='utf-8-sig')))
            parents, name, attrs, _ = nodes[0]
            version = attrs.get('version', '')
            if parents or name != 'EQUATOR_PRESET' or not VERSION.fullmatch(version):
                raise ValueError
        except (IndexError, OSError, ValueError):
            rejected += 1
            continue
        summarize(versions[version], nodes)
    return {'rejected': rejected, 'versions': versions}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('roots', nargs='+', type=Path)
    args = parser.parse_args()
    for root in args.roots:
        if not root.is_dir():
            parser.error(f'Input directory does not exist: {root}')
    print(json.dumps([survey(root) for root in args.roots], indent=2, sort_keys=True, default=str))


if __name__ == '__main__':
    main()
