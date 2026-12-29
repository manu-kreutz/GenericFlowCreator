"""Sphinx configuration of the GenericFlowCreator documentation (DOC-001)."""

import os
import re
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# -- Project information -----------------------------------------------------
_cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
_version = re.search(r"project\(\s*GenericFlowCreator\s+VERSION\s+([0-9.]+)", _cmake)

project = "GenericFlowCreator"
author = "GenericFlowCreator contributors"
project_copyright = f"{datetime.now().year}, {author}"
release = _version.group(1) if _version else "unknown"
version = release

# -- General configuration ---------------------------------------------------
extensions = [
    "breathe",
    "myst_parser",
    "sphinx.ext.githubpages",
    "sphinx_copybutton",
    "sphinx_design",
    "sphinxcontrib.mermaid",
]

source_suffix = {".rst": "restructuredtext", ".md": "markdown"}
root_doc = "index"
# README.md is for people who change the documentation and is read on GitHub.
exclude_patterns = ["_build", "Thumbs.db", ".DS_Store", "requirements.txt", "README.md"]
myst_enable_extensions = ["colon_fence", "deflist"]
myst_heading_anchors = 3
# Mermaid is the default for all diagrams (DOC-007): ```mermaid fences render on GitHub and in Sphinx.
myst_fence_as_directive = ["mermaid"]
nitpicky = False

# -- Breathe (Doxygen XML) ---------------------------------------------------
breathe_projects = {
    "gfc": os.environ.get("GFC_DOXYGEN_XML", str(ROOT / "build" / "docs" / "doxygen" / "xml")),
}
breathe_default_project = "gfc"
breathe_default_members = ("members",)
breathe_domain_by_extension = {"cppm": "cpp", "hpp": "cpp"}

# -- HTML output -------------------------------------------------------------
html_theme = "sphinx_rtd_theme"
html_title = f"{project} {release}"
html_static_path = ["_static"]
html_css_files = ["custom.css"]
html_theme_options = {
    "navigation_depth": 3,
    "collapse_navigation": False,
    "style_external_links": True,
}
html_context = {
    "display_github": True,
    "github_user": "manu-kreutz",
    "github_repo": "GenericFlowCreator",
    "github_version": "main",
    "conf_py_path": "/docs/",
}
