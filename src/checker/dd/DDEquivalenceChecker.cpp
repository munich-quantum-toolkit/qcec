/*
 * Copyright (c) 2023 - 2026 Chair for Design Automation, TUM
 * Copyright (c) 2025 - 2026 Munich Quantum Software Company GmbH
 * All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * Licensed under the MIT License
 */

#include "checker/dd/DDEquivalenceChecker.hpp"

#include "Configuration.hpp"
#include "EquivalenceCriterion.hpp"
#include "checker/dd/TaskManager.hpp"
#include "checker/dd/applicationscheme/ApplicationScheme.hpp"
#include "checker/dd/applicationscheme/GateCostApplicationScheme.hpp"
#include "checker/dd/applicationscheme/LookaheadApplicationScheme.hpp"
#include "checker/dd/applicationscheme/OneToOneApplicationScheme.hpp"
#include "checker/dd/applicationscheme/ProportionalApplicationScheme.hpp"
#include "checker/dd/applicationscheme/SequentialApplicationScheme.hpp"
#include "dd/ComplexNumbers.hpp"
#include "dd/DDDefinitions.hpp"
#include "dd/MatrixComparison.hpp"
#include "dd/Node.hpp"
#include "dd/Package.hpp"
#include "ir/Definitions.hpp"
#include "ir/QuantumComputation.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace ec {

namespace {
using Matrix = dd::MatrixDD;

// Insert a label bit next to each measured wire. In block y, keep exactly
// the rows with outcome y. Skipped matrix levels represent identities.
Matrix tagOutputs(dd::Package& package, const Matrix& root,
                  const std::vector<bool>& measured, const std::size_t labels) {
  std::vector<std::unordered_map<const dd::mNode*, Matrix>> cache(
      measured.size());
  const auto zero = Matrix::zero();
  const auto tag = [&](const auto& self, const Matrix& edge,
                       const std::size_t width,
                       const std::size_t levels) -> Matrix {
    if (width == 0 || edge.w.exactlyZero()) {
      return edge;
    }
    const auto q = width - 1;
    auto& entries = cache[q];
    auto [it, inserted] = entries.try_emplace(edge.p);
    if (inserted) {
      const auto level = static_cast<dd::Qubit>(levels - 1 - measured[q]);
      std::array<Matrix, 4> children{};
      if (edge.isTerminal() || edge.p->v < q) {
        const auto child =
            self(self, Matrix{.p = edge.p, .w = dd::Complex::one()}, q, level);
        children = {child, zero, zero, child};
      } else {
        for (std::size_t i = 0; i < children.size(); ++i) {
          children.at(i) = self(self, edge.p->e.at(i), q, level);
        }
      }
      if (measured[q]) {
        const auto low = package.makeDDNode(
            level, std::array{children[0], children[1], zero, zero});
        const auto high = package.makeDDNode(
            level, std::array{zero, zero, children[2], children[3]});
        it->second = package.makeDDNode(static_cast<dd::Qubit>(level + 1),
                                        std::array{low, zero, zero, high});
      } else {
        it->second = package.makeDDNode(level, children);
      }
    }
    const auto& result = it->second;
    return {.p = result.p, .w = package.cn.lookup(result.w * edge.w)};
  };
  return tag(tag, root, measured.size(), measured.size() + labels);
}

// Squared Frobenius norm divided by the matrix dimension. Each skipped
// identity level doubles both quantities and needs no explicit contribution.
double squaredNorm(const Matrix& root) {
  std::unordered_map<const dd::mNode*, double> cache;
  const auto norm = [&](const auto& self, const Matrix& edge) -> double {
    const auto weight = dd::ComplexNumbers::mag2(edge.w);
    if (edge.isTerminal()) {
      return weight;
    }
    auto [it, inserted] = cache.try_emplace(edge.p);
    auto& sum = it->second;
    if (inserted) {
      for (const auto& child : edge.p->e) {
        sum += self(self, child) / 2;
      }
    }
    return weight * sum;
  };
  return norm(norm, root);
}

EquivalenceCriterion compareEffects(dd::Package& package,
                                    const qc::QuantumComputation& qc1,
                                    const qc::QuantumComputation& qc2,
                                    const Matrix& e, const Matrix& f,
                                    const double tolerance) {
  if (e == f) {
    return EquivalenceCriterion::Equivalent;
  }
  const auto nqubits = qc1.getNqubits();
  std::vector<bool> measured(nqubits);
  for (qc::Qubit q = 0; q < nqubits; ++q) {
    measured[q] =
        !qc1.logicalQubitIsGarbage(q) || !qc2.logicalQubitIsGarbage(q);
  }
  const auto labels =
      static_cast<std::size_t>(std::ranges::count(measured, true));
  if (nqubits + labels > dd::Package::MAX_POSSIBLE_QUBITS) {
    return EquivalenceCriterion::NoInformation;
  }
  package.resize(nqubits + labels);
  // The Gram matrix stores A† P_y A for every outcome y, including
  // interference between distinct allowed input columns.
  const auto effects = [&](const Matrix& matrix) {
    const auto tagged = tagOutputs(package, matrix, measured, labels);
    return package.multiply(package.conjugateTranspose(tagged), tagged);
  };
  const auto left = effects(e);
  auto right = effects(f);
  if (left.w.exactlyZero() || right.w.exactlyZero()) {
    return EquivalenceCriterion::NoInformation;
  }
  right.w = dd::ComplexNumbers::neg(right.w);
  // Normalize by twice the number of free input columns.
  const auto difference = package.add(left, right);
  const auto distance =
      std::ldexp(squaredNorm(difference),
                 static_cast<int>(labels + qc1.getNancillae()) - 1);
  if (!std::isfinite(distance) ||
      (distance == 0 && !difference.w.exactlyZero())) {
    return EquivalenceCriterion::NoInformation;
  }
  return distance <= tolerance * tolerance
             ? EquivalenceCriterion::Equivalent
             : EquivalenceCriterion::NotEquivalent;
}
} // namespace

