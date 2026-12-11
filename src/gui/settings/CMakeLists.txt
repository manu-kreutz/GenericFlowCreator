# ==================================================================================================
# gfc.gui.settings - the user's GUI settings (theme, recent files, panels, shortcuts)
# ==================================================================================================
# Purpose  : Reads and writes the settings file in the user's configuration folder. The file is
#            untrusted input (GUI-006): what cannot be read is skipped with a warning. No GUI library
#            is used, so it is always built, unit-tested and fuzzed (TST-002, TST-004).
# Provides : library gfc_gui_settings (alias gfc::gui_settings), C++ module gfc.gui.settings
# Depends  : public  gfc::ui gfc::data
#            private gfc::project_warnings
# Usage    : target_link_libraries(<target> PRIVATE gfc::gui_settings)
# ==================================================================================================

# --- Target ---------------------------------------------------------------------------------------
add_library(gfc_gui_settings)
add_library(gfc::gui_settings ALIAS gfc_gui_settings)

# --- Sources --------------------------------------------------------------------------------------
target_sources(gfc_gui_settings PUBLIC FILE_SET CXX_MODULES FILES settings.cppm)

# --- Dependencies ---------------------------------------------------------------------------------
target_link_libraries(
    gfc_gui_settings
    PUBLIC gfc::ui gfc::data
    PRIVATE gfc::project_warnings
)
