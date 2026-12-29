#!/usr/bin/env python3
"""Compares the JSON schemas with the decoder of gfc-cli, so they cannot drift apart (DOC-005).

The decoder is the reference. Two documents in data/schema use every member of the formats (a third one
is the library they require). From them, the test derives documents with one change each and asks both the schema and
the code behind `gfc-cli validate`. There are thousands of them, so a program that checks many documents in one run
(validate_documents.cpp) takes the place of gfc-cli:

- a missing member: the schema and the decoder must agree on whether it is required,
- a member in a place where it does not belong: both must refuse it,
- a value of another type: both must refuse it,
- another text or number: the schema may refuse it only if the decoder does, too.

The last rule is one-sided, because a schema cannot check units, formulas and references. In addition, the schema
must accept every valid document given on the command line.

Usage: compare_schemas.py <validate_documents> <schema folder> <data folder> <file or folder>...   (exit code 1 on a difference)
"""

import concurrent.futures
import copy
import itertools
import json
import os
import pathlib
import re
import subprocess
import sys
import tempfile

try:
    import jsonschema
except ImportError:
    print('The Python package jsonschema is not installed: rebuild the dev container.', file=sys.stderr)
    sys.exit(1 if os.environ.get('CI') else 77)  # 77: skipped (SKIP_RETURN_CODE in CMakeLists.txt)

sys.dont_write_bytecode = True  # no __pycache__ in the source folder
sys.path.append(str(pathlib.Path(__file__).resolve().parents[2] / 'tools'))
from make_fuzz_dictionaries import document_keys  # noqa: E402 (reads the member names from the decoder's source)

LIBRARY = 'gfc.library/1'
FLOW = 'gfc.flow/1'
UNKNOWN_MEMBER = 'no_such_member'
NO_FORMAT = 'not a GFC document'  # what gfc-cli says if "format" is missing
TEXTS = ['', 'x', 'X_1', '1x', '1', '1.2', '01.2.3', '1.2.3-01', '1.2.3-a.', '1.0.0-rc.1+5', '3.0.0',
         'two words', 'a.b', 'a.b[0]', 'a.b[x]', '.', 'ü', '%', '5 A', '-1', 'input', 'info', LIBRARY]
NUMBERS = [0, 1, 1.0, 2.5, -1, 1024, 1025]
CASES_PER_RUN = 250  # few starts of the program, but enough runs to use all processors
ANSWER = re.compile('(.*?)\n\x1e(\\d+)\n', re.DOTALL)  # of validate_documents: the messages, then the exit code


def write(file, document):
    """Writes a document into a new folder.

    :param file: the path of the file.
    :param document: the document.
    :returns: the path.
    """
    file.parent.mkdir()
    file.write_text(json.dumps(document), encoding='utf-8')
    return file


def walk(value, path=()):
    """Lists all values of a document.

    :param value: the document or a part of it.
    :param path: keys and indices that lead to the value.
    :returns: pairs of path and value, the document itself first.
    """
    yield path, value
    children = value.items() if isinstance(value, dict) else enumerate(value) if isinstance(value, list) else ()
    for key, child in children:
        yield from walk(child, (*path, key))


def changed(document, path, change):
    """Copies a document and changes one value.

    :param document: the document.
    :param path: path of the value.
    :param change: receives the object or array that holds the value, and the value's key.
    :returns: the changed copy.
    """
    root = [copy.deepcopy(document)]
    holder, full_path = root, (0, *path)
    for key in full_path[:-1]:
        holder = holder[key]
    change(holder, full_path[-1])
    return root[0]


def replaced(document, path, value):
    """Copies a document with another value in one place.

    :param document: the document.
    :param path: path of the value.
    :param value: the new value.
    :returns: the changed copy.
    """
    return changed(document, path, lambda holder, key: holder.__setitem__(key, value))


def resolve(schema, root):
    """Follows a reference inside a schema.

    :param schema: a schema or a reference to one.
    :param root: the whole schema document.
    :returns: the schema that is meant.
    """
    return root['$defs'][schema['$ref'].rsplit('/', 1)[1]] if '$ref' in schema else schema


def as_list(value):
    """Gives the types a schema allows in one form.

    :param value: the value of "type": a name, a list of names or None.
    :returns: the list of names.
    """
    return value if isinstance(value, list) else [value]


