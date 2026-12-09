#pragma once
#include "core/GameTypes.hpp"

namespace ga {

class Evaluator {
public:
    // The 8 scoring lines: 0-2 Rows, 3-5 Cols, 6-7 Diagonals
    static constexpr std::array<std::array<int, 3>, 8> LINES = {{
        {0, 1, 2}, // Row 1
        {3, 4, 5}, // Row 2
        {6, 7, 8}, // Row 3
        {0, 3, 6}, // Col 1
        {1, 4, 7}, // Col 2
        {2, 5, 8}, // Col 3
        {0, 4, 8}, // Diag 1
        {2, 4, 6}  // Diag 2
    }};

    static EvaluationContext makeDefaultContext();

    static LineResult evaluateLine(
        int lineIndex,
        const std::array<std::optional<CardInstance>, 9>& grid,
        const EvaluationContext& ctx);

    static BoardEvaluation evaluateBoard(
        const std::array<std::optional<CardInstance>, 9>& grid,
        const EvaluationContext& ctx);

    static const char* patternName(PatternType p);
};

} // namespace ga