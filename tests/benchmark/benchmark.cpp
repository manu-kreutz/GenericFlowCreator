/// @file
/// @brief Measures how loading, evaluating, editing and drawing scale with the size of a flow.
#ifdef __linux__
#    include <malloc.h> // mallinfo2: the heap in use, for the memory of an undo step
#endif

import std;
import gfc.app;
import gfc.core;
import gfc.data;
import gfc.editor;
import gfc.engine;
import gfc.io.json;
import gfc.model;
import gfc.ui;

namespace {

/// @brief Reads how much heap memory is in use.
/// @return the size in bytes; 0 on systems without mallinfo2, where the memory of an undo step is shown as 0.
[[nodiscard]] double heapInUse()
{
#ifdef __linux__
    return static_cast<double>(mallinfo2().uordblks);
#else
    return 0.0;
#endif
}

/// Sizes measured without arguments, in distribution boxes; every box adds NODES_PER_BOX nodes.
constexpr std::array<std::size_t, 4> DEFAULT_BOXES{ 4, 40, 80, 320 };

constexpr std::size_t SUBS_PER_BOX = 4;                                             ///< Sub-distributors per box.
constexpr std::size_t CONSUMERS_PER_SUB = 6;                                        ///< Consumers per sub-distributor.
constexpr std::size_t NODES_PER_BOX = 1 + (SUBS_PER_BOX * (1 + CONSUMERS_PER_SUB)); ///< Nodes of one box.
constexpr int REPETITIONS = 5;                                                      ///< Runs per value; the fastest counts.
constexpr gfc::ui::Vec2 VIEW_SIZE{ .x = 1600.0F, .y = 900.0F };                     ///< Size of the drawn view.
constexpr gfc::ui::Vec2 POINTER{ .x = 400.0F, .y = 300.0F };                        ///< Where the pointer hovers.

/// The times and the memory measured for one flow.
struct Measurement
{
    std::size_t nodes{};  ///< Nodes of the flow.
    double load{};        ///< Reading, parsing and checking the files, in ms.
    double save{};        ///< Writing the flow file, in ms.
    double evaluate{};    ///< Evaluating the whole flow, in ms.
    double edit{};        ///< Changing a parameter and preparing the frame that shows it, in ms.
    double draw{};        ///< One frame without an edit: hit testing and painting, in ms.
    double draw_detail{}; ///< The same, zoomed in to a few nodes, in ms.
    double unsaved{};     ///< The test for unsaved changes, which the title bar does every frame, in ms.
    double undo_step{};   ///< Memory of one undo step, in KiB.
};

/// @brief Measures the fastest of several runs, which is the one least disturbed by other programs.
/// @tparam Run  a callable without arguments.
/// @param[in] run  the code to measure.
/// @return the time in milliseconds.
template<std::invocable Run>
[[nodiscard]] double milliseconds(const Run & run)
{
    double fastest = std::numeric_limits<double>::max();
    for (int repetition = 0; repetition < REPETITIONS; ++repetition)
    {
        const auto start = std::chrono::steady_clock::now();
        run();
        const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - start;
        fastest = std::min(fastest, elapsed.count());
    }
    return fastest;
}

/// @brief Builds a node.
/// @param[in] id    the node id.
/// @param[in] type  the node type id.
/// @return the node, with default parameters.
[[nodiscard]] gfc::model::Node makeNode(std::string id, std::string type)
{
    gfc::model::Node node;
    node.id = std::move(id);
    node.type = std::move(type);
    return node;
}

/// @brief Builds a cable from the supply pin of a node to an outlet.
/// @param[in] consumer  the node that is supplied.
/// @param[in] outlet    the outlet it is plugged into.
/// @param[in] type      the cable type.
/// @return the link, 25 m long.
[[nodiscard]] gfc::model::Link makeCable(const std::string & consumer, gfc::model::PinRef outlet, std::string type)
{
    gfc::model::Link link;
    link.from.node = consumer;
    link.from.pin = "supply";
    link.to = std::move(outlet);
    link.type = std::move(type);
    link.parameters["length"].text = "25 m";
    return link;
}

/// @brief Adds one distribution box with its sub-distributors and their consumers to a power plan.
/// @param[in] box       the number of the box.
/// @param[in,out] flow  receives the nodes and cables.
void addBox(std::size_t box, gfc::model::Flow & flow)
{
    const std::string box_id = std::format("box{}", box);
    flow.nodes.push_back(makeNode(box_id, "distributor.main_125a"));
    for (const std::size_t sub : std::views::iota(std::size_t{ 0 }, SUBS_PER_BOX))
    {
        const std::string sub_id = std::format("{}_sub{}", box_id, sub);
        flow.nodes.push_back(makeNode(sub_id, "distributor.sub_32a"));
        flow.links.push_back(makeCable(sub_id, { .node = box_id, .pin = "outlets", .index = sub }, "cable.h07rn_f.5g6"));
        for (const std::size_t consumer : std::views::iota(std::size_t{ 0 }, CONSUMERS_PER_SUB))
        {
            const std::string id = std::format("{}_load{}", sub_id, consumer);
            gfc::model::Node load = makeNode(id, "consumer.three_phase");
            load.parameters["P_phase"].text = "1 kW";
            flow.nodes.push_back(std::move(load));
            flow.links.push_back(makeCable(id, { .node = sub_id, .pin = "outlets", .index = consumer }, "cable.h07rn_f.5g2_5"));
        }
    }
}

/// @brief Builds a power plan with stored node positions, as the editor saves it.
/// @param[in] boxes  the number of distribution boxes.
/// @return the flow; its parameters are texts that loading parses.
[[nodiscard]] gfc::model::Flow powerPlan(std::size_t boxes)
{
    gfc::model::Flow flow;
    flow.libraries.emplace_back("power.events");
    for (const std::size_t box : std::views::iota(std::size_t{ 0 }, boxes))
    {
        addBox(box, flow);
    }
    flow.layout = gfc::editor::writePositions({}, gfc::editor::autoLayout(flow, {}));
    return flow;
}

/// A folder with the example library and a generated flow; deleted at the end.
class PlanFolder
{
public:
    /// @brief Creates the folder and its files.
    /// @param[in] boxes    the number of distribution boxes.
    /// @param[in] formats  the supported file formats.
    PlanFolder(std::size_t boxes, const gfc::data::FormatSet & formats)
    {
        const std::string library = "power.events.json";
        std::filesystem::create_directories(_path);
        const std::filesystem::path example = std::filesystem::path{ GFC_EXAMPLES_DIR } / "libraries" / library;
        std::filesystem::copy_file(example, _path / library, std::filesystem::copy_options::overwrite_existing);
        const std::vector<std::filesystem::path> only_library{ _path / library };
        const gfc::app::Workspace loaded = gfc::app::load(only_library, formats);
        const auto saved = gfc::app::saveFlow(_path / "plan.json", loaded.catalog, powerPlan(boxes), formats);
        if (!saved.has_value())
        {
            throw std::runtime_error{ gfc::core::format(saved.error()) };
        }
    }

