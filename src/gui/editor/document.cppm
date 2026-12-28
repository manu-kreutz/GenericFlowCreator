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
import :edits;
import :flow_change;
import :hit_test;
import :interaction;
import :layout;
import :node_view;
import :recovery;
import :state;

export namespace gfc::editor {

/// A problem to list in the Problems panel.
struct Problem
{
    core::Severity severity{};         ///< Severity.
    std::string source;                ///< File, or node name or link name (e.g. "a.out -> b.in") for their results.
    std::string message;               ///< The message.
    std::optional<std::string> node;   ///< The node the problem belongs to, if any.
    std::optional<model::PinRef> link; ///< The input pin of the link the problem belongs to, if any.

    /// @brief Compares all members.
    /// @return true if both problems are equal.
    [[nodiscard]] bool operator==(const Problem &) const = default;
};

/// @brief The name under which a flow is shown: its file name, or "Untitled" for a new flow without a file.
/// @param[in] path  the flow's file; empty for a new flow.
/// @return the name.
[[nodiscard]] std::string displayName(const std::filesystem::path & path)
{
    return path.empty() ? std::string{ "Untitled" } : path.filename().string();
}

/// @brief Tells whether a file is one of the given paths or lies in one of them.
/// @param[in] file   the file.
/// @param[in] paths  files and directories.
/// @return true if reloading @p paths reads @p file.
[[nodiscard]] bool coveredBy(const std::filesystem::path & file, std::span<const std::filesystem::path> paths)
{
    const std::filesystem::path normal = file.lexically_normal();
    const auto covers = [&normal](const std::filesystem::path & path)
    {
        const std::filesystem::path relative = normal.lexically_relative(path.lexically_normal());
        return !relative.empty() && *relative.begin() != "..";
    };
    return std::ranges::any_of(paths, covers);
}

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
        for (const model::Flow & flow : document._saved)
        {
            document._histories.emplace_back(flow);
        }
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
        return !_histories.empty();
    }

    /// @brief The index of the active flow.
    /// @return the index into workspace().flows.
    [[nodiscard]] std::size_t activeIndex() const noexcept
    {
        return _active;
    }

    /// @brief Activates a flow: evaluates it and resets the selection. The current flow keeps its changes,
    /// which stay unsaved until it is saved, and its undo history.
    /// @param[in] index  the index into workspace().flows.
    void activate(std::size_t index) GFC_PRE(index < workspace().flows.size())
    {
        _active = index;
        _evaluation = engine::evaluate(_workspace.catalog, flow());
        _state.positions = readPositions(flow().layout);
        _state.selection.clear();
        _state.selected_link.reset();
        _views_stale = true;
    }

    /// @brief Starts a new, empty flow that uses every loaded library, and activates it. It has no file
    /// until it is saved with saveAs, and no unsaved changes until it is edited.
    void newFlow()
    {
        addEmptyFlow({});
        activate(_workspace.flows.size() - 1);
    }

    /// @brief Tells whether the active flow has a file (a new flow has none until it is saved).
    /// @return true if save() can write it.
    [[nodiscard]] bool hasFile() const GFC_PRE(hasFlow())
    {
        return !path().empty();
    }

    /// @brief The active flow.
    /// @return the current state of the active flow.
    [[nodiscard]] const model::Flow & flow() const GFC_PRE(hasFlow())
    {
        return history().current();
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

    /// @brief The evaluation result of one typed link.
    /// @param[in] to  the input pin of the link.
    /// @return the result, or std::nullopt if the link has no type or the evaluation does not exist.
    [[nodiscard]] core::OptionalRef<engine::LinkResult> linkResult(const model::PinRef & to) const
    {
        return _evaluation.has_value() ? _evaluation->findLink(to) : std::nullopt;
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
        _link_views = builder.buildLinks(_workspace.catalog, flow(), evaluation);
        _link_ends = linkEnds(_views, flow().links);
        _state.positions = completePositions(flow(), _views, _state.positions);
        _views_stale = false;
    }

    /// @brief The node views of the active flow.
    /// @return one view per node, in the order of the flow's nodes.
    [[nodiscard]] std::span<const NodeView> views() const noexcept
    {
        return _views;
    }

    /// @brief The link views of the active flow.
    /// @return one view per link, in the order of the flow's links.
    [[nodiscard]] std::span<const LinkView> linkViews() const noexcept
    {
        return _link_views;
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
        return {
            .views = _views,
            .corners = cornersOf(_views, _state.positions),
            .links = flow().links,
            .link_ends = _link_ends,
            .link_views = _link_views,
        };
    }

    /// @brief Stores the current positions in the flow's layout as one undo step. The layout keeps whole
    /// canvas units, so the shown positions snap to the stored ones: what is shown is what is saved, and
    /// undo and redo return to exactly the shown positions.
    /// Positions equal to the stored ones change nothing, so arranging an empty flow leaves it saved.
    /// @return true if the layout changed.
    bool commitPositions() GFC_PRE(hasFlow())
    {
        // The stored positions written again give the layout as it is in normal form; positions that
        // write the same layout change nothing.
        const data::Value unchanged = writePositions(flow().layout, readPositions(flow().layout));
        data::Value layout = writePositions(flow().layout, _state.positions);
        if (layout == unchanged)
        {
            return false;
        }
        model::Flow next = flow();
        next.layout = std::move(layout);
        _state.positions = readPositions(next.layout);
        ++_revision;
        return _histories.at(_active).push(std::move(next));
    }

    /// @brief Applies an edit to the active flow as one undo step: the flow is evaluated again and the node
    /// views are rebuilt. Positions shown but not yet stored (from the automatic layout) are stored with the
    /// edit, so existing nodes stay where they are; positions and selection of removed nodes are dropped.
    /// @param[in] edit  the edit.
    /// @return nothing, or why the edit was refused (the flow is then unchanged).
    /// @tparam E  the edit type.
    /// @pre a flow is active.
    template<FlowEdit E>
    std::expected<void, std::string> apply(const E & edit)
    {
        GFC_ASSERT(hasFlow()); // precondition; GFC_PRE is not checked in templates (gfc/contracts.hpp)
        model::Flow start = flow();
        start.layout = writePositions(start.layout, _state.positions);
        model::EditResult next = edit.apply(_workspace.catalog, std::move(start));
        if (!next.has_value())
        {
            return std::unexpected{ std::move(next).error() };
        }
        commit(std::move(*next));
        return {};
    }

    /// @brief Tries an edit without applying it, e.g. to show whether a dragged link would be accepted.
    /// @param[in] edit  the edit.
    /// @return nothing, or why the edit would be refused.
    /// @tparam E  the edit type.
    /// @pre a flow is active.
    template<FlowEdit E>
    [[nodiscard]] std::expected<void, std::string> check(const E & edit) const
    {
        GFC_ASSERT(hasFlow()); // precondition; GFC_PRE is not checked in templates (gfc/contracts.hpp)
        const auto accepted = [](const model::Flow &)
        {
            return;
        };
        return edit.apply(_workspace.catalog, flow()).transform(accepted);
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
        return hasFlow() && history().canUndo();
    }

    /// @brief Tells whether a step can be redone.
    /// @return true if a newer state exists.
    [[nodiscard]] bool canRedo() const noexcept
    {
        return hasFlow() && history().canRedo();
    }

    /// @brief Undoes the last step.
    void undo() GFC_PRE(canUndo())
    {
        _histories.at(_active).undo();
        restoreFromFlow();
    }

    /// @brief Redoes the last undone step.
    void redo() GFC_PRE(canRedo())
    {
        _histories.at(_active).redo();
        restoreFromFlow();
    }

    /// @brief Tells whether the active flow differs from its file.
    /// @return true if there are unsaved changes.
    [[nodiscard]] bool dirty() const noexcept
    {
        return hasFlow() && history().current() != _saved.at(_active);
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

    /// @brief Writes the active flow to another file, which becomes its file. Reloading reads the new file
    /// as well, also when it lies outside the paths the document was opened from.
    /// @param[in] path     the new file; its extension selects the format.
    /// @param[in] formats  the supported file formats.
    /// @return nothing, or the reason it could not be written (the flow then keeps its file).
    [[nodiscard]] std::expected<void, core::Diagnostic> saveAs(const std::filesystem::path & path, const data::FormatSet & formats)
        GFC_PRE(hasFlow())
    {
        const model::Flow & current = flow();
        auto written = app::saveFlow(path, _workspace.catalog, current, formats);
        if (!written.has_value())
        {
            return written;
        }
        _workspace.flows.at(_active).first = path;
        _saved.at(_active) = current;
        if (!coveredBy(path, _sources))
        {
            _sources.push_back(path);
        }
        return written;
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

    /// @brief Counts the changes of the flows, so that a caller notices whether something changed since it last
    /// looked. Opening files starts a new document and a new count.
    /// @return the number of edits, undone and redone steps.
    [[nodiscard]] std::size_t revision() const noexcept
    {
        return _revision;
    }

    /// @brief The changes that closing the document would lose, to be stored in a recovery file (GUI-010).
    /// @return every flow that differs from its file, and the paths to open before restoring them.
    [[nodiscard]] Recovery unsavedChanges() const
    {
        Recovery recovery{ .sources = _sources | std::views::transform(absolutePath) | std::ranges::to<std::vector>(), .flows = {} };
        for (const auto [index, entry] : core::indexed(_workspace.flows))
        {
            if (currentFlow(index) != _saved.at(index))
            {
                recovery.flows.push_back({
                    .path = absolutePath(entry.first),
                    .content = model::encodeFlow(_workspace.catalog, currentFlow(index)),
                });
            }
        }
        return recovery;
    }

    /// @brief Applies unsaved changes from a recovery file to the loaded flows, each as one undo step, so
    /// undoing it gives the flow as it is in its file. A flow whose file is not loaded is added. The first
    /// restored flow is activated; flows that do not fit the loaded libraries become problems.
    /// @param[in] unsaved  the changed flows (untrusted).
    /// @return the number of restored flows.
    std::size_t restore(std::span<const UnsavedFlow> unsaved)
    {
        std::vector<std::size_t> restored;
        for (const UnsavedFlow & changed : unsaved)
        {
            const std::string source = displayName(changed.path);
            _workspace.diagnostics.append_range(model::versionWarnings(_workspace.catalog, changed.content, source));
            auto flow = model::decodeFlow(_workspace.catalog, changed.content, source);
            if (!flow.has_value())
            {
                _workspace.diagnostics.append_range(flow.error());
                continue;
            }
            const std::size_t index = indexOf(changed.path);
            _histories.at(index).push(std::move(*flow));
            restored.push_back(index);
        }
        if (!restored.empty())
        {
            ++_revision;
            activate(restored.front());
        }
        return restored.size();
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
    /// @brief The path of a file or folder independent of the working directory.
    /// @param[in] path  the path; empty for a new flow.
    /// @return the absolute path without "." and ".."; empty if @p path is.
    [[nodiscard]] static std::filesystem::path absolutePath(const std::filesystem::path & path)
    {
        if (path.empty())
        {
            return path;
        }
        std::error_code error;
        return std::filesystem::absolute(path, error).lexically_normal();
    }

    /// @brief Finds the loaded flow of a file and adds an empty one if there is none.
    /// @param[in] path  the file; empty for a new flow, which is always added.
    /// @return the index into workspace().flows.
    [[nodiscard]] std::size_t indexOf(const std::filesystem::path & path)
    {
        const auto is_file = [&path](const auto & entry)
        {
            return !path.empty() && absolutePath(entry.first) == path;
        };
        const auto found = std::ranges::find_if(_workspace.flows, is_file);
        if (found == _workspace.flows.end())
        {
            addEmptyFlow(path);
            return _workspace.flows.size() - 1;
        }
        return static_cast<std::size_t>(std::distance(_workspace.flows.begin(), found));
    }

    /// @brief Adds an empty flow that uses every loaded library.
    /// @param[in] path  its file; empty for a new flow.
    void addEmptyFlow(const std::filesystem::path & path)
    {
        model::Flow flow;
        flow.libraries = _workspace.catalog.libraries | std::views::transform(&model::Library::id) | std::ranges::to<std::vector>();
        _workspace.flows.emplace_back(path, flow);
        _histories.emplace_back(flow);
        _saved.push_back(std::move(flow));
    }

    /// @brief The undo history of the active flow.
    /// @return its history, whose current state is the flow.
    [[nodiscard]] const FlowHistory & history() const noexcept
    {
        return _histories.at(_active);
    }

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
                .link = std::nullopt,
            };
        };
        return _workspace.diagnostics | std::views::transform(to_problem) | std::ranges::to<std::vector>();
    }

    /// @brief The problems of the active flow's evaluation: why it failed, or the failed checks and errors of
    /// its nodes, its typed links and the flow itself.
    /// @return the problems in this order.
    [[nodiscard]] std::vector<Problem> evaluationProblems() const
    {
        if (!hasFlow())
        {
            return {};
        }
        if (!_evaluation.has_value())
        {
            return {
                Problem{
                    .severity = core::Severity::ERROR,
                    .source = path().string(),
                    .message = _evaluation.error(),
                    .node = std::nullopt,
                    .link = std::nullopt,
                },
            };
        }
        std::vector<Problem> problems;
        for (const auto & [node, result] : std::views::zip(flow().nodes, _evaluation->nodes)) // one result per node, in the same order
        {
            Problem owner;
            owner.source = model::displayName(node);
            owner.node = result.node;
            addResultProblems(owner, result.checks, result.diagnostics, problems);
        }
        for (const engine::LinkResult & result : _evaluation->links)
        {
            Problem owner;
            owner.source = result.link;
            owner.link = result.to;
            addResultProblems(owner, result.checks, result.diagnostics, problems);
        }
        Problem whole_flow;
        whole_flow.source = displayName(path());
        addResultProblems(whole_flow, _evaluation->flow.checks, _evaluation->flow.diagnostics, problems);
        return problems;
    }

    /// @brief Adds the failed checks and the errors of a node, a link or the flow as problems.
    /// @param[in]     owner        source, node and link of the problems (severity and message are replaced).
    /// @param[in]     checks       the check outcomes of the result.
    /// @param[in]     diagnostics  the errors of the result.
    /// @param[in,out] problems     the list to add to.
    static void addResultProblems(const Problem & owner,
                                  std::span<const engine::CheckOutcome> checks,
                                  std::span<const core::Diagnostic> diagnostics,
                                  std::vector<Problem> & problems)
    {
        const auto add = [&](core::Severity severity, const std::string & message)
        {
            Problem problem = owner;
            problem.severity = severity;
            problem.message = message;
            problems.push_back(std::move(problem));
        };
        const auto failed = [](const engine::CheckOutcome & outcome)
        {
            return !outcome.passed;
        };
        for (const engine::CheckOutcome & check : checks | std::views::filter(failed))
        {
            add(check.severity, check.message);
        }
        for (const core::Diagnostic & diagnostic : diagnostics)
        {
            add(diagnostic.severity, diagnostic.message);
        }
    }

    /// @brief The current state of a loaded flow, with the changes made since it was loaded.
    /// @param[in] index  the index into workspace().flows.
    /// @return the flow.
    [[nodiscard]] const model::Flow & currentFlow(std::size_t index) const
    {
        return _histories.at(index).current();
    }

    /// @brief Writes one loaded flow to its file and records it as saved.
    /// @param[in] index    the index into workspace().flows.
    /// @param[in] formats  the supported file formats.
    /// @return nothing, or the reason it could not be written.
    [[nodiscard]] std::expected<void, core::Diagnostic> saveFlow(std::size_t index, const data::FormatSet & formats)
    {
        const model::Flow & flow = currentFlow(index);
        const std::filesystem::path & path = _workspace.flows.at(index).first;
        if (path.empty())
        {
            return std::unexpected{ core::Diagnostic{
                .severity = core::Severity::ERROR,
                .message = "the new flow has no file yet: save it with Save As",
                .location = {},
            } };
        }
        auto written = app::saveFlow(path, _workspace.catalog, flow, formats);
        if (written.has_value())
        {
            _saved.at(index) = flow;
        }
        return written;
    }

    /// @brief Records an edited flow as the next undo step and shows it.
    /// @param[in] next  the edited flow.
    void commit(model::Flow next)
    {
        next.layout = writePositions(next.layout, positionsOfNodes(next, readPositions(next.layout)));
        _histories.at(_active).push(std::move(next));
        restoreFromFlow();
    }

    /// @brief Shows the current flow after an edit, undo or redo: evaluates it, takes the positions from its
    /// layout and keeps only the selected nodes that still exist.
    void restoreFromFlow()
    {
        ++_revision;
        _evaluation = engine::evaluate(_workspace.catalog, flow());
        _state.positions = readPositions(flow().layout);
        const model::IndexedNodes nodes{ flow() };
        const auto removed = [&nodes](const std::string & id)
        {
            return !nodes.findNode(id).has_value();
        };
        std::erase_if(_state.selection, removed);
        if (_state.selected_link.has_value() && !flow().findLink(*_state.selected_link).has_value())
        {
            _state.selected_link.reset();
        }
        _views_stale = true;
    }

    /// @brief Keeps the positions of the nodes a flow has.
    /// @param[in] flow       the flow.
    /// @param[in] positions  positions, possibly of nodes that no longer exist.
    /// @return the positions of the nodes of @p flow.
    [[nodiscard]] static Positions positionsOfNodes(const model::Flow & flow, Positions positions)
    {
        const model::IndexedNodes nodes{ flow };
        const auto removed = [&nodes](const auto & entry)
        {
            return !nodes.findNode(entry.first).has_value();
        };
        std::erase_if(positions, removed);
        return positions;
    }

    app::Workspace _workspace;                   ///< Loaded libraries and flows.
    std::vector<std::filesystem::path> _sources; ///< The paths the document was opened from.
    std::size_t _active{};                       ///< Index of the active flow.
    std::size_t _revision{};                     ///< Number of changes, see revision().
    std::vector<FlowHistory> _histories;         ///< States of every flow, by workspace index.
    std::vector<model::Flow> _saved;             ///< Every flow as last read or written, by workspace index.
    std::expected<engine::Evaluation, std::string> _evaluation{ std::unexpected{ std::string{ "no flow loaded" } } }; ///< Its evaluation.
    std::vector<NodeView> _views;      ///< Node views of the active flow.
    std::vector<LinkView> _link_views; ///< Link views of the active flow.
    AllLinkEnds _link_ends;            ///< Where the links of the active flow are drawn, as of its node views.
    EditorState _state;                ///< Canvas, positions and selection.
    bool _views_stale{ true };         ///< Whether the views must be rebuilt.
};

} // namespace gfc::editor
