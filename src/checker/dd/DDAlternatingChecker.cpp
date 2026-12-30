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
#include "dd/ComplexNumbers.hpp"
#include "dd/Node.hpp"
#include "dd/Operations.hpp"
#include "dd/Package.hpp"
#include "ir/Definitions.hpp"
#include "ir/Permutation.hpp"
#include "ir/operations/CompoundOperation.hpp"
#include "ir/operations/Operation.hpp"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <nlohmann/json.hpp>
#include <ranges>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ec {
void DDAlternatingChecker::initialize() {
  DDEquivalenceChecker::initialize();
  functionality = initialMatrix(qc1->getGlobalPhase() - qc2->getGlobalPhase());
  dd->incRef(functionality);

  if (!canHandle(*qc1, *qc2,
                 configuration.functionality.checkPartialEquivalence)) {
    throw std::invalid_argument(
        "The alternating method does not support these ancillary qubits.");
  }

  std::vector<bool> ancillary(nqubits);
  for (qc::Qubit q = 0U; q < nqubits; ++q) {
    ancillary[static_cast<std::size_t>(q)] =
        qc1->logicalQubitIsAncillary(q) && qc2->logicalQubitIsAncillary(q);
  }

  // Project each common ancillary input onto zero between the two circuits.
  functionality = dd->reduceAncillae(functionality, ancillary);
}

namespace {
// Include Toffoli decompositions, but bound the size of each fused matrix.
constexpr std::size_t MAX_BLOCK_QUBITS = 3;

/// Track the next operation on each logical qubit without building its DD.
struct Frontier {
  struct Gate {
    qc::QuantumComputation::const_iterator it;
    qc::Targets wires;
    std::size_t hits = 0;
    // The last gate of a fused run records its full length.
    std::size_t groupSize = 1;
  };

  const qc::Permutation* layout;
  std::vector<Gate> gates;
  std::vector<std::vector<std::size_t>> pending;
  std::size_t next = 0;
  std::size_t remaining = 0;

