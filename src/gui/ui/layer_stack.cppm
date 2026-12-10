module;

#include "gfc/contracts.hpp"

// The ordered set of layers: normal layers below, overlays (e.g. tool windows, notifications) on top.
export module gfc.ui:layer_stack;

import std;
import gfc.core;
import :context;
import :event;
import :layer;

export namespace gfc::ui {

/// Identifies a layer in a LayerStack; ids are never reused within one stack.
using LayerId = core::StrongType<std::uint32_t, struct LayerIdTag>;

/// Owns the layers in drawing order. Layers draw from the bottom up and receive events from the top
/// down; overlays always stay above normal layers.
class LayerStack
{
public:
    /// @brief Adds a layer below all overlays.
    /// @param[in] layer  the layer.
    /// @return the id of the added layer.
    /// @pre @p layer owns a layer.
    LayerId pushLayer(AnyLayer layer) GFC_PRE(layer.hasValue()) GFC_POST(id : contains(id))
    {
        const LayerId id = nextId();
        const auto position = _entries.begin() + static_cast<std::ptrdiff_t>(_overlay_start);
        Entry entry{ .id = id, .layer = std::move(layer) };
        _entries.insert(position, std::move(entry));
        ++_overlay_start;
        return id;
    }

    /// @brief Adds an overlay on top of all layers.
    /// @param[in] layer  the overlay.
    /// @return the id of the added overlay.
    /// @pre @p layer owns a layer.
    LayerId pushOverlay(AnyLayer layer) GFC_PRE(layer.hasValue()) GFC_POST(id : contains(id))
    {
        const LayerId id = nextId();
        Entry entry{ .id = id, .layer = std::move(layer) };
        _entries.push_back(std::move(entry));
        return id;
    }

    /// @brief Tells whether a layer is in the stack.
    /// @param[in] id  the layer's id.
    /// @return true if the layer was added and not removed.
    [[nodiscard]] bool contains(LayerId id) const noexcept
    {
        return find(id) != _entries.end();
    }

    /// @brief Accesses a layer.
    /// @param[in] id  the layer's id.
    /// @return the layer.
    /// @pre the layer is in the stack.
    [[nodiscard]] AnyLayer & at(LayerId id) GFC_PRE(contains(id))
    {
        return std::ranges::find(_entries, id, &Entry::id)->layer;
    }

    /// @brief Removes a layer or an overlay.
    /// @param[in] id  the layer's id.
    /// @return the removed layer, or nothing if it is not in the stack.
    [[nodiscard]] std::optional<AnyLayer> remove(const LayerId id) GFC_POST(!contains(id))
    {
        const auto found = std::ranges::find(_entries, id, &Entry::id);
        if (found == _entries.end())
        {
            return std::nullopt;
        }
        if (std::cmp_less(std::distance(_entries.begin(), found), _overlay_start))
        {
            --_overlay_start;
        }
        AnyLayer removed = std::move(found->layer);
        _entries.erase(found);
        return removed;
    }

    /// @brief Removes the top layer (the topmost overlay, or the topmost layer if there are no overlays).
    /// @return the removed layer, or nothing if the stack is empty.
    [[nodiscard]] std::optional<AnyLayer> popTop()
    {
        if (_entries.empty())
        {
            return std::nullopt;
        }
        AnyLayer top = std::move(_entries.back().layer);
        _entries.pop_back();
        _overlay_start = std::min(_overlay_start, _entries.size());
        return top;
    }

    /// @brief Passes an event from the top layer down until a layer handles it.
    /// @param[in]     event    the event.
    /// @param[in,out] context  the application services.
    /// @return true if a layer handled the event.
    [[nodiscard]] bool dispatch(const Event & event, AppContext & context)
    {
        const auto handles = [&](Entry & entry)
        {
            return entry.layer.handle(event, context);
        };
        return std::ranges::any_of(_entries | std::views::reverse, handles);
    }

    /// @brief The layers from the bottom up.
    /// @return a view of the layers in drawing order.
    [[nodiscard]] auto bottomUp() noexcept
    {
        return _entries | std::views::transform(&Entry::layer);
    }

    /// @brief Number of layers and overlays.
    /// @return the size of the stack.
    [[nodiscard]] std::size_t size() const noexcept
    {
        return _entries.size();
    }

    /// @brief Number of normal layers (below the overlays).
    /// @return the number of layers that are not overlays.
    [[nodiscard]] std::size_t layerCount() const noexcept
    {
        return _overlay_start;
    }

private:
    /// A layer with its id.
    struct Entry
    {
        LayerId id;     ///< The id.
        AnyLayer layer; ///< The layer.
    };

    /// @brief Finds a layer.
    /// @param[in] id  the layer's id.
    /// @return the entry, or end if the layer is not in the stack.
    [[nodiscard]] std::vector<Entry>::const_iterator find(LayerId id) const noexcept
    {
        return std::ranges::find(_entries, id, &Entry::id);
    }

    /// @brief Hands out the next unused id.
    /// @return a new id.
    LayerId nextId() noexcept
    {
        return LayerId{ _next_id++ };
    }

    std::vector<Entry> _entries;  ///< Layers, then overlays, bottom first.
    std::size_t _overlay_start{}; ///< Index of the first overlay.
    std::uint32_t _next_id{};     ///< Id of the next added layer.
};

} // namespace gfc::ui
