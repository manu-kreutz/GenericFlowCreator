/// The application window as seen by layers: a concept that window backends satisfy, and a copyable
/// handle that refers to any such window without naming its type (ARC-004, ARC-005).
export module gfc.ui:window;

import std;
import :chrome;

export namespace gfc::ui {

/// Operations on an application window that layers need, e.g. for a custom title bar. Satisfied by the
/// platform backend's window (gfc::ui::glfw::Platform) and by test doubles.
template<typename W>
concept WindowControls = requires(W & window, const W & const_window, ChromeRegion region, std::string_view title) {
    { const_window.customTitleBar() } -> std::same_as<bool>; ///< The UI draws the title bar and the window buttons.
    { const_window.maximized() } -> std::same_as<bool>;      ///< The window is maximised.
    { window.minimize() } -> std::same_as<void>;             ///< Minimises (iconifies) the window.
    { window.toggleMaximize() } -> std::same_as<void>;       ///< Maximises or restores the window.
    { window.beginDrag(region) } -> std::same_as<void>;      ///< Moves (CAPTION) or resizes (borders) with the mouse.
    { window.setTitle(title) } -> std::same_as<void>;        ///< Sets the title shown by the system.
};

/// An lvalue reference to window controls, e.g. the result of a backend's `controls()`.
template<typename T>
concept WindowReference = std::is_lvalue_reference_v<T> && WindowControls<std::remove_reference_t<T>>;

/// A non-owning handle to a window that satisfies WindowControls. It is copied like a value; all copies
/// refer to the same window, which must outlive them. The window's type is erased, so layers use any
/// backend's window without being templates.
class WindowRef
{
public:
    /// @brief Refers to a window.
    /// @tparam W  the window type.
    /// @param[in,out] window  the window; must outlive the handle and all its copies.
    template<WindowControls W>
        requires(!std::same_as<std::remove_cvref_t<W>, WindowRef>)
    explicit WindowRef(W & window) :
        _window(std::make_shared<const Holder<W>>(window))
    {}

    /// @brief Tells whether the window has no system title bar, so the UI draws its own.
    /// @return true if the UI must draw the title bar and the window buttons.
    [[nodiscard]] bool customTitleBar() const
    {
        return _window->customTitleBar();
    }

    /// @brief Tells whether the window is maximised.
    /// @return true if maximised.
    [[nodiscard]] bool maximized() const
    {
        return _window->maximized();
    }

    /// @brief Minimises (iconifies) the window.
    void minimize()
    {
        _window->minimize();
    }

    /// @brief Maximises the window, or restores it if it is maximised.
    void toggleMaximize()
    {
        _window->toggleMaximize();
    }

    /// @brief Starts moving or resizing the window with the pressed mouse button.
    /// @param[in] region  the dragged region (CAPTION moves, borders resize).
    void beginDrag(ChromeRegion region)
    {
        _window->beginDrag(region);
    }

    /// @brief Sets the window title shown by the system (task bar, window list).
    /// @param[in] title  the UTF-8 title.
    void setTitle(std::string_view title)
    {
        _window->setTitle(title);
    }

private:
    /// The type-erased calls; an implementation detail of the handle, not an interface to derive from.
    class Erased
    {
    public:
        Erased() = default;
        Erased(const Erased &) = delete ("held behind a shared pointer and never copied");
        Erased(Erased &&) = delete ("held behind a shared pointer and never moved");
        Erased & operator=(const Erased &) = delete ("held behind a shared pointer and never copied");
        Erased & operator=(Erased &&) = delete ("held behind a shared pointer and never moved");
        /// @brief Destroys the holder.
        virtual ~Erased() = default;

        /// @brief Forwards customTitleBar.
        /// @return the window's answer.
        [[nodiscard]] virtual bool customTitleBar() const = 0;
        /// @brief Forwards maximized.
        /// @return the window's answer.
        [[nodiscard]] virtual bool maximized() const = 0;
        /// @brief Forwards minimize.
        virtual void minimize() const = 0;
        /// @brief Forwards toggleMaximize.
        virtual void toggleMaximize() const = 0;
        /// @brief Forwards beginDrag.
        /// @param[in] region  the dragged region.
        virtual void beginDrag(ChromeRegion region) const = 0;
        /// @brief Forwards setTitle.
        /// @param[in] title  the title.
        virtual void setTitle(std::string_view title) const = 0;
    };

    /// Forwards the calls to a window of type @p W.
    /// @tparam W  the window type.
    template<WindowControls W>
    class Holder final : public Erased
    {
    public:
        /// @brief Refers to a window.
        /// @param[in,out] window  the window.
        explicit Holder(W & window) :
            _target(window)
        {}

        /// @brief Forwards customTitleBar.
        /// @return the window's answer.
        [[nodiscard]] bool customTitleBar() const override
        {
            return _target.get().customTitleBar();
        }

        /// @brief Forwards maximized.
        /// @return the window's answer.
        [[nodiscard]] bool maximized() const override
        {
            return _target.get().maximized();
        }

        /// @brief Forwards minimize.
        void minimize() const override
        {
            _target.get().minimize();
        }

        /// @brief Forwards toggleMaximize.
        void toggleMaximize() const override
        {
            _target.get().toggleMaximize();
        }

        /// @brief Forwards beginDrag.
        /// @param[in] region  the dragged region.
        void beginDrag(ChromeRegion region) const override
        {
            _target.get().beginDrag(region);
        }

        /// @brief Forwards setTitle.
        /// @param[in] title  the title.
        void setTitle(std::string_view title) const override
        {
            _target.get().setTitle(title);
        }

    private:
        std::reference_wrapper<W> _target; ///< The window.
    };

    std::shared_ptr<const Erased> _window; ///< The type-erased window; shared by all copies.
};

static_assert(WindowControls<WindowRef>, "the handle itself offers the window controls");

} // namespace gfc::ui
