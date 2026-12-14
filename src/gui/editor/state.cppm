// The editable view state of the editor: where the user looks, where the nodes are and what is selected.
export module gfc.editor:state;

import std;
import gfc.model;
import :canvas;
import :layout;

export namespace gfc::editor {

/// The ids of the selected nodes.
using Selection = std::set<std::string, std::less<>>;

/// What the user changes by looking around and arranging, as one value. Nodes or one link are selected,
/// never both.
struct EditorState
{
    Canvas canvas;                              ///< Pan and zoom.
    Positions positions;                        ///< Position of every node.
    Selection selection;                        ///< Selected nodes.
    std::optional<model::PinRef> selected_link; ///< The input pin of the selected link, if a link is selected.

    /// @brief Tells whether anything is selected.
    /// @return true if a node or a link is selected.
    [[nodiscard]] bool hasSelection() const noexcept
    {
        return !selection.empty() || selected_link.has_value();
    }
};

} // namespace gfc::editor
