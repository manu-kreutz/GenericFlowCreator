#include <gtest/gtest.h>

import std;
import gfc.expr;
import gfc.units;

namespace {

using namespace gfc::expr;

/// Fixture for formula tests: a scope and an environment with scalars, phase vectors and a pin group.
class ExprTest : public ::testing::Test
{
protected:
    /// @brief Creates a scope and an environment with scalars, phase vectors and a pin group.
    ExprTest()
    {
        const auto power = registry.findKind("power");
        const auto apparent = registry.findKind("apparent_power");
        const auto voltage = registry.findKind("voltage");
        const auto dimensionless = registry.findKind("dimensionless");
        scope.index_sets.emplace("phases", std::vector<std::string>{ "L1", "L2", "L3" });
        scope.index_sets.emplace("other", std::vector<std::string>{ "A", "B" });

        Type phase_power = quantityType(registry, *power);
        phase_power.index_set = "phases";
        phase_power.size = 3;
        Type other_power = phase_power;
        other_power.index_set = "other";
        other_power.size = 2;

        scope.symbols.emplace("P_phase", Symbol{ .type = quantityType(registry, *power), .group_size = std::nullopt });
        scope.symbols.emplace("S_rated", Symbol{ .type = quantityType(registry, *apparent), .group_size = std::nullopt });
        scope.symbols.emplace("U", Symbol{ .type = quantityType(registry, *voltage), .group_size = std::nullopt });
        scope.symbols.emplace("phase", Symbol{ .type = quantityType(registry, *dimensionless), .group_size = std::nullopt });
        scope.symbols.emplace("feed.P", Symbol{ .type = phase_power, .group_size = std::nullopt });
        scope.symbols.emplace("x.Q", Symbol{ .type = other_power, .group_size = std::nullopt });
        scope.symbols.emplace("outlets[*].P", Symbol{ .type = phase_power, .group_size = 3 });

        environment.values.emplace("P_phase", Value{ { 2000.0 } });
        environment.values.emplace("S_rated", Value{ { 100000.0 } });
        environment.values.emplace("U", Value{ { 230.0 } });
        environment.values.emplace("phase", Value{ { 2.0 } });
        environment.values.emplace("feed.P",
                                   Value{
                                       { 1000.0, 2000.0, 3000.0 },
                                   });
        environment.groups.emplace("outlets[*].P", GroupValue{ Value{ { 1.0, 2.0, 3.0 } }, std::nullopt, Value{ { 10.0, 20.0, 30.0 } } });
    }

    /// @brief Compiles a formula against the test scope.
    /// @param[in] text  the formula.
    /// @return the checked expression, or the error.
    [[nodiscard]] std::expected<CheckedExpression, FormulaError> compileFormula(std::string_view text) const
    {
        return compile(text, scope, registry);
    }

    /// @brief Compiles a formula that is expected to be invalid.
    /// @param[in] text  the formula.
    /// @return the error message, or "<no error>".
    [[nodiscard]] std::string error(std::string_view text) const
    {
        const auto result = compileFormula(text);
        return result.has_value() ? std::string{ "<no error>" } : result.error().message;
    }

    /// @brief Compiles and evaluates a formula that is expected to succeed; a failure fails the test.
    /// @param[in] text  the formula.
    /// @return the elements of the result; empty after a failure.
    [[nodiscard]] std::vector<double> run(std::string_view text) const
    {
        const auto checked = compileFormula(text);
        if (!checked.has_value())
        {
            ADD_FAILURE() << text << ": " << checked.error().message;
            return {};
        }
        const auto value = evaluate(*checked, environment);
        if (!value.has_value())
        {
            ADD_FAILURE() << text << ": " << value.error().message;
            return {};
        }
        return value->elements;
    }

