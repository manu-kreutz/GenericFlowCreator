// Panels as plug-ins (ARC-007): a panel is any type with `PanelInfo info() const` and
// `void draw(Workbench &, const ui::Palette &)`. The front-end keeps them as AnyPanel values, gives each a
// dockable window, a View menu toggle and a place in the default layout. A new panel is a new type added
// in one place; nothing else changes.
export module gfc.gui.app:panel;

import std;
import gfc.ui;

import :workbench;

export namespace gfc::gui {

/// A panel: presentation and content.
/// @tparam P  the panel type.
template<typename P>
concept Panel = std::movable<P> && requires(P & panel, const P & observed, Workbench & bench, const ui::Palette & palette) {
    { observed.info() } -> std::same_as<PanelInfo>;
    { panel.draw(bench, palette) } -> std::same_as<void>;
};

/// A panel of any type. Owns the panel (panels keep state, e.g. the text of a filter field), so it is
/// movable but not copyable. A panel's presentation never changes, so it is read once.
class AnyPanel
{
public:
    /// @brief Takes over a panel.
    /// @tparam P  the panel type.
    /// @param[in] panel  the panel.
    template<Panel P>
    explicit AnyPanel(P panel) :
        _info(panel.info()),
        _draw(
            [held = std::move(panel)](Workbench & bench, const ui::Palette & palette) mutable
            {
                held.draw(bench, palette);
            })
    {}

    /// @brief The presentation.
    /// @return id, title, default place and visibility.
    [[nodiscard]] const PanelInfo & info() const noexcept
    {
        return _info;
    }

    /// @brief Draws the content into the current window.
    /// @param[in,out] bench    the workbench.
    /// @param[in]     palette  the colours.
    void draw(Workbench & bench, const ui::Palette & palette)
    {
        _draw(bench, palette);
    }

private:
    PanelInfo _info;                                                       ///< Presentation.
    std::move_only_function<void(Workbench &, const ui::Palette &)> _draw; ///< The panel, drawing.
};

} // namespace gfc::gui
