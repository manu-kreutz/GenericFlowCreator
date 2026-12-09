#!/usr/bin/env python3
"""Checks the function documentation required by DOC-002 - in every language of the project.

C++ (.cppm, .hpp, .cpp): every documented function, function template and function-like macro needs
  - a `@brief`,
  - a `@param[in|out|in,out] name` for every named parameter (macros: `@param name`),
  - a `@tparam Name` for every template parameter,
  - a `@return` unless it returns void or is a constructor.

A function definition without any doc block is reported as well. This matters for the tests, which
Doxygen does not read. Doxygen (WARN_IF_UNDOCUMENTED) fails on undocumented entities in `src`, but it
cannot reliably check the parameters of exported module functions (requirements OP-12). This script
closes that gap.

Python (.py): every function needs a docstring with a `:param name:` for every parameter (except
`self` and `cls`) and a `:returns:` if it returns a value.

Shell (.sh): every function needs a comment block directly above it that names every positional
argument it uses (`$1`, `$2`, ...).

Usage: check_docs.py <file or directory>...   (exit code 1 if a gap was found)
"""

import ast

import pathlib
import re
import sys

CPP_SUFFIXES = {'.cppm', '.hpp', '.cpp'}
SUFFIXES = CPP_SUFFIXES | {'.py', '.sh'}
SPECIFIERS = r'\b(static|constexpr|consteval|inline|explicit|virtual|friend|extern\s+"C"|export)\b'
NOT_FUNCTIONS = r'(class|struct|enum|union|concept|using|namespace|module|import|export\s+(module|import))\b'
KEYWORDS = {'if', 'for', 'while', 'switch', 'return', 'sizeof', 'decltype', 'requires', 'alignas', 'noexcept',
            'static_assert'}


def split_top_level(text):
    """Splits a parameter list at commas that are not nested in brackets.

    :param text: the parameter list without the enclosing parentheses.
    :returns: the parameters as written, without the separating commas.
    """
    depth, current, parts = 0, '', []
    for character in text:
        if character in '<([{':
            depth += 1
        elif character in '>)]}':
            depth -= 1
        if character == ',' and depth == 0:
            parts.append(current)
            current = ''
        else:
            current += character
    if current.strip():
        parts.append(current)
    return [part.strip() for part in parts]


def closing(text, begin, open_char, close_char):
    """Finds the bracket that closes an opening one, taking nesting into account.

    :param text: the text to search.
    :param begin: the index of the opening bracket in `text`.
    :param open_char: the opening bracket character, e.g. '('.
    :param close_char: the matching closing bracket character, e.g. ')'.
    :returns: the index of the closing bracket, or None if it is missing.
    """
    depth = 0
    for index in range(begin, len(text)):
        if text[index] == open_char:
            depth += 1
        elif text[index] == close_char:
            depth -= 1
            if depth == 0:
                return index
    return None


def declaration(lines, start):
    """Joins the declaration following a doc block, up to its body or terminating semicolon.

    :param lines: the lines of the file.
    :param start: the index of the first line after the doc block.
    :returns: the declaration as one string.
    """
    text = ''
    for line in lines[start:start + 20]:
        stripped = line.strip()
        if stripped.startswith('//') or stripped.startswith('requires'):
            continue
        text += ' ' + stripped
        if stripped.startswith('#') or re.search(r'([;{]|\)\s*:|:)\s*$', stripped):
            break
    return text.strip()


def parameter_names(parameter_list):
    """Extracts the names of the named parameters in a parameter list.

    :param parameter_list: the parameter list without the enclosing parentheses.
    :returns: the parameter names; unnamed parameters and `void` are left out.
    """
    names = []
    for parameter in split_top_level(parameter_list):
        parameter = parameter.split('=')[0].strip()
        match = re.search(r'([A-Za-z_][A-Za-z_0-9]*)\s*(\[[^\]]*\])?$', parameter)
        if parameter not in ('', 'void', '...') and match and parameter[:match.start()].strip():
            names.append(match.group(1))
    return names


def analyse_macro(text):
    """Describes a function-like macro.

    :param text: the `#define` line.
    :returns: a description (name, params, tparams, needs_return, macro) or None for an object-like macro.
    """
    match = re.match(r'#\s*define\s+([A-Za-z_][A-Za-z_0-9]*)\(([^)]*)\)', text)
    if not match:
        return None
    names = [name.strip() for name in match.group(2).split(',') if name.strip() and name.strip() != '...']
    return {'name': match.group(1), 'params': names, 'tparams': [], 'needs_return': False, 'macro': True}


