/*
 * Copyright (c) 2023 - 2026 Chair for Design Automation, TUM
 * Copyright (c) 2025 - 2026 Munich Quantum Software Company GmbH
 * All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * Licensed under the MIT License
 */

#include "EquivalenceCheckingManager.hpp"
#include "EquivalenceCriterion.hpp"
#include "checker/dd/DDAlternatingChecker.hpp"
#include "checker/dd/DDEquivalenceChecker.hpp"
#include "checker/dd/applicationscheme/ApplicationScheme.hpp"
#include "dd/DDDefinitions.hpp"
#include "dd/Node.hpp"
#include "ir/Definitions.hpp"
#include "ir/QuantumComputation.hpp"
#include "ir/operations/Control.hpp"
#include "ir/operations/OpType.hpp"
#include "ir/operations/StandardOperation.hpp"

#include <cstddef>
#include <gtest/gtest.h>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <vector>

namespace {

class EqualityTest : public testing::Test {
protected:
  void SetUp() override {
    qc1 = qc::QuantumComputation(nqubits);
    qc2 = qc::QuantumComputation(nqubits);

    config.simulation.maxSims = 0U;
    config.execution.runAlternatingChecker = false;
    config.execution.runConstructionChecker = false;
    config.execution.runZXChecker = false;
  }

  std::size_t nqubits = 1U;
  qc::QuantumComputation qc1;
  qc::QuantumComputation qc2;
  ec::Configuration config{};
};

class CancelAfterExecuteChecker
    : public ec::DDEquivalenceChecker<dd::MatrixDD> {
public:
  using DDEquivalenceChecker::DDEquivalenceChecker;

  bool cancel = false;
  int finishes = 0;
  int postprocesses = 0;

protected:
  void execute() override {
    if (cancel) {
      signalDone();
    }
  }
  void finish() override { ++finishes; }
  void postprocess() override { ++postprocesses; }
  ec::EquivalenceCriterion checkEquivalence() override {
    return ec::EquivalenceCriterion::Equivalent;
  }
};

} // namespace

TEST(CancellationTest, SkipsRemainingStages) {
  auto qc = qc::QuantumComputation(1);
  qc.x(0);
  auto checker = CancelAfterExecuteChecker(qc, qc, {});

  EXPECT_EQ(checker.run(), ec::EquivalenceCriterion::Equivalent);
  checker.cancel = true;
  EXPECT_EQ(checker.run(), ec::EquivalenceCriterion::NoInformation);
  EXPECT_EQ(checker.getEquivalence(), ec::EquivalenceCriterion::NoInformation);
  EXPECT_EQ(checker.finishes, 1);
  EXPECT_EQ(checker.postprocesses, 1);
}

TEST_F(EqualityTest, RotationTolerance) {
  for (const auto alternating : {false, true}) {
    SCOPED_TRACE(alternating);
    config.execution.runAlternatingChecker = alternating;
    config.execution.runConstructionChecker = !alternating;
    config.optimizations.fuseSingleQubitGates = false;
    for (const auto threshold : {1e-6, 1e-8, 1e-10}) {
      SCOPED_TRACE(threshold);
      config.functionality.traceThreshold = threshold;
      for (const auto angle : {0.25 * threshold, 4.0 * threshold}) {
        SCOPED_TRACE(angle);
        for (const auto interior : {false, true}) {
          SCOPED_TRACE(interior);
          qc1 = qc::QuantumComputation(1);
          qc2 = qc::QuantumComputation(1);
          qc1.h(0);
          qc1.h(0);
          qc2.h(0);
          if (interior) {
            qc2.rz(angle, 0);
          }
          qc2.h(0);
          if (!interior) {
            qc2.rz(angle, 0);
          }
          ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
          ecm.run();
          EXPECT_EQ(ecm.getResults().consideredEquivalent(), angle < threshold);
        }
      }
    }
  }
}

TEST_F(EqualityTest, PairwiseRotationTolerance) {
  config.optimizations.fuseSingleQubitGates = false;
  constexpr auto threshold = 1e-8;
  config.functionality.traceThreshold = threshold;
  for (const auto alternating : {false, true}) {
    config.execution.runAlternatingChecker = alternating;
    config.execution.runConstructionChecker = !alternating;
    qc1 = qc::QuantumComputation(1);
    qc2 = qc::QuantumComputation(1);
    qc1.rx(1.5 * threshold, 0);
    qc2.rx(-1.5 * threshold, 0);
    ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
    ecm.run();
    EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::NotEquivalent);
  }
}

