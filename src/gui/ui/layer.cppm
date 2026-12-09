module;

#include "gfc/contracts.hpp"

/// Layers: the building blocks of the application, as in game engines (Hazel, Walnut). Each layer
/// handles events, advances its state and draws its user interface once per frame. A layer is any type
/// that satisfies the Layer concept; it derives from nothing. AnyLayer owns layers of different types as
/// values, so the layer stack can add and remove them while the application runs.
export module gfc.ui:layer;

import std;
import :context;
import :event;

export namespace gfc::ui {

/// A layer that prepares itself when it is added: `void onAttach(AppContext &)`.
template<typename L>
concept Attaches = requires(L & layer, AppContext & context) {
    { layer.onAttach(context) } -> std::same_as<void>;
};

/// A layer that cleans up before it is removed: `void onDetach()`.
template<typename L>
concept Detaches = requires(L & layer) {
    { layer.onDetach() } -> std::same_as<void>;
};

/// A layer that handles events: `bool onEvent(const Event &, AppContext &)`, true if handled. Events
/// travel from the top layer down until one handles them.
template<typename L>
concept HandlesEvents = requires(L & layer, const Event & event, AppContext & context) {
    { layer.onEvent(event, context) } -> std::same_as<bool>;
};

/// A layer that advances its state once per frame before drawing: `void onUpdate(Timestep)`.
template<typename L>
concept Updates = requires(L & layer, Timestep step) {
    { layer.onUpdate(step) } -> std::same_as<void>;
};

/// A layer that draws its user interface once per frame, from the bottom layer up: `void onUi(AppContext &)`.
template<typename L>
concept DrawsUi = requires(L & layer, AppContext & context) {
    { layer.onUi(context) } -> std::same_as<void>;
};

/// A layer with a name for logs and debugging: `std::string_view name() const`.
template<typename L>
concept Named = requires(const L & layer) {
    { layer.name() } -> std::convertible_to<std::string_view>;
};

/// A layer: a named object type with at least one of the hooks above; hooks it does not offer are
/// skipped. A member with a hook's name but a different signature does not count as that hook, so every
/// layer states the hooks it means to offer, e.g. `static_assert(DrawsUi<EditorLayer>)`.
template<typename L>
concept Layer = std::same_as<L, std::remove_cvref_t<L>> && std::destructible<L> && Named<L>
                && (Attaches<L> || Detaches<L> || HandlesEvents<L> || Updates<L> || DrawsUi<L>);

/// Owns one layer of any type that satisfies Layer. Move-only; a moved-from AnyLayer is empty and only
/// destroyed or assigned to. The layer itself never moves in memory, so references to it stay valid.
class AnyLayer
{
public:
    /// @brief Creates a layer in place.
    /// @tparam L     the layer type.
    /// @tparam Args  the constructor argument types.
    /// @param[in] type  selects the layer type.
    /// @param[in] args  the constructor arguments.
    template<Layer L, typename... Args>
        requires std::constructible_from<L, Args...>
    explicit AnyLayer([[maybe_unused]] std::in_place_type_t<L> type, Args &&... args) :
        _layer(std::make_unique<Holder<L>>(std::forward<Args>(args)...))
    {}

    /// @brief Takes over a layer.
    /// @tparam L  the layer type.
    /// @param[in] layer  the layer.
    template<Layer L>
        requires std::move_constructible<L>
    explicit AnyLayer(L layer) :
        AnyLayer(std::in_place_type<L>, std::move(layer))
    {}

    AnyLayer(const AnyLayer &) = delete ("a layer has one owner");
    /// @brief Takes over the layer of another AnyLayer, which becomes empty.
    AnyLayer(AnyLayer &&) noexcept = default;
    AnyLayer & operator=(const AnyLayer &) = delete ("a layer has one owner");
    /// @brief Takes over the layer of another AnyLayer, which becomes empty; the own layer is destroyed.
    /// @return this.
    AnyLayer & operator=(AnyLayer &&) noexcept = default;
    /// @brief Destroys the layer.
    ~AnyLayer() = default;

    /// @brief Tells whether a layer is owned (false after a move).
    /// @return true if not moved from.
    [[nodiscard]] bool hasValue() const noexcept
    {
        return _layer != nullptr;
    }

    /// @brief Calls the layer's onAttach, if it has one.
    /// @param[in,out] context  the application services.
    /// @pre a layer is owned.
    void attach(AppContext & context) GFC_PRE(hasValue())
    {
        _layer->attach(context);
    }

    /// @brief Calls the layer's onDetach, if it has one.
    /// @pre a layer is owned.
    void detach() GFC_PRE(hasValue())
    {
        _layer->detach();
    }

    /// @brief Passes an event to the layer's onEvent, if it has one.
    /// @param[in]     event    the event.
    /// @param[in,out] context  the application services.
    /// @return true if the layer handled the event; false if not or if it has no onEvent.
    /// @pre a layer is owned.
    [[nodiscard]] bool handle(const Event & event, AppContext & context) GFC_PRE(hasValue())
    {
        return _layer->handle(event, context);
    }

    /// @brief Calls the layer's onUpdate, if it has one.
    /// @param[in] step  the time since the previous frame.
    /// @pre a layer is owned.
    void update(Timestep step) GFC_PRE(hasValue())
    {
        _layer->update(step);
    }

