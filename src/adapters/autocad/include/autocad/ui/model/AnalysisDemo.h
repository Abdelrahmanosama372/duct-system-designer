#pragma once
#include <array>

// Fixed demonstration records. Never sent to application services or DWG persistence.
namespace DuctUi::Demo {
struct ClashComponent {const wchar_t* id;const wchar_t* system;const wchar_t* type;};
struct Clash {
    const wchar_t* id;
    ClashComponent first,second;
    const wchar_t* type;
    double x,y,z,clearance;
};
inline constexpr std::array<Clash,12> Clashes{{
    {L"CL-001",{L"DUCT-014",L"Supply 01",L"Rectangular Duct"},{L"ELBOW-008",L"Return 01",L"Rectangular Elbow"},L"Physical Intersection",4250,1800,2850,-12},
    {L"CL-002",{L"DUCT-021",L"Supply 01",L"Rectangular Duct"},{L"DUCT-035",L"Return 01",L"Rectangular Duct"},L"Physical Intersection",6100,2450,2900,-25},
    {L"CL-003",{L"REDUCER-004",L"Supply 01",L"Rectangular Reducer"},{L"ELBOW-012",L"Exhaust 01",L"Rectangular Elbow"},L"Physical Intersection",7350,3200,2750,-18},
    {L"CL-004",{L"DUCT-018",L"Return 01",L"Rectangular Duct"},{L"DUCT-042",L"Exhaust 01",L"Rectangular Duct"},L"Physical Intersection",8200,4100,2800,-30},
    {L"CL-005",{L"ELBOW-005",L"Supply 01",L"Rectangular Elbow"},{L"DUCT-028",L"Return 01",L"Rectangular Duct"},L"Physical Intersection",9400,1850,3000,-8},
    {L"CL-006",{L"DUCT-032",L"Supply 01",L"Rectangular Duct"},{L"DAMPER-006",L"Exhaust 01",L"Volume Control Damper"},L"Physical Intersection",10500,2250,2850,-16},
    {L"CL-007",{L"TAKEOFF-003",L"Return 01",L"Rectangular Takeoff"},{L"DUCT-046",L"Exhaust 01",L"Rectangular Duct"},L"Physical Intersection",11750,3400,2900,-22},
    {L"CL-008",{L"DUCT-039",L"Supply 01",L"Rectangular Duct"},{L"ELBOW-017",L"Return 01",L"Rectangular Elbow"},L"Physical Intersection",13200,4600,2800,-14},
    {L"CL-009",{L"REDUCER-009",L"Supply 01",L"Rectangular Reducer"},{L"DUCT-051",L"Exhaust 01",L"Rectangular Duct"},L"Physical Intersection",14600,5200,2950,-10},
    {L"CL-010",{L"DUCT-044",L"Return 01",L"Rectangular Duct"},{L"ELBOW-020",L"Exhaust 01",L"Rectangular Elbow"},L"Physical Intersection",15800,2800,2850,-28},
    {L"CL-011",{L"ELBOW-022",L"Supply 01",L"Rectangular Elbow"},{L"DUCT-059",L"Return 01",L"Rectangular Duct"},L"Physical Intersection",16450,3650,3000,-6},
    {L"CL-012",{L"DUCT-062",L"Supply 01",L"Rectangular Duct"},{L"DAMPER-011",L"Exhaust 01",L"Volume Control Damper"},L"Physical Intersection",17800,5900,2800,-20}
}};
}