TEST_F(EqualityTest, AccumulatedSmallRotations) {
  config.optimizations.fuseSingleQubitGates = false;
  config.functionality.traceThreshold = 1e-8;
  for (const auto partial : {false, true}) {
    config.functionality.checkPartialEquivalence = partial;
    for (const auto alternating : {false, true}) {
      config.execution.runAlternatingChecker = alternating;
      config.execution.runConstructionChecker = !alternating;
      qc1 = qc::QuantumComputation(64);
      for (qc::Qubit q = 0; q < 64; ++q) {
        qc1.h(q);
        qc1.h(q);
      }
      qc2 = qc1;
      for (qc::Qubit q = 0; q < 64; ++q) {
        qc2.rx(1e-8, q);
      }
      ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
      ecm.run();
      EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::NotEquivalent);
    }
  }
}

TEST_F(EqualityTest, AccumulatedRotationRoundoff) {
  for (const auto alternating : {false, true}) {
    SCOPED_TRACE(alternating);
    config.execution.runAlternatingChecker = alternating;
    config.execution.runConstructionChecker = !alternating;
    config.optimizations.fuseSingleQubitGates = false;
    qc1 = qc::QuantumComputation(2);
    qc2 = qc::QuantumComputation(2);
    qc1.h(0);
    qc2.h(0);
    for (std::size_t i = 0; i < 128; ++i) {
      const auto angle = 0.01 * static_cast<double>(i + 1);
      qc1.rx(angle, 0);
      qc1.cx(0, 1);
      qc1.rz(-angle, 1);
      qc2.h(0);
      qc2.rz(angle, 0);
      qc2.h(0);
      qc2.cx(0, 1);
      qc2.rz(-angle / 2.0, 1);
      qc2.rz(-angle / 2.0, 1);
    }
    ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
    ecm.run();
    EXPECT_TRUE(ecm.getResults().consideredEquivalent());
  }
}

TEST_F(EqualityTest, NothingToDo) {
  qc1.x(0);
  qc2.x(0);

  auto ecm = ec::EquivalenceCheckingManager(qc1, qc2, config);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::NoInformation);
}

TEST_F(EqualityTest, AlternatingTracksSwapsBeforeCancellingGates) {
  qc1 = qc::QuantumComputation(2);
  qc1.swap(0, 1);
  qc1.x(0);
  qc1.swap(0, 1);
  qc2 = qc::QuantumComputation(2);
  qc2.x(0);

  config.application.alternatingScheme =
      ec::ApplicationSchemeType::Proportional;
  ec::DDAlternatingChecker checker(qc1, qc2, config);
  EXPECT_EQ(checker.run(), ec::EquivalenceCriterion::NotEquivalent);
}

TEST_F(EqualityTest, GlobalPhase) {
  qc1.x(0);
  qc2.x(0);

  // add a global phase of -1
  qc2.z(0);
  qc2.x(0);
  qc2.z(0);
  qc2.x(0);

  config.execution.runAlternatingChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(),
            ec::EquivalenceCriterion::EquivalentUpToGlobalPhase);

  qc1.emplace_back<qc::StandardOperation>(qc::Targets{}, qc::GPhase,
                                          std::vector{qc::PI});
  ec::EquivalenceCheckingManager shifted(qc1, qc2, config);
  shifted.run();
  EXPECT_EQ(shifted.equivalence(), ec::EquivalenceCriterion::Equivalent);
}

/**
 * @brief The following is a regression test for
 * https://github.com/munich-quantum-toolkit/qcec/issues/347
 */
TEST_F(EqualityTest, GlobalPhaseSimulation) {
  qc1.x(0);
  qc2.x(0);

  // add a global phase of -1
  qc2.z(0);
  qc2.x(0);
  qc2.z(0);
  qc2.x(0);

  config.execution.runAlternatingChecker = false;
  config.execution.runConstructionChecker = false;
  config.execution.runZXChecker = false;
  config.simulation.maxSims = ec::Configuration::Simulation::computeMaxSims();
  config.execution.nthreads = 1U;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  const auto json = ecm.getResults().json();
  const auto simChecker = json["checkers"].front();
  EXPECT_EQ(simChecker["equivalence"], "equivalent_up_to_phase");
}

TEST_F(EqualityTest, CloseButNotEqualAlternating) {
  qc1.x(0);

  qc2.x(0);
  qc2.p(dd::PI / 1024., 0);

  config.functionality.traceThreshold = 1e-2;
  config.execution.runAlternatingChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  std::cout << ecm.getResults() << "\n";
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::Equivalent);
}

