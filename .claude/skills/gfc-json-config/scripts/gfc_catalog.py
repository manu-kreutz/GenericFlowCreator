#!/usr/bin/env python3
"""Prints what a GFC JSON document may use, read live from the sources so it never drifts from the code.

Subcommands:
  units      built-in quantity kinds (with dimension) and unit symbols, from src/units/catalogue.cppm
  limits     robustness limits, formula keywords and functions, from the C++ sources
  libraries  every gfc.library/1 file found under the given paths: index sets, kinds, units,
             pin types, node types (parameters, pins, values, outputs, checks) and link types
             (carried pin type, connectors, parameters, values, checks, caption, variants)
  flows      every gfc.flow/1 file found under the given paths: libraries, nodes with their types and
             parameter overrides, links with their types; shows which flows a library change affects

Usage: gfc_catalog.py [--root DIR] units | limits | libraries [PATH...] | flows [PATH...]
"""

import argparse
import json
import pathlib
import re
import sys

BASE_SYMBOLS = ('m', 'kg', 's', 'A', 'K', 'mol', 'cd')
SKIPPED_DIRECTORIES = {'.git', 'build', 'install', 'corpus', 'node_modules', '.cache'}

KIND_PATTERN = re.compile(
    r'KindDefinition\{\s*\.name\s*=\s*"(?P<name>[^"]+)"\s*,\s*'
    r'\.dimension\s*=\s*detail::checkedDimension<[^,]+,(?P<exponents>[-\d,\s]+)>\(\)')
UNIT_PATTERN = re.compile(
    r'UnitDefinition\{\s*\.symbol\s*=\s*"(?P<symbol>[^"]+)"\s*,\s*\.kind\s*=\s*"(?P<kind>[^"]+)"\s*,\s*'
    r'\.factor\s*=\s*detail::checkedFactor<[^,]+,\s*(?P<unit>.+?),\s*[^,]+>\(\)\s*,\s*'
    r'\.display\s*=\s*(?P<display>true|false)', re.DOTALL)

# (file, constant, meaning) of every limit a document can hit.
LIMITS = (
    ('src/app/app.cppm', 'MAX_FILE_SIZE', 'bytes per file (16 * 1 MiB)'),
    ('src/io/json/json.cppm', 'MAX_DEPTH', 'JSON nesting levels'),
    ('src/expr/syntax.cppm', 'MAX_FORMULA_LENGTH', 'characters per formula'),
    ('src/expr/syntax.cppm', 'MAX_NESTING', 'nesting levels per formula'),
    ('src/units/dimension.cppm', 'MAX_EXPONENT', 'largest |exponent| of a base dimension'),
    ('src/model/definitions.cppm', 'MAX_PIN_COUNT', 'pins per pin group ("count")'),
)


def dimension_text(exponents):
    """Writes base dimension exponents the way GFC diagnostics do, e.g. m^2*kg*s^-3.

    :param exponents: the exponents of m, kg, s, A, K, mol, cd; missing trailing ones are 0.
    :returns: the dimension as text, or "1" if dimensionless.
    """
    parts = []
    for symbol, exponent in zip(BASE_SYMBOLS, exponents):
        if exponent == 1:
            parts.append(symbol)
        elif exponent != 0:
            parts.append(f'{symbol}^{exponent}')
    return '*'.join(parts) or '1'


def read_source(root, relative):
    """Reads a source file of the repository.

    :param root: the repository root.
    :param relative: the path of the file below the root.
    :returns: the file content.
    """
    return (root / relative).read_text(encoding='utf-8')


def print_units(root):
    """Prints the built-in kinds and units of src/units/catalogue.cppm as Markdown tables.

    :param root: the repository root.
    """
    source = read_source(root, 'src/units/catalogue.cppm')
    kinds = [(match['name'], [int(value) for value in match['exponents'].split(',') if value.strip()])
             for match in KIND_PATTERN.finditer(source)]
    units = [(match['symbol'], match['kind'], ' '.join(match['unit'].split()), match['display'] == 'true')
             for match in UNIT_PATTERN.finditer(source)]
    if not kinds or not units:
        sys.exit('gfc_catalog.py: catalogue.cppm changed its layout; read it directly')

    print('## Built-in kinds (src/units/catalogue.cppm)\n')
    print('| kind | dimension | units (symbol, * = never used to display results) |')
    print('|------|-----------|------------|')
    for name, exponents in kinds:
        symbols = ', '.join(f'`{symbol}`' + ('' if display else '*')
                            for symbol, kind, _, display in units if kind == name)
        print(f'| `{name}` | {dimension_text(exponents)} | {symbols} |')
    print('\n## Built-in units\n')
    print('| symbol | kind | mp-units definition |')
    print('|--------|------|---------------------|')
    for symbol, kind, unit, _ in units:
        print(f'| `{symbol}` | {kind} | `{unit}` |')
    print('\nKinds with equal dimensions (power, apparent_power, reactive_power) are still distinct:\n'
          'they cannot be added, compared or assigned to each other.')