def analyse(text):
    """Describes the function declared in a text.

    :param text: the declaration, as joined by `declaration`.
    :returns: a description (name, params, tparams, needs_return, macro) or None if it declares no function.
    """
    if text.startswith('#'):
        return analyse_macro(text)
    template_parameters = []
    template = re.match(r'template\s*<', text)
    if template:
        end = closing(text, template.end() - 1, '<', '>')
        for parameter in split_top_level(text[template.end():end]):
            name = re.search(r'([A-Za-z_][A-Za-z_0-9]*)\s*$', parameter.split('=')[0].strip())
            if name:
                template_parameters.append(name.group(1))
        text = text[end + 1:].strip()
    if re.match(NOT_FUNCTIONS, text):
        return None
    text = re.sub(r'\[\[.*?\]\]', '', text).strip()
    depth = 0
    for index, character in enumerate(text):
        if character in '<[{':
            depth += 1
        elif character in '>]}':
            depth -= 1
        elif character == '=' and depth == 0 and not re.search(r'operator\s*\S*$', text[:index + 1]):
            return None  # a variable with an initializer
        elif character == ';' and depth == 0:
            return None
        elif character == '(' and depth <= 0:
            before = text[:index].rstrip()
            name = re.search(r'(operator\s*[^\s(]+|operator\(\)|~?[A-Za-z_][A-Za-z_0-9]*)$', before)
            if not name or name.group(1) in KEYWORDS:
                return None
            end = closing(text, index, '(', ')')
            if end is None:
                return None
            if re.search(r'=\s*(delete|default)\b', text[end + 1:]) and not re.search(r'operator(==|<=>)', name.group(1)):
                return None  # deleted or defaulted special member
            return_type = re.sub(SPECIFIERS, '', before[:name.start()]).strip()
            is_constructor = return_type == '' or name.group(1).startswith('~')
            return {'name': name.group(1), 'params': parameter_names(text[index + 1:end]), 'tparams': template_parameters,
                    'needs_return': not is_constructor and return_type != 'void', 'macro': False}
    return None


CONTRACT = re.compile(r'GFC_(PRE|POST|ASSERT)\b')
CONTROL = re.compile(r'(if|else|for|while|switch|catch|do|return|case|TEST|TEST_F|TEST_P|TYPED_TEST)\b|\[(?!\[)')


def is_return_type_line(line):
    """Tells whether a line holds only the return type of a signature that continues on the next line.

    :param line: the line (surrounding spaces are ignored).
    :returns: True if it is not empty, no comment, preprocessor line or closing brace, and does not end with
        one of `; { } ( ) : ,` - e.g. `[[nodiscard]] std::optional<int>`.
    """
    stripped = line.strip()
    return bool(stripped) and not stripped.startswith(('/', '#', '}')) and not re.search(r'[;{}():,]\s*$', stripped)


def continues_previous_line(lines, index):
    """Tells whether a line continues an expression or condition of the line before.

    :param lines: the lines of the file.
    :param index: the index of the line to test.
    :returns: True if the line starts with an operator (`&&`, `||`, `?`, `:`, `+`, ...) or the line before
        has more opening than closing parentheses.
    """
    if lines[index].strip().startswith(('&&', '||', '?', ':', '+', '-', '*', '/', '<<', '|')):
        return True
    previous = lines[index - 1] if index > 0 else ''
    return previous.count('(') > previous.count(')')


def signature_start(lines, index):
    """Finds the signature line of a definition whose contracts clang-format wrapped onto own lines.

    :param lines: the lines of the file.
    :param index: the index of the line just before the body's opening brace.
    :returns: the index of the first line above that is no `GFC_PRE`/`GFC_POST`/`GFC_ASSERT` line, or
        @p index if the line is no contract line.
    """
    while index > 0 and CONTRACT.match(lines[index].strip()):
        index -= 1
    return index


def is_documented(lines, index):
    """Tells whether a declaration is preceded by a doc block.

    :param lines: the lines of the file.
    :param index: the index of the first line of the declaration.
    :returns: True if the lines above it (attributes and template heads skipped) end a `///` block.
    """
    previous = index - 1
    while previous >= 0 and (re.match(r'\s*(template\b|requires\b|//(?!/)|\[\[)', lines[previous])
                             or is_return_type_line(lines[previous])):
        previous -= 1
    return previous >= 0 and lines[previous].strip().startswith('///')


def undocumented_definitions(path, lines):
    """Reports function definitions (one-line signature; body on the next or the same line) without a doc block.

    :param path: the file, used in the printed messages.
    :param lines: the lines of the file.
    :returns: the number of undocumented definitions.
    """
    gaps = 0
    for index, line in enumerate(lines[:-1]):
        stripped = line.strip()
        one_line = re.match(r'(.*\)[\sA-Za-z]*)\{.*\}$', stripped)
        if one_line:
            stripped = one_line.group(1).strip()  # signature and body on one line
        elif lines[index + 1].strip() not in ('{', 'try'):
            continue
        if not one_line and CONTRACT.match(stripped):
            index = signature_start(lines, index)  # contracts wrapped below the signature
            stripped = lines[index].strip()
        if not stripped or CONTROL.match(stripped) or continues_previous_line(lines, index):
            continue
        if index > 0 and re.search(r'[,:]\s*$', lines[index - 1]):
            continue  # last entry of a constructor's member initializer list
        if re.search(r'::~?[A-Za-z_][A-Za-z_0-9]*\s*\(', stripped.split('(')[0] + '('):
            continue  # out-of-class definition, documented at its declaration
        function = analyse(stripped)
        if function and not stripped.startswith('#') and not is_documented(lines, index):
            gaps += 1
            print(f'{path}:{index + 1}: {function["name"]}: no documentation')
    return gaps


