/*
 * Copyright (c) 2023 - 2026 Chair for Design Automation, TUM
 * Copyright (c) 2025 - 2026 Munich Quantum Software Company GmbH
 * All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * Licensed under the MIT License
 */

#include "checker/dd/DDAlternatingChecker.hpp"

#include "EquivalenceCriterion.hpp"
#include "checker/EquivalenceChecker.hpp"
#include "checker/dd/DDEquivalenceChecker.hpp"
#include "checker/dd/DDPackageConfigs.hpp"
#include "checker/dd/TaskManager.hpp"
#include "checker/dd/applicationscheme/ApplicationScheme.hpp"
#include "checker/dd/applicationscheme/LookaheadApplicationScheme.hpp"
#include "dd/Operations.hpp"
#include "dd/Package.hpp"
#include "ir/Definitions.hpp"
#include "ir/Permutation.hpp"
#include "ir/operations/Operation.hpp"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace ec {
void DDAlternatingChecker::initialize() {
  DDEquivalenceChecker::initialize();
  functionality = initialMatrix(qc1->getGlobalPhase() - qc2->getGlobalPhase());
  dd->incRef(functionality);

  // Only count ancillaries that are present in but not acted upon in both of
  // the circuits. Otherwise, the alternating checker must not be used.
  // Counter-example: H |0><0| H^-1 = [[0.5, 0.5], [0.5, 0.5]] != |0><0|
  if (!canHandle(*qc1, *qc2)) {
    throw std::invalid_argument(
        "Alternating checker must not be used for "
        "circuits that both have non-idle ancillary "
        "qubits. Use the construction checker instead.");
  }

  std::vector<bool> ancillary(nqubits);
  for (qc::Qubit q = 0U; q < nqubits; ++q) {
    ancillary[static_cast<std::size_t>(q)] =
        qc1->logicalQubitIsAncillary(q) && qc2->logicalQubitIsAncillary(q);
  }

  // reduce the ancillary qubit contributions
  // [1 0] if the qubit is no ancillary, or it is acted upon by both circuits
  // [0 1]
  //
  // [1 0] (= |0><0|) for an ancillary only acted on in one circuit
  // [0 0]
  functionality = dd->reduceAncillae(functionality, ancillary);
}

namespace {
// Include Toffoli decompositions, but bound the size of each fused matrix.
constexpr std::size_t MAX_BLOCK_QUBITS = 3;

/// Track the next operation on each logical qubit without building its DD.
struct Frontier {
  struct Gate {
    const qc::Operation* op;
    qc::Targets wires;
  };

  const qc::Permutation* layout;
  std::vector<Gate> gates;
  std::vector<std::vector<std::size_t>> pending;
  std::size_t next = 0;
  std::size_t remaining = 0;

  Frontier(TaskManager<dd::MatrixDD>& task, const EquivalenceChecker& checker,
           const std::size_t nqubits)
      : layout(&task.getCircuit()->initialLayout), pending(nqubits + 1U) {
    gates.reserve(static_cast<std::size_t>(task.getCircuit()->cend() -
                                           task.getIterator()));
    while (!task.finished() && !checker.isDone()) {
      const auto& op = *task();
      auto& wires = gates.emplace_back(Gate{.op = &op, .wires = {}}).wires;
      const auto used = op.getUsedQubits();
      wires.reserve(used.size());
      for (const auto q : used) {
        wires.push_back(layout->apply(q));
      }
      // Scalar gates commute with all qubits but must retain their phase.
      if (wires.empty()) {
        wires.push_back(static_cast<qc::Qubit>(nqubits));
      }
      for (const auto q : wires) {
        pending.at(q).push_back(remaining);
      }
      ++remaining;
      task.advanceIterator();
    }
  }

  [[nodiscard]] bool ready(const std::size_t i) const {
    return std::ranges::all_of(gates[i].wires,
                               [&](auto q) { return pending[q].back() == i; });
  }

  void pop(const std::size_t i) {
    for (const auto q : gates[i].wires) {
      pending[q].pop_back();
    }
    gates[i].op = nullptr;
    --remaining;
    while (next < gates.size() && gates[next].op == nullptr) {
      ++next;
    }
  }

  // Disjoint gates can cancel in any order at the outputs.
  void cancelOutputs(Frontier& other, const EquivalenceChecker& checker) {
    for (auto i = gates.size(); i > 0 && !checker.isDone();) {
      const auto& gate = gates[--i];
      const auto& stack = other.pending[gate.wires.front()];
      if (!stack.empty() && gate.op->equals(*other.gates[stack.back()].op) &&
          ready(i) && other.ready(stack.back())) {
        other.pop(stack.back());
        pop(i);
      }
    }
  }