    /// @brief Compiles and evaluates a formula that is expected to fail during evaluation.
    /// @param[in] text  the formula.
    /// @return the evaluation error message, "<no error>", or "<compile error: ...>".
    [[nodiscard]] std::string runError(std::string_view text) const
    {
        const auto checked = compileFormula(text);
        if (!checked.has_value())
        {
            return "<compile error: " + checked.error().message + ">";
        }
        const auto value = evaluate(*checked, environment);
        return value.has_value() ? std::string{ "<no error>" } : value.error().message;
    }

    gfc::units::Registry registry = gfc::units::Registry::builtin(); ///< The built-in kinds and units.
    Scope scope;                                                     ///< The names test formulas may use.
    Environment environment;                                         ///< The values of these names.
};

TEST_F(ExprTest, ParsesPrecedenceAndUnits)
{
    EXPECT_EQ(run("1 + 2 * 3 ^ 2"), std::vector<double>{ 19.0 });
    EXPECT_EQ(run("-2 ^ 2"), std::vector<double>{ -4.0 });
    EXPECT_EQ(run("(1 + 2) * 3"), std::vector<double>{ 9.0 });
    EXPECT_EQ(run("2 kW + P_phase"), std::vector<double>{ 4000.0 });
    EXPECT_EQ(run("2 ^ -1"), std::vector<double>{ 0.5 });
    EXPECT_EQ(run("1.5e3 W"), std::vector<double>{ 1500.0 });
    EXPECT_EQ(run(".5"), std::vector<double>{ 0.5 });
    EXPECT_EQ(run("50 %"), std::vector<double>{ 0.5 });
}

TEST_F(ExprTest, ReportsSyntaxErrorsWithColumn)
{
    const auto result = parse("1 + $", registry);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), (FormulaError{ "unexpected character '$'", 5 }));
    EXPECT_EQ(error("1 +"), "unexpected end of formula");
    EXPECT_EQ(error("(1"), "unexpected end of formula");
    EXPECT_EQ(error("1 2"), "unexpected '2'");
    EXPECT_EQ(error("x ^ y"), "integer exponent expected");
    EXPECT_EQ(error("feed.P["), "index label expected");
    EXPECT_EQ(error("feed.P[L1"), "unexpected end of formula");
    EXPECT_EQ(error("outlets[*]"), "'.field' expected after pin selector");
    EXPECT_EQ(error("outlets[1.5].P"), "pin index expected");
    EXPECT_EQ(error("feed."), "field name expected");
    EXPECT_EQ(error("feed.P."), "field name expected");
    EXPECT_EQ(error("outlets[0].P.x"), "unexpected '.'");
    EXPECT_EQ(error("sum(1,"), "unexpected end of formula");
    EXPECT_EQ(error("sum(1"), "unexpected end of formula");
    EXPECT_EQ(error("1..2"), "invalid number '1..2'");
    EXPECT_EQ(error("1e999"), "invalid number '1e999'");
    EXPECT_EQ(error("1e308 MW"), "value out of range");
    EXPECT_EQ(error(std::string(MAX_FORMULA_LENGTH + 1, '1')), std::format("formula longer than {} characters", MAX_FORMULA_LENGTH));
    EXPECT_EQ(error(std::string(MAX_NESTING + 1, '(') + "1" + std::string(MAX_NESTING + 1, ')')),
              std::format("formula nests deeper than {} levels", MAX_NESTING));
    EXPECT_EQ(error(std::string(MAX_NESTING + 1, '-') + "1"), std::format("formula nests deeper than {} levels", MAX_NESTING));
    std::string nots;
    for (std::size_t index = 0; index <= MAX_NESTING; ++index)
    {
        nots += "not ";
    }
    EXPECT_EQ(error(nots + "x"), std::format("formula nests deeper than {} levels", MAX_NESTING));
}

TEST_F(ExprTest, LongChainsNeedNoRecursion)
{
    std::string text = "1";
    for (int index = 0; index < 1000; ++index)
    {
        text += "+1";
    }
    EXPECT_EQ(run(text), std::vector<double>{ 1001.0 });
}