def check_file(path):
    """Prints and counts the documentation gaps of one C++ file.

    :param path: the file to check.
    :returns: the number of functions with gaps.
    """
    lines = path.read_text(encoding='utf-8').split('\n')
    gaps = undocumented_definitions(path, lines)
    index = 0
    while index < len(lines):
        stripped = lines[index].strip()
        if not stripped.startswith('///') or stripped.startswith('///<'):
            index += 1
            continue
        end = index
        while end < len(lines) and lines[end].strip().startswith('///'):
            end += 1
        block = '\n'.join(line.strip()[3:] for line in lines[index:end])
        function = analyse(declaration(lines, end))
        if function:
            problems = []
            if '@brief' not in block:
                problems.append('no @brief')
            documented = {name: direction for direction, name in
                          re.findall(r'@param(\[[a-z,]+\])?\s+([A-Za-z_][A-Za-z_0-9]*)', block)}
            for name in function['params']:
                if name not in documented:
                    problems.append(f'@param {name} missing')
                elif not documented[name] and not function['macro']:
                    problems.append(f'@param {name} has no direction ([in], [out] or [in,out])')
            for name in function['tparams']:
                if not re.search(rf'@tparam\s+{name}\b', block):
                    problems.append(f'@tparam {name} missing')
            if function['needs_return'] and '@return' not in block:
                problems.append('@return missing')
            if problems:
                gaps += 1
                print(f'{path}:{end + 1}: {function["name"]}: {", ".join(problems)}')
        index = end
    return gaps


def returns_value(function):
    """Tells whether a Python function returns a value.

    :param function: the function node of the syntax tree.
    :returns: True if it has a return annotation other than None or a `return <value>` of its own
        (returns of nested functions do not count).
    """
    if function.returns is not None:
        return not (isinstance(function.returns, ast.Constant) and function.returns.value is None)
    nested = (ast.FunctionDef, ast.AsyncFunctionDef, ast.Lambda)
    pending = list(ast.iter_child_nodes(function))
    while pending:
        node = pending.pop()
        if isinstance(node, ast.Return) and node.value is not None:
            return True
        if not isinstance(node, nested):
            pending.extend(ast.iter_child_nodes(node))
    return False


def check_python(path):
    """Prints and counts the documentation gaps of one Python file.

    :param path: the file to check.
    :returns: the number of functions with gaps.
    """
    tree = ast.parse(path.read_text(encoding='utf-8'), filename=str(path))
    gaps = 0
    for node in ast.walk(tree):
        if not isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)):
            continue
        docstring = ast.get_docstring(node) or ''
        problems = [] if docstring else ['no docstring']
        arguments = node.args.posonlyargs + node.args.args + node.args.kwonlyargs
        arguments += [a for a in (node.args.vararg, node.args.kwarg) if a is not None]
        for argument in arguments:
            if argument.arg not in {'self', 'cls'} and not re.search(rf':param {argument.arg}:', docstring):
                problems.append(f':param {argument.arg}: missing')
        if returns_value(node) and ':returns:' not in docstring:
            problems.append(':returns: missing')
        if problems:
            gaps += 1
            print(f'{path}:{node.lineno}: {node.name}: {", ".join(problems)}')
    return gaps


def check_shell(path):
    """Prints and counts the documentation gaps of one shell script.

    :param path: the file to check.
    :returns: the number of functions with gaps.
    """
    lines = path.read_text(encoding='utf-8').split('\n')
    gaps = 0
    for index, line in enumerate(lines):
        match = re.match(r'\s*(?:function\s+)?([A-Za-z_][A-Za-z_0-9]*)\s*\(\)\s*\{', line)
        if not match:
            continue
        comment_start = index
        while comment_start > 0 and lines[comment_start - 1].lstrip().startswith('#'):
            comment_start -= 1
        comment = '\n'.join(lines[comment_start:index])
        end = index + 1
        while end < len(lines) and not lines[end].startswith('}'):
            end += 1
        used = sorted(set(re.findall(r'\$\{?([1-9])\b', '\n'.join(lines[index:end]))))
        problems = [] if comment else ['no comment block above the function']
        problems += [f'argument ${number} not described' for number in used if comment and f'${number}' not in comment]
        if problems:
            gaps += 1
            print(f'{path}:{index + 1}: {match.group(1)}: {", ".join(problems)}')
    return gaps


def main(arguments):
    """Checks all C++, Python and shell sources below the given files or directories.

    :param arguments: the files and directories to check.
    :returns: the process exit code, 1 if a gap was found.
    """
    paths = []
    for argument in arguments:
        root = pathlib.Path(argument)
        paths += sorted(p for p in root.rglob('*') if p.suffix in SUFFIXES) if root.is_dir() else [root]
    checks = {'.py': check_python, '.sh': check_shell}
    gaps = sum(checks.get(path.suffix, check_file)(path) for path in paths)
    print(f'check_docs: {len(paths)} file(s), {gaps} function(s) with documentation gaps')
    return 1 if gaps else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
