# docs

The sources of the [online documentation](https://manu-kreutz.github.io/GenericFlowCreator/): guides written in Markdown,
and an API reference generated from the comments in the code. This page is for people who change them. It is shown on
GitHub only and is not part of the site.

## How it is built

[Doxygen](https://www.doxygen.nl) reads the comments in `src/` and writes them as XML.
[Sphinx](https://www.sphinx-doc.org) turns the pages of this folder into HTML and adds the API reference from the XML
(DOC-001):

```mermaid
flowchart LR
    code[/"src/<br/>*.cppm · *.hpp · *.cpp"/] --> doxygen["Doxygen<br/>Doxyfile"] --> xml[("XML")]
    pages[/"docs/<br/>*.md · *.rst"/] --> sphinx["Sphinx<br/>conf.py"]
    contributing[/"CONTRIBUTING.md"/] --> sphinx
    xml -- "Breathe" --> sphinx --> html[("HTML<br/>build/gcc-debug/docs/html")]
    schemas[/"schemas/"/] -- "copied" --> html
    html -- "push to main" --> site(["GitHub Pages"])
```

## What is where

| File | What it is |
|------|------------|
| [index.rst](index.rst) | Start page of the site, and the list of all pages (`toctree`) |
| [getting_started.md](getting_started.md) | Setting up the dev container, building, and installing a release |
| [architecture.md](architecture.md) | Ideas behind GFC, its modules, the JSON formats and the tests |
| [json_rules.md](json_rules.md) | Rules for library and flow files |
| [requirements.md](requirements.md) | All requirements and decisions, each with an ID such as `GUI-010` or `D-31` |
| [platforms.md](platforms.md) | Supported systems, and the tests that are skipped on each |
| [contributing.md](contributing.md) | Shows [CONTRIBUTING.md](../CONTRIBUTING.md) from the main folder; change that file, not this one |
| [api/index.rst](api/index.rst) | API reference: which namespaces and headers it shows |
| [media](media) | Logo and pictures of the main README |
| [conf.py](conf.py), [_static](_static) | Settings of Sphinx, and small changes to the look of the site |
| [Doxyfile](Doxyfile) | Settings of Doxygen |
| [requirements.txt](requirements.txt) | Versions of Sphinx and its extensions. A change builds a new dev container. |

The components, tests and scripts are described next to their files: [src](../src/README.md),
[tests](../tests/README.md), [tools](../tools/README.md) and [cmake](../cmake/README.md).

## Building

The dev container has all the tools. The commands run in the main folder of the repository:

```bash
cmake --preset gcc-debug         # once: prepares the build folder
cmake --build --preset docs      # writes build/gcc-debug/docs/html
```

This does not compile GFC. **Every warning is an error**: a function without a complete description, a broken link
between pages or a page that is missing in `index.rst` stops the build. The rules are in
[Docs.cmake](../cmake/Docs.cmake).

While you write, you can run Sphinx alone. It only renders the pages that changed and uses the API reference of the last
full build:

```bash
GFC_DOXYGEN_XML="$PWD/build/gcc-debug/docs/doxygen/xml" sphinx-build docs build/gcc-debug/docs/html
```

## Looking at the result

```bash
python3 -m http.server 8002 --bind 127.0.0.1 --directory build/gcc-debug/docs/html
```

Then open <http://localhost:8002>; VS Code forwards the port from the dev container to your browser. The server can keep
running: after a new build, reload the page. Ctrl+C stops it.

The diagrams are drawn in the browser by a script from the internet, so they need a connection.

## Checks and publishing

| When | What happens |
|------|--------------|
| before a push | a Git hook builds the documentation if `src/`, `docs/` or `schemas/` changed |
| on every pull request | the workflow [docs.yml](../.github/workflows/docs.yml) builds it; a warning fails the check |
| on every push to `main` | the same workflow publishes it on GitHub Pages |

The JSON schemas are published with it, for example as
[schemas/gfc.flow-1.schema.json](https://manu-kreutz.github.io/GenericFlowCreator/schemas/gfc.flow-1.schema.json) (DOC-005).

## Writing

- **A new page** is a Markdown file in this folder. Add its name to the `toctree` in `index.rst`, and a card if it should
  be on the start page.
- **A new namespace** appears in the API reference only when it is listed in `api/index.rst`. Doxygen checks the comments
  of all code in `src/` either way (DOC-002).
- **Diagrams** are written in [Mermaid](https://mermaid.js.org), in code blocks marked `mermaid` (DOC-007). GitHub and
  the site both draw them.
- **Links** between the pages are relative, e.g. `[rules](json_rules.md)`. To a file outside of this folder, use the full
  address on GitHub, because the file is not on the site.
- **Requirements and decisions** get a new, unique ID. Raise the version at the top of `requirements.md` with them.
- **A change of behaviour** and its documentation belong in the same pull request.