  void startFromInputs() {
    for (auto& stack : pending) {
      std::ranges::reverse(stack);
    }
  }

  [[nodiscard]] const qc::Targets& anchor(const Frontier& other) const {
    const auto& wires = gates[next].wires;
    if (other.remaining != 0) {
      const auto& candidate = other.gates[other.next].wires;
      // Prefer the wider of two overlapping gates if it fits in one block.
      if (candidate.size() > wires.size() &&
          candidate.size() <= MAX_BLOCK_QUBITS &&
          std::ranges::any_of(wires, [&](auto q) {
            return std::ranges::find(candidate, q) != candidate.end();
          })) {
        return candidate;
      }
    }
    return wires;
  }

  dd::MatrixDD take(const qc::Targets& wires, dd::Package& package,
                    const EquivalenceChecker& checker, const bool inverse) {
    auto block = dd::MatrixDD::one();
    while (!checker.isDone()) {
      // Only pass disjoint gates. A gate must lead every wire it touches.
      const auto wire = std::ranges::find_if(wires, [&](auto q) {
        if (pending[q].empty()) {
          return false;
        }
        const auto i = pending[q].back();
        return ready(i) && std::ranges::all_of(gates[i].wires, [&](auto p) {
                 return std::ranges::find(wires, p) != wires.end();
               });
      });
      if (wire == wires.end()) {
        break;
      }
      const auto i = pending[*wire].back();
      const auto matrix = dd::getDD(*gates[i].op, package, *layout, inverse);
      block = inverse ? package.multiply(block, matrix)
                      : package.multiply(matrix, block);
      pop(i);
      if (wires.size() > MAX_BLOCK_QUBITS) {
        break;
      }
    }
    return block;
  }
};
} // namespace

void DDAlternatingChecker::applyBlocks() {
  // Process SWAPs as gates so both schedules keep a fixed wire mapping.
  const bool sameLayout = taskManager1.hasSamePermutation(taskManager2);
  if (functionality.isIdentity() && sameLayout) {
    while (!isDone() && gatesAreIdentical()) {
      taskManager1.advanceIterator();
      taskManager2.advanceIterator();
    }
  }
  if (taskManager1.finished() || taskManager2.finished() || isDone()) {
    return;
  }
  Frontier left(taskManager1, *this, nqubits);
  Frontier right(taskManager2, *this, nqubits);
  // Conjugation preserves the Frobenius distance to identity.
  if (!configuration.functionality.checkPartialEquivalence &&
      !hasAncillaryInputs() && sameLayout &&
      qc1->outputPermutation == qc2->outputPermutation) {
    left.cancelOutputs(right, *this);
  }
  left.startFromInputs();
  right.startFromInputs();
  while ((left.remaining != 0 || right.remaining != 0) && !isDone()) {
    // Start with the side that has the larger fraction left.
    const bool preferLeft = left.remaining * right.gates.size() >=
                            right.remaining * left.gates.size();
    const auto& wires = preferLeft ? left.anchor(right) : right.anchor(left);
    // Build the inverse on the right in reverse multiplication order.
    const auto a = left.take(wires, *dd, *this, false);
    const auto b = right.take(wires, *dd, *this, true);
    const auto result = dd->multiply(dd->multiply(a, functionality), b);
    dd->incRef(result);
    dd->decRef(functionality);
    functionality = result;
    dd->garbageCollect();
  }
}

void DDAlternatingChecker::execute() {
  if (configuration.application.alternatingScheme ==
      ApplicationSchemeType::Frontier) {
    applyBlocks();
    return;
  }
  while (!taskManager1.finished() && !taskManager2.finished() && !isDone()) {
    // skip over any SWAP operations
    taskManager1.applySwapOperations();
    taskManager2.applySwapOperations();

    if (!taskManager1.finished() && !taskManager2.finished() && !isDone()) {
      // whenever the current functionality resembles the identity, identical
      // gates on both sides cancel
      if (functionality.isIdentity() &&
          (configuration.application.alternatingScheme !=
           ApplicationSchemeType::Lookahead) &&
          gatesAreIdentical() &&
          taskManager1.hasSamePermutation(taskManager2)) {
        taskManager1.advanceIterator();
        taskManager2.advanceIterator();
        continue;
      }
      // query application scheme on how to proceed
      const auto [apply1, apply2] = (*applicationScheme)();

      // advance both tasks correspondingly
      for (std::size_t i = 0U;
           i < apply1 && !taskManager1.finished() && !isDone(); ++i) {
        taskManager1.advance(functionality);
      }
      for (std::size_t i = 0U;
           i < apply2 && !taskManager2.finished() && !isDone(); ++i) {
        taskManager2.advance(functionality);
      }
    }
  }
}

