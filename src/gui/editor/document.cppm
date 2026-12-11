module;

#include "gfc/contracts.hpp"

// The open document of the editor: the loaded libraries and flows, the active flow with its evaluation,
// node views, positions, selection and undo history. Uses the same services as the CLI (gfc.app), so
// every rule is identical in both front-ends.
export module gfc.editor:document;

import std;
import gfc.app;
import gfc.core;
import gfc.data;
import gfc.engine;
import gfc.model;
import gfc.ui;
import :canvas;
import :history;
import :hit_test;
import :interaction;
import :layout;
import :node_view;
import :state;

export namespace gfc::editor {

/// A problem to list in the Problems panel.
struct Problem
{
    core::Severity severity{};       ///< Severity.
    std::string source;              ///< File, or node id for evaluation results.
    std::string message;             ///< The message.
    std::optional<std::string> node; ///< The node the problem belongs to, if any.

    /// @brief Compares all members.
    /// @return true if both problems are equal.
    [[nodiscard]] bool operator==(const Problem &) const = default;
};

/// The documents loaded into the editor and the state of the active flow.
class Document
{
public:
    /// @brief Creates an empty document (no libraries, no flows).
    Document() = default;

    /// @brief Loads libraries and flows from files and directories, as `gfc-cli validate` does, and
    /// activates the first flow. Paths are untrusted input: failures become problems, never exceptions.
    /// @param[in] paths    files and directories.
    /// @param[in] formats  the supported file formats.
    /// @return the document.
    [[nodiscard]] static Document open(std::span<const std::filesystem::path> paths, const data::FormatSet & formats)
    {
        Document document;
        document._workspace = app::load(paths, formats);
        document._sources.assign(paths.begin(), paths.end());
        document._saved = document._workspace.flows | std::views::values | std::ranges::to<std::vector>();
        if (!document._workspace.flows.empty())
        {
            document.activate(0);
        }
        return document;
    }

    /// @brief The paths the document was opened from (to reload it).
    /// @return the files and directories.
    [[nodiscard]] std::span<const std::filesystem::path> sources() const noexcept
    {
        return _sources;
    }

    /// @brief The loaded libraries, flows and load diagnostics.
    /// @return the workspace.
    [[nodiscard]] const app::Workspace & workspace() const noexcept
    {
        return _workspace;
    }

    /// @brief Tells whether a flow is active.
    /// @return true if at least one flow was loaded.
    [[nodiscard]] bool hasFlow() const noexcept
    {
        return _history.has_value();
    }

    /// @brief The index of the active flow.
    /// @return the index into workspace().flows.
    [[nodiscard]] std::size_t activeIndex() const noexcept
    {
        return _active;
    }

    /// @brief Activates a flow: evaluates it and resets selection and undo history. The current flow, with
    /// its changes, is kept in the workspace and stays unsaved until it is saved.
    /// @param[in] index  the index into workspace().flows.
    void activate(std::size_t index) GFC_PRE(index < workspace().flows.size())
    {
        if (_history.has_value())
        {
            _workspace.flows.at(_active).second = _history->current();
        }
        _active = index;
        const model::Flow & flow = _workspace.flows.at(index).second;
        _history.emplace(flow);
        _evaluation = engine::evaluate(_workspace.catalog, flow);
        _state.positions = readPositions(flow.layout);
        _state.selection.clear();
        _views_stale = true;
    }

    /// @brief The active flow.
    /// @return the current state of the active flow.
    [[nodiscard]] const model::Flow & flow() const GFC_PRE(hasFlow())
    {
        return _history->current();
    }

    /// @brief The file of the active flow.
    /// @return its path.
    [[nodiscard]] const std::filesystem::path & path() const GFC_PRE(hasFlow())
    {
        return _workspace.flows.at(_active).first;
    }

    /// @brief The evaluation of the active flow.
    /// @return the evaluation, or the reason the flow could not be evaluated.
    [[nodiscard]] const std::expected<engine::Evaluation, std::string> & evaluation() const noexcept
    {
        return _evaluation;
    }

    /// @brief The evaluation result of one node.
    /// @param[in] id  the node id.
    /// @return the result, or std::nullopt if the node or the evaluation does not exist.
    [[nodiscard]] core::OptionalRef<engine::NodeResult> result(std::string_view id) const
    {
        return _evaluation.has_value() ? _evaluation->find(id) : std::nullopt;
    }

    /// @brief Tells whether the node views must be rebuilt (after loading, undo, or a style change).
    /// @return true if refreshViews must be called before drawing.
    [[nodiscard]] bool viewsStale() const noexcept
    {
        return _views_stale;
    }