def constant_value(source, name):
    """Finds the initialiser of an `inline constexpr` constant.

    :param source: the C++ source text.
    :param name: the constant name.
    :returns: the initialiser text, or "?" if the constant is not found.
    """
    match = re.search(rf'constexpr\s+[\w:<>, ]+\s+{name}\s*=\s*([^;]+);', source)
    return ' '.join(match[1].split()) if match else '?'


def print_limits(root):
    """Prints the robustness limits, formula keywords and functions found in the C++ sources.

    :param root: the repository root.
    """
    print('## Limits\n')
    print('| limit | value | constant |')
    print('|-------|-------|----------|')
    for relative, name, meaning in LIMITS:
        print(f'| {meaning} | `{constant_value(read_source(root, relative), name)}` | `{name}` in {relative} |')

    syntax = read_source(root, 'src/expr/syntax.cppm')
    keywords = re.search(r'KEYWORDS\{([^}]*)\}', syntax)
    symbols = re.search(r'TWO_CHAR_SYMBOLS\{([^}]*)\}', syntax)
    check = read_source(root, 'src/expr/check.cppm')
    functions = re.findall(r'\.name\s*=\s*"(\w+)",\s*\.function\s*=\s*Function::\w+,\s*\.arity\s*=\s*(\d+)(?:,\s*\.optional\s*=\s*(\d+))?', check)
    print('\n## Formula language\n')
    print(f'- keywords: {keywords[1].strip() if keywords else "?"}')
    print(f'- two-character operators: {symbols[1].strip() if symbols else "?"}')
    print('- functions: ' + ', '.join(
        f'{name}/{arity}' + (f'-{int(arity) + int(optional)}' if optional else '') for name, arity, optional in functions))


def documents(paths, document_format):
    """Finds every GFC document of one format below the given paths.

    :param paths: files or directories to search.
    :param document_format: the format tag, e.g. "gfc.library/1".
    :returns: pairs of (path, parsed document), sorted by path.
    """
    found = []
    for path in paths:
        candidates = [path] if path.is_file() else sorted(path.rglob('*.json'))
        for candidate in candidates:
            if SKIPPED_DIRECTORIES.intersection(candidate.parts):
                continue
            try:
                document = json.loads(candidate.read_text(encoding='utf-8'))
            except (OSError, UnicodeDecodeError, json.JSONDecodeError):
                continue
            if isinstance(document, dict) and document.get('format') == document_format:
                found.append((candidate, document))
    return found


def pin_text(pin):
    """Describes a pin declaration in one line.

    :param pin: the pin object of a node type.
    :returns: e.g. "outlets: input ac3, connector cee16, count 6".
    """
    text = f'{pin.get("name")}: {pin.get("direction")} {pin.get("type")}'
    if 'connector' in pin:
        text += f', connector {pin["connector"]}'
    if 'count' in pin:
        text += f', count {pin["count"]} (group: refer to it as {pin.get("name")}[0..{pin["count"] - 1}])'
    return text


def print_header(definition):
    """Prints the id, title and description of a node type or link type.

    :param definition: the node type or link type object.
    """
    print(f'\n#### `{definition.get("id")}` — {definition.get("title", "")}\n')
    if definition.get('description'):
        print(f'{definition["description"]}\n')


def print_parameters(definition):
    """Prints the parameters of a node type or link type.

    :param definition: the node type or link type object.
    """
    for parameter in definition.get('parameters', []):
        print(f'- parameter `{parameter.get("name")}`: {parameter.get("kind")}, default `{parameter.get("default")}`'
              + (f' — {parameter["description"]}' if parameter.get('description') else ''))


def print_values(definition):
    """Prints the named values of a node type or link type.

    :param definition: the node type or link type object.
    """
    for value in definition.get('values', []):
        kind = f' ({value["kind"]})' if 'kind' in value else ''
        print(f'- value `{value.get("name")}`{kind} = `{value.get("formula")}`')


def print_checks(definition):
    """Prints the checks of a node type, a link type or a flow.

    :param definition: the node type, link type or flow object.
    """
    for check in definition.get('checks', []):
        print(f'- check [{check.get("severity", "error")}] `{check.get("condition")}`')


def print_node_type(node_type):
    """Prints one node type of a library.

    :param node_type: the node type object.
    """
    print_header(node_type)
    print_parameters(node_type)
    for pin in node_type.get('pins', []):
        print(f'- pin {pin_text(pin)}')
    print_values(node_type)
    for target, formula in node_type.get('outputs', {}).items():
        print(f'- output `{target}` = `{formula}`')
    print_checks(node_type)


