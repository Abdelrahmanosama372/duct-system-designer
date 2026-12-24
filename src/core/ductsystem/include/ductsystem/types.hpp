#pragma once

namespace dsd::ductsystem {

enum class Material { GalvanizedSteel, Aluminum, StainlessSteel, CarbonSteel };
enum class PressureLevel { LowPressure, MediumPressure, HighPressure };
enum class SystemType { Supply, Return, Exhaust };
enum class DamperType { Manual, Motorized };

enum class TakeoffSide { Left, Right };
enum class ElbowOrientation { Horizontal, Downward, Upward };
enum class ElbowPurpose { Run, Terminal };
enum class TakeoffOrientation { Horizontal, Downward };

} // namespace dsd::ductsystem