template <class DDType>
EquivalenceCriterion DDEquivalenceChecker<DDType>::equals(const DDType& e,
                                                          const DDType& f) {
  // A unitary circuit or its action on a normalized state cannot be zero.
  // Numerical collapse cannot establish equivalence or non-equivalence.
  if (e.w.exactlyZero() || f.w.exactlyZero()) {
    return EquivalenceCriterion::NoInformation;
  }

  if constexpr (std::is_same_v<DDType, dd::MatrixDD>) {
    if (hasAncillaryInputs() &&
        configuration.functionality.checkPartialEquivalence) {
      return compareEffects(*dd, *qc1, *qc2, e, f,
                            configuration.functionality.traceThreshold);
    }
    if (!hasAncillaryInputs()) {
      if (e.p == f.p && e.w.r == f.w.r && e.w.i == f.w.i) {
        return EquivalenceCriterion::Equivalent;
      }
      return compareUnitary(dd->multiply(e, dd->conjugateTranspose(f)));
    }
  }

  // both node pointers being equivalent is the strongest indication that the
  // two decision diagrams are equivalent
  if (e.p == f.p) {
    // whenever the top edge weights differ, both decision diagrams are only
    // equivalent up to a global phase
    if (!e.w.approximatelyEquals(f.w)) {
      if constexpr (std::is_same_v<DDType, dd::MatrixDD>) {
        return EquivalenceCriterion::EquivalentUpToGlobalPhase;
      } else {
        return EquivalenceCriterion::EquivalentUpToPhase;
      }
    }
    return EquivalenceCriterion::Equivalent;
  }

  // in general, decision diagrams are canonic. This implies that if their top
  // nodes differ, they are not equivalent. However, numerical instabilities
  // might create a scenario where two nodes differ besides their underlying
  // decision diagrams being extremely close (for some definition of `close`).
  if constexpr (std::is_same_v<DDType, dd::MatrixDD>) {
    // First check exact equivalence using the regular numerical tolerance. This
    // preserves the distinction between exact equivalence and exact
    // equivalence up to a global phase in approximate mode.
    std::optional<dd::MatrixDD> functionality{};
    bool isClose{};
    const bool eIsClose =
        dd->isCloseToIdentity(e, configuration.functionality.traceThreshold);
    const bool fIsClose =
        dd->isCloseToIdentity(f, configuration.functionality.traceThreshold);
    if (eIsClose || fIsClose) {
      // if any of the DDs is close to the identity (structure), the result can
      // be decided by whether both DDs are close enough to the identity.
      isClose = eIsClose && fIsClose;
    } else {
      // otherwise, one DD needs to be inverted before multiplying both of them
      // together and checking whether the resulting DD is close enough to the
      // identity.
      functionality = dd->multiply(e, dd->conjugateTranspose(f));
      if (functionality->w.exactlyZero()) {
        return EquivalenceCriterion::NoInformation;
      }
      isClose = dd->isCloseToIdentity(
          *functionality, configuration.functionality.traceThreshold);
    }
    if (isClose) {
      // whenever the top edge weights differ, both decision diagrams are only
      // equivalent up to a global phase
      if (!e.w.approximatelyEquals(f.w)) {
        return EquivalenceCriterion::EquivalentUpToGlobalPhase;
      }
      return EquivalenceCriterion::Equivalent;
    }

    if (configuration.functionality.checkApproximateEquivalence) {
      if (!functionality.has_value()) {
        functionality = dd->multiply(e, dd->conjugateTranspose(f));
        if (functionality->w.exactlyZero()) {
          return EquivalenceCriterion::NoInformation;
        }
      }
      if (projectiveHilbertSchmidtDistanceWithinThreshold(*functionality)) {
        return EquivalenceCriterion::Equivalent;
      }
    }
  } else {
    // for vectors this is resolved by computing the inner product (or fidelity)
    // between both decision diagrams and comparing it to some threshold
    const auto innerProduct = dd->innerProduct(e, f);

    // whenever <e,f> ≃ 1, both decision diagrams should be considered
    // equivalent
    if (std::abs(innerProduct.r - 1.) <
        configuration.simulation.fidelityThreshold) {
      return EquivalenceCriterion::Equivalent;
    }

    // whenever |<e,f>|^2 ≃ 1, both decision diagrams should be considered
    // equivalent up to a phase
    const auto fidelity =
        (innerProduct.r * innerProduct.r) + (innerProduct.i * innerProduct.i);
    if (std::abs(fidelity - 1.0) < configuration.simulation.fidelityThreshold) {
      return EquivalenceCriterion::EquivalentUpToPhase;
    }
  }

  return EquivalenceCriterion::NotEquivalent;
}

