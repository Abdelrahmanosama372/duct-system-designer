#pragma once
#include <algorithm>
#include <array>
#include <cstddef>

// Temporary 3D UI state only. No application services or drawing persistence.
namespace DuctUi::Demo {
struct Geometry3D {
    enum class Scope { AllSystems, IndividualSystem };
    inline static constexpr std::array<const wchar_t*,3> Networks{
        L"Supply Network 01",L"Return Network 01",L"Exhaust Network 01"};
    inline static constexpr std::array<const wchar_t*,4> Components{
        L"Ducts",L"Fittings",L"Air Terminals",L"Dampers"};
    Scope scope=Scope::AllSystems;
    std::size_t network=0;
    std::array<bool,4> included{true,true,true,true};
    bool HasContent() const {return std::any_of(included.begin(),included.end(),[](bool checked){return checked;});}
};
}
