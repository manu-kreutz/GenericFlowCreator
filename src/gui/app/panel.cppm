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
/// movable but not copyable.
class AnyPanel
{
public:
    /// @brief Takes over a panel.
    /// @tparam P  the panel type.
    /// @param[in] panel  the panel.
    template<Panel P>
    explicit AnyPanel(P panel) :
        _panel(std::make_unique<Holder<P>>(std::move(panel)))
    {}

    /// @brief The presentation.
    /// @return id, title, default place and visibility.
    [[nodiscard]] PanelInfo info() const
    {
        return _panel->info();
    }

    /// @brief Draws the content into the current window.
    /// @param[in,out] bench    the workbench.
    /// @param[in]     palette  the colours.
    void draw(Workbench & bench, const ui::Palette & palette)
    {
        _panel->draw(bench, palette);
    }

private:
    /// The type-erased panel; an implementation detail of AnyPanel, not an interface to derive from.
    class Erased
    {
    public:
        Erased() = default;
        Erased(const Erased &) = delete ("owned by one AnyPanel");
        Erased(Erased &&) = delete ("owned by one AnyPanel");
        Erased & operator=(const Erased &) = delete ("owned by one AnyPanel");
        Erased & operator=(Erased &&) = delete ("owned by one AnyPanel");
        /// @brief Destroys the panel.
        virtual ~Erased() = default;
        /// @brief Forwards info.
        /// @return the presentation.
        [[nodiscard]] virtual PanelInfo info() const = 0;
        /// @brief Forwards draw.
        /// @param[in,out] bench    the workbench.
        /// @param[in]     palette  the colours.
        virtual void draw(Workbench & bench, const ui::Palette & palette) = 0;
    };

    /// Holds a panel of type P.
    /// @tparam P  the panel type.
    template<Panel P>
    class Holder final : public Erased
    {
    public:
        /// @brief Takes over the panel.
        /// @param[in] held  the panel.
        explicit Holder(P held) :
            _held(std::move(held))
        {}

        /// @brief Asks the panel.
        /// @return its presentation.
        [[nodiscard]] PanelInfo info() const override
        {
            return _held.info();
        }

        /// @brief Draws the panel.
        /// @param[in,out] bench    the workbench.
        /// @param[in]     palette  the colours.
        void draw(Workbench & bench, const ui::Palette & palette) override
        {
            _held.draw(bench, palette);
        }

    private:
        P _held; ///< The panel.
    };

    std::unique_ptr<Erased> _panel; ///< The panel.
};

} // namespace gfc::gui
