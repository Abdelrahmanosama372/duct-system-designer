#pragma once
#include "ductsystem/types.hpp"
#include <cmath>
#include <stdexcept>

namespace dsd::application {
struct NetworkDamperConfiguration {
    ductsystem::DamperType type = ductsystem::DamperType::Manual;
    bool n_minus_one = false;
    double body_length_mm = 150;

    void validate() const {
        if (type != ductsystem::DamperType::Manual && type != ductsystem::DamperType::Motorized)
            throw std::invalid_argument("Invalid automatic damper type");
        if (!std::isfinite(body_length_mm) || body_length_mm <= 0)
            throw std::invalid_argument("Damper body length must be positive and finite");
    }

    bool operator==(const NetworkDamperConfiguration &) const = default;
};
} // namespace dsd::application