TEST_F(EqualityTest, CloseButNotEqualConstruction) {
  qc1.x(0);

  qc2.x(0);
  qc2.p(dd::PI / 1024., 0);

  config.functionality.traceThreshold = 1e-2;
  config.execution.runConstructionChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  std::cout << ecm.getResults() << "\n";
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::Equivalent);
}

TEST_F(EqualityTest, CloseButNotEqualAlternatingGlobalPhase) {
  qc1.x(0);

  qc2.x(0);
  qc2.p(dd::PI / 1024., 0);
  // add a global phase of -1
  qc2.z(0);
  qc2.x(0);
  qc2.z(0);
  qc2.x(0);

  config.functionality.traceThreshold = 1e-2;
  config.execution.runAlternatingChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  std::cout << ecm.getResults() << "\n";
  EXPECT_EQ(ecm.equivalence(),
            ec::EquivalenceCriterion::EquivalentUpToGlobalPhase);
}

TEST_F(EqualityTest, CloseButNotEqualSimulation) {
  qc1.h(0);

  qc2.h(0);
  qc2.p(dd::PI / 1024., 0);

  config.simulation.fidelityThreshold = 1e-2;
  config.simulation.maxSims = ec::Configuration::Simulation::computeMaxSims();
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  std::cout << ecm.getResults() << "\n";
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::ProbablyEquivalent);
}

// Regression test for
// https://github.com/munich-quantum-toolkit/qcec/issues/1084.
// Controlled RZ gates are not symmetric in their control and target qubits.
TEST_F(EqualityTest, ControlledRZControlTargetSwap) {
  config.execution.runAlternatingChecker = true;

  qc1 = qc::QuantumComputation(2U);
  qc2 = qc::QuantumComputation(2U);
  qc1.crz(1.0, 0, 1);
  qc2.crz(1.0, 1, 0);
  ec::EquivalenceCheckingManager crz(qc1, qc2, config);
  crz.run();
  EXPECT_EQ(crz.equivalence(), ec::EquivalenceCriterion::NotEquivalent);

  qc1 = qc::QuantumComputation(3U);
  qc2 = qc::QuantumComputation(3U);
  qc1.mcrz(1.0, qc::Controls{0, 1}, 2);
  qc2.mcrz(1.0, qc::Controls{0, 2}, 1);
  ec::EquivalenceCheckingManager mcrz(qc1, qc2, config);
  mcrz.run();
  EXPECT_EQ(mcrz.equivalence(), ec::EquivalenceCriterion::NotEquivalent);

  qc1 = qc::QuantumComputation(3U);
  qc2 = qc::QuantumComputation(3U);
  qc1.crzz(1.0, 0, 1, 2);
  qc2.crzz(1.0, 1, 0, 2);
  ec::EquivalenceCheckingManager crzz(qc1, qc2, config);
  crzz.run();
  EXPECT_EQ(crzz.equivalence(), ec::EquivalenceCriterion::NotEquivalent);
}

TEST_F(EqualityTest, FrontierSchemeRespectsSharedControls) {
  config.execution.runAlternatingChecker = true;
  config.application.alternatingScheme = ec::ApplicationSchemeType::Frontier;
  config.optimizations.fuseSingleQubitGates = false;
  qc1 = qc::QuantumComputation(3);
  qc1.cx(0, 1);
  qc1.h(2);
  qc1.x(0);

  for (const auto before : {false, true}) {
    qc2 = qc::QuantumComputation(3);
    qc2.h(2);
    if (before) {
      qc2.x(0);
    }
    qc2.cx(0, 1);
    if (!before) {
      qc2.x(0);
    }
    qc2.gphase(0.5);
    for (const bool reorder : {false, true}) {
      config.optimizations.reorderOperations = reorder;
      ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
      ecm.run();
      EXPECT_EQ(ecm.equivalence(),
                before ? ec::EquivalenceCriterion::NotEquivalent
                       : ec::EquivalenceCriterion::EquivalentUpToGlobalPhase);
    }
  }
}