    /// @brief Deletes the folder.
    ~PlanFolder()
    {
        std::error_code ignored; // a leftover folder in the temporary directory does no harm
        std::filesystem::remove_all(_path, ignored);
    }

    PlanFolder(const PlanFolder &) = delete;
    PlanFolder & operator=(const PlanFolder &) = delete;
    PlanFolder(PlanFolder &&) = delete;
    PlanFolder & operator=(PlanFolder &&) = delete;

    /// @brief The folder.
    /// @return its path.
    [[nodiscard]] const std::filesystem::path & path() const noexcept
    {
        return _path;
    }

private:
    /// The folder; the time in its name keeps two benchmarks apart.
    std::filesystem::path _path = std::filesystem::temp_directory_path()
                                  / std::format("gfc_benchmark_{}", std::chrono::steady_clock::now().time_since_epoch().count());
};

/// @brief Estimates the size of a text without fonts.
/// @param[in] size  the font size.
/// @param[in] text  the text.
/// @return the size of the text.
[[nodiscard]] gfc::ui::Vec2 measureText(gfc::ui::FontRole /*font*/, float size, std::string_view text)
{
    constexpr float WIDTH_PER_BYTE = 0.6F; // typical for the editor's fonts, relative to the font size
    return { .x = WIDTH_PER_BYTE * size * static_cast<float>(text.size()), .y = size };
}

/// @brief Measures the editor: edits, frames and the memory of the undo history.
/// @param[in] folder           the folder with the plan.
/// @param[in] formats          the supported file formats.
/// @param[in,out] measurement  receives the values.
void measureEditor(const std::filesystem::path & folder, const gfc::data::FormatSet & formats, Measurement & measurement)
{
    gfc::editor::Session session{ formats };
    const std::vector<std::filesystem::path> paths{ folder };
    session.open(paths);
    gfc::editor::PointerInput input;
    input.hovered = true;
    input.position = POINTER;
    const gfc::ui::Palette palette = gfc::ui::palette(gfc::ui::ThemeKind::DARK);
    const auto frame = [&]
    {
        session.update(input, VIEW_SIZE, measureText);
        const gfc::ui::DrawList list = session.paint(palette);
    };
    frame(); // the first frame builds the node views and fits the view

    const std::string edited = session.document().flow().nodes.back().id;
    int watts = 0;
    const auto edit = [&]
    {
        ++watts;
        session.apply(gfc::editor::SetParameter{ .node = edited, .values = { .name = "P_phase", .text = std::format("{} W", watts) } });
    };
    measurement.edit = milliseconds(
        [&]
        {
            edit();
            session.update(input, VIEW_SIZE, measureText);
        });
    measurement.draw = milliseconds(frame);
    measurement.unsaved = milliseconds(
        [&]
        {
            const bool unsaved = session.document().dirty();
            std::ignore = unsaved;
        });
    session.focus(edited);
    session.resetZoom();
    measurement.draw_detail = milliseconds(frame);

    constexpr int STEPS = 50;
    constexpr double BYTES_PER_KIB = 1024.0;
    const double before = heapInUse();
    for (int step = 0; step < STEPS; ++step)
    {
        edit();
    }
    const double after = heapInUse();
    measurement.undo_step = (after - before) / STEPS / BYTES_PER_KIB;
}

/// @brief Measures everything for one plan.
/// @param[in] boxes  the number of distribution boxes.
/// @return the measured values.
[[nodiscard]] Measurement measure(std::size_t boxes)
{
    const gfc::data::FormatSet formats{ { gfc::io::json::format() } };
    const PlanFolder folder{ boxes, formats };
    const std::vector<std::filesystem::path> paths{ folder.path() };
    Measurement measurement;
    gfc::app::Workspace workspace;
    measurement.load = milliseconds(
        [&]
        {
            workspace = gfc::app::load(paths, formats);
        });
    if (!workspace.diagnostics.empty())
    {
        throw std::runtime_error{ gfc::core::format(workspace.diagnostics.front()) };
    }
    const auto & [path, flow] = workspace.flows.front();
    measurement.nodes = flow.nodes.size();
    measurement.save = milliseconds(
        [&]
        {
            std::ignore = gfc::app::saveFlow(path, workspace.catalog, flow, formats);
        });
    measurement.evaluate = milliseconds(
        [&]
        {
            std::ignore = gfc::engine::evaluate(workspace.catalog, flow);
        });
    measureEditor(folder.path(), formats, measurement);
    return measurement;
}

/// @brief Reads the sizes to measure from the command line.
/// @param[in] arguments  the arguments without the program name: node counts.
/// @return the number of distribution boxes per size, at least one each; the default sizes without arguments.
[[nodiscard]] std::vector<std::size_t> boxesOf(std::span<const std::string_view> arguments)
{
    if (arguments.empty())
    {
        return { std::from_range, DEFAULT_BOXES };
    }
    std::vector<std::size_t> boxes;
    for (const std::string_view argument : arguments)
    {
        const auto nodes = gfc::core::parseWholeNumber<std::size_t>(argument);
        if (!nodes.has_value())
        {
            throw std::runtime_error{ std::format("'{}' is not a number of nodes", argument) };
        }
        boxes.push_back(std::max(std::size_t{ 1 }, *nodes / NODES_PER_BOX));
    }
    return boxes;
}

} // namespace