TEST_F(ExprTest, ChecksKindsAndDimensions)
{
    EXPECT_EQ(error("P_phase + S_rated"), "cannot add power and apparent_power");
    EXPECT_EQ(error("P_phase - U"), "cannot subtract power and voltage");
    EXPECT_EQ(error("P_phase < S_rated"), "cannot compare power and apparent_power");
    EXPECT_EQ(error("unknown"), "unknown name 'unknown'");
    EXPECT_EQ(error("1 and 2"), "'and'/'or' need booleans, got unnamed 1 and unnamed 1");
    EXPECT_EQ(error("not 1"), "'not' cannot be applied to unnamed 1");
    EXPECT_EQ(error("-(1 < 2)"), "'-' cannot be applied to boolean");
    EXPECT_EQ(error("(1 < 2) * 2"), "'*'/'/' need quantities, got boolean and unnamed 1");
    EXPECT_EQ(error("(1 < 2) + 2"), "add needs quantities, got boolean and unnamed 1");
    EXPECT_EQ(error("(1 < 2) ^ 2"), "'^' needs a quantity, got boolean");
    EXPECT_EQ(error("U ^ 30"), "dimension exponent out of range");
    EXPECT_EQ(error("U ^ 10 * U ^ 10"), "dimension exponent out of range");
    EXPECT_EQ(error("feed.P + x.Q"), "cannot combine [phases] with [other]");

    // Products are unnamed, so they can be compared with any kind of the same dimension.
    const auto current = compileFormula("P_phase / U");
    ASSERT_TRUE(current.has_value());
    EXPECT_FALSE(current->type().kind.has_value());
    EXPECT_TRUE(compileFormula("P_phase / U * U <= S_rated").has_value());
    // Scaling by a plain number keeps the kind.
    EXPECT_EQ(compileFormula("2 * P_phase")->type().kind, registry.findKind("power"));
    EXPECT_EQ(compileFormula("P_phase / 2")->type().kind, registry.findKind("power"));
    EXPECT_EQ(error("2 * P_phase + S_rated"), "cannot add power and apparent_power");
    EXPECT_EQ(describe(compileFormula("P_phase / U")->type(), registry), "unnamed A");
}

TEST_F(ExprTest, ChecksPinGroupsAndElements)
{
    EXPECT_EQ(error("outlets[*].P"), "a pin group selection ('[*]') must be reduced with sum, min, max or avg");
    EXPECT_EQ(error("outlets.P"), "'outlets' is a pin group: select pins with outlets[*].P or outlets[0].P");
    EXPECT_EQ(error("outlets[3].P"), "pin index 3 is out of range, 'outlets' has 3 pins");
    EXPECT_EQ(error("P_phase[L1]"), "[L1] needs a vector, got power");
    EXPECT_EQ(error("feed.P[L4]"), "'L4' is not a label of index set 'phases'");
    EXPECT_EQ(error("sum(1 < 2)"), "sum() needs a quantity, got boolean");
    EXPECT_EQ(error("sum(1, 2)"), "sum() takes 1 argument(s), got 2");
    EXPECT_EQ(error("max()"), "max() takes 1 or 2 argument(s), got 0");
    EXPECT_EQ(error("max(1, 2, 3)"), "max() takes 1 or 2 argument(s), got 3");
    EXPECT_EQ(error("abs(1 < 2)"), "abs() needs a quantity, got boolean");
    EXPECT_EQ(error("sqrt(U)"), "sqrt() of voltage has no valid dimension");
    EXPECT_EQ(error("sqrt()"), "sqrt() takes 1 argument(s), got 0");
    EXPECT_EQ(error("if(1, 2, 3)"), "if() needs a boolean condition, got unnamed 1");
    EXPECT_EQ(error("if(1 < 2, U, P_phase)"), "cannot choose between voltage and power");
    EXPECT_EQ(error("if(1 < 2, 1)"), "if() takes 3 argument(s), got 2");
    EXPECT_EQ(error("positions(feed)"), "positions() needs the name of an index set, got 'feed'");
    EXPECT_EQ(error("positions()"), "positions() takes 1 argument(s), got 0");
    EXPECT_EQ(error("magic(1)"), "unknown function 'magic'");
    EXPECT_EQ(describe(compileFormula("sum(outlets[*].P)")->type(), registry), "power[phases]");
}