template <class DDType>
EquivalenceCriterion DDEquivalenceChecker<DDType>::compareUnitary(
    const dd::MatrixDD& functionality) {
  if (functionality.w.exactlyZero()) {
    return EquivalenceCriterion::NoInformation;
  }
  const auto tolerance = configuration.functionality.traceThreshold;
  if (configuration.functionality.checkPartialEquivalence) {
    std::vector<bool> garbage(nqubits);
    for (qc::Qubit q = 0; q < nqubits; ++q) {
      garbage[q] =
          qc1->logicalQubitIsGarbage(q) && qc2->logicalQubitIsGarbage(q);
    }
    return dd::isCloseToDiagonal(functionality, tolerance, garbage)
               ? EquivalenceCriterion::Equivalent
               : EquivalenceCriterion::NotEquivalent;
  }
  const auto comparison = dd::compareToIdentity(functionality, tolerance);
  if (comparison.closeToIdentity) {
    return EquivalenceCriterion::Equivalent;
  }
  if (comparison.closeUpToGlobalPhase) {
    return EquivalenceCriterion::EquivalentUpToGlobalPhase;
  }
  if (configuration.functionality.checkApproximateEquivalence &&
      projectiveHilbertSchmidtDistanceWithinThreshold(functionality)) {
    return EquivalenceCriterion::Equivalent;
  }
  return EquivalenceCriterion::NotEquivalent;
}

template <class DDType>
bool DDEquivalenceChecker<DDType>::
    projectiveHilbertSchmidtDistanceWithinThreshold(
        const dd::MatrixDD& functionality) const {
  // MQT Core returns the trace normalized by the matrix dimension. Clamping
  // guards against small floating-point excursions outside the theoretical
  // interval [0, 1]. Compare squared values to avoid an unnecessary square
  // root: D_HS(U, V)^2 = 1 - |Tr(U V^dagger) / d|^2.
  const auto normalizedOverlapSquared =
      std::clamp(dd->trace(functionality, nqubits).mag2(), 0., 1.);
  const auto threshold =
      configuration.functionality.approximateCheckingThreshold;
  return 1. - normalizedOverlapSquared <= threshold * threshold;
}

template <class DDType>
EquivalenceCriterion DDEquivalenceChecker<DDType>::run() {
  const auto start = std::chrono::steady_clock::now();
  equivalence = EquivalenceCriterion::NoInformation;

  // initialize the internal representation (initial state, initial matrix,
  // etc.)
  if (!isDone()) {
    initialize();
  }

  // execute the equivalence checking scheme
  if (!isDone()) {
    execute();
  }

  // finish off both circuits
  if (!isDone()) {
    finish();
  }

  // postprocess the result
  if (!isDone()) {
    postprocess();
  }

  if (isDone()) {
    return equivalence;
  }

  // check the equivalence
  const auto result = checkEquivalence();
  if (isDone()) {
    return equivalence;
  }
  equivalence = result;

  const auto end = std::chrono::steady_clock::now();
  runtime += std::chrono::duration<double>(end - start).count();

  return equivalence;
}

