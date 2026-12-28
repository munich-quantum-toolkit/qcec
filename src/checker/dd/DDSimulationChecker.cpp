/*
 * Copyright (c) 2023 - 2026 Chair for Design Automation, TUM
 * Copyright (c) 2025 - 2026 Munich Quantum Software Company GmbH
 * All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * Licensed under the MIT License
 */

#include "checker/dd/DDSimulationChecker.hpp"

#include "Configuration.hpp"
#include "EquivalenceCriterion.hpp"
#include "checker/dd/DDEquivalenceChecker.hpp"
#include "checker/dd/DDPackageConfigs.hpp"
#include "checker/dd/TaskManager.hpp"
#include "checker/dd/simulation/StateGenerator.hpp"
#include "dd/Operations.hpp"
#include "dd/StateGeneration.hpp"
#include "ir/Definitions.hpp"
#include "ir/QuantumComputation.hpp"

#include <algorithm>
#include <nlohmann/json.hpp>
#include <utility>

namespace ec {
DDSimulationChecker::DDSimulationChecker(const qc::QuantumComputation& circ1,
                                         const qc::QuantumComputation& circ2,
                                         Configuration config)
    : DDEquivalenceChecker(circ1, circ2, std::move(config),
                           SimulationDDPackageConfig{}) {
  initialState = dd::makeZeroState(nqubits, *dd);
  initializeApplicationScheme(configuration.application.simulationScheme);
}

void DDSimulationChecker::initializeTask(
    TaskManager<dd::VectorDD>& taskManager) {
  DDEquivalenceChecker::initializeTask(taskManager);
  taskManager.setInternalState(initialState);
  taskManager.incRef();
}

EquivalenceCriterion DDSimulationChecker::checkEquivalence() {
  equivalence = DDEquivalenceChecker::checkEquivalence();

  // adjust reference counts to facilitate reuse of the simulation checker
  taskManager1.decRef();
  taskManager2.decRef();
  dd->decRef(initialState);

  return equivalence;
}

void DDSimulationChecker::setRandomInitialState(StateGenerator& generator) {
  const auto nancillary = nqubits - qc1->getNqubitsWithoutAncillae();
  const auto stateType = configuration.simulation.stateType;

  initialState =
      generator.generateRandomState(*dd, nqubits, nancillary, stateType);
  if (nancillary != 0U && !std::ranges::is_sorted(qc1->getAncillary())) {
    // The generator packs free inputs below all fixed inputs.
    auto packed = qc1->initialLayout;
    qc::Qubit free = 0;
    auto fixed = static_cast<qc::Qubit>(nqubits - nancillary);
    for (auto& [physical, logical] : packed) {
      logical = qc1->logicalQubitIsAncillary(logical) ? fixed++ : free++;
    }
    dd::changePermutation(initialState, packed, qc1->initialLayout, *dd);
  }
}

void DDSimulationChecker::json(nlohmann::basic_json<>& j) const {
  DDEquivalenceChecker::json(j);
  j["checker"] = "decision_diagram_simulation";
}

} // namespace ec