TEST_F(ExprTest, EvaluatesVectorsAndReductions)
{
    EXPECT_EQ(run("feed.P * 2"), (std::vector<double>{ 2000.0, 4000.0, 6000.0 }));
    EXPECT_EQ(run("feed.P[L2]"), std::vector<double>{ 2000.0 });
    EXPECT_EQ(run("sum(feed.P)"), std::vector<double>{ 6000.0 });
    EXPECT_EQ(run("max(feed.P) - min(feed.P)"), std::vector<double>{ 2000.0 });
    EXPECT_EQ(run("avg(feed.P)"), std::vector<double>{ 2000.0 });
    EXPECT_EQ(run("sum(outlets[*].P)"), (std::vector<double>{ 11.0, 22.0, 33.0 }));
    EXPECT_EQ(run("max(outlets[*].P)"), (std::vector<double>{ 10.0, 20.0, 30.0 }));
    EXPECT_EQ(run("min(outlets[*].P)"), (std::vector<double>{ 1.0, 2.0, 3.0 }));
    EXPECT_EQ(run("avg(outlets[*].P)"), (std::vector<double>{ 5.5, 11.0, 16.5 }));
    EXPECT_EQ(run("sum(outlets[*].P[L3])"), std::vector<double>{ 33.0 });
    EXPECT_EQ(run("outlets[2].P[L1]"), std::vector<double>{ 10.0 });
    EXPECT_EQ(run("sum(P_phase)"), std::vector<double>{ 2000.0 });
    EXPECT_EQ(run("abs(-U)"), std::vector<double>{ 230.0 });
    EXPECT_EQ(run("sqrt(U * U)"), std::vector<double>{ 230.0 });
    EXPECT_EQ(run("positions(phases)"), (std::vector<double>{ 1.0, 2.0, 3.0 }));
    EXPECT_EQ(run("if(positions(phases) == phase, P_phase, 0 W)"), (std::vector<double>{ 0.0, 2000.0, 0.0 }));
}

TEST_F(ExprTest, ComparesTwoArgumentsOfMinAndMax)
{
    EXPECT_EQ(run("max(2, 3)"), std::vector<double>{ 3.0 });
    EXPECT_EQ(run("min(2, 3)"), std::vector<double>{ 2.0 });
    // Element by element, not over all elements; a scalar stands for every element.
    EXPECT_EQ(run("max(feed.P, P_phase)"), (std::vector<double>{ 2000.0, 2000.0, 3000.0 }));
    EXPECT_EQ(run("min(P_phase, feed.P)"), (std::vector<double>{ 1000.0, 2000.0, 2000.0 }));
    // All connected pins of a group take part, wherever the group stands.
    EXPECT_EQ(run("max(outlets[*].P, 15 W)"), (std::vector<double>{ 15.0, 20.0, 30.0 }));
    EXPECT_EQ(run("min(2 W, outlets[*].P)"), (std::vector<double>{ 1.0, 2.0, 2.0 }));
    EXPECT_EQ(run("max(outlets[*].P[L1], outlets[*].P[L2])"), std::vector<double>{ 20.0 });
    EXPECT_EQ(run("max(outlets[*].P, 0.5 * sum(outlets[*].P))"), (std::vector<double>{ 10.0, 20.0, 30.0 }));
    EXPECT_EQ(runError("max(1, 1 / 0)"), "division by zero");
}