    /// @brief Calls the layer's onUi, if it has one.
    /// @param[in,out] context  the application services.
    /// @pre a layer is owned.
    void drawUi(AppContext & context) GFC_PRE(hasValue())
    {
        _layer->drawUi(context);
    }

    /// @brief The layer's name.
    /// @return the name for logs and debugging.
    /// @pre a layer is owned.
    [[nodiscard]] std::string_view name() const GFC_PRE(hasValue())
    {
        return _layer->name();
    }

    /// @brief Tells whether the owned layer has type @p L.
    /// @tparam L  the layer type.
    /// @return true if a layer of exactly type @p L is owned.
    template<Layer L>
    [[nodiscard]] bool holds() const noexcept
    {
        return hasValue() && _layer->type() == typeid(L);
    }

    /// @brief Accesses the owned layer with its own type.
    /// @tparam L  the layer type.
    /// @return the layer; the reference stays valid while this AnyLayer, or the one it moves to, lives.
    /// @pre the owned layer has type @p L.
    template<Layer L>
    [[nodiscard]] L & get()
    {
        GFC_ASSERT(holds<L>()); // precondition; GFC_PRE is not checked in templates (gfc/contracts.hpp)
        return static_cast<Holder<L> &>(*_layer).layer;
    }

private:
    /// The type-erased hooks; an implementation detail of AnyLayer, not an interface to derive from.
    class Erased
    {
    public:
        Erased() = default;
        Erased(const Erased &) = delete ("held behind a unique pointer and never copied");
        Erased(Erased &&) = delete ("held behind a unique pointer and never moved");
        Erased & operator=(const Erased &) = delete ("held behind a unique pointer and never copied");
        Erased & operator=(Erased &&) = delete ("held behind a unique pointer and never moved");
        /// @brief Destroys the layer.
        virtual ~Erased() = default;

        /// @brief Forwards onAttach.
        /// @param[in,out] context  the application services.
        virtual void attach(AppContext & context) = 0;
        /// @brief Forwards onDetach.
        virtual void detach() = 0;
        /// @brief Forwards onEvent.
        /// @param[in]     event    the event.
        /// @param[in,out] context  the application services.
        /// @return true if handled.
        [[nodiscard]] virtual bool handle(const Event & event, AppContext & context) = 0;
        /// @brief Forwards onUpdate.
        /// @param[in] step  the time since the previous frame.
        virtual void update(Timestep step) = 0;
        /// @brief Forwards onUi.
        /// @param[in,out] context  the application services.
        virtual void drawUi(AppContext & context) = 0;
        /// @brief Forwards name.
        /// @return the name.
        [[nodiscard]] virtual std::string_view name() const = 0;
        /// @brief The type of the held layer.
        /// @return its type information.
        [[nodiscard]] virtual const std::type_info & type() const noexcept = 0;
    };

    /// Holds a layer of type @p L and calls the hooks it offers.
    /// @tparam L  the layer type.
    template<Layer L>
    class Holder final : public Erased
    {
    public:
        /// @brief Creates the layer.
        /// @tparam Args  the constructor argument types.
        /// @param[in] args  the constructor arguments.
        template<typename... Args>
        explicit Holder(Args &&... args) :
            layer(std::forward<Args>(args)...)
        {}

        /// @brief Calls onAttach if @p L has it.
        /// @param[in,out] context  the application services.
        void attach([[maybe_unused]] AppContext & context) override
        {
            if constexpr (Attaches<L>)
            {
                layer.onAttach(context);
            }
        }

        /// @brief Calls onDetach if @p L has it.
        void detach() override
        {
            if constexpr (Detaches<L>)
            {
                layer.onDetach();
            }
        }

        /// @brief Calls onEvent if @p L has it.
        /// @param[in]     event    the event.
        /// @param[in,out] context  the application services.
        /// @return true if handled; false if @p L has no onEvent.
        [[nodiscard]] bool handle([[maybe_unused]] const Event & event, [[maybe_unused]] AppContext & context) override
        {
            if constexpr (HandlesEvents<L>)
            {
                return layer.onEvent(event, context);
            }
            return false;
        }

        /// @brief Calls onUpdate if @p L has it.
        /// @param[in] step  the time since the previous frame.
        void update([[maybe_unused]] Timestep step) override
        {
            if constexpr (Updates<L>)
            {
                layer.onUpdate(step);
            }
        }

        /// @brief Calls onUi if @p L has it.
        /// @param[in,out] context  the application services.
        void drawUi([[maybe_unused]] AppContext & context) override
        {
            if constexpr (DrawsUi<L>)
            {
                layer.onUi(context);
            }
        }

        /// @brief The layer's name.
        /// @return the name.
        [[nodiscard]] std::string_view name() const override
        {
            return layer.name();
        }

        /// @brief The type of the held layer.
        /// @return the type information of @p L.
        [[nodiscard]] const std::type_info & type() const noexcept override
        {
            return typeid(L);
        }

        L layer; ///< The layer.
    };

    std::unique_ptr<Erased> _layer; ///< The type-erased layer; null after a move.
};

} // namespace gfc::ui