template <class DDType>
void DDEquivalenceChecker<DDType>::initializeTask(
    TaskManager<DDType>& taskManager) {
  taskManager.reset();
}

template <class DDType> void DDEquivalenceChecker<DDType>::initialize() {
  initializeTask(taskManager1);
  initializeTask(taskManager2);
}

template <class DDType> void DDEquivalenceChecker<DDType>::execute() {
  while (!taskManager1.finished() && !taskManager2.finished() && !isDone()) {
    // skip over any SWAP operations
    taskManager1.applySwapOperations();
    taskManager2.applySwapOperations();

    if (!taskManager1.finished() && !taskManager2.finished() && !isDone()) {
      // query application scheme on how to proceed
      const auto [apply1, apply2] = (*applicationScheme)();

      // advance both tasks correspondingly
      for (std::size_t i = 0U;
           i < apply1 && !taskManager1.finished() && !isDone(); ++i) {
        taskManager1.advance();
      }
      for (std::size_t i = 0U;
           i < apply2 && !taskManager2.finished() && !isDone(); ++i) {
        taskManager2.advance();
      }
    }
  }
}

template <class DDType> void DDEquivalenceChecker<DDType>::finish() {
  while (!taskManager1.finished() && !isDone()) {
    taskManager1.advance();
  }
  while (!taskManager2.finished() && !isDone()) {
    taskManager2.advance();
  }
}

template <class DDType>
void DDEquivalenceChecker<DDType>::postprocessTask(TaskManager<DDType>& task) {
  // ensure that the permutation that was tracked throughout the circuit matches
  // the expected output permutation
  task.changePermutation();
  if (isDone()) {
    return;
  }
  // eliminate the superfluous contributions of ancillary qubits (this only has
  // an effect on matrices)
  task.reduceAncillae();
  if (isDone()) {
    return;
  }
  if constexpr (std::is_same_v<DDType, dd::VectorDD>) {
    if (configuration.functionality.checkPartialEquivalence) {
      task.reduceGarbage();
    }
  }
}

template <class DDType> void DDEquivalenceChecker<DDType>::postprocess() {
  if (!isDone()) {
    postprocessTask(taskManager1);
  }
  if (!isDone()) {
    postprocessTask(taskManager2);
  }
}

template <class DDType>
EquivalenceCriterion DDEquivalenceChecker<DDType>::checkEquivalence() {
  return equals(taskManager1.getInternalState(),
                taskManager2.getInternalState());
}

template <class DDType>
void DDEquivalenceChecker<DDType>::initializeApplicationScheme(
    const ApplicationSchemeType scheme) {
  switch (scheme) {
  case ApplicationSchemeType::Frontier:
    throw std::invalid_argument(
        "The frontier application scheme requires the alternating checker.");
  case ApplicationSchemeType::Sequential:
    applicationScheme = std::make_unique<SequentialApplicationScheme<DDType>>(
        taskManager1, taskManager2);
    break;
  case ApplicationSchemeType::OneToOne:
    applicationScheme = std::make_unique<OneToOneApplicationScheme<DDType>>(
        taskManager1, taskManager2);
    break;
  case ApplicationSchemeType::Lookahead:
    if constexpr (std::is_same_v<DDType, dd::MatrixDD>) {
      applicationScheme = std::make_unique<LookaheadApplicationScheme>(
          taskManager1, taskManager2);
    } else {
      throw std::invalid_argument(
          "Lookahead application scheme can only be used for matrices.");
    }
    break;
  case ApplicationSchemeType::GateCost:
    if (!configuration.application.profile.empty()) {
      applicationScheme = std::make_unique<GateCostApplicationScheme<DDType>>(
          taskManager1, taskManager2, configuration.application.profile,
          configuration.optimizations.fuseSingleQubitGates);
    } else {
      applicationScheme = std::make_unique<GateCostApplicationScheme<DDType>>(
          taskManager1, taskManager2, configuration.application.costFunction,
          configuration.optimizations.fuseSingleQubitGates);
    }
    break;
  default:
    applicationScheme = std::make_unique<ProportionalApplicationScheme<DDType>>(
        taskManager1, taskManager2,
        configuration.optimizations.fuseSingleQubitGates);
    break;
  }
}

template class DDEquivalenceChecker<dd::VectorDD>;
template class DDEquivalenceChecker<dd::MatrixDD>;
} // namespace ec