TEST_F(ExprTest, ChecksTwoArgumentsOfMinAndMax)
{
    EXPECT_EQ(describe(compileFormula("max(outlets[*].P, 0 W)")->type(), registry), "power[phases]");
    EXPECT_EQ(describe(compileFormula("max(P_phase, 0 W)")->type(), registry), "power");
    EXPECT_EQ(error("max(P_phase, S_rated)"), "cannot compare power and apparent_power");
    EXPECT_EQ(error("max(feed.P, x.Q)"), "cannot combine [phases] with [other]");
    EXPECT_EQ(error("min(1 < 2, 1)"), "compare needs quantities, got boolean and unnamed 1");
}

TEST_F(ExprTest, ComparesAGroupWithoutConnectedPinsWithAValue)
{
    Environment unconnected;
    unconnected.groups.emplace("outlets[*].P", GroupValue(3));
    EXPECT_EQ(evaluate(*compileFormula("max(outlets[*].P, 4 W)"), unconnected)->elements, (std::vector<double>{ 4.0, 4.0, 4.0 }));
    EXPECT_EQ(evaluate(*compileFormula("max(outlets[*].P, 4 W)[L3]"), unconnected)->elements, std::vector<double>{ 4.0 });
    EXPECT_EQ(evaluate(*compileFormula("max(outlets[*].P, outlets[*].P)"), unconnected).error().message, "max() of no connected pins");
}

TEST_F(ExprTest, EvaluatesLogic)
{
    EXPECT_EQ(run("1 < 2 and 2 <= 2 and 3 > 2 and 3 >= 3 and 1 == 1 and 1 != 2"), std::vector<double>{ 1.0 });
    EXPECT_EQ(run("1 > 2 or not (1 < 2) || 1 == 2"), std::vector<double>{ 0.0 });
    EXPECT_EQ(run("1 < 2 && 2 < 1"), std::vector<double>{ 0.0 });
    EXPECT_EQ(run("feed.P > 1500 W"), (std::vector<double>{ 0.0, 1.0, 1.0 }));
    EXPECT_EQ(run("if(1 < 2, 1, 1 / 0)"), std::vector<double>{ 1.0 });
    EXPECT_EQ(run("if(1 > 2, 1 / 0, 7)"), std::vector<double>{ 7.0 });
}

TEST_F(ExprTest, ComparisonsIgnoreRoundingErrors)
{
    // 0.1 + 0.2 is 0.30000000000000004 in binary floating point.
    EXPECT_EQ(run("0.1 + 0.2 <= 0.3 and 0.3 >= 0.1 + 0.2 and 0.1 + 0.2 == 0.3"), std::vector<double>{ 1.0 });
    EXPECT_EQ(run("0.1 + 0.2 > 0.3 or 0.3 < 0.1 + 0.2 or 0.1 + 0.2 != 0.3"), std::vector<double>{ 0.0 });
    // Real differences count, however small or large the values are.
    EXPECT_EQ(run("1.00001 > 1 and 1 < 1.00001 and 1.00001 != 1"), std::vector<double>{ 1.0 });
    EXPECT_EQ(run("1.00001 <= 1 or 1 >= 1.00001 or 1.00001 == 1"), std::vector<double>{ 0.0 });
    EXPECT_EQ(run("2e-12 > 1e-12 and 2e12 > 1e12 and 1e-12 > 0 and -1 < 1"), std::vector<double>{ 1.0 });
    EXPECT_EQ(run("0 == 0 and 0 <= 0 and not (0 < 0)"), std::vector<double>{ 1.0 });
}