TEST_F(EqualityTest, LocalizedPhaseBeforeCommonBasisChange) {
  // A single sign change has normalized Frobenius distance 2 / sqrt(2^44).
  // After conjugation by H on every wire, each entry differs by only 2^-43.
  constexpr qc::Qubit width = 44;
  qc::Controls controls;
  for (qc::Qubit q = 1; q < width; ++q) {
    controls.emplace(q);
  }
  qc1 = qc::QuantumComputation(width);
  qc2 = qc::QuantumComputation(width);
  qc::QuantumComputation solo(width);
  for (qc::Qubit q = 0; q < width; ++q) {
    // The final X and basis change can fuse into one operation.
    qc1.x(q);
    solo.sdg(q);
    solo.h(q);
  }
  solo.mcz(controls, 0);
  qc1.mcz(controls, 0);
  for (qc::Qubit q = 0; q < width; ++q) {
    qc1.x(q);
    qc1.h(q);
    qc1.s(q);
    // H Rx(pi/2) equals S H up to global phase.
    for (auto* circuit : {&qc2, &solo}) {
      circuit->rx(qc::PI / 4., q);
      circuit->rx(qc::PI / 4., q);
      circuit->h(q);
    }
  }
  config.execution.runAlternatingChecker = true;
  for (const auto scheme : {
           ec::ApplicationSchemeType::Frontier,
           ec::ApplicationSchemeType::Proportional,
       }) {
    config.application.alternatingScheme = scheme;
    ec::EquivalenceCheckingManager manager(qc1, qc2, config);
    manager.run();
    EXPECT_EQ(manager.equivalence(), ec::EquivalenceCriterion::NotEquivalent);
    ec::EquivalenceCheckingManager againstIdentity(
        solo, qc::QuantumComputation(width), config);
    againstIdentity.run();
    EXPECT_EQ(againstIdentity.equivalence(),
              ec::EquivalenceCriterion::NotEquivalent);
  }
}

TEST_F(EqualityTest, CommonGateActsOnDifferentOutputs) {
  qc1 = qc::QuantumComputation(2);
  qc2 = qc::QuantumComputation(2);
  qc1.swap(0, 1);
  qc1.outputPermutation = {{0, 1}, {1, 0}};
  // The output permutation reverses the direction of the first CNOT.
  qc1.cx(0, 1);
  qc2.cx(0, 1);
  ec::DDAlternatingChecker checker(qc1, qc2, config);
  EXPECT_EQ(checker.run(), ec::EquivalenceCriterion::NotEquivalent);
}

// A controlled phase gate is symmetric in its control and target qubits.
TEST_F(EqualityTest, ControlledPhaseControlTargetSwap) {
  config.execution.runAlternatingChecker = true;

  qc1 = qc::QuantumComputation(2U);
  qc2 = qc::QuantumComputation(2U);
  qc1.cp(1.0, 0, 1);
  qc2.cp(1.0, 1, 0);
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::Equivalent);
}

TEST_F(EqualityTest, SimulationMoreThan64Qubits) {
  using namespace qc::literals;

  qc1 = qc::QuantumComputation(65U);
  qc1.h(0);
  for (auto i = 0U; i < 64U; ++i) {
    qc1.cx(0_pc, i + 1);
  }
  qc2 = qc1;
  config.simulation.maxSims = ec::Configuration::Simulation::computeMaxSims();
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  std::cout << ecm.getResults() << "\n";
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::ProbablyEquivalent);
}

TEST_F(EqualityTest, AutomaticSwitchToConstructionChecker) {
  // add ancillary qubits to both circuits
  qc1.addAncillaryQubit(1, std::nullopt);
  qc2.addAncillaryQubit(1, std::nullopt);

  // perform the same action on both circuits' primary qubit
  qc1.x(0);
  qc2.x(0);

  // perform a different action on the ancillary qubit
  qc1.x(1);
  qc2.z(1);

  // The full check still requires construction.
  config = ec::Configuration{};
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  EXPECT_TRUE(ecm.getConfiguration().execution.runConstructionChecker);
  EXPECT_FALSE(ecm.getConfiguration().execution.runAlternatingChecker);
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::NotEquivalent);

  auto& conf = ecm.getConfiguration();
  conf.execution.method = "alternating";
  EXPECT_THROW(ecm.run(), std::invalid_argument);

  ec::DDAlternatingChecker checker(qc1, qc2, conf);
  EXPECT_THROW(checker.run(), std::invalid_argument);

  // The measured output agrees even though both circuits use the ancilla.
  conf.functionality.checkPartialEquivalence = true;
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::Equivalent);
}

