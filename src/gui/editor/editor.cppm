/// The node editor core (GUI-003): canvas, node views, layout, hit testing, interaction, painting and
/// the document with undo history, its edits and its commands. It draws into gfc.ui's DrawList and reads a PointerInput, so it works
/// with any UI backend and is unit-tested without a window.
export module gfc.editor;

export import :canvas;
export import :commands;
export import :document;
export import :edits;
export import :flow_change;
export import :history;
export import :hit_test;
export import :interaction;
export import :layout;
export import :node_view;
export import :painter;
export import :recovery;
export import :session;
export import :state;
