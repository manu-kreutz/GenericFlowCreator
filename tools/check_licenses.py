#!/usr/bin/env python3
"""Checks that the licences of all third-party code are listed and shipped (DEP-014).

Without options, it compares the table "Dependencies" in THIRD_PARTY_LICENSES.md with the packages and
versions in cmake/Dependencies.cmake and cmake/CPM.cmake, and accepts only licences known to be compatible
with GFC's MIT License.

With --package, it checks an unpacked release for the system it runs on: the list, GFC's own licence and the
licence text of every dependency used in that program must be there.

Usage: check_licenses.py [--package <directory> --used-in <CLI|GUI>]   (exit code 1 if something is missing)
"""

import argparse
import pathlib
import platform
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
LIST_NAME = 'THIRD_PARTY_LICENSES.md'
DOCUMENTS = pathlib.Path('share/doc/gfc')
# A new licence is added here after somebody checked that it is compatible with MIT.
COMPATIBLE = {'MIT', 'Zlib', 'BSD-3-Clause', 'OFL-1.1', 'Apache-2.0'}
PLACES = {'CLI', 'GUI', 'GUI on macOS', 'tests', 'build'}


def listed_dependencies(text):
    """Reads the table of the section "Dependencies".

    :param text: the content of THIRD_PARTY_LICENSES.md.
    :returns: name -> (version, licence, set of places where it is used).
    """
    section = text.partition('\n## Dependencies\n')[2].partition('\n## ')[0]
    rows = [[cell.strip() for cell in line.strip('|').split('|')] for line in section.splitlines() if line.startswith('|')]
    # The first two rows are the head of the table and the line below it.
    return {row[0]: (row[1], row[2], {place.strip() for place in row[3].split(',')}) for row in rows[2:]}


def used_dependencies(dependencies, cpm):
    """Finds the packages the build downloads.

    :param dependencies: the content of cmake/Dependencies.cmake.
    :param cpm: the content of cmake/CPM.cmake.
    :returns: name -> version; the version is the Git tag or the release tag in the download address.
    """
    used = {'CPM.cmake': re.search(r'set\(CPM_DOWNLOAD_VERSION (\S+)\)', cpm).group(1)}
    code = re.sub(r'#.*', '', dependencies)
    for call in re.findall(r'CPMAddPackage\((.*?)\n\s*\)', code, re.DOTALL):
        name = re.search(r'\bNAME\s+(\S+)', call).group(1)
        version = re.search(r'\bGIT_TAG\s+(\S+)', call) or re.search(r'/releases/download/([^/\s]+)/', call)
        used[name] = version.group(1) if version else 'unknown'
    return used


def check_list(listed, used):
    """Compares the list with what the build uses.

    :param listed: result of listed_dependencies().
    :param used: result of used_dependencies().
    :returns: a message for every problem.
    """
    problems = [f'{name} {used[name]} is not listed' for name in used.keys() - listed.keys()]
    problems += [f'{name} is listed but not used by the build' for name in listed.keys() - used.keys()]
    for name in listed.keys() & used.keys():
        version, licence, places = listed[name]
        if version != used[name]:
            problems.append(f'{name}: the list says {version}, the build uses {used[name]}')
        if licence not in COMPATIBLE:
            problems.append(f'{name}: the licence {licence} is not known to be compatible (see COMPATIBLE)')
        if not places <= PLACES:
            problems.append(f'{name}: "Used in" may only contain {", ".join(sorted(PLACES))}')
    return sorted(problems)


def check_package(listed, package, program):
    """Checks that an unpacked release contains all licence texts.

    :param listed: result of listed_dependencies().
    :param package: directory of the unpacked release.
    :param program: the program in the release as named in the list, CLI or GUI.
    :returns: a message for every missing or empty file.
    """
    wanted = {program, f'{program} on macOS'} if platform.system() == 'Darwin' else {program}
    names = [name for name, (_, _, places) in listed.items() if wanted & places]
    files = [DOCUMENTS / 'LICENSE', DOCUMENTS / LIST_NAME, *(DOCUMENTS / 'licenses' / f'{name}.txt' for name in names)]
    return [f'{file} is missing or empty' for file in files
            if not (package / file).is_file() or (package / file).stat().st_size == 0]


def main():
    """Runs the check chosen on the command line.

    :returns: the exit code.
    """
    parser = argparse.ArgumentParser(description='Checks the licences of third-party code (DEP-014).')
    parser.add_argument('--package', type=pathlib.Path, help='directory of an unpacked release')
    parser.add_argument('--used-in', choices=['CLI', 'GUI'], help='the program in the release')
    arguments = parser.parse_args()
    if (arguments.package is None) != (arguments.used_in is None):
        parser.error('--package and --used-in belong together')

    listed = listed_dependencies((ROOT / LIST_NAME).read_text(encoding='utf-8'))
    if arguments.package is not None:
        problems = check_package(listed, arguments.package, arguments.used_in)
    else:
        used = used_dependencies((ROOT / 'cmake/Dependencies.cmake').read_text(encoding='utf-8'),
                                 (ROOT / 'cmake/CPM.cmake').read_text(encoding='utf-8'))
        problems = check_list(listed, used)
    for problem in problems:
        print(f'licences: {problem}', file=sys.stderr)
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
