#!/usr/bin/env python3
"""Checks the machine-readable report of gfc-cli (--format json, CLI-004).

Runs `validate` and `evaluate` on valid, invalid and missing files, each with both formats, and checks that

- standard output is one document that fits schemas/gfc.report-1.schema.json, and nothing else is printed,
- the report uses no member that the schema does not know, and every member of the schema occurs in a report,
- both formats report the same: exit code, diagnostics, failed checks and totals.

Usage: check_report.py <gfc-cli> <schema folder> <examples> <data folder>   (exit code 1 on a difference)
"""

import copy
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


def objects(value):
    """Lists all objects in a document or schema.

    :param value: the document or a part of it.
    :returns: the objects, the outer ones first.
    """
    if isinstance(value, dict):
        yield value
    for child in value.values() if isinstance(value, dict) else value if isinstance(value, list) else ():
        yield from objects(child)


def closed(schema):
    """Makes a schema refuse unknown members, so that a member without documentation is noticed.

    :param schema: the published schema, which allows them.
    :returns: a copy that refuses them.
    """
    strict = copy.deepcopy(schema)
    for part in list(objects(strict)):
        if part.get('type') == 'object' and 'properties' in part:
            part['additionalProperties'] = False
    return strict


def as_line(diagnostic):
    """Writes a diagnostic as the text output does.

    :param diagnostic: the diagnostic of a report.
    :returns: the line.
    """
    place = [str(diagnostic[key]) for key in ('source', 'pointer', 'column') if key in diagnostic]
    return f'{":".join(place)}: {diagnostic["severity"]}: {diagnostic["message"]}'


def text_of(report):
    """Lists what the text output must say about the files and the flows of a report.

    :param report: the report.
    :returns: the lines, sorted, without indentation and without the values.
    """
    errors = sum(diagnostic['severity'] == 'error' for diagnostic in report['diagnostics'])
    lines = [f'{report["library_files"]} library file(s), {report["flow_files"]} flow file(s) checked, {errors} error(s)']
    for flow in report['flows']:
        results = flow['nodes'] + flow['links'] + [flow]
        failed = [check for result in results for check in result['checks'] if not check['passed']]
        broken = [diagnostic for result in results for diagnostic in result['diagnostics']]
        lines += [f'{check["severity"]}: {check["message"]}' for check in failed]
        lines += [f'error: {diagnostic["message"]}' for diagnostic in broken]
        links = f', {len(flow["links"])} link(s) with a type' if flow['links'] else ''
        errors = len(broken) + sum(check['severity'] == 'error' for check in failed)
        warnings = sum(check['severity'] == 'warning' for check in failed)
        lines.append(f'{len(flow["nodes"])} node(s){links}, {errors} error(s), {warnings} warning(s)')
    return sorted(lines)


def problems_of(run, validator):
    """Runs one command with both formats and compares them.

    :param run: runs gfc-cli with a format; returns the finished process.
    :param validator: the strict validator of the report.
    :returns: pair of the report and the messages.
    """
    text, written = run('text'), run('json')
    if text.returncode not in (0, 1):
        return {}, [f'exit code {text.returncode}: {text.stderr}']
    report = json.loads(written.stdout)
    problems = [f'{error.json_path}: {error.message}' for error in validator.iter_errors(report)]
    if problems:
        return report, problems
    if written.stderr:
        problems.append(f'the JSON output also prints {written.stderr!r}')
    if not text.returncode == written.returncode == (0 if report['valid'] else 1):
        problems.append(f'exit codes: text {text.returncode}, JSON {written.returncode}, "valid" is {report["valid"]}')
    if text.stderr.splitlines() != [as_line(diagnostic) for diagnostic in report['diagnostics']]:
        problems.append(f'other diagnostics than the text output:\n{text.stderr}')
    printed = sorted(line.strip() for line in text.stdout.splitlines() if re.match(r'\s*(info|warning|error): |\d+ (library|node)', line))
    if printed != text_of(report):
        problems.append(f'other results than the text output:\n{text.stdout}')
    return report, problems


def unused_members(schema, reports):
    """Finds members of the schema that no report has.

    :param schema: the schema.
    :param reports: all reports.
    :returns: a message for each.
    """
    used = {key for part in objects(reports) for key in part}
    known = {key for part in objects(schema) if part.get('type') == 'object' for key in part.get('properties', {})}
    return [f'no report has the member "{key}"' for key in sorted(known - used)]


def main():
    """Checks all reports.

    :returns: the exit code.
    """
    program, schema_folder, examples, data = sys.argv[1:]
    schema = json.loads((pathlib.Path(schema_folder) / 'gfc.report-1.schema.json').read_text(encoding='utf-8'))
    jsonschema.Draft202012Validator.check_schema(schema)
    validator = jsonschema.Draft202012Validator(closed(schema))
    reports, problems = [], []
    with tempfile.TemporaryDirectory() as folder:
        # A quotation mark has to be escaped in JSON. Windows does not allow it in a file name.
        broken = pathlib.Path(folder) / ('broken ü.json' if os.name == 'nt' else 'broken "ü".json')
        broken.write_text('{ "format": ', encoding='utf-8')
        cases = [[examples], [examples, f'{data}/overloaded.json', f'{data}/undersized_cable.json'], [f'{data}/invalid'], [f'{data}/schema'],
                 [f'{data}/report'], [f'{data}/report', f'{data}/deleted_node.json'],
                 [broken, f'{folder}/missing.json', examples]]
        for command in ('validate', 'evaluate'):
            for paths in cases:
                def run(output, command=command, paths=paths):
                    """Runs gfc-cli.

                    :param output: the value of --format.
                    :param command: the command.
                    :param paths: the files and folders.
                    :returns: the finished process.
                    """
                    return subprocess.run([program, command, '--format', output, *paths], capture_output=True, encoding='utf-8', check=False)

                report, found = problems_of(run, validator)
                reports.append(report)
                problems += [f'{command} {" ".join(map(str, paths))}: {problem}' for problem in found]
    problems += unused_members(schema, reports)
    print(f'{len(reports)} reports checked, {len(problems)} difference(s)')
    for problem in problems:
        print(problem, file=sys.stderr)
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