  Frontier(const TaskManager<dd::MatrixDD>& task,
           const EquivalenceChecker& checker, const std::size_t nqubits)
      : layout(&task.getCircuit()->initialLayout), pending(nqubits + 1U) {
    gates.reserve(task.remaining());
    const auto append = [&](const auto it) {
      const auto& op = **it;
      auto& wires = gates.emplace_back(Gate{.it = it, .wires = {}}).wires;
      if (op.isStandardOperation() && op.getTargets().size() == 1) {
        wires.reserve(1 + op.getNcontrols());
        wires.push_back(layout->apply(op.getTargets().front()));
        for (const auto& control : op.getControls()) {
          wires.push_back(layout->apply(control.qubit));
        }
      } else {
        for (const auto q : op.getUsedQubits()) {
          wires.push_back(layout->apply(q));
        }
      }
      // Scalar gates commute with all qubits but must retain their phase.
      if (wires.empty()) {
        wires.push_back(static_cast<qc::Qubit>(nqubits));
      }
      for (const auto q : wires) {
        pending.at(q).push_back(remaining);
      }
      ++remaining;
    };
    // A fused run can straddle the start of the common output gates.
    for (auto cursor = task.getIterator();
         cursor != task.getCircuit()->cend() && !checker.isDone(); ++cursor) {
      const auto* compound =
          dynamic_cast<const qc::CompoundOperation*>(cursor->get());
      if (compound != nullptr && !compound->isControlled() &&
          compound->getUsedQubits().size() == 1) {
        for (auto it = compound->cbegin(); it != compound->cend(); ++it) {
          append(it);
        }
        gates.back().groupSize = compound->size();
      } else {
        append(cursor);
      }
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
    gates[i].wires.clear();
    --remaining;
    while (next < gates.size() && gates[next].wires.empty()) {
      ++next;
    }
  }

  // Compare output runs of any length up to phase. On an idle partner
  // wire we can instead cancel an input run against its inverse at the
  // output, since conjugation preserves the distance to identity.
  double cancelRuns(Frontier& other, qc::Qubit q, dd::Package& package,
                    const EquivalenceChecker& checker) {
    auto& left = pending[q];
    auto& right = other.pending[q];
    const bool inverse = this == &other;
    const auto scan = [&](const Frontier& side, bool input, auto visit) {
      auto block = dd::MatrixDD::one();
      const auto& stack = side.pending[q];
      for (std::size_t n = 1; n <= stack.size() && !checker.isDone(); ++n) {
        const auto& gate = side.gates[stack[input ? n - 1 : stack.size() - n]];
        if (gate.wires.size() != 1) {
          break;
        }
        block = package.multiply(block,
                                 dd::getDD(**gate.it, package, *layout, input));
        if (block.isZeroTerminal()) {
          break;
        }
        visit(block, n);
      }
    };
    // A normalized node identifies a unitary up to its root phase.
    std::unordered_map<const dd::mNode*, std::pair<std::size_t, double>> runs;
    scan(*this, false, [&](const auto& block, auto n) {
      runs[block.p] = {n, dd::ComplexNumbers::arg(block.w)};
    });
    std::size_t x = 0;
    std::size_t y = 0;
    double phase = 0.;
    scan(other, inverse, [&](const auto& block, auto n) {
      const auto it = runs.find(block.p);
      if (it != runs.end() &&
          (!inverse || it->second.first + n <= left.size())) {
        x = it->second.first;
        y = n;
        phase = it->second.second - dd::ComplexNumbers::arg(block.w);
      }
    });
    if (inverse) {
      // Move the matched input gates to the same end as output gates.
      std::ranges::rotate(right,
                          right.begin() + static_cast<std::ptrdiff_t>(y));
    }
    for (std::size_t i = 0; i < y; ++i) {
      other.pop(right.back());
    }
    for (std::size_t i = 0; i < x; ++i) {
      pop(left.back());
    }
    return phase;
  }

  double cancelOutputs(Frontier& other, const EquivalenceChecker& checker,
                       dd::Package& package) {
    double phase = 0.;
    for (auto i = gates.size(); i > 0 && !checker.isDone();) {
      const auto& gate = gates[--i];
      if (gate.wires.empty() || !ready(i)) {
        continue;
      }
      const auto q = gate.wires.front();
      const auto& stack = other.pending[q];
      if (stack.empty() || !other.ready(stack.back())) {
        continue;
      }
      const auto& partner = other.gates[stack.back()];
      if ((*gate.it)->equals(**partner.it)) {
        other.pop(stack.back());
        pop(i);
      } else if (gate.wires.size() == 1 && gate.wires == partner.wires) {
        phase += cancelRuns(other, q, package, checker);
      }
    }
    for (qc::Qubit q = 0; q < pending.size() - 1 && !checker.isDone(); ++q) {
      if (other.pending[q].empty() && pending[q].size() > 1) {
        phase += cancelRuns(*this, q, package, checker);
      } else if (pending[q].empty() && other.pending[q].size() > 1) {
        phase -= other.cancelRuns(other, q, package, checker);
      }
    }
    return phase;
  }

  void resume(TaskManager<dd::MatrixDD>& task) const {
    if (remaining == gates.size()) {
      return;
    }
    std::vector<qc::QuantumComputation::const_iterator> retained;
    retained.reserve(remaining);
    auto cursor = task.getCircuit()->cend();
    auto rest = std::span{gates};
    while (!rest.empty()) {
      // Only split a fused gate when cancellation removed part of it.
      const auto group = rest.last(rest.back().groupSize);
      rest = rest.first(rest.size() - group.size());
      --cursor;
      const auto active = [](const Gate& gate) { return !gate.wires.empty(); };
      if (std::ranges::all_of(group, active)) {
        retained.push_back(cursor);
      } else {
        for (const auto& gate :
             std::views::reverse(group) | std::views::filter(active)) {
          retained.push_back(gate.it);
        }
      }
    }
    task.retain(std::move(retained));
  }

  void startFromInputs() {
    for (auto& stack : pending) {
      std::ranges::reverse(stack);
    }
  }

  [[nodiscard]] qc::Targets anchor() const {
    auto wires = gates[next].wires;
    // Fuse successive gates on the same target with different controls.
    for (const auto i : std::views::reverse(pending[wires.front()])) {
      const auto& candidate = gates[i].wires;
      if (wires.size() >= MAX_BLOCK_QUBITS || candidate.size() > 2 ||
          candidate.front() != wires.front()) {
        break;
      }
      if (std::ranges::find(wires, candidate.back()) == wires.end()) {
        wires.push_back(candidate.back());
      }
    }
    return wires;
  }

  dd::MatrixDD take(const qc::Targets& wires, dd::Package& package,
                    const EquivalenceChecker& checker, const bool inverse) {
    auto block = dd::MatrixDD::one();
    while (!checker.isDone()) {
      // Count the stacks led by each candidate. Keep the first ready wire.
      auto i = gates.size();
      for (const auto q : wires) {
        if (!pending[q].empty()) {
          gates[pending[q].back()].hits = 0;
        }
      }
      for (const auto q : std::views::reverse(wires)) {
        if (!pending[q].empty()) {
          const auto k = pending[q].back();
          if (++gates[k].hits == gates[k].wires.size()) {
            i = k;
          }
        }
      }
      if (i == gates.size()) {
        break;
      }
      const auto matrix = dd::getDD(**gates[i].it, package, *layout, inverse);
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
  const bool blocks = configuration.application.alternatingScheme ==
                      ApplicationSchemeType::Frontier;
  // Output cancellation needs a common wire mapping on both sides.
  const bool sameLayout = taskManager1.hasSamePermutation(taskManager2);
  const bool cancel = !configuration.functionality.checkPartialEquivalence &&
                      !hasAncillaryInputs() && sameLayout &&
                      qc1->outputPermutation == qc2->outputPermutation;
  if (!blocks && !cancel) {
    return;
  }
  if (functionality.isIdentity() && sameLayout) {
    while (!isDone() && gatesAreIdentical()) {
      taskManager1.advanceIterator();
      taskManager2.advanceIterator();
    }
  }
  if (isDone() || (taskManager1.finished() && taskManager2.finished())) {
    return;
  }
  Frontier left(taskManager1, *this, nqubits);
  Frontier right(taskManager2, *this, nqubits);
  if (cancel) {
    const auto phase = left.cancelOutputs(right, *this, *dd);
    if (phase != 0.) {
      dd->decRef(functionality);
      functionality =
          initialMatrix(qc1->getGlobalPhase() - qc2->getGlobalPhase() + phase);
      dd->incRef(functionality);
    }
  }
  if (isDone()) {
    return;
  }
  if (!blocks) {
    left.resume(taskManager1);
    right.resume(taskManager2);
    return;
  }
  taskManager1.retain({});
  taskManager2.retain({});
  left.startFromInputs();
  right.startFromInputs();
  while ((left.remaining != 0 || right.remaining != 0) && !isDone()) {
    // Start with the side that has the larger fraction left.
    const bool preferLeft =
        right.remaining == 0 ||
        (left.remaining != 0 && left.remaining * right.gates.size() >=
                                    right.remaining * left.gates.size());
    const auto wires = (preferLeft ? left : right).anchor();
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
  applyBlocks();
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

  if (configuration.functionality.checkPartialEquivalence) {
    // For isometries A and B, the miter M = A B† satisfies M† M = B B†.
    // The effects of M and M† M are those of A and B conjugated by B.
    const auto support =
        dd->multiply(dd->conjugateTranspose(functionality), functionality);
    return equals(functionality, support);
  }

  if (dd->isCloseToIdentity(functionality,
                            configuration.functionality.traceThreshold)) {
    // whenever the top edge weight is not one, both decision diagrams are only
    // equivalent up to a global phase
    if (!functionality.w.approximatelyEquals(dd::Complex::one())) {
      return EquivalenceCriterion::EquivalentUpToGlobalPhase;
    }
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
                                     const qc::QuantumComputation& qc2,
                                     const bool partial) {
  assert(qc1.getNqubits() == qc2.getNqubits());
  if (partial) {
    return qc1.getAncillary() == qc2.getAncillary();
  }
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