TEST_F(EqualityTest, ExceptionInParallelThread) {
  qc1.x(0);

  config = ec::Configuration{};
  config.execution.runAlternatingChecker = false;
  config.execution.runConstructionChecker = false;
  config.simulation.maxSims = ec::Configuration::Simulation::computeMaxSims();
  config.execution.runZXChecker = false;
  config.application.simulationScheme = ec::ApplicationSchemeType::Lookahead;
  // clang-tidy is having an aneurysm here and suggests to use const.
  // NOLINTNEXTLINE(misc-const-correctness)
  ec::EquivalenceCheckingManager ecm(qc1, qc1, config);
  EXPECT_THROW(ecm.run(), std::invalid_argument);
}

TEST_F(EqualityTest, BothCircuitsEmptyAlternatingChecker) {
  config.execution.runAlternatingChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.setApplicationScheme(ec::ApplicationSchemeType::Proportional);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::Equivalent);
}

TEST_F(EqualityTest, BothCircuitsEmptyConstructionChecker) {
  config.execution.runConstructionChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.setApplicationScheme(ec::ApplicationSchemeType::Proportional);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::Equivalent);
}

TEST_F(EqualityTest, BothCircuitsEmptySimulationChecker) {
  config.simulation.maxSims = ec::Configuration::Simulation::computeMaxSims();
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.setApplicationScheme(ec::ApplicationSchemeType::Proportional);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::Equivalent);
}

TEST_F(EqualityTest, BothCircuitsEmptyZXChecker) {
  config.execution.runZXChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.setApplicationScheme(ec::ApplicationSchemeType::Proportional);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::Equivalent);
}

TEST_F(EqualityTest, OneCircuitEmptyAlternatingChecker) {
  qc2.h(0);
  qc2.x(0);
  qc2.h(0);
  qc2.z(0);
  config.execution.runAlternatingChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.setApplicationScheme(ec::ApplicationSchemeType::Proportional);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::Equivalent);
}

TEST_F(EqualityTest, OneCircuitEmptyConstructionChecker) {
  qc2.h(0);
  qc2.x(0);
  qc2.h(0);
  qc2.z(0);
  config.execution.runConstructionChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.setApplicationScheme(ec::ApplicationSchemeType::Proportional);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::Equivalent);
}

TEST_F(EqualityTest, OneCircuitEmptySimulationChecker) {
  qc2.h(0);
  qc2.x(0);
  qc2.h(0);
  qc2.z(0);
  config.simulation.maxSims = ec::Configuration::Simulation::computeMaxSims();
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.setApplicationScheme(ec::ApplicationSchemeType::Proportional);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::ProbablyEquivalent);
}

TEST_F(EqualityTest, OneCircuitEmptyZXChecker) {
  qc2.h(0);
  qc2.x(0);
  qc2.h(0);
  qc2.z(0);
  config.execution.runZXChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.setApplicationScheme(ec::ApplicationSchemeType::Proportional);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::Equivalent);
}

TEST_F(EqualityTest, onlySingleTask) {
  qc1.h(0);
  qc2.h(0);
  config.simulation.maxSims = 1U;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  EXPECT_TRUE(ecm.getConfiguration().onlySingleTask());

  ecm.reset();
  ecm.disableAllCheckers();
  ecm.getConfiguration().execution.runConstructionChecker = true;
  ecm.run();
  EXPECT_TRUE(ecm.getConfiguration().onlySingleTask());

  ecm.reset();
  ecm.disableAllCheckers();
  ecm.getConfiguration().execution.runZXChecker = true;
  ecm.run();
  EXPECT_TRUE(ecm.getConfiguration().onlySingleTask());

  ecm.reset();
  ecm.disableAllCheckers();
  ecm.getConfiguration().execution.runAlternatingChecker = true;
  ecm.run();
  EXPECT_TRUE(ecm.getConfiguration().onlySingleTask());
}

TEST_F(EqualityTest, StripIdleQubitPresentInBothCircuits) {
  //  Remove an idle qubit that is present in both circuits
  qc1 = qc::QuantumComputation(2, 1);
  qc1.h(0);
  qc1.measure(0, 0);
  qc1.setLogicalQubitGarbage(1);
  qc1.initializeIOMapping();

  qc2 = qc::QuantumComputation(2, 1);
  qc2.x(0);
  qc2.measure(0, 0);
  qc2.setLogicalQubitGarbage(1);
  qc2.initializeIOMapping();

  config.execution.runConstructionChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::NotEquivalent);
  const auto& circ1 = ecm.getFirstCircuit();
  const auto& circ2 = ecm.getSecondCircuit();
  EXPECT_EQ(circ1.getNqubits(), circ2.getNqubits());
  EXPECT_EQ(circ2.getNqubits(), qc2.getNqubits() - 1);
  EXPECT_EQ(circ1.getNqubits() - circ1.getNgarbageQubits(), 1);
  EXPECT_EQ(circ2.getNqubits() - circ2.getNgarbageQubits(), 1);
}

