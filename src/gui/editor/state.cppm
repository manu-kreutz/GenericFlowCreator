/// The editable view state of the editor: where the user looks, where the nodes are and what is selected.
export module gfc.editor:state;

import std;
import :canvas;
import :layout;

export namespace gfc::editor {

/// The ids of the selected nodes.
using Selection = std::set<std::string, std::less<>>;

/// What the user changes by looking around and arranging, as one value.
struct EditorState
{
    Canvas canvas;       ///< Pan and zoom.
    Positions positions; ///< Position of every node.
    Selection selection; ///< Selected nodes.
};

} // namespace gfc::editor
