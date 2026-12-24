# ==================================================================================================
# gfc.editor - node editor core (GUI-003, GUI-004)
# ==================================================================================================
# Purpose  : Everything the node editor does except drawing pixels and reading devices: canvas pan and
#            zoom, node views, automatic layout, hit testing, the interaction state machine, painting
#            into gfc.ui's DrawList and the document with undo history. No GUI library is used, so it
#            is always built and covered by the unit tests (TST-002).
# Provides : library gfc_editor (alias gfc::editor), C++ module gfc.editor
# Depends  : public  gfc::ui gfc::app gfc::engine
#            private gfc::project_warnings
# Usage    : target_link_libraries(<target> PRIVATE gfc::editor)
# ==================================================================================================

# --- Target ---------------------------------------------------------------------------------------
add_library(gfc_editor)
add_library(gfc::editor ALIAS gfc_editor)

# --- Sources --------------------------------------------------------------------------------------
target_sources(
    gfc_editor
    PUBLIC FILE_SET
           CXX_MODULES
           FILES
           editor.cppm
           canvas.cppm
           commands.cppm
           document.cppm
           edits.cppm
           flow_change.cppm
           history.cppm
           hit_test.cppm
           interaction.cppm
           layout.cppm
           node_view.cppm
           painter.cppm
           recovery.cppm
           session.cppm
           state.cppm
)

# --- Dependencies ---------------------------------------------------------------------------------
target_link_libraries(
    gfc_editor
    PUBLIC gfc::ui gfc::app gfc::engine
    PRIVATE gfc::project_warnings
)