    /// @brief Rebuilds the node views and gives every node without a position one from the automatic layout.
    /// @param[in] measure  measures text in the backend's fonts.
    /// @param[in] style    the node sizes.
    void refreshViews(ui::TextMeasure measure, const NodeStyle & style) GFC_PRE(hasFlow())
    {
        const core::OptionalRef<engine::Evaluation> evaluation =
            _evaluation.has_value() ? core::OptionalRef<engine::Evaluation>{ *_evaluation } : std::nullopt;
        const NodeViewBuilder builder{ _workspace.catalog, measure, style };
        _views = builder.buildAll(_workspace.catalog, flow(), evaluation);
        _state.positions = completePositions(flow(), _views, _state.positions);
        _views_stale = false;
    }

    /// @brief Marks the node views as outdated (e.g. after the fonts changed).
    void invalidateViews() noexcept
    {
        _views_stale = true;
    }

    /// @brief The node views of the active flow.
    /// @return one view per node, in the order of the flow's nodes.
    [[nodiscard]] std::span<const NodeView> views() const noexcept
    {
        return _views;
    }

    /// @brief The view state: canvas, positions and selection.
    /// @return the editor state.
    [[nodiscard]] EditorState & state() noexcept
    {
        return _state;
    }

    /// @brief The view state: canvas, positions and selection.
    /// @return the editor state.
    [[nodiscard]] const EditorState & state() const noexcept
    {
        return _state;
    }

    /// @brief The drawn flow for hit testing and painting.
    /// @return the scene; valid until the document changes.
    [[nodiscard]] Scene scene() const GFC_PRE(hasFlow())
    {
        const std::ranges::ref_view<const Positions> positions{ _state.positions };
        return { .views = _views, .positions = positions, .links = flow().links };
    }

    /// @brief Stores the current positions in the flow's layout as one undo step. The layout keeps whole
    /// canvas units, so the shown positions snap to the stored ones: what is shown is what is saved, and
    /// undo and redo return to exactly the shown positions.
    /// @return true if the layout changed.
    bool commitPositions() GFC_PRE(hasFlow())
    {
        model::Flow next = flow();
        next.layout = writePositions(next.layout, _state.positions);
        _state.positions = readPositions(next.layout);
        return _history->push(std::move(next));
    }

    /// @brief Arranges all nodes automatically, as one undo step.
    /// @return true if the layout changed.
    bool autoArrange() GFC_PRE(hasFlow())
    {
        _state.positions = autoLayout(flow(), _views);
        return commitPositions();
    }

    /// @brief Tells whether a step can be undone.
    /// @return true if an older state exists.
    [[nodiscard]] bool canUndo() const noexcept
    {
        return _history.has_value() && _history->canUndo();
    }

    /// @brief Tells whether a step can be redone.
    /// @return true if a newer state exists.
    [[nodiscard]] bool canRedo() const noexcept
    {
        return _history.has_value() && _history->canRedo();
    }

    /// @brief Undoes the last step.
    void undo() GFC_PRE(canUndo())
    {
        _history->undo();
        restoreFromFlow();
    }

    /// @brief Redoes the last undone step.
    void redo() GFC_PRE(canRedo())
    {
        _history->redo();
        restoreFromFlow();
    }

    /// @brief Tells whether the active flow differs from its file.
    /// @return true if there are unsaved changes.
    [[nodiscard]] bool dirty() const noexcept
    {
        return _history.has_value() && _history->current() != _saved.at(_active);
    }

    /// @brief Tells whether any loaded flow differs from its file: the active one or one edited before
    /// another flow was activated.
    /// @return true if closing the document would lose changes.
    [[nodiscard]] bool hasUnsavedChanges() const
    {
        const auto unsaved = [this](std::size_t index)
        {
            return currentFlow(index) != _saved.at(index);
        };
        return std::ranges::any_of(std::views::iota(std::size_t{ 0 }, _saved.size()), unsaved);
    }

    /// @brief Writes the active flow to its file.
    /// @param[in] formats  the supported file formats.
    /// @return nothing, or the reason it could not be written.
    [[nodiscard]] std::expected<void, core::Diagnostic> save(const data::FormatSet & formats) GFC_PRE(hasFlow())
    {
        return saveFlow(_active, formats);
    }