void DDAlternatingChecker::finish() {
  while (!taskManager1.finished() && !isDone()) {
    taskManager1.advance(functionality);
  }
  while (!taskManager2.finished() && !isDone()) {
    taskManager2.advance(functionality);
  }
}

void DDAlternatingChecker::postprocess() {
  if (isDone()) {
    return;
  }
  // ensure that the permutations that were tracked throughout the circuit match
  // the expected output permutations
  taskManager1.changePermutation(functionality);
  if (!isDone()) {
    taskManager2.changePermutation(functionality);
  }
}

EquivalenceCriterion DDAlternatingChecker::checkEquivalence() {
  if (functionality.w.exactlyZero()) {
    return EquivalenceCriterion::NoInformation;
  }

  if (!hasAncillaryInputs()) {
    return compareUnitary(functionality);
  }

  std::vector<bool> garbage(nqubits);
  for (qc::Qubit q = 0U; q < nqubits; ++q) {
    garbage[static_cast<std::size_t>(q)] =
        qc1->logicalQubitIsGarbage(q) && qc2->logicalQubitIsGarbage(q);
  }
  // First check exact equivalence using the regular numerical tolerance. This
  // preserves the distinction between exact equivalence and exact equivalence
  // up to a global phase in approximate mode.
  const bool isClose =
      configuration.functionality.checkPartialEquivalence
          ? dd->isCloseToIdentity(functionality,
                                  configuration.functionality.traceThreshold,
                                  garbage, false)
          : dd->isCloseToIdentity(functionality,
                                  configuration.functionality.traceThreshold);

  if (isClose) {
    // whenever the top edge weight is not one, both decision diagrams are only
    // equivalent up to a global phase
    if (!functionality.w.approximatelyEquals(dd::Complex::one())) {
      return EquivalenceCriterion::EquivalentUpToGlobalPhase;
    }
    return EquivalenceCriterion::Equivalent;
  }

  if (configuration.functionality.checkApproximateEquivalence &&
      projectiveHilbertSchmidtDistanceWithinThreshold(functionality)) {
    return EquivalenceCriterion::Equivalent;
  }
  return EquivalenceCriterion::NotEquivalent;
}

[[nodiscard]] bool DDAlternatingChecker::gatesAreIdentical() const {
  if (taskManager1.finished() || taskManager2.finished()) {
    return false;
  }

  const auto& op1 = *taskManager1();
  const auto& op2 = *taskManager2();

  return op1.equals(op2);
}

bool DDAlternatingChecker::canHandle(const qc::QuantumComputation& qc1,
                                     const qc::QuantumComputation& qc2) {
  assert(qc1.getNqubits() == qc2.getNqubits());
  const auto nqubits = qc1.getNqubits();

  for (auto qubit = static_cast<std::make_signed_t<qc::Qubit>>(nqubits - 1U);
       qubit >= 0; --qubit) {
    const auto q = static_cast<qc::Qubit>(qubit);
    if (qc1.logicalQubitIsAncillary(q) && qc2.logicalQubitIsAncillary(q)) {
      const auto [found1, physical1] = qc1.containsLogicalQubit(q);
      const auto [found2, physical2] = qc2.containsLogicalQubit(q);

      // just continue, if a qubit is not found in both circuits
      if (found1 != found2) {
        continue;
      }

      const auto isIdle1 = found1 && qc1.isIdleQubit(*physical1);
      const auto isIdle2 = found2 && qc2.isIdleQubit(*physical2);

      // if an ancillary qubit is acted on in both circuits,
      // the alternating checker cannot be used.
      if (!isIdle1 && !isIdle2) {
        return false;
      }
    }
  }
  return true;
}

DDAlternatingChecker::DDAlternatingChecker(const qc::QuantumComputation& circ1,
                                           const qc::QuantumComputation& circ2,
                                           Configuration config)
    : DDEquivalenceChecker(circ1, circ2, std::move(config),
                           AlternatingDDPackageConfig{}) {
  // gates from the second circuit shall be applied "from the right"
  taskManager2.flipDirection();

  if (configuration.application.alternatingScheme ==
      ApplicationSchemeType::Frontier) {
    return;
  }
  initializeApplicationScheme(configuration.application.alternatingScheme);

  // special treatment for the lookahead application scheme
  if (auto* lookahead =
          dynamic_cast<LookaheadApplicationScheme*>(applicationScheme.get())) {
    // initialize links for the internal state and the package of the
    // lookahead scheme
    lookahead->setInternalState(functionality);
    lookahead->setPackage(dd.get());
  }
}

void DDAlternatingChecker::json(nlohmann::basic_json<>& j) const {
  DDEquivalenceChecker::json(j);
  j["checker"] = "decision_diagram_alternating";
}

} // namespace ec