TEST_F(ExprTest, ReportsEvaluationErrors)
{
    EXPECT_EQ(runError("1 / 0"), "division by zero");
    EXPECT_EQ(runError("1e300 * 1e300"), "result is out of range");
    EXPECT_EQ(runError("1e300 ^ 2"), "result is out of range");
    EXPECT_EQ(runError("sqrt(0 V * 0 V - U * U)"), "sqrt() of a negative value");
    EXPECT_EQ(runError("outlets[1].P[L1]"), "pin outlets[1] is not connected");
    EXPECT_EQ(runError("if(1 / 0 > 1, 1, 2)"), "division by zero");
    EXPECT_EQ(runError("sum(1 / 0)"), "division by zero");
    EXPECT_EQ(runError("-(1 / 0)"), "division by zero");
    EXPECT_EQ(runError("(1 / 0) + 1"), "division by zero");
    EXPECT_EQ(runError("1 + 1 / 0"), "division by zero");
    EXPECT_EQ(runError("(1 / 0) ^ 2"), "division by zero");
    EXPECT_EQ(runError("(1 / 0 * feed.P)[L1]"), "division by zero");

    Environment empty;
    EXPECT_EQ(evaluate(*compileFormula("U"), empty).error().message, "'U' has no value");
    EXPECT_EQ(evaluate(*compileFormula("sum(outlets[*].P)"), empty).error().message, "'outlets[*].P' has no value");
    EXPECT_EQ(evaluate(*compileFormula("outlets[0].P[L1]"), empty).error().message, "'outlets[*].P' has no value");

    Environment unconnected;
    unconnected.groups.emplace("outlets[*].P", GroupValue(3));
    EXPECT_EQ(evaluate(*compileFormula("sum(outlets[*].P)"), unconnected)->elements, (std::vector<double>{ 0.0, 0.0, 0.0 }));
    EXPECT_EQ(evaluate(*compileFormula("max(outlets[*].P)"), unconnected).error().message, "max() of no connected pins");

    Environment short_vector;
    short_vector.values.emplace("feed.P", Value{ { 1.0 } });
    short_vector.groups.emplace("outlets[*].P", GroupValue{ Value{ { 1.0 } } });
    EXPECT_EQ(evaluate(*compileFormula("feed.P[L3]"), short_vector).error().message, "value has no element 'L3'");
    EXPECT_EQ(evaluate(*compileFormula("sum(outlets[*].P[L3])"), short_vector).error().message, "value has no element 'L3'");
}

TEST_F(ExprTest, AssignabilityFollowsKinds)
{
    const Type power = quantityType(registry, *registry.findKind("power"));
    const Type apparent = quantityType(registry, *registry.findKind("apparent_power"));
    Type unnamed = power;
    unnamed.kind.reset();
    Type vector = power;
    vector.index_set = "phases";
    vector.size = 3;

    EXPECT_TRUE(isAssignable(power, power));
    EXPECT_TRUE(isAssignable(unnamed, apparent));
    EXPECT_TRUE(isAssignable(power, vector));
    EXPECT_FALSE(isAssignable(vector, power));
    EXPECT_FALSE(isAssignable(power, apparent));
    EXPECT_FALSE(isAssignable(booleanType(), power));
    EXPECT_EQ(keyOf(Reference{ .name = "a", .pin = PinSelector{ 2 }, .field = "b" }), "a[*].b");
}

TEST_F(ExprTest, ReadsNamesOfThreeParts)
{
    // The checks of a flow name an output field of a node: "node.pin.field".
    const auto syntax = parse("sound.supply.P", registry);

    ASSERT_TRUE(syntax.has_value());
    const Reference reference = std::get<Reference>(syntax->nodes.at(syntax->root).content);
    EXPECT_EQ(reference, (Reference{ .name = "sound", .pin = std::nullopt, .field = "supply.P" }));
    EXPECT_EQ(keyOf(reference), "sound.supply.P");
    EXPECT_EQ(error("sound.supply.P"), "unknown name 'sound.supply.P'");
}

TEST_F(ExprTest, TellsWhatCanBeAName)
{
    EXPECT_TRUE(isName("stand_a"));
    EXPECT_TRUE(isName("_1"));
    EXPECT_TRUE(isName("bühne"));
    EXPECT_FALSE(isName(""));
    EXPECT_FALSE(isName("1st"));
    EXPECT_FALSE(isName("food court"));
    EXPECT_FALSE(isName("three-phase"));
    EXPECT_FALSE(isName("50%"));
    EXPECT_FALSE(isName("not"));
}

TEST_F(ExprTest, CoversLexerCorners)
{
    EXPECT_EQ(run("1\t+\n1\r"), std::vector<double>{ 2.0 });
    EXPECT_EQ(run("2E2"), std::vector<double>{ 200.0 });
    EXPECT_EQ(run("1e+2"), std::vector<double>{ 100.0 });
    EXPECT_EQ(run("1e-2"), std::vector<double>{ 0.01 });
    EXPECT_EQ(error("1e"), "unexpected 'e'");
    EXPECT_EQ(error("1e+"), "unexpected 'e'");
    EXPECT_EQ(error("Abc_9"), "unknown name 'Abc_9'");
    EXPECT_EQ(error("_x"), "unknown name '_x'");
    EXPECT_EQ(error("2 \xCE\xA9"), "unexpected '\xCE\xA9'");
    EXPECT_EQ(error("and"), "unexpected 'and'");
    EXPECT_EQ(error("or"), "unexpected 'or'");
    EXPECT_EQ(error("%"), "unexpected '%'");
    EXPECT_EQ(error("not"), "unexpected end of formula");
    EXPECT_EQ(error("U ^"), "integer exponent expected");
    EXPECT_EQ(error("U ^ 1.5"), "integer exponent expected");
    EXPECT_EQ(error("U ^ - x"), "integer exponent expected");
    EXPECT_EQ(error("outlets[+].P"), "index label expected");
    EXPECT_EQ(error("outlets[x].P"), "unexpected '.'");
    EXPECT_EQ(error("outlets[99999999999999999999999].P"), "pin index expected");
    EXPECT_EQ(error("outlets[*"), "unexpected end of formula");
    EXPECT_EQ(error("outlets["), "index label expected");
    EXPECT_EQ(error("feed[*].P"), "unknown name 'feed[*].P'");
    EXPECT_EQ(error("sum()"), "sum() takes 1 argument(s), got 0");
}

TEST_F(ExprTest, RejectsEveryCharacterClassBoundary)
{
    // Characters just outside the identifier ranges: '@' < 'A', '[' > 'Z', '`' < 'a', '{' > 'z', '/' < '0', ':' > '9'.
    for (const std::string_view text : { "@", "1 + `", "1 + {", "x@", "a`", "a{", "1 : 2", "~" })
    {
        EXPECT_NE(error(text), "<no error>") << text;
    }
    EXPECT_NE(error("U ^ 99999999999999999999"), "<no error>");
    EXPECT_NE(error("1e999"), "<no error>");
    EXPECT_EQ(run("1e1"), std::vector<double>{ 10.0 });
}

TEST_F(ExprTest, CoversCheckerCorners)
{
    EXPECT_EQ(error("1 < (1 < 2)"), "compare needs quantities, got unnamed 1 and boolean");
    EXPECT_EQ(error("1 and (1 < 2)"), "'and'/'or' need booleans, got unnamed 1 and boolean");
    EXPECT_EQ(error("(1 < 2) or 1"), "'and'/'or' need booleans, got boolean and unnamed 1");
    EXPECT_EQ(error("2 * (1 < 2)"), "'*'/'/' need quantities, got unnamed 1 and boolean");
    EXPECT_EQ(error("positions(outlets[*].P)"), "positions() needs the name of an index set, got 'outlets[*].P'");
    EXPECT_EQ(error("positions(feed.P)"), "positions() needs the name of an index set, got 'feed.P'");
    EXPECT_EQ(error("positions(nope)"), "positions() needs the name of an index set, got 'nope'");
    EXPECT_EQ(error("nope.P"), "unknown name 'nope.P'");
    EXPECT_FALSE(compileFormula("P_phase * phase")->type().kind.has_value());
    EXPECT_EQ(compileFormula("phase * P_phase")->type().kind, std::nullopt);
    EXPECT_EQ(compileFormula("U ^ 1")->type().kind, registry.findKind("voltage"));
    EXPECT_EQ(compileFormula("-U")->type().kind, registry.findKind("voltage"));

    Scope ghost = scope;
    Type vector = quantityType(registry, *registry.findKind("power"));
    vector.index_set = "ghost";
    vector.size = 2;
    ghost.symbols.emplace("g.P", Symbol{ .type = vector, .group_size = std::nullopt });
    EXPECT_EQ(compile("g.P[L1]", ghost, registry).error().message, "unknown index set 'ghost'");

    Type invalid_kind = quantityType(registry, *registry.findKind("power"));
    invalid_kind.kind = gfc::units::KindId{ 9999 };
    EXPECT_EQ(describe(invalid_kind, registry), "unnamed m^2*kg*s^-3");
}