TEST_F(EqualityTest, NotEqualDueToNoSeparateIdleQubitStripping) {
  // Test that circuits are not equivalent because different idle qubits are not
  // removed individually
  qc1 = qc::QuantumComputation(3, 3);
  qc1.h(0);
  qc1.x(2);
  qc1.measure(0, 0);
  qc1.measure(2, 2);
  qc1.setLogicalQubitGarbage(1);
  qc1.initializeIOMapping();

  qc2 = qc::QuantumComputation(3, 3);
  qc2.h(0);
  qc2.x(1);
  qc2.measure(0, 0);
  qc2.measure(1, 1);
  qc2.setLogicalQubitGarbage(2);
  qc2.initializeIOMapping();

  config.execution.runConstructionChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::NotEquivalent);
  // Check that idle qubits have not been removed and re-added as ancillary
  // qubits
  const auto& circ1 = ecm.getFirstCircuit();
  const auto& circ2 = ecm.getSecondCircuit();
  EXPECT_EQ(circ1.getNqubits(), qc1.getNqubits());
  EXPECT_EQ(circ2.getNqubits(), qc2.getNqubits());
  EXPECT_EQ(circ1.getNancillae(), 0);
  EXPECT_EQ(circ2.getNancillae(), 0);
  EXPECT_EQ(circ1.getNqubits() - circ1.getNgarbageQubits(), 2);
  EXPECT_EQ(circ2.getNqubits() - circ2.getNgarbageQubits(), 2);
}

TEST_F(EqualityTest, EqualDueToNoSeparateIdleQubitStripping) {
  // Test that circuits are equivalent because different idle qubits are not
  // removed individually
  qc1 = qc::QuantumComputation(3, 1);
  qc1.h(0);
  qc1.cswap(0, 1, 2);
  qc1.cswap(0, 1, 2);
  qc1.measure(0, 0);
  qc1.setLogicalQubitGarbage(1);
  qc1.setLogicalQubitGarbage(2);
  qc1.initializeIOMapping();

  qc2 = qc::QuantumComputation(3, 1);
  qc2.h(0);
  qc2.measure(0, 0);
  qc2.setLogicalQubitGarbage(1);
  qc2.setLogicalQubitGarbage(2);
  qc2.initializeIOMapping();

  config.execution.runConstructionChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::Equivalent);
  const auto& circ1 = ecm.getFirstCircuit();
  const auto& circ2 = ecm.getSecondCircuit();
  EXPECT_EQ(circ1.getNqubits(), qc1.getNqubits());
  EXPECT_EQ(circ2.getNqubits(), qc2.getNqubits());
  EXPECT_EQ(circ1.getNancillae(), 0);
  EXPECT_EQ(circ2.getNancillae(), 0);
}

TEST_F(EqualityTest,
       StripIdleQubitPresentInBothCircuitsWithDifferentInitialLayout) {
  // Test that idle qubits are removed correctly even if the initial layout is
  // different
  qc1 = qc::QuantumComputation(3, 2);
  qc1.initialLayout[0] = 0;
  qc1.initialLayout[1] = 2;
  qc1.initialLayout[2] = 1;
  qc1.h(0);
  qc1.x(2);
  qc1.measure(0, 0);
  qc1.measure(2, 1);
  qc1.initializeIOMapping();

  qc2 = qc::QuantumComputation(3, 2);
  qc2.h(0);
  qc2.x(1);
  qc2.measure(0, 0);
  qc2.measure(1, 1);
  qc2.setLogicalQubitGarbage(2);
  qc2.initializeIOMapping();

  config.execution.runConstructionChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::Equivalent);
  const auto& circ1 = ecm.getFirstCircuit();
  const auto& circ2 = ecm.getSecondCircuit();
  EXPECT_EQ(circ1.getNqubits(), circ2.getNqubits());
  EXPECT_EQ(circ2.getNqubits(), qc2.getNqubits() - 1);
}