def schema_at(root, path):
    """Finds the schema of a value.

    :param root: the whole schema document.
    :param path: path of the value in a document.
    :returns: the schema of the value, {} if nothing is said about it.
    """
    schema = root
    for key in path:
        schema = resolve(schema, root)
        if isinstance(key, int):
            schema = schema.get('items', {})
        else:
            schema = schema.get('properties', {}).get(key, schema.get('additionalProperties')) or {}
    return resolve(schema, root)


def fixed_objects(document, schema):
    """Finds the objects whose members the format defines, unlike e.g. "outputs", where the author names them.

    :param document: the document.
    :param schema: its schema.
    :returns: triples of path, object and schema.
    """
    for path, value in walk(document):
        part = schema_at(schema, path)
        if isinstance(value, dict) and 'properties' in part:
            yield path, value, part


class Decoder:
    """Asks the code behind `gfc-cli validate` whether documents are valid."""

    def __init__(self, program):
        """Takes over the program.

        :param program: path of validate_documents.
        """
        self.program = program

    def errors(self, needed, documents):
        """Validates documents, each on its own.

        :param needed: the documents that are loaded before each of them.
        :param documents: the documents.
        :returns: for each document, the messages of gfc-cli; empty if it is valid.
        """
        with tempfile.TemporaryDirectory() as name:
            folder = pathlib.Path(name)
            shared = [write(folder / f'needed_{index}' / 'document.json', document) for index, document in enumerate(needed)]
            # A folder for each: GFC looks for missing libraries in the folder of the document.
            calls = [[*shared, write(folder / str(index) / 'document.json', document)] for index, document in enumerate(documents)]
            lines = ''.join('\t'.join(map(str, files)) + '\n' for files in calls)
            result = subprocess.run([self.program], input=lines, capture_output=True, encoding='utf-8', check=False)
        answers = ANSWER.findall(result.stdout)
        if result.returncode != 0 or len(answers) != len(documents):
            raise RuntimeError(f'{self.program} ended with {result.returncode} after {len(answers)} of {len(documents)} '
                               f'documents: {result.stderr}')
        if unexpected := [code for _, code in answers if code not in ('0', '1')]:
            raise RuntimeError(f'gfc-cli would end with {unexpected[0]}')
        return [messages if code == '1' else '' for messages, code in answers]