def connectors_text(definition):
    """Describes the connectors of a link type or variant.

    :param definition: the link type or variant object.
    :returns: e.g. "cee32 -> cee32" (output pin -> input pin), or an empty string if it names none.
    """
    ends = definition.get('connectors')
    return f'{ends.get("from")} -> {ends.get("to")}' if ends else ''


def print_link_type(link_type):
    """Prints one link type of a library with its variants.

    :param link_type: the link type object.
    """
    print_header(link_type)
    print(f'- carries `{link_type.get("carries")}`')
    if connectors_text(link_type):
        print(f'- connectors {connectors_text(link_type)}')
    print_parameters(link_type)
    print_values(link_type)
    print_checks(link_type)
    if 'caption' in link_type:
        print(f'- caption `{link_type["caption"]}`')
    for variant in link_type.get('variants', []):
        details = [f'{name} = {value}' for name, value in variant.get('defaults', {}).items()]
        if connectors_text(variant):
            details.insert(0, f'connectors {connectors_text(variant)}')
        print(f'- variant `{variant.get("id")}`' + (f': {", ".join(details)}' if details else ''))


def print_libraries(paths):
    """Prints every library found below the given paths.

    :param paths: files or directories to search.
    """
    libraries = documents(paths, 'gfc.library/1')
    if not libraries:
        print('No gfc.library/1 files found.')
        return
    for path, document in libraries:
        header = document.get('library', {})
        print(f'## Library `{header.get("id")}` {header.get("version", "")} — {path}\n')
        for reference in document.get('requires', []):
            print(f'- requires `{library_text(reference)}`')
        for name, labels in document.get('index_sets', {}).items():
            print(f'- index set `{name}`: {", ".join(labels)}')
        for kind in document.get('kinds', []):
            print(f'- kind `{kind.get("name")}` with unit `{kind.get("unit")}`')
        for unit in document.get('units', []):
            print(f'- unit `{unit.get("symbol")}` = `{unit.get("equals")}`' + (f' ({unit["kind"]})' if 'kind' in unit else ''))
        for pin_type in document.get('pin_types', []):
            fields = ', '.join(f'{field.get("name")}: {field.get("kind")}'
                               + (f'[{field["over"]}]' if 'over' in field else '')
                               for field in pin_type.get('fields', []))
            print(f'- pin type `{pin_type.get("id")}`: {fields}')
        print('\n### Node types')
        for node_type in document.get('node_types', []):
            print_node_type(node_type)
        if document.get('link_types'):
            print('\n### Link types')
        for link_type in document.get('link_types', []):
            print_link_type(link_type)
        print()


def parameters_text(instance):
    """Lists the parameter values a node or link sets.

    :param instance: the node or link object of a flow.
    :returns: e.g. " (length = 75 m)", or an empty string if it sets none.
    """
    parameters = ', '.join(f'{name} = {value}' for name, value in instance.get('parameters', {}).items())
    return f' ({parameters})' if parameters else ''


def library_text(reference):
    """Names a library as a document refers to it.

    :param reference: its id, or an object with "id" and an optional "version".
    :returns: e.g. "power.events 0.2.0".
    """
    if isinstance(reference, str):
        return reference
    return ' '.join(filter(None, (reference.get('id'), reference.get('version'))))


def print_flows(paths):
    """Prints every flow found below the given paths.

    :param paths: files or directories to search.
    """
    flows = documents(paths, 'gfc.flow/1')
    if not flows:
        print('No gfc.flow/1 files found.')
        return
    for path, document in flows:
        print(f'## Flow {path}\n')
        print(f'- libraries: {", ".join(map(library_text, document.get("libraries", [])))}')
        for node in document.get('nodes', []):
            print(f'- node `{node.get("id")}`: `{node.get("type")}`{parameters_text(node)}')
        for link in document.get('links', []):
            link_type = f': `{link["type"]}`' if 'type' in link else ''
            print(f'- link {link.get("from")} -> {link.get("to")}{link_type}{parameters_text(link)}')
        print_checks(document)
        print()


def main(arguments):
    """Runs the requested subcommand.

    :param arguments: command line arguments without the program name.
    :returns: the exit code.
    """
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--root', type=pathlib.Path, default=pathlib.Path(__file__).resolve().parents[4],
                        help='repository root (default: found from this script)')
    parser.add_argument('command', choices=('units', 'limits', 'libraries', 'flows'))
    parser.add_argument('paths', nargs='*', type=pathlib.Path, help='libraries, flows: files or directories to search')
    options = parser.parse_args(arguments)
    if options.command == 'units':
        print_units(options.root)
    elif options.command == 'limits':
        print_limits(options.root)
    elif options.command == 'libraries':
        print_libraries(options.paths or [options.root])
    else:
        print_flows(options.paths or [options.root])
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
