/*
 * Copyright (c) 2023 - 2026 Chair for Design Automation, TUM
 * Copyright (c) 2025 - 2026 Munich Quantum Software Company GmbH
 * All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * Licensed under the MIT License
 */

#pragma once

#include "checker/dd/applicationscheme/ApplicationScheme.hpp"
#include "checker/dd/applicationscheme/GateCostApplicationScheme.hpp"
#include "checker/dd/simulation/StateType.hpp"
#include "dd/DDDefinitions.hpp"
#include "dd/RealNumber.hpp"

#include <algorithm>
#include <cstddef>
#include <iosfwd>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <string_view>
#include <thread>

namespace ec {

class Configuration {
public:
  // configuration options for execution
  struct Execution {
    // A concurrent check can temporarily change the MQT Core DD tolerance.
    static inline const dd::fp DEFAULT_TOLERANCE = dd::RealNumber::eps;
    dd::fp numericalTolerance = DEFAULT_TOLERANCE;

    std::size_t nthreads = std::max(2U, std::thread::hardware_concurrency());
    double timeout = 0.; // in seconds

    /// Select one checker, or use the checker flags and simulation budget in
    /// auto.
    std::string method = "auto";

    bool runConstructionChecker = false;
    bool runAlternatingChecker = true;
    bool runZXChecker = true;
    bool setAllAncillaeGarbage = false;
  };

  // configuration options for pre-check optimizations
  struct Optimizations {
    bool fuseSingleQubitGates = true;
    bool reconstructSWAPs = true;
    bool removeDiagonalGatesBeforeMeasure = false;
    bool transformDynamicCircuit = false;
    bool reorderOperations = true;
    bool backpropagateOutputPermutation = false;
  };

  // configuration options for application schemes
  struct Application {
    ApplicationSchemeType constructionScheme =
        ApplicationSchemeType::Proportional;
    ApplicationSchemeType simulationScheme =
        ApplicationSchemeType::Proportional;
    ApplicationSchemeType alternatingScheme = ApplicationSchemeType::Frontier;

    // options for the gate cost application scheme
    std::string profile;
    CostFunction costFunction = [](const GateCostLookupTableKeyType& /*key*/) {
      return 1U;
    };
  };

  struct Functionality {
    double traceThreshold = 1e-8;
    bool checkPartialEquivalence = false;
    double approximateCheckingThreshold = 1e-8;
    bool checkApproximateEquivalence = false;
  };

  // configuration options for the simulation scheme
  struct Simulation {
    double fidelityThreshold = 1e-8;
    /// A zero budget disables simulations in auto mode.
    std::size_t maxSims = computeMaxSims();
    StateType stateType = StateType::ComputationalBasis;
    std::size_t seed = 0U;

    // this function makes sure that the maximum number of simulations is
    // configured properly.
    static std::size_t computeMaxSims() {
      constexpr std::size_t defaultMaxSims = 16U;
      constexpr std::size_t defaultConfiguredOtherCheckers = 2U;
      const auto systemThreads = std::thread::hardware_concurrency();
      // catch the case where hardware_concurrency() returns 0 or the other
      // pre-configured checkers already use up all the available threads
      if (systemThreads < defaultConfiguredOtherCheckers) {
        return defaultMaxSims;
      }
      return std::max(defaultMaxSims,
                      systemThreads - defaultConfiguredOtherCheckers);
    }
  };

  struct Parameterized {
    double parameterizedTol = 1e-12;
    std::size_t nAdditionalInstantiations = 0;
  };

  Execution execution{};
  Optimizations optimizations{};
  Application application{};
  Functionality functionality{};
  Simulation simulation{};
  Parameterized parameterized{};

  /// Whether a checker is selected by method or by the legacy flags in auto.
  [[nodiscard]] bool shouldRunChecker(std::string_view checker) const noexcept;

  [[nodiscard]] bool anythingToExecute() const noexcept;

  [[nodiscard]] bool onlySingleTask() const noexcept;

  [[nodiscard]] bool onlyZXCheckerConfigured() const noexcept;

  [[nodiscard]] bool onlySimulationCheckerConfigured() const noexcept;

  [[nodiscard]] nlohmann::json json() const;

  [[nodiscard]] std::string toString() const;

  friend std::ostream& operator<<(std::ostream& os,
                                  const Configuration& config);
};
} // namespace ec