TEST_F(EqualityTest, StripIdleQubitPresentOnlyInOneCircuit) {
  //  Remove an idle logical qubit that is present only in one circuit
  qc1 = qc::QuantumComputation(2, 2);
  qc1.h(0);
  qc1.x(1);
  qc1.measure(0, 0);
  qc1.measure(1, 1);
  qc1.initializeIOMapping();

  qc2 = qc::QuantumComputation(3, 2);
  qc2.h(0);
  qc2.x(1);
  qc2.measure(0, 0);
  qc2.measure(1, 1);
  qc2.setLogicalQubitGarbage(2);
  qc2.initializeIOMapping();

  config.execution.runConstructionChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::Equivalent);
  EXPECT_EQ(ecm.getSecondCircuit().getNqubits(), qc2.getNqubits() - 1);
}

TEST_F(EqualityTest, StripIdleQubitLogicalOnlyInOnePhysicalInBothCircuits) {
  //  Remove an idle logical qubit that is present only in one circuit, but
  //  which is mapped to a physical qubit that is present in both circuits
  qc1 = qc::QuantumComputation(2, 2);
  qc1.h(0);
  qc1.x(1);
  qc1.measure(0, 0);
  qc1.measure(1, 1);
  qc1.initializeIOMapping();

  qc2 = qc::QuantumComputation(3, 2);
  qc2.initialLayout[0] = 0;
  qc2.initialLayout[1] = 2;
  qc2.initialLayout[2] = 1;
  qc2.h(0);
  qc2.x(2);
  qc2.measure(0, 0);
  qc2.measure(2, 1);
  qc2.initializeIOMapping();

  config.execution.runConstructionChecker = true;

  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::Equivalent);
  EXPECT_EQ(ecm.getSecondCircuit().getNqubits(), qc2.getNqubits() - 1);
}

TEST_F(EqualityTest, StripIdleQubitOutputPermutationDifferent) {
  // Test that qubits are not removed if they occur in the output permutation
  // and input and output permutation are not equivalent
  qc1 = qc::QuantumComputation(2);
  // Simulating Qiskit Import, where no measurements are included but
  // outputPermutation is set
  qc1.swap(0, 1);
  qc1.initializeIOMapping();

  qc2 = qc::QuantumComputation(2);
  qc2.outputPermutation[0] = 1;
  qc2.outputPermutation[1] = 0;
  qc2.initializeIOMapping();

  config.execution.runConstructionChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::Equivalent);
  // Check that no qubits were removed as the initial and output permutation are
  // not equivalent for the idle qubits
  const auto& circ1 = ecm.getFirstCircuit();
  const auto& circ2 = ecm.getSecondCircuit();
  EXPECT_EQ(circ1.getNqubits(), qc1.getNqubits());
  EXPECT_EQ(circ2.getNqubits(), qc2.getNqubits());
  EXPECT_EQ(circ1.getNancillae(), 0);
  EXPECT_EQ(circ2.getNancillae(), 0);
}

TEST_F(EqualityTest, StripIdleQubitOutputPermutationEquivalent) {
  // Test that idle qubits are removed if they occur in the output permutation
  // and input and output permutation are equivalent
  qc1 = qc::QuantumComputation(2);
  qc1.initializeIOMapping();

  qc2 = qc::QuantumComputation(2);
  qc2.initialLayout[0] = 1;
  qc2.initialLayout[1] = 0;
  qc2.outputPermutation[0] = 1;
  qc2.outputPermutation[1] = 0;
  qc2.initializeIOMapping();

  config.execution.runConstructionChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::Equivalent);
  // Check that qubits were removed as the initial and output permutation are
  // equivalent
  const auto& circ1 = ecm.getFirstCircuit();
  const auto& circ2 = ecm.getSecondCircuit();
  EXPECT_EQ(circ1.getNqubits(), 0);
  EXPECT_EQ(circ2.getNqubits(), 0);
}

TEST_F(EqualityTest, StripQubitIdleInOneCircuitOnlyOutputPermutationDifferent) {
  // Test that qubits, idle in one circuit only, are not removed if they occur
  // in the output permutation and input and output permutation are not
  // equivalent
  qc1 = qc::QuantumComputation(1);
  qc1.initializeIOMapping();

  qc2 = qc::QuantumComputation(2);
  qc2.outputPermutation[0] = 1;
  qc2.outputPermutation[1] = 0;
  qc2.initializeIOMapping();

  config.execution.runConstructionChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::NotEquivalent);
  // Check that no qubits were removed as the initial and output permutation are
  // not equivalent for the idle qubits
  const auto& circ1 = ecm.getFirstCircuit();
  const auto& circ2 = ecm.getSecondCircuit();
  EXPECT_EQ(circ1.getNqubits(), 2);
  EXPECT_EQ(circ2.getNqubits(), 2);
  EXPECT_EQ(circ1.getNancillae(), 1);
  EXPECT_EQ(circ2.getNancillae(), 1);
}

