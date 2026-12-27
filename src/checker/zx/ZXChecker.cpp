/*
 * Copyright (c) 2023 - 2026 Chair for Design Automation, TUM
 * Copyright (c) 2025 - 2026 Munich Quantum Software Company GmbH
 * All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * Licensed under the MIT License
 */

#include "checker/zx/ZXChecker.hpp"

#include "Configuration.hpp"
#include "EquivalenceCriterion.hpp"
#include "checker/EquivalenceChecker.hpp"
#include "checker/zx/FunctionalityConstruction.hpp"
#include "checker/zx/Simplify.hpp"
#include "checker/zx/ZXDefinitions.hpp"
#include "checker/zx/ZXDiagram.hpp"
#include "ir/Definitions.hpp"
#include "ir/QuantumComputation.hpp"

#include <cassert>
#include <chrono>
#include <cstddef>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ec {
ZXEquivalenceChecker::ZXEquivalenceChecker(const qc::QuantumComputation& circ1,
                                           const qc::QuantumComputation& circ2,
                                           Configuration config) noexcept
    : EquivalenceChecker(circ1, circ2, std::move(config)),
      miter(::ec::zx::FunctionalityConstruction::buildFunctionality(qc1)),
      tolerance(configuration.functionality.traceThreshold) {
  ::ec::zx::ZXDiagram dPrime =
      ::ec::zx::FunctionalityConstruction::buildFunctionality(qc2);

  // Compose V†U before fixing the inputs. Postselecting the two circuits
  // separately would hide any difference outside the zero output subspace.
  std::vector<std::size_t> wiring(nqubits);
  const auto first = invertPermutations(*qc1);
  for (const auto [logical, second] : invertPermutations(*qc2)) {
    wiring.at(second) = first.at(logical);
  }
  miter.concat(dPrime.invert(), wiring);
  for (auto q = static_cast<qc::Qubit>(nqubits); q > 0; --q) {
    if (qc1->logicalQubitIsAncillary(q - 1)) {
      miter.initializeZero(q - 1);
    }
  }
}

EquivalenceCriterion ZXEquivalenceChecker::run() {
  const auto start = std::chrono::steady_clock::now();
  if (nqubits != 0) {
    ::ec::zx::fullReduceApproximate(miter, tolerance,
                                    [this] { return isDone(); });
  }

  // Each output must connect directly to its input or to a |0> state
  // (a zero-phase Z spider behind a Hadamard edge in graph-like form).
  std::size_t data = 0;
  bool equivalent = miter.getNEdges() == nqubits;
  for (qc::Qubit q = 0; equivalent && q < nqubits; ++q) {
    const auto& edge = miter.incidentEdge(miter.getOutput(q), 0);
    if (qc1->logicalQubitIsAncillary(q)) {
      equivalent = edge.type == zx::EdgeType::Hadamard &&
                   miter.type(edge.to) == zx::VertexType::Z &&
                   miter.degree(edge.to) == 1 && miter.phase(edge.to).isZero();
    } else {
      equivalent = edge.type == zx::EdgeType::Simple &&
                   edge.to == miter.getInput(data++);
    }
  }

  const auto end = std::chrono::steady_clock::now();
  runtime += std::chrono::duration<double>(end - start).count();

  if ((!equivalent && qc1->getNancillae() != 0) || isDone()) {
    equivalence = EquivalenceCriterion::NoInformation;
  } else {
    if (equivalent) {
      const auto phase = miter.getGlobalPhase();
      if (phase.isZero() ||
          (phase.isConstant() && phase.getConst().isClose(0., tolerance))) {
        equivalence = EquivalenceCriterion::Equivalent;
      } else {
        equivalence = EquivalenceCriterion::EquivalentUpToGlobalPhase;
      }
    } else {
      equivalence = EquivalenceCriterion::ProbablyNotEquivalent;
    }
  }
  return equivalence;
}

qc::Permutation invert(const qc::Permutation& p) {
  qc::Permutation pInv{};
  for (const auto [v, w] : p) {
    pInv[w] = v;
  }
  return pInv;
}
qc::Permutation concat(const qc::Permutation& p1,
                       const qc::Permutation& p2) { // p2 after p1
  qc::Permutation pComb{};

  for (const auto [v, w] : p1) {
    if (p2.find(w) != p2.end()) {
      pComb[v] = p2.at(w);
    }
  }
  return pComb;
}

qc::Permutation complete(const qc::Permutation& p,
                         const qc::Permutation& reference) {
  if (p.size() == reference.size()) {
    return p;
  }

  qc::Permutation pComp = p;

  std::unordered_set<qc::Qubit> usedLogicals;
  usedLogicals.reserve(p.size());
  for (const auto& [physical, logical] : p) {
    usedLogicals.insert(logical);
  }

  std::vector<qc::Qubit> unmappedPhysicals;
  unmappedPhysicals.reserve(reference.size() - p.size());
  for (const auto& [physical, logical] : reference) {
    if (pComp.find(physical) == pComp.end()) {
      unmappedPhysicals.emplace_back(physical);
    }
  }

  std::vector<qc::Qubit> unusedLogicals;
  unusedLogicals.reserve(reference.size() - p.size());
  for (const auto& [physical, logical] : reference) {
    if (!usedLogicals.contains(logical)) {
      unusedLogicals.emplace_back(logical);
    }
  }

  assert(unmappedPhysicals.size() == unusedLogicals.size());
  for (std::size_t i = 0; i < unmappedPhysicals.size(); ++i) {
    pComp[unmappedPhysicals[i]] = unusedLogicals[i];
  }
  return pComp;
}

qc::Permutation invertPermutations(const qc::QuantumComputation& qc) {
  return concat(invert(complete(qc.outputPermutation, qc.initialLayout)),
                qc.initialLayout);
}

bool ZXEquivalenceChecker::canHandle(const qc::QuantumComputation& qc1,
                                     const qc::QuantumComputation& qc2) {
  if (qc1.getNqubits() != qc2.getNqubits()) {
    return false;
  }
  // Removing idle wires can leave unused entries in the ancillary flags.
  for (qc::Qubit q = 0; q < qc1.getNqubits(); ++q) {
    if (qc1.logicalQubitIsAncillary(q) != qc2.logicalQubitIsAncillary(q)) {
      return false;
    }
  }
  return ::ec::zx::FunctionalityConstruction::transformableToZX(&qc1) &&
         ::ec::zx::FunctionalityConstruction::transformableToZX(&qc2);
}
} // namespace ec