    /// @brief Writes every flow with unsaved changes to its file. Stops at the first flow that cannot be
    /// written; the flows written before stay saved.
    /// @param[in] formats  the supported file formats.
    /// @return the number of written files, or the reason a file could not be written.
    [[nodiscard]] std::expected<std::size_t, core::Diagnostic> saveAll(const data::FormatSet & formats)
    {
        std::size_t written = 0;
        for (std::size_t index = 0; index < _saved.size(); ++index)
        {
            if (currentFlow(index) == _saved.at(index))
            {
                continue;
            }
            if (auto saved = saveFlow(index, formats); !saved.has_value())
            {
                return std::unexpected{ std::move(saved).error() };
            }
            ++written;
        }
        return written;
    }

    /// @brief Collects everything that went wrong: load diagnostics, evaluation errors and failed checks.
    /// @return the problems, errors first.
    [[nodiscard]] std::vector<Problem> problems() const
    {
        std::vector<Problem> problems = loadProblems();
        std::ranges::move(evaluationProblems(), std::back_inserter(problems));
        std::ranges::stable_sort(problems, std::ranges::greater{}, &Problem::severity);
        return problems;
    }

private:
    /// @brief The problems found while loading the files.
    /// @return one problem per load diagnostic.
    [[nodiscard]] std::vector<Problem> loadProblems() const
    {
        const auto to_problem = [](const core::Diagnostic & diagnostic)
        {
            return Problem{
                .severity = diagnostic.severity,
                .source = diagnostic.location.source,
                .message = diagnostic.message,
                .node = std::nullopt,
            };
        };
        return _workspace.diagnostics | std::views::transform(to_problem) | std::ranges::to<std::vector>();
    }

    /// @brief The problems of the active flow's evaluation: why it failed, or its failed checks and errors.
    /// @return the problems, in node order.
    [[nodiscard]] std::vector<Problem> evaluationProblems() const
    {
        if (!hasFlow())
        {
            return {};
        }
        if (!_evaluation.has_value())
        {
            return {
                { .severity = core::Severity::ERROR, .source = path().string(), .message = _evaluation.error(), .node = std::nullopt },
            };
        }
        std::vector<Problem> problems;
        for (const engine::NodeResult & result : _evaluation->nodes)
        {
            const auto add = [&](core::Severity severity, const std::string & message)
            {
                problems.push_back({ .severity = severity, .source = result.node, .message = message, .node = result.node });
            };
            const auto failed = [](const engine::CheckOutcome & outcome)
            {
                return !outcome.passed;
            };
            for (const engine::CheckOutcome & check : result.checks | std::views::filter(failed))
            {
                add(check.severity, check.message);
            }
            for (const core::Diagnostic & diagnostic : result.diagnostics)
            {
                add(diagnostic.severity, diagnostic.message);
            }
        }
        return problems;
    }

    /// @brief The current state of a loaded flow: the history's state for the active flow, the workspace's
    /// copy (with the changes made while it was active) for every other.
    /// @param[in] index  the index into workspace().flows.
    /// @return the flow.
    [[nodiscard]] const model::Flow & currentFlow(std::size_t index) const
    {
        return _history.has_value() && index == _active ? _history->current() : _workspace.flows.at(index).second;
    }

    /// @brief Writes one loaded flow to its file and records it as saved.
    /// @param[in] index    the index into workspace().flows.
    /// @param[in] formats  the supported file formats.
    /// @return nothing, or the reason it could not be written.
    [[nodiscard]] std::expected<void, core::Diagnostic> saveFlow(std::size_t index, const data::FormatSet & formats)
    {
        const model::Flow & flow = currentFlow(index);
        auto written = app::saveFlow(_workspace.flows.at(index).first, _workspace.catalog, flow, formats);
        if (written.has_value())
        {
            _saved.at(index) = flow;
        }
        return written;
    }

    /// @brief Takes the positions from the current flow after undo or redo.
    void restoreFromFlow()
    {
        _state.positions = readPositions(flow().layout);
        _views_stale = true;
    }

    app::Workspace _workspace;                    ///< Loaded libraries and flows.
    std::vector<std::filesystem::path> _sources;  ///< The paths the document was opened from.
    std::size_t _active{};                        ///< Index of the active flow.
    std::optional<History<model::Flow>> _history; ///< States of the active flow.
    std::vector<model::Flow> _saved;              ///< Every flow as last read or written, by workspace index.
    std::expected<engine::Evaluation, std::string> _evaluation{ std::unexpected{ std::string{ "no flow loaded" } } }; ///< Its evaluation.
    std::vector<NodeView> _views; ///< Node views of the active flow.
    EditorState _state;           ///< Canvas, positions and selection.
    bool _views_stale{ true };    ///< Whether the views must be rebuilt.
};

} // namespace gfc::editor