TEST_F(EqualityTest,
       StripQubitIdleInOneCircuitOnlyOutputPermutationEquivalent) {
  // Test that qubits, idle in one circuit only, are removed if they occur in
  // the output permutation and input and output permutation are equivalent
  qc1 = qc::QuantumComputation(0);
  qc1.initializeIOMapping();

  qc2 = qc::QuantumComputation(1);
  qc1.initializeIOMapping();
  config.execution.runConstructionChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  EXPECT_EQ(ecm.equivalence(), ec::EquivalenceCriterion::Equivalent);
  // Check that qubits were removed as the initial and output permutation are
  // equivalent
  const auto& circ1 = ecm.getFirstCircuit();
  const auto& circ2 = ecm.getSecondCircuit();
  EXPECT_EQ(circ1.getNqubits(), 0);
  EXPECT_EQ(circ2.getNqubits(), 0);
}

TEST_F(EqualityTest, StripIdleQubitInOutputPermutationWithAncilla) {
  // Test that idle qubits, which are present in the output permutation of one
  // circuit and match the initial layout, are eliminated even if they do not
  // appear in the output permutation of the other circuit
  qc1 = qc::QuantumComputation(0);
  qc1.addAncillaryRegister(2);
  // Here, qubits that are ancillary and idle are removed from output
  // permutation
  qc1.initializeIOMapping();

  qc2 = qc::QuantumComputation(2);
  qc2.initializeIOMapping();

  config.execution.runConstructionChecker = true;
  ec::EquivalenceCheckingManager ecm(qc1, qc2, config);
  ecm.run();
  const auto& circ1 = ecm.getFirstCircuit();
  const auto& circ2 = ecm.getSecondCircuit();
  EXPECT_EQ(circ1.getNqubits(), 0);
  EXPECT_EQ(circ2.getNqubits(), 0);
  EXPECT_EQ(circ1.getNancillae(), 0);
  EXPECT_EQ(circ2.getNancillae(), 0);
}

TEST_F(EqualityTest, RemoveDiagonalGatesBeforeMeasure) {
  qc1.addClassicalRegister(1U);
  qc1.x(0);
  qc1.measure(0, 0U);
  std::cout << qc1 << "\n";
  std::cout << "-----------------------------\n";

  qc2.addClassicalRegister(1U);
  qc2.x(0);
  qc2.z(0);
  qc2.measure(0, 0U);
  std::cout << qc2 << "\n";
  std::cout << "-----------------------------\n";

  // the standard check should reveal that both circuits are not equivalent
  auto ecm = ec::EquivalenceCheckingManager(qc1, qc2);
  ecm.run();
  EXPECT_FALSE(ecm.getResults().consideredEquivalent());
  std::cout << ecm.getResults() << "\n";

  // simulations should suggest both circuits to be equivalent
  ecm.reset();
  ecm.disableAllCheckers();
  ecm.getConfiguration().simulation.maxSims =
      ec::Configuration::Simulation::computeMaxSims();
  ecm.run();
  EXPECT_TRUE(ecm.getResults().consideredEquivalent());
  std::cout << ecm.getResults() << "\n";

  // if configured to remove diagonal gates before measurements, the circuits
  // are equivalent
  config = ec::Configuration{};
  config.optimizations.removeDiagonalGatesBeforeMeasure = true;
  auto ecm2 = ec::EquivalenceCheckingManager(qc1, qc2, config);
  ecm2.run();
  EXPECT_TRUE(ecm2.getResults().consideredEquivalent());
  std::cout << ecm2.getResults() << "\n";
}

TEST(MethodSelection, RestoreAutomaticSelection) {
  qc::QuantumComputation circuit(1);
  circuit.h(0);
  ec::Configuration config{};
  config.execution.method = "construction";
  config.simulation.maxSims = 0U;
  config.execution.runZXChecker = false;
  ec::EquivalenceCheckingManager manager(circuit, circuit, config);
  manager.run();
  ASSERT_EQ(manager.getResults().checkerResults.size(), 1U);
  EXPECT_EQ(manager.getResults().checkerResults.at(0).at("checker"),
            "decision_diagram_construction");

  manager.reset();
  manager.getConfiguration().execution.method = "auto";
  manager.run();
  ASSERT_EQ(manager.getResults().checkerResults.size(), 1U);
  EXPECT_EQ(manager.getResults().checkerResults.at(0).at("checker"),
            "decision_diagram_alternating");
}