/// @brief Measures flows of several sizes and prints one table row per size.
/// @param[in] argc  the number of arguments.
/// @param[in] argv  the program name and the node counts to measure; none for the default sizes.
/// @return 0, or 1 if a plan could not be measured.
int main(int argc, char * argv[])
{
    try
    {
        const auto arguments = std::span{ argv, static_cast<std::size_t>(argc) } | std::ranges::to<std::vector<std::string_view>>();
        std::println("| Nodes | Load | Save | Evaluate | Edit + frame | Draw all | Draw detail | Unsaved? | Undo step |");
        std::println("|---:|---:|---:|---:|---:|---:|---:|---:|---:|");
        for (const std::size_t boxes : boxesOf(std::span{ arguments }.subspan(1)))
        {
            const Measurement row = measure(boxes);
            std::println("| {} | {:.1f} ms | {:.1f} ms | {:.1f} ms | {:.1f} ms | {:.2f} ms | {:.2f} ms | {:.3f} ms | {:.1f} KiB |",
                         row.nodes,
                         row.load,
                         row.save,
                         row.evaluate,
                         row.edit,
                         row.draw,
                         row.draw_detail,
                         row.unsaved,
                         row.undo_step);
        }
        return 0;
    }
    catch (const std::exception & error)
    {
        std::cerr << "gfc_benchmark: " << error.what() << '\n'; // unlike std::println this does not throw
        return 1;
    }
}