TEST_F(ExprTest, CoversEvaluatorCorners)
{
    EXPECT_EQ(run("2 < 1 and 1 < 2"), std::vector<double>{ 0.0 });
    EXPECT_EQ(run("1 < 2 and 1 < 2"), std::vector<double>{ 1.0 });
    EXPECT_EQ(run("2 < 1 or 1 < 2"), std::vector<double>{ 1.0 });
    EXPECT_EQ(run("if(feed.P > 1500 W, feed.P, 0 W)"), (std::vector<double>{ 0.0, 2000.0, 3000.0 }));
    EXPECT_EQ(run("if(feed.P > 1500 W, 1 W, 0 W)"), (std::vector<double>{ 0.0, 1.0, 1.0 }));
    EXPECT_EQ(runError("if(1 < 2, 1 / 0, 1)"), "division by zero");
    EXPECT_EQ(runError("if(feed.P > 1500 W, 1 W / 0, 0 W)"), "division by zero");

    Environment small = environment;
    small.groups.insert_or_assign("outlets[*].P", GroupValue{ Value{ { 1.0, 2.0, 3.0 } } });
    EXPECT_EQ(evaluate(*compileFormula("outlets[2].P[L1]"), small).error().message, "pin outlets[2] is not connected");
}

TEST_F(ExprTest, ScalingByAPercentageGivesAnUnnamedResult)
{
    // 50 % is dimensionless but has a kind, so it is not a plain number and the product is unnamed.
    EXPECT_FALSE(compileFormula("P_phase * 50 %")->type().kind.has_value());
    EXPECT_EQ(compileFormula("P_phase * 0.5")->type().kind, registry.findKind("power"));
}

TEST_F(ExprTest, RejectsTrailingTokensAndDeepCalls)
{
    EXPECT_EQ(error("1 2"), "unexpected '2'");
    EXPECT_EQ(error("2 not"), "unexpected 'not'");
    std::string calls;
    for (std::size_t level = 0; level <= MAX_NESTING; ++level)
    {
        calls += "abs(";
    }
    EXPECT_EQ(error(calls + "1" + std::string(MAX_NESTING + 1, ')')), std::format("formula nests deeper than {} levels", MAX_NESTING));
}

} // namespace

namespace {

TEST_F(ExprTest, RejectsKeywordsAndPercentAsOperands)
{
    EXPECT_EQ(error("and"), "unexpected 'and'");
    EXPECT_EQ(error("or"), "unexpected 'or'");
    EXPECT_EQ(error("%"), "unexpected '%'");
    EXPECT_EQ(error("2 +"), "unexpected end of formula");
    EXPECT_EQ(error("sum("), "unexpected end of formula");
    EXPECT_EQ(error("P_phase P_phase"), "unexpected 'P_phase'");
}

TEST_F(ExprTest, ReadsNamesOfAllCharacterClasses)
{
    EXPECT_EQ(error("_x"), "unknown name '_x'");
    EXPECT_EQ(error("Zed"), "unknown name 'Zed'");
    EXPECT_EQ(error("x1"), "unknown name 'x1'");
    EXPECT_EQ(error("\xCE\xA9"), "unknown name '\xCE\xA9'"); // "Ω" in UTF-8
    EXPECT_EQ(error("outlets.P"), "'outlets' is a pin group: select pins with outlets[*].P or outlets[0].P");
}

} // namespace
