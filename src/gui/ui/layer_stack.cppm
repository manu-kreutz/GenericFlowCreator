module;

#include "gfc/contracts.hpp"

/// The ordered set of layers: normal layers below, overlays (e.g. tool windows, notifications) on top.
export module gfc.ui:layer_stack;

import std;
import :event;
import :layer;

export namespace gfc::ui {

/// Owns the layers in drawing order. Layers draw from the bottom up and receive events from the top
/// down; overlays always stay above normal layers.
class LayerStack
{
public:
    /// @brief Adds a layer below all overlays.
    /// @param[in] layer  the layer.
    /// @return the added layer.
    Layer & pushLayer(std::unique_ptr<Layer> layer) GFC_PRE(layer != nullptr)
    {
        const auto position = _layers.begin() + static_cast<std::ptrdiff_t>(_overlay_start);
        Layer & added = **_layers.insert(position, std::move(layer));
        ++_overlay_start;
        return added;
    }

    /// @brief Adds an overlay on top of all layers.
    /// @param[in] layer  the overlay.
    /// @return the added overlay.
    Layer & pushOverlay(std::unique_ptr<Layer> layer) GFC_PRE(layer != nullptr)
    {
        return *_layers.emplace_back(std::move(layer));
    }

    /// @brief Removes a layer or an overlay.
    /// @param[in] layer  the layer to remove.
    /// @return the removed layer, or nullptr if it is not in the stack.
    [[nodiscard]] std::unique_ptr<Layer> remove(const Layer & layer)
    {
        const auto found = std::ranges::find(_layers,
                                             &layer,
                                             [](const std::unique_ptr<Layer> & owned)
                                             {
                                                 return owned.get();
                                             });
        if (found == _layers.end())
        {
            return nullptr;
        }
        if (static_cast<std::size_t>(found - _layers.begin()) < _overlay_start)
        {
            --_overlay_start;
        }
        std::unique_ptr<Layer> removed = std::move(*found);
        _layers.erase(found);
        return removed;
    }

    /// @brief Passes an event from the top layer down until a layer handles it.
    /// @param[in]     event    the event.
    /// @param[in,out] context  the application services.
    /// @return true if a layer handled the event.
    [[nodiscard]] bool dispatch(const Event & event, AppContext & context)
    {
        return std::ranges::any_of(_layers | std::views::reverse,
                                   [&](const std::unique_ptr<Layer> & layer)
                                   {
                                       return layer->onEvent(event, context);
                                   });
    }

    /// @brief The layers from the bottom up.
    /// @return a view of the layers in drawing order.
    [[nodiscard]] auto bottomUp() const noexcept
    {
        return _layers
               | std::views::transform(
                   [](const std::unique_ptr<Layer> & layer) -> Layer &
                   {
                       return *layer;
                   });
    }

    /// @brief Number of layers and overlays.
    /// @return the size of the stack.
    [[nodiscard]] std::size_t size() const noexcept
    {
        return _layers.size();
    }

    /// @brief Number of normal layers (below the overlays).
    /// @return the number of layers that are not overlays.
    [[nodiscard]] std::size_t layerCount() const noexcept
    {
        return _overlay_start;
    }

    /// @brief Removes the top layer (the topmost overlay, or the topmost layer if there are no overlays).
    /// @return the removed layer, or nullptr if the stack is empty.
    [[nodiscard]] std::unique_ptr<Layer> popTop()
    {
        if (_layers.empty())
        {
            return nullptr;
        }
        std::unique_ptr<Layer> top = std::move(_layers.back());
        _layers.pop_back();
        _overlay_start = std::min(_overlay_start, _layers.size());
        return top;
    }

private:
    std::vector<std::unique_ptr<Layer>> _layers; ///< Layers, then overlays, bottom first.
    std::size_t _overlay_start{};                ///< Index of the first overlay.
};

} // namespace gfc::ui