class Comparison:
    """Compares one schema with the decoder, starting from a document that uses every member."""

    def __init__(self, schema, document, needed, decoder):
        """Takes over what is compared.

        :param schema: the JSON schema.
        :param document: a valid document that uses every member.
        :param needed: the documents that must be loaded before it.
        :param decoder: a Decoder.
        """
        jsonschema.Draft202012Validator.check_schema(schema)
        self.schema = schema
        self.document = document
        self.needed = needed
        self.decoder = decoder
        self.validator = jsonschema.Draft202012Validator(schema)

    def unused_members(self):
        """Finds members of the schema that the document does not use.

        :returns: a message for each.
        """
        used = {}
        for _, value, part in fixed_objects(self.document, self.schema):
            used.setdefault(id(part), (part, set()))[1].update(value)
        parts = [self.schema, *self.schema['$defs'].values()]
        parts += [value for _, value in walk(self.schema['properties']) if isinstance(value, dict) and 'properties' in value]
        return [f'the complete document does not use "{key}" ({part["description"]})' for part in parts
                for key in part['properties'].keys() - used.get(id(part), (part, set()))[1]]

    def cases(self, keys):
        """Derives the changed documents.

        :param keys: every member name of the formats.
        :returns: triples of description, document and rule ("required", "optional", "unknown", "type" or "value").
        """
        for path, value, part in fixed_objects(self.document, self.schema):
            for key in value:
                rule = 'required' if key in part.get('required', []) else 'optional'
                yield f'without {(*path, key)}', changed(self.document, (*path, key), lambda holder, last: holder.pop(last)), rule
            for key in keys - part['properties'].keys():
                yield f'{key} added to {path}', replaced(self.document, (*path, key), 'x'), 'unknown'
        for path, value in walk(self.document):
            if path[:1] == ('layout',):
                continue  # belongs to the node editor; GFC accepts anything there
            also_text = 'string' in as_list(schema_at(self.schema, path).get('type')) and not isinstance(value, str)
            for other in ('x', 1.5, True, None, [], {}):
                if also_text and isinstance(other, str):
                    continue  # no other type here, see the texts below
                if type(other) is not type(value) and not (isinstance(value, int) and isinstance(other, float)):
                    yield f'{path} = {other!r}', replaced(self.document, path, other), 'type'
            for other in TEXTS if also_text or isinstance(value, str) else NUMBERS if isinstance(value, int) else ():
                yield f'{path} = {other!r}', replaced(self.document, path, other), 'value'
            if isinstance(value, dict) and 'properties' not in schema_at(self.schema, path):
                for name in TEXTS:
                    yield f'{path} with only {name!r}', replaced(self.document, path, dict([(name, next(iter(value.values())))])), 'value'

    def check(self, description, document, rule, errors):
        """Compares the answers of the schema and the decoder about one changed document.

        :param description: what was changed.
        :param document: the changed document.
        :param rule: which result is expected, see cases().
        :param errors: the messages of the decoder.
        :returns: a message if they differ in a way the rule forbids, otherwise None.
        """
        refused = not self.validator.is_valid(document)
        if rule in ('required', 'optional'):
            missing = "missing member '" in errors or NO_FORMAT in errors
            wrong = refused != missing or refused != (rule == 'required')
        elif rule == 'unknown':
            wrong = not refused or "unknown member '" not in errors
        elif rule == 'type':
            wrong = not refused or not errors
        else:
            wrong = refused and not errors
        if not wrong:
            return None
        return f'{description} [{rule}]: the schema {"refuses" if refused else "accepts"} it, gfc-cli says: {errors.strip() or "valid"}'

    def run(self, keys, pool):
        """Checks the document and everything derived from it.

        :param keys: every member name of the formats.
        :param pool: an executor for parallel runs of the decoder.
        :returns: pair of the number of cases and the messages.
        """
        problems = self.unused_members()
        problems += [f'the complete document is refused: {error.message}' for error in self.validator.iter_errors(self.document)]
        if errors := self.decoder.errors(self.needed, [self.document])[0]:
            problems.append(f'gfc-cli refuses the complete document: {errors}')
        cases = list(self.cases(keys))
        documents = [document for _, document, _ in cases]
        parts = [documents[start:start + CASES_PER_RUN] for start in range(0, len(documents), CASES_PER_RUN)]
        errors = itertools.chain.from_iterable(pool.map(lambda part: self.decoder.errors(self.needed, part), parts))
        return len(cases), problems + [message for case, found in zip(cases, errors) if (message := self.check(*case, found))]


def refused_files(schemas, places):
    """Checks valid documents against their schema.

    :param schemas: format -> schema.
    :param places: files and folders.
    :returns: a message for every problem.
    """
    problems = []
    for place in map(pathlib.Path, places):
        for file in sorted(place.rglob('*.json')) if place.is_dir() else [place]:
            document = json.loads(file.read_text(encoding='utf-8'))
            validator = jsonschema.Draft202012Validator(schemas[document['format']])
            problems += [f'{file}: {error.json_path}: {error.message}' for error in validator.iter_errors(document)]
    return problems


def main():
    """Runs all comparisons.

    :returns: the exit code.
    """
    program, schema_folder, data_folder, *valid = sys.argv[1:]

    def load(folder, name):
        """Reads a JSON file.

        :param folder: its folder.
        :param name: its name.
        :returns: the content.
        """
        return json.loads((pathlib.Path(folder) / name).read_text(encoding='utf-8'))

    schemas = {LIBRARY: load(schema_folder, 'gfc.library-1.schema.json'), FLOW: load(schema_folder, 'gfc.flow-1.schema.json')}
    base, library, flow = (load(data_folder, f'{name}.json') for name in ('base_library', 'complete_library', 'complete_flow'))
    # With the names from the decoder's source, a new member there is noticed although no schema knows it.
    keys = {UNKNOWN_MEMBER, *document_keys()} | {key for schema in schemas.values() for _, value in walk(schema) if isinstance(value, dict)
            for key in value.get('properties', {}) if isinstance(value.get('properties'), dict)}
    problems = refused_files(schemas, valid)
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        decoder = Decoder(program)
        for schema, document, needed in ((schemas[LIBRARY], library, [base]), (schemas[FLOW], flow, [base, library])):
            count, found = Comparison(schema, document, needed, decoder).run(keys, pool)
            print(f'{document["format"]}: {count} changed documents compared, {len(found)} difference(s)')
            problems += found
    for problem in problems:
        print(problem, file=sys.stderr)
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
