// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file dpt_values.hpp
 * @brief The values of the standard's datapoint types (03/07/02), in namespace
 *        knx::application::value.
 *
 * A value has the name of its type: `dpt::HVACMode` carries a
 * `value::HVACMode`. Numbers whose step is their unit are plain integers and
 * floats; those that are scaled on the bus are DptScaled, so that a percentage
 * cannot be mistaken for the octet that carries it. A struct's `Layout` is its
 * codec: its fields in the order of the bus, most significant bit first.
 *
 * Included by dpt.hpp.
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include "knx/application/dpt_fields.hpp"

namespace knx {
namespace application {
namespace value {

// ─── Scaled numbers ──────────────────────────────────────────────────────────

using Scaling = DptScaled<uint8_t, 100, 255>;             ///< 5.001: 0…255 is 0…100 %
using Angle = DptScaled<uint8_t, 360, 255>;               ///< 5.003: 0…255 is 0…360°
using TimePeriod10Ms = DptScaled<uint16_t, 10>;           ///< 7.003, in ms
using TimePeriod100Ms = DptScaled<uint16_t, 100>;         ///< 7.004, in ms
using DeltaTime10Ms = DptScaled<int16_t, 10>;             ///< 8.003, in ms
using DeltaTime100Ms = DptScaled<int16_t, 100>;           ///< 8.004, in ms
using PercentV16 = DptScaled<int16_t, 1, 100>;            ///< 8.010, in steps of 0.01 %
using FlowRate = DptScaled<int32_t, 1, 10000>;            ///< 13.002, in m³/h
using Chromaticity = DptScaled<uint16_t, 1, 65535>;       ///< x or y of a colour, 0…1
using HVACTemperature = DptScaled<int16_t, 1, 50>;        ///< °C or K, in steps of 0.02
using Hundredths = DptScaled<uint16_t, 1, 100>;           ///< steps of 0.01 of the unit
using Twentieths = DptScaled<uint16_t, 1, 20>;            ///< steps of 0.05 of the unit

/// 8.010: "invalid data".
inline constexpr PercentV16 kPercentV16Invalid = PercentV16::fromRaw(0x7FFF);

// ─── Text ────────────────────────────────────────────────────────────────────

/// How the characters of a text are coded.
enum class TextCoding : uint8_t {
    Latin1,  ///< ISO 8859-1, one octet each
    Ascii,   ///< 7 bits; others are not sent, but received ones are passed on
    Utf8,
};

/**
 * @brief Text of up to @p Capacity octets, stored in place.
 *
 * Longer text is cut, as the standard asks of a receiver. For UTF-8 use
 * utf8(), which cuts between characters.
 */
template <size_t Capacity>
class Text {
    static_assert(Capacity > 0u && Capacity < 256u);

public:
    static constexpr size_t kCapacity = Capacity;

    constexpr Text() = default;
    constexpr Text(std::string_view text)
        : _length(static_cast<uint8_t>(text.size() < Capacity ? text.size() : Capacity))
    {
        for (size_t i = 0; i < _length; ++i) {
            _characters[i] = text[i];
        }
    }
    constexpr Text(const char* text)
        : Text(std::string_view(text))
    {
    }

    static Text utf8(std::string_view text) { return text.substr(0, dpt_detail::utf8Length(text, Capacity)); }

    constexpr std::string_view view() const { return {_characters.data(), _length}; }
    constexpr operator std::string_view() const { return view(); }
    constexpr size_t size() const { return _length; }
    constexpr bool empty() const { return _length == 0u; }
    /// NUL-terminated.
    constexpr const char* c_str() const { return _characters.data(); }

    friend constexpr bool operator==(const Text& a, const Text& b) { return a.view() == b.view(); }

private:
    std::array<char, Capacity + 1u> _characters{};
    uint8_t _length{0};
};

// ─── DPT 2, 3: controlled ────────────────────────────────────────────────────

/// DPT 2: a value that is only to be followed while @p control is set.
struct Controlled {
    bool control{false};
    bool value{false};
    bool operator==(const Controlled&) const = default;
    using Layout = DptFields<Controlled, Flag<&Controlled::control>, Flag<&Controlled::value>>;
};

/// DPT 3: a relative step. Dimming: @p control = brighter; blinds: = down.
struct ControlledStep {
    bool control{false};
    uint8_t stepCode{0};  ///< 1…7 = 100 % / 2^(stepCode − 1); 0 = stop
    bool operator==(const ControlledStep&) const = default;
    using Layout = DptFields<ControlledStep, Flag<&ControlledStep::control>, Field<&ControlledStep::stepCode, 3>>;
    /// As an octet of a larger type, r4B1U3.
    using OctetLayout = DptFields<ControlledStep, Reserved<4>, Flag<&ControlledStep::control>,
                                  Field<&ControlledStep::stepCode, 3>>;
};

/// DPT 6.020: five status bits, 0 = set on the bus, and one of three modes.
struct StatusMode3 {
    enum class Mode : uint8_t { Mode0 = 1, Mode1 = 2, Mode2 = 4 };
    bool a{false};
    bool b{false};
    bool c{false};
    bool d{false};
    bool e{false};
    Mode mode{Mode::Mode0};
    bool operator==(const StatusMode3&) const = default;
    bool normalise() { return mode == Mode::Mode0 || mode == Mode::Mode1 || mode == Mode::Mode2; }
    using Layout = DptFields<StatusMode3, InvertedFlag<&StatusMode3::a>, InvertedFlag<&StatusMode3::b>,
                             InvertedFlag<&StatusMode3::c>, InvertedFlag<&StatusMode3::d>,
                             InvertedFlag<&StatusMode3::e>, Field<&StatusMode3::mode, 3>>;
};

// ─── DPT 10, 11, 19: time and date ───────────────────────────────────────────

enum class DayOfWeek : uint8_t {
    Any = 0,  ///< No day, or any
    Monday,
    Tuesday,
    Wednesday,
    Thursday,
    Friday,
    Saturday,
    Sunday,
};

struct TimeOfDay {
    DayOfWeek dayOfWeek{DayOfWeek::Any};
    uint8_t hour{0};
    uint8_t minute{0};
    uint8_t second{0};
    bool operator==(const TimeOfDay&) const = default;
    using Layout = DptFields<TimeOfDay, Field<&TimeOfDay::dayOfWeek, 3>, Field<&TimeOfDay::hour, 5, 0, 23>, Reserved<2>,
                             Field<&TimeOfDay::minute, 6, 0, 59>, Reserved<2>, Field<&TimeOfDay::second, 6, 0, 59>>;
};

struct Date {
    uint8_t day{1};
    uint8_t month{1};
    uint8_t year{0};  ///< Two digits, for 1990…2089; see fullYear()

    constexpr uint16_t fullYear() const { return static_cast<uint16_t>(year >= 90u ? 1900u + year : 2000u + year); }
    bool operator==(const Date&) const = default;
    using Layout = DptFields<Date, Reserved<3>, Field<&Date::day, 5, 1, 31>, Reserved<4>, Field<&Date::month, 4, 1, 12>,
                             Reserved<1>, Field<&Date::year, 7, 0, 99>>;
};

/// A field that is declared void (`no…`) is sent as zero and not checked.
struct DateTime {
    uint16_t year{1900};                   ///< 1900…2155
    uint8_t month{1};
    uint8_t day{1};
    DayOfWeek dayOfWeek{DayOfWeek::Any};
    uint8_t hour{0};                       ///< 0…24; 24 only as 24:00:00
    uint8_t minute{0};
    uint8_t second{0};
    bool fault{false};
    bool workingDay{false};
    bool noWorkingDay{false};              ///< workingDay is void
    bool noYear{false};
    bool noDate{false};                    ///< month and day are void
    bool noDayOfWeek{false};
    bool noTime{false};
    bool summerTime{false};                ///< Already in the hour
    bool externalSync{false};              ///< The clock is synchronised from outside
    bool reliableSource{false};            ///< … by a reliable source
    bool operator==(const DateTime&) const = default;
    bool normalise();
    // The receiver has to check the last six bits.
    using Layout =
        DptFields<DateTime, OffsetField<&DateTime::year, 8, 1900>, Reserved<4>, Field<&DateTime::month, 4>, Reserved<3>,
                  Field<&DateTime::day, 5>, FieldAs<'U', Field<&DateTime::dayOfWeek, 3>>, Field<&DateTime::hour, 5>, Reserved<2>,
                  Field<&DateTime::minute, 6>, Reserved<2>, Field<&DateTime::second, 6>, Flag<&DateTime::fault>,
                  Flag<&DateTime::workingDay>, Flag<&DateTime::noWorkingDay>, Flag<&DateTime::noYear>,
                  Flag<&DateTime::noDate>, Flag<&DateTime::noDayOfWeek>, Flag<&DateTime::noTime>,
                  Flag<&DateTime::summerTime>, Flag<&DateTime::externalSync>, Flag<&DateTime::reliableSource>,
                  Reserved<6, true>>;
};

// ─── DPT 15, 17, 18, 25, 26, 27 ──────────────────────────────────────────────

struct AccessData {
    uint32_t accessCode{0};     ///< 0…999 999
    bool error{false};          ///< The code could not be read
    bool permission{false};     ///< Access accepted
    bool readRightToLeft{false};
    bool encrypted{false};
    uint8_t index{0};           ///< Of the access code, 0…15
    bool operator==(const AccessData&) const = default;
    using Layout = DptFields<AccessData, DigitsField<&AccessData::accessCode, 6>, Flag<&AccessData::error>,
                             Flag<&AccessData::permission>, Flag<&AccessData::readRightToLeft>,
                             Flag<&AccessData::encrypted>, Code<&AccessData::index, 4>>;
};

/// Scenes are 0…63 on the bus, which ETS and most user interfaces show as 1…64.
struct SceneNumber {
    uint8_t scene{0};
    bool operator==(const SceneNumber&) const = default;
    using Layout = DptFields<SceneNumber, Reserved<2>, Field<&SceneNumber::scene, 6>>;
};

struct SceneControl {
    uint8_t scene{0};   ///< 0…63
    bool learn{false};  ///< Store the scene instead of recalling it
    bool operator==(const SceneControl&) const = default;
    using Layout = DptFields<SceneControl, Flag<&SceneControl::learn>, Reserved<1>, Field<&SceneControl::scene, 6>>;
};

/// DPT 25.1000: repetitions on the bus.
struct DoubleNibble {
    uint8_t busy{0};  ///< 0…3
    uint8_t nak{0};   ///< 0…3
    bool operator==(const DoubleNibble&) const = default;
    using Layout = DptFields<DoubleNibble, Field<&DoubleNibble::busy, 4, 0, 3>, Field<&DoubleNibble::nak, 4, 0, 3>>;
};

struct SceneInfo {
    uint8_t scene{0};     ///< 0…63
    bool active{false};
    bool operator==(const SceneInfo&) const = default;
    using Layout = DptFields<SceneInfo, Reserved<1>, InvertedFlag<&SceneInfo::active>, Field<&SceneInfo::scene, 6>>;
};

/// DPT 27.001: 16 states, bit n is state n.
struct CombinedInfoOnOff {
    uint16_t valid{0};
    uint16_t on{0};
    bool operator==(const CombinedInfoOnOff&) const = default;
    using Layout = DptFields<CombinedInfoOnOff, Mask<&CombinedInfoOnOff::valid, 16>, Mask<&CombinedInfoOnOff::on, 16>>;
};

// ─── DPT 20, 23, 31: enumerations ────────────────────────────────────────────

enum class SCLOMode : uint8_t { Autonomous = 0, Slave, Master };
enum class BuildingMode : uint8_t { InUse = 0, NotUsed, Protection };
enum class OccMode : uint8_t { Occupied = 0, Standby, NotOccupied };
enum class Priority : uint8_t { High = 0, Medium, Low, Void };
/// 17…255 are the manufacturer's.
enum class LightApplicationMode : uint8_t { Normal = 0, PresenceSimulation, NightRound };
enum class ApplicationArea : uint8_t {
    NoFault = 0,
    System = 1,
    HVACGeneral = 10,
    HVACHotWaterHeating = 11,
    HVACDirectElectricalHeating = 12,
    HVACTerminalUnits = 13,
    HVACVentilationAirConditioning = 14,
    Lighting = 20,
    Security = 30,
    LoadManagement = 40,
    ShuttersAndBlinds = 50,
};
enum class AlarmClassType : uint8_t { None = 0, SimpleAlarm, BasicAlarm, ExtendedAlarm };
enum class PSUMode : uint8_t { Disabled = 0, Enabled, Auto };
enum class ErrorClassSystem : uint8_t {
    NoFault = 0,
    GeneralDeviceFault,
    CommunicationFault,
    ConfigurationFault,
    HardwareFault,
    SoftwareFault,
    InsufficientNonVolatileMemory,
    InsufficientVolatileMemory,
    AllocationOfSizeZero,
    CRCError,
    WatchdogReset,
    InvalidOpcode,
    GeneralProtectionFault,
    TableLengthExceeded,
    UndefinedLoadCommand,
    GroupAddressTableNotSorted,
    InvalidConnectionNumber,
    InvalidGroupObjectNumber,
    GroupObjectTypeTooLong,
};
enum class ErrorClassHVAC : uint8_t { NoFault = 0, SensorFault, ProcessFault, ActuatorFault, OtherFault };
enum class TimeDelay : uint8_t {
    NotActive = 0,
    Sec1,
    Sec2,
    Sec3,
    Sec5,
    Sec10,
    Sec15,
    Sec20,
    Sec30,
    Sec45,
    Min1,
    Sec75,
    Sec90,
    Min2,
    Sec150,
    Min3,
    Min5,
    Min15,
    Min20,
    Min30,
    Hour1,
    Hour2,
    Hour3,
    Hour5,
    Hour12,
    Hour24,
};
enum class BeaufortWindForceScale : uint8_t {
    Calm = 0,
    LightAir,
    LightBreeze,
    GentleBreeze,
    ModerateBreeze,
    FreshBreeze,
    StrongBreeze,
    NearGale,
    FreshGale,
    StrongGale,
    Storm,
    ViolentStorm,
    Hurricane,
};
enum class SensorSelect : uint8_t {
    Inactive = 0,
    DigitalInput,
    DigitalInputInverted,
    AnalogInputPercent,
    TemperatureSensorInput,
};
enum class ActuatorConnectType : uint8_t { None = 0, SensorConnection, ControllerConnection };
/// In okta; the standard names not all of them.
enum class CloudCover : uint8_t {
    Cloudless = 0,
    Sunny,
    Sunshiny,
    LightlyCloudy,
    ScatteredClouds,
    Cloudy,
    Okta6,
    Okta7,
    Overcast,
    SkyObstructed,
};
enum class PowerReturnMode : uint8_t { DoNotSend = 0, SendAlways, SendIfChanged };

enum class FuelType : uint8_t { Auto = 0, Oil, Gas, SolidStateFuel };
enum class BurnerType : uint8_t { None = 0, OneStage, TwoStage, Modulating };
/// In 206.100 the value 0 is "undefined".
enum class HVACMode : uint8_t { Auto = 0, Comfort, Standby, Economy, BuildingProtection };
/// In 206.102 the value 0 is "undefined".
enum class DHWMode : uint8_t { Auto = 0, LegioProtect, Normal, Reduced, OffFrostProtect };
enum class LoadPriority : uint8_t { None = 0, ShiftLoadPriority, AbsoluteLoadPriority };
enum class HVACContrMode : uint8_t {
    Auto = 0,
    Heat = 1,
    MorningWarmup = 2,
    Cool = 3,
    NightPurge = 4,
    Precool = 5,
    Off = 6,
    Test = 7,
    EmergencyHeat = 8,
    FanOnly = 9,
    FreeCool = 10,
    Ice = 11,
    MaximumHeating = 12,
    EconomicHeatCool = 13,
    Dehumidification = 14,
    Calibration = 15,
    EmergencyCool = 16,
    EmergencySteam = 17,
    NoDemand = 20,
};
enum class HVACEmergMode : uint8_t { Normal = 0, Pressure, Depressure, Purge, Shutdown, Fire };
enum class ChangeoverMode : uint8_t { Auto = 0, CoolingOnly, HeatingOnly };
enum class ValveMode : uint8_t { None = 0, HeatStageA, HeatStageB, CoolStageA, CoolStageB, HeatCoolChangeover };
enum class DamperMode : uint8_t { None = 0, FreshAir, SupplyAir, DischargeAir, ExtractAir };
enum class HeaterMode : uint8_t { None = 0, HeatStageAOnOff, HeatStageAProportional, HeatStageBProportional };
enum class FanMode : uint8_t { NotRunning = 0, PermanentlyRunning, RunningInIntervals };
enum class MasterSlaveMode : uint8_t { Autonomous = 0, Master, Slave };
enum class StatusRoomSetp : uint8_t { Normal = 0, Alternative, BuildingProtection };
enum class MeteringDeviceType : uint8_t {
    Other = 0,
    Oil = 1,
    Electricity = 2,
    Gas = 3,
    Heat = 4,
    Steam = 5,
    WarmWater = 6,
    Water = 7,
    HeatCostAllocator = 8,
    CoolingLoadOutlet = 10,
    CoolingLoadInlet = 11,
    HeatInlet = 12,
    HeatAndCool = 13,
    Breaker = 32,
    Valve = 33,
    WasteWater = 40,
    Garbage = 41,
    Void = 255,
};
enum class HumDehumMode : uint8_t { Inactive = 0, Humidification, Dehumidification };
enum class EnableHCStage : uint8_t { Disabled = 0, StageA, StageB, BothStages };
enum class ADAType : uint8_t { None = 0, AirDamper, VAV };
enum class BackupMode : uint8_t { BackupValue = 0, KeepLastState };
enum class StartSynchronization : uint8_t { PositionUnchanged = 0, SingleClose, SingleOpen };

enum class BehaviourLockUnlock : uint8_t {
    Off = 0,
    On,
    NoChange,
    ByParameter,
    MemoryFunctionValue,
    UpdatedValue,
    ValueBeforeLocking,
};
enum class BehaviourBusPowerUpDown : uint8_t { Off = 0, On, NoChange, ByParameter, LastValue };
enum class DALIFadeTime : uint8_t {
    None = 0,
    Ms700,
    Ms1000,
    Ms1400,
    Ms2000,
    Ms2800,
    Ms4000,
    Ms5700,
    Ms8000,
    Ms11300,
    Ms16000,
    Ms22600,
    Ms32000,
    Ms45300,
    Ms64000,
    Ms90500,
};
enum class BlinkingMode : uint8_t { Disabled = 0, WithoutAcknowledge, WithAcknowledge };
enum class LightControlMode : uint8_t { Automatic = 0, Manual };
enum class SwitchPBModel : uint8_t { None = 0, OneInput, TwoInputs };
enum class PBAction : uint8_t { Inactive = 0, SwitchOff, SwitchOn, InvertInfoOnOff };
enum class DimmPBModel : uint8_t { None = 0, OneInputToggle, OneInputOnUp, OneInputOffDown, TwoInputs };
enum class SwitchOnMode : uint8_t { LastActualValue = 0, ByParameter, LastReceivedValue };
enum class LoadTypeSet : uint8_t {
    Automatic = 0,
    LeadingEdge,
    TrailingEdge,
    SwitchOnly,
    AutomaticOnce,
    CFLLeading,
    CFLTrailing,
    LEDLeading,
    LEDTrailing,
};
enum class LoadTypeDetected : uint8_t {
    Undefined = 0,
    LeadingEdge,
    TrailingEdge,
    NotPossible,
    CalibrationPending,
    CFLLeading,
    CFLTrailing,
    LEDLeading,
    LEDTrailing,
};
enum class ConverterTestControl : uint8_t {
    None = 0,
    StartFunctionTest,
    StartDurationTest,
    StartPartialDurationTest,
    StopTest,
    ResetFunctionTestDone,
    ResetDurationTestDone,
};
enum class ConverterControl : uint8_t {
    RestoreFactoryDefaults = 0,
    GotoRestMode,
    GotoInhibitMode,
    RelightResetInhibit,
    ResetLampTime,
};
enum class ConverterDataRequest : uint8_t {
    None = 0,
    Status,
    TestResult,
    BatteryInfo,
    FunctionTestInfo,
    DurationTestInfo,
    PartialDurationTestInfo,
    Info,
    InfoFix,
};

enum class SABExceptBehaviour : uint8_t { Up = 0, Down, NoChange, ByParameter, Stop };
enum class SABBehaviourLockUnlock : uint8_t {
    Up = 0,
    Down,
    NoChange,
    ByParameter,
    Stop,
    UpdatedValue,
    ValueBeforeLocking,
};
enum class SSSBMode : uint8_t { None = 0, OneInputToggle, OneInputUp, OneInputDown, TwoInputs };
enum class BlindsControlMode : uint8_t { Automatic = 0, Manual };

enum class CommMode : uint8_t {
    DataLinkLayer = 0,
    DataLinkLayerBusmonitor = 1,
    DataLinkLayerRawFrames = 2,
    CEMITransportLayer = 6,
    NoLayer = 255,
};
enum class AddInfoTypes : uint8_t {
    None = 0,
    PLDomainAddress = 1,
    RFControlAndSerialNumber = 2,
    BusmonitorErrorFlags = 3,
    RelativeTimestamp = 4,
    TimeDelay = 5,
    ExtendedRelativeTimestamp = 6,
    BiBat = 7,
    Extension = 255,
};
enum class RFModeSelect : uint8_t { Asynchronous = 0, AsynchronousBiBatMaster, AsynchronousBiBatSlave };
enum class RFFilterSelect : uint8_t { None = 0, DomainAddress, SerialNumber, DomainAddressAndSerialNumber };
enum class Medium : uint8_t { TP1 = 0, PL110 = 1, RF = 2, IP = 5 };
/// What a push button does. "A / B": A when it is pressed, B when released.
enum class PBFunction : uint8_t {
    None = 0,
    Default = 1,
    On = 2,
    Off = 3,
    Toggle = 4,
    DimmingUpDown = 5,
    DimmingUp = 6,
    DimmingDown = 7,
    OnOff = 8,
    TimedOnOff = 9,
    ForcedOn = 10,
    ForcedOff = 11,
    ShutterUp = 12,
    ShutterDown = 13,
    ShutterUpDown = 14,
    ForcedUp = 16,
    ForcedDown = 17,
    WindAlarm = 18,
    RainAlarm = 19,
    HVACComfortEconomy = 20,
    HVACComfort = 21,
    HVACEconomy = 22,
    HVACBuildingProtectionAuto = 23,
    ShutterStop = 24,
    TimedComfortStandby = 25,
    ForcedComfort = 26,
    ForcedBuildingProtection = 27,
    Scene1 = 28,
    Scene2 = 29,
    Scene3 = 30,
    Scene4 = 31,
    Scene5 = 32,
    Scene6 = 33,
    Scene7 = 34,
    Scene8 = 35,
    AbsoluteDimming25 = 36,
    AbsoluteDimming50 = 37,
    AbsoluteDimming75 = 38,
    AbsoluteDimming100 = 39,
    SwitchShutterUp = 40,
    SwitchShutterDown = 41,
    SwitchShutterUpDown = 42,
    SwitchShutterDownUp = 43,
    LightSensor = 44,
    SystemClock = 45,
    BatteryStatus = 46,
    HVACStandby = 47,
    HVACAuto = 48,
    HVACComfortStandby = 49,
    HVACBuildingProtection = 50,
    TimedToggle = 51,
    DimmingAbsoluteSwitch = 52,
    SceneSwitch = 53,
    SmokeAlarm = 54,
    SubDetector = 55,
};

enum class MBusBreakerValveState : uint8_t { Closed = 0, Open = 1, Released = 2, Invalid = 255 };
enum class GasMeasurementCondition : uint8_t { Unknown = 0, TemperatureConverted, AtBase, AtMeasurement };
enum class BreakerStatus : uint8_t {
    Closed = 0,
    OpenOnOverload,
    OpenOnOvervoltage,
    OpenOnLoadShedding,
    OpenOnCommand,
    OpenOnOverheatAboveMaximumCurrent,
    OpenOnOverheatBelowMaximumCurrent,
};
enum class EuridisCommunicationInterfaceStatus : uint8_t { Deactivated = 0, Activated, ActivatedWithSecurity };
/// S-FSK / G3-PLC.
enum class PLCStatus : uint8_t { NewUnlockedOrNotAssociated = 0, NewLockedOrAssociated, Registered };
enum class PeakEventNotice : uint8_t { None = 0, PE1, PE2, PE3 };
enum class PeakEvent : uint8_t { None = 0, PE1, PE2, PE3 };
enum class TICType : uint8_t { Historical = 0, Standard };
enum class TypeTICChannel : uint8_t {
    None = 0,
    HistoricalSinglePhase,
    HistoricalThreePhase,
    StandardSinglePhase,
    StandardThreePhase,
};
enum class HeatpumpMode : uint8_t { Deactivated = 0, Blocked, Normal, Boost, KickIn, Off, GridSupporting };
/// 20.1219: the state of the control pilot.
enum class EVSEMode1 : uint8_t {
    Standby = 0,
    VehicleDetected,
    ReadyCharging,
    ChargingWithVentilation,
    Finished,
    Reserved,
    Unavailable,
    Error,
    SuspendedEVSE,
    SuspendedEV,
};
/// 20.1220: the state in OCPP.
enum class EVSEMode2 : uint8_t {
    Charging = 0,
    EVConnected,
    SuspendedEV,
    SuspendedEVSE,
    Idle,
    Available,
    Occupied,
    Reserved,
    Unavailable,
    Faulted,
};
/// 20.1221: the error of the charging point.
enum class EVSEMode3 : uint8_t {
    ConnectorLockFailure = 0,
    EVCommunicationError,
    GroundFailure,
    HighTemperature,
    InternalError,
    LocalListConflict,
    NoError,
};

enum class OnOffAction : uint8_t { Off = 0, On, OffOn, OnOff };
enum class AlarmReaction : uint8_t { NoAlarm = 0, AlarmPositionUp, AlarmPositionDown };
enum class UpDownAction : uint8_t { Up = 0, Down, UpDown, DownUp };
/// The mode when the button is pressed, and when it is released.
enum class HVACPBAction : uint8_t { ComfortEconomy = 0, Comfort, Economy, BuildingProtectionAuto };
enum class PBActionHVACExtended : uint8_t {
    ComfortEconomy = 0,
    Comfort,
    Economy,
    BuildingProtectionAuto,
    BuildingProtection,
    Auto,
    Standby,
    ComfortStandby,
};

// ─── DPT 21, 22: flags ───────────────────────────────────────────────────────

struct StatusGen {
    bool outOfService{false};
    bool fault{false};
    bool overridden{false};
    bool inAlarm{false};
    bool alarmUnacknowledged{false};
    bool operator==(const StatusGen&) const = default;
    using Layout = DptFields<StatusGen, Reserved<3>, Flag<&StatusGen::alarmUnacknowledged>, Flag<&StatusGen::inAlarm>,
                             Flag<&StatusGen::overridden>, Flag<&StatusGen::fault>, Flag<&StatusGen::outOfService>>;
};

struct DeviceControl {
    bool userStopped{false};
    bool ownIndividualAddress{false};  ///< A frame with the device's own address was received
    bool verifyMode{false};
    bool operator==(const DeviceControl&) const = default;
    using Layout = DptFields<DeviceControl, Reserved<5>, Flag<&DeviceControl::verifyMode>,
                             Flag<&DeviceControl::ownIndividualAddress>, Flag<&DeviceControl::userStopped>>;
};

struct ForceSign {
    bool forceRequest{false};  ///< The other flags are valid
    bool protection{false};    ///< Critical overheat: consumers shall take heat
    bool oversupply{false};    ///< Uncritical overheat: consumers may take heat
    bool overrun{false};
    bool dhwNorm{false};
    bool dhwLegio{false};
    bool roomHComf{false};
    bool roomHMax{false};
    bool operator==(const ForceSign&) const = default;
    using Layout = DptFields<ForceSign, Flag<&ForceSign::roomHMax>, Flag<&ForceSign::roomHComf>,
                             Flag<&ForceSign::dhwLegio>, Flag<&ForceSign::dhwNorm>, Flag<&ForceSign::overrun>,
                             Flag<&ForceSign::oversupply>, Flag<&ForceSign::protection>, Flag<&ForceSign::forceRequest>>;
};

struct ForceSignCool {
    bool forceRequest{false};
    bool operator==(const ForceSignCool&) const = default;
    using Layout = DptFields<ForceSignCool, Reserved<7>, Flag<&ForceSignCool::forceRequest>>;
};

struct StatusRHC {
    bool fault{false};
    bool eco{false};
    bool tempFlowLimit{false};
    bool tempReturnLimit{false};
    bool morningBoost{false};
    bool startOptimisation{false};
    bool stopOptimisation{false};
    bool summerMode{false};
    bool operator==(const StatusRHC&) const = default;
    using Layout = DptFields<StatusRHC, Flag<&StatusRHC::summerMode>, Flag<&StatusRHC::stopOptimisation>,
                             Flag<&StatusRHC::startOptimisation>, Flag<&StatusRHC::morningBoost>,
                             Flag<&StatusRHC::tempReturnLimit>, Flag<&StatusRHC::tempFlowLimit>, Flag<&StatusRHC::eco>,
                             Flag<&StatusRHC::fault>>;
};

struct StatusSDHWC {
    bool fault{false};
    bool loadActive{false};
    bool solarLoadSufficient{false};
    bool operator==(const StatusSDHWC&) const = default;
    using Layout = DptFields<StatusSDHWC, Reserved<5>, Flag<&StatusSDHWC::solarLoadSufficient>,
                             Flag<&StatusSDHWC::loadActive>, Flag<&StatusSDHWC::fault>>;
};

struct FuelTypeSet {
    bool oil{false};
    bool gas{false};
    bool solidState{false};
    bool operator==(const FuelTypeSet&) const = default;
    using Layout = DptFields<FuelTypeSet, Reserved<5>, Flag<&FuelTypeSet::solidState>, Flag<&FuelTypeSet::gas>,
                             Flag<&FuelTypeSet::oil>>;
};

struct StatusRCC {
    bool fault{false};
    bool operator==(const StatusRCC&) const = default;
    using Layout = DptFields<StatusRCC, Reserved<7>, Flag<&StatusRCC::fault>>;
};

struct StatusAHU {
    bool fault{false};
    bool fanActive{false};
    bool heat{false};
    bool cool{false};
    bool operator==(const StatusAHU&) const = default;
    using Layout = DptFields<StatusAHU, Reserved<4>, Flag<&StatusAHU::cool>, Flag<&StatusAHU::heat>,
                             Flag<&StatusAHU::fanActive>, Flag<&StatusAHU::fault>>;
};

struct CombinedStatusRTSM {
    bool window{false};
    bool presence{false};
    bool comfortPushButton{false};
    bool comfortProlongationUser{false};
    bool hvacModeUser{false};
    bool operator==(const CombinedStatusRTSM&) const = default;
    using Layout = DptFields<CombinedStatusRTSM, Reserved<3>, Flag<&CombinedStatusRTSM::hvacModeUser>,
                             Flag<&CombinedStatusRTSM::comfortProlongationUser>,
                             Flag<&CombinedStatusRTSM::comfortPushButton>, Flag<&CombinedStatusRTSM::presence>,
                             Flag<&CombinedStatusRTSM::window>>;
};

struct LightActuatorErrorInfo {
    bool loadDetectionError{false};
    bool undervoltage{false};
    bool overcurrent{false};
    bool underload{false};
    bool defectiveLoad{false};
    bool lampFailure{false};
    bool overheat{false};
    bool operator==(const LightActuatorErrorInfo&) const = default;
    using Layout = DptFields<LightActuatorErrorInfo, Reserved<1>, Flag<&LightActuatorErrorInfo::overheat>,
                             Flag<&LightActuatorErrorInfo::lampFailure>, Flag<&LightActuatorErrorInfo::defectiveLoad>,
                             Flag<&LightActuatorErrorInfo::underload>, Flag<&LightActuatorErrorInfo::overcurrent>,
                             Flag<&LightActuatorErrorInfo::undervoltage>,
                             Flag<&LightActuatorErrorInfo::loadDetectionError>>;
};

struct RFModeInfo {
    bool asynchronous{false};
    bool biBatMaster{false};
    bool biBatSlave{false};
    bool operator==(const RFModeInfo&) const = default;
    using Layout = DptFields<RFModeInfo, Reserved<5>, Flag<&RFModeInfo::biBatSlave>, Flag<&RFModeInfo::biBatMaster>,
                             Flag<&RFModeInfo::asynchronous>>;
};

struct RFFilterInfo {
    bool domainAddress{false};
    bool serialNumber{false};
    bool domainAddressAndSerialNumber{false};
    bool operator==(const RFFilterInfo&) const = default;
    using Layout = DptFields<RFFilterInfo, Reserved<5>, Flag<&RFFilterInfo::domainAddressAndSerialNumber>,
                             Flag<&RFFilterInfo::serialNumber>, Flag<&RFFilterInfo::domainAddress>>;
};

struct SecurityReport {
    bool securityFailure{false};
    bool operator==(const SecurityReport&) const = default;
    using Layout = DptFields<SecurityReport, Reserved<7>, Flag<&SecurityReport::securityFailure>>;
};

struct PhasesStatus {
    bool phase1{false};  ///< Present
    bool phase2{false};
    bool phase3{false};
    bool operator==(const PhasesStatus&) const = default;
    using Layout = DptFields<PhasesStatus, Reserved<5>, Flag<&PhasesStatus::phase3>, Flag<&PhasesStatus::phase2>,
                             Flag<&PhasesStatus::phase1>>;
};

struct StatusDHWC {
    bool fault{false};
    bool loadActive{false};
    bool legioProtActive{false};
    bool pushActive{false};
    bool otherEnergySourceActive{false};
    bool solarEnergyOnly{false};
    bool solarEnergySupport{false};
    bool tempOptimShiftActive{false};
    bool operator==(const StatusDHWC&) const = default;
    using Layout = DptFields<StatusDHWC, Reserved<8>, Flag<&StatusDHWC::tempOptimShiftActive>,
                             Flag<&StatusDHWC::solarEnergySupport>, Flag<&StatusDHWC::solarEnergyOnly>,
                             Flag<&StatusDHWC::otherEnergySourceActive>, Flag<&StatusDHWC::pushActive>,
                             Flag<&StatusDHWC::legioProtActive>, Flag<&StatusDHWC::loadActive>, Flag<&StatusDHWC::fault>>;
};

/// The controller cools if !heating && !coolingDisabled, and heats if
/// heating && !heatingDisabled.
struct StatusRHCC {
    bool fault{false};
    bool ecoHeating{false};         ///< No heat demand for now, although in heating mode
    bool tempFlowLimit{false};
    bool tempReturnLimit{false};
    bool morningBoostHeating{false};
    bool startOptimisation{false};
    bool stopOptimisation{false};
    bool heatingDisabled{false};
    bool heating{false};            ///< HeatCoolMode: heating, else cooling
    bool ecoCooling{false};         ///< No cooling demand for now, although in cooling mode
    bool preCool{false};
    bool coolingDisabled{false};
    bool dewPointAlarm{false};
    bool frostAlarm{false};
    bool overheatAlarm{false};
    bool operator==(const StatusRHCC&) const = default;
    using Layout =
        DptFields<StatusRHCC, Reserved<1>, Flag<&StatusRHCC::overheatAlarm>, Flag<&StatusRHCC::frostAlarm>,
                  Flag<&StatusRHCC::dewPointAlarm>, Flag<&StatusRHCC::coolingDisabled>, Flag<&StatusRHCC::preCool>,
                  Flag<&StatusRHCC::ecoCooling>, Flag<&StatusRHCC::heating>, Flag<&StatusRHCC::heatingDisabled>,
                  Flag<&StatusRHCC::stopOptimisation>, Flag<&StatusRHCC::startOptimisation>,
                  Flag<&StatusRHCC::morningBoostHeating>, Flag<&StatusRHCC::tempReturnLimit>,
                  Flag<&StatusRHCC::tempFlowLimit>, Flag<&StatusRHCC::ecoHeating>, Flag<&StatusRHCC::fault>>;
};

struct CombinedStatusHVA {
    bool currentValvePosition{false};
    bool shortCircuit{false};
    bool overload{false};
    bool valveKick{false};
    bool serviceMode{false};
    bool manualOperation{false};
    bool forcedPosition{false};
    bool lockedPosition{false};
    bool calibrationMode{false};
    bool operator==(const CombinedStatusHVA&) const = default;
    using Layout = DptFields<CombinedStatusHVA, Reserved<7>, Flag<&CombinedStatusHVA::calibrationMode>,
                             Flag<&CombinedStatusHVA::lockedPosition>, Flag<&CombinedStatusHVA::forcedPosition>,
                             Flag<&CombinedStatusHVA::manualOperation>, Flag<&CombinedStatusHVA::serviceMode>,
                             Flag<&CombinedStatusHVA::valveKick>, Flag<&CombinedStatusHVA::overload>,
                             Flag<&CombinedStatusHVA::shortCircuit>, Flag<&CombinedStatusHVA::currentValvePosition>>;
};

struct CombinedStatusRTC {
    bool fault{false};
    bool activeMode{false};
    bool dewPoint{false};
    bool frostAlarm{false};
    bool overheatAlarm{false};
    bool controllerInactive{false};
    bool additionalStage{false};
    bool heatingEnabled{false};
    bool coolingEnabled{false};
    bool operator==(const CombinedStatusRTC&) const = default;
    using Layout = DptFields<CombinedStatusRTC, Reserved<7>, Flag<&CombinedStatusRTC::coolingEnabled>,
                             Flag<&CombinedStatusRTC::heatingEnabled>, Flag<&CombinedStatusRTC::additionalStage>,
                             Flag<&CombinedStatusRTC::controllerInactive>, Flag<&CombinedStatusRTC::overheatAlarm>,
                             Flag<&CombinedStatusRTC::frostAlarm>, Flag<&CombinedStatusRTC::dewPoint>,
                             Flag<&CombinedStatusRTC::activeMode>, Flag<&CombinedStatusRTC::fault>>;
};

struct Media {
    bool tp1{false};
    bool pl110{false};
    bool rf{false};
    bool ip{false};
    bool operator==(const Media&) const = default;
    using Layout = DptFields<Media, Reserved<10>, Flag<&Media::ip>, Flag<&Media::rf>, Reserved<1>, Flag<&Media::pl110>,
                             Flag<&Media::tp1>, Reserved<1>>;
};

// ─── DPT 200 … 218: values with status or command (Z8) ───────────────────────

/**
 * @brief The Z8 octet: a status in a response or a report, a command in a write.
 *
 * Only for interface object properties: in a group telegram a receiver could
 * not tell which of the two it is (03/07/02 §4.1.2).
 */
struct StatusCommand {
    enum class Command : uint8_t {
        NormalWrite = 0,
        Override,
        Release,
        SetOutOfService,
        ResetOutOfService,
        AlarmAcknowledge,
        SetToDefault,
    };

    uint8_t octet{0};

    static StatusCommand of(const StatusGen& status);
    static constexpr StatusCommand of(Command command) { return {static_cast<uint8_t>(command)}; }
    StatusGen status() const;
    constexpr Command command() const { return static_cast<Command>(octet); }
    bool operator==(const StatusCommand&) const = default;
    using Layout = DptFields<StatusCommand, Field<&StatusCommand::octet, 8>>;
};

/// A value and its Z8. With the status `fault` the value is the reason instead:
/// 0 = unknown, 1 = open circuit, 2 = short circuit.
template <typename T>
struct WithStatus {
    T value{};
    StatusCommand z{};
    bool operator==(const WithStatus&) const = default;
};

/// DPT 206: a mode and when it begins. 0 minutes = not known.
template <typename Mode>
struct ModeNext {
    uint16_t delayMinutes{0};
    Mode mode{};
    bool operator==(const ModeNext&) const = default;
};

} // namespace value

/// A value of @p Bits bits, 0…7 of them reserved before it, and the Z8 octet.
template <typename T, unsigned Bits = sizeof(T) * 8u, int64_t Min = std::numeric_limits<int64_t>::min(),
          int64_t Max = std::numeric_limits<int64_t>::max()>
struct DptWithStatus
    : DptFields<value::WithStatus<T>, Field<&value::WithStatus<T>::value, Bits, Min, Max>,
                FieldAs<'Z', Nested<&value::WithStatus<T>::z, value::StatusCommand::Layout>>> {};
template <>
struct DptWithStatus<bool>
    : DptFields<value::WithStatus<bool>, Reserved<7>, Flag<&value::WithStatus<bool>::value>,
                FieldAs<'Z', Nested<&value::WithStatus<bool>::z, value::StatusCommand::Layout>>> {};
/// An enumeration up to @p Last, and the Z8 octet.
template <auto Last>
struct DptEnumWithStatus : DptWithStatus<decltype(Last), 8, 0, static_cast<int64_t>(Last)> {};

/// DPT 206, for the enumeration of @p Last.
template <auto Last>
struct DptModeNext : DptFields<value::ModeNext<decltype(Last)>, Field<&value::ModeNext<decltype(Last)>::delayMinutes, 16>,
                               Field<&value::ModeNext<decltype(Last)>::mode, 8, 0, static_cast<int64_t>(Last)>> {};

namespace value {

// ─── DPT 207 … 224: heating, ventilation, air conditioning ───────────────────

struct StatusBUC {
    uint8_t relativePower{0};  ///< 0…100 %
    bool relativePowerValid{false};
    bool fault{false};
    bool stage1{false};
    bool stage2{false};
    bool operator==(const StatusBUC&) const = default;
    using Layout = DptFields<StatusBUC, Field<&StatusBUC::relativePower, 8, 0, 100>, Reserved<4>, Flag<&StatusBUC::stage2>,
                             Flag<&StatusBUC::stage1>, Flag<&StatusBUC::fault>, Flag<&StatusBUC::relativePowerValid>>;
};

struct LockSign {
    uint8_t powerReduction{0};  ///< 0…100 %
    bool lockRequest{false};    ///< powerReduction is valid
    bool critical{false};
    bool operator==(const LockSign&) const = default;
    using Layout = DptFields<LockSign, Field<&LockSign::powerReduction, 8, 0, 100>, Reserved<6>,
                             Flag<&LockSign::critical>, Flag<&LockSign::lockRequest>>;
};

struct ValueDemBOC {
    uint8_t relativeDemand{0};  ///< 0…100 %
    bool stage1{false};
    bool stage2{false};
    bool operator==(const ValueDemBOC&) const = default;
    using Layout = DptFields<ValueDemBOC, Field<&ValueDemBOC::relativeDemand, 8, 0, 100>, Reserved<6>,
                             Flag<&ValueDemBOC::stage2>, Flag<&ValueDemBOC::stage1>>;
};

struct ActPosDemAbs {
    uint8_t position{0};  ///< 0…100 %
    bool valid{false};    ///< False is also "no demand"
    bool absoluteLoadPriority{false};
    bool shiftLoadPriority{false};
    bool emergencyDemand{false};
    bool operator==(const ActPosDemAbs&) const = default;
    using Layout = DptFields<ActPosDemAbs, Field<&ActPosDemAbs::position, 8, 0, 100>, Reserved<4>,
                             Flag<&ActPosDemAbs::emergencyDemand>, Flag<&ActPosDemAbs::shiftLoadPriority>,
                             Flag<&ActPosDemAbs::absoluteLoadPriority>, Flag<&ActPosDemAbs::valid>>;
};

struct StatusAct {
    uint8_t position{0};  ///< 0…100 %
    bool failure{false};
    bool manualOverride{false};
    bool calibrationMode{false};
    bool valveKick{false};
    bool synchronisationMode{false};
    bool operator==(const StatusAct&) const = default;
    using Layout = DptFields<StatusAct, Field<&StatusAct::position, 8, 0, 100>, Reserved<3>,
                             Flag<&StatusAct::synchronisationMode>, Flag<&StatusAct::valveKick>,
                             Flag<&StatusAct::calibrationMode>, Flag<&StatusAct::manualOverride>,
                             Flag<&StatusAct::failure>>;
};

struct StatusLightingActuator {
    Scaling actualValue{};
    bool actualValueValid{false};
    bool locked{false};
    bool forced{false};
    bool nightModeActive{false};
    bool staircaseLightingFunction{false};
    bool dimming{false};
    bool localOverride{false};
    bool failure{false};
    bool operator==(const StatusLightingActuator&) const = default;
    using Layout = DptFields<StatusLightingActuator, Field<&StatusLightingActuator::actualValue, 8>,
                             Flag<&StatusLightingActuator::failure>, Flag<&StatusLightingActuator::localOverride>,
                             Flag<&StatusLightingActuator::dimming>,
                             Flag<&StatusLightingActuator::staircaseLightingFunction>,
                             Flag<&StatusLightingActuator::nightModeActive>, Flag<&StatusLightingActuator::forced>,
                             Flag<&StatusLightingActuator::locked>, Flag<&StatusLightingActuator::actualValueValid>>;
};

struct StatusHPM {
    HVACTemperature flowTemperature{};
    bool flowTemperatureValid{false};
    bool fault{false};
    bool summerMode{false};
    bool permanentlyOff{false};
    bool noHeatAvailable{false};
    bool operator==(const StatusHPM&) const = default;
    using Layout = DptFields<StatusHPM, Field<&StatusHPM::flowTemperature, 16>, Reserved<3>,
                             Flag<&StatusHPM::noHeatAvailable>, Flag<&StatusHPM::permanentlyOff>,
                             Flag<&StatusHPM::summerMode>, Flag<&StatusHPM::fault>, Flag<&StatusHPM::flowTemperatureValid>>;
};

struct TempRoomDemAbs {
    HVACTemperature temperature{};
    bool valid{false};  ///< False is also "no demand"
    bool absoluteLoadPriority{false};
    bool shiftLoadPriority{false};
    bool emergencyDemand{false};
    bool operator==(const TempRoomDemAbs&) const = default;
    using Layout = DptFields<TempRoomDemAbs, Field<&TempRoomDemAbs::temperature, 16>, Reserved<4>,
                             Flag<&TempRoomDemAbs::emergencyDemand>, Flag<&TempRoomDemAbs::shiftLoadPriority>,
                             Flag<&TempRoomDemAbs::absoluteLoadPriority>, Flag<&TempRoomDemAbs::valid>>;
};

struct StatusCPM {
    HVACTemperature flowTemperature{};
    bool flowTemperatureValid{false};
    bool fault{false};
    bool permanentlyOff{false};
    bool noCoolAvailable{false};
    bool operator==(const StatusCPM&) const = default;
    using Layout = DptFields<StatusCPM, Field<&StatusCPM::flowTemperature, 16>, Reserved<4>,
                             Flag<&StatusCPM::noCoolAvailable>, Flag<&StatusCPM::permanentlyOff>,
                             Flag<&StatusCPM::fault>, Flag<&StatusCPM::flowTemperatureValid>>;
};

struct StatusWTC {
    HVACTemperature waterTemperature{};
    bool waterTemperatureValid{false};
    bool fault{false};
    bool controllerOn{false};
    bool operator==(const StatusWTC&) const = default;
    using Layout = DptFields<StatusWTC, Field<&StatusWTC::waterTemperature, 16>, Reserved<5>,
                             Flag<&StatusWTC::controllerOn>, Flag<&StatusWTC::fault>,
                             Flag<&StatusWTC::waterTemperatureValid>>;
};

struct TempFlowWaterDemAbs {
    HVACTemperature temperature{};
    bool valid{false};  ///< False is also "no demand"
    bool absoluteLoadPriority{false};
    bool shiftLoadPriority{false};
    bool maxTemperatureLimit{false};  ///< The temperature is an upper limit
    bool minTemperatureLimit{false};  ///< … a lower limit
    bool dhwRequest{false};
    bool roomControlRequest{false};
    bool ventilationRequest{false};
    bool auxiliaryAllSeasonRequest{false};
    bool systemPumpRequest{false};
    bool emergencyDemand{false};
    bool dhwLegioRequest{false};
    bool operator==(const TempFlowWaterDemAbs&) const = default;
    using Layout =
        DptFields<TempFlowWaterDemAbs, Field<&TempFlowWaterDemAbs::temperature, 16>, Reserved<4>,
                  Flag<&TempFlowWaterDemAbs::dhwLegioRequest>, Flag<&TempFlowWaterDemAbs::emergencyDemand>,
                  Flag<&TempFlowWaterDemAbs::systemPumpRequest>, Flag<&TempFlowWaterDemAbs::auxiliaryAllSeasonRequest>,
                  Flag<&TempFlowWaterDemAbs::ventilationRequest>, Flag<&TempFlowWaterDemAbs::roomControlRequest>,
                  Flag<&TempFlowWaterDemAbs::dhwRequest>, Flag<&TempFlowWaterDemAbs::minTemperatureLimit>,
                  Flag<&TempFlowWaterDemAbs::maxTemperatureLimit>, Flag<&TempFlowWaterDemAbs::shiftLoadPriority>,
                  Flag<&TempFlowWaterDemAbs::absoluteLoadPriority>, Flag<&TempFlowWaterDemAbs::valid>>;
};

struct EnergyDemWater {
    uint8_t demand{0};  ///< 0…100 %
    HVACContrMode controllerMode{HVACContrMode::Auto};
    bool operator==(const EnergyDemWater&) const = default;
    using Layout = DptFields<EnergyDemWater, Field<&EnergyDemWater::demand, 8, 0, 100>,
                             Field<&EnergyDemWater::controllerMode, 8, 0, 20>>;
};

/// 212: setpoints in °C, or shifts of them in K.
struct RoomSetpoints3 {
    HVACTemperature comfort{};
    HVACTemperature standby{};
    HVACTemperature economy{};
    bool operator==(const RoomSetpoints3&) const = default;
    using Layout = DptFields<RoomSetpoints3, Field<&RoomSetpoints3::comfort, 16>, Field<&RoomSetpoints3::standby, 16>,
                             Field<&RoomSetpoints3::economy, 16>>;
};

/// 213.100 and 213.102: setpoints in °C, or shifts of them in K.
struct RoomSetpoints4 {
    HVACTemperature comfort{};
    HVACTemperature standby{};
    HVACTemperature economy{};
    HVACTemperature buildingProtection{};
    bool operator==(const RoomSetpoints4&) const = default;
    using Layout = DptFields<RoomSetpoints4, Field<&RoomSetpoints4::comfort, 16>, Field<&RoomSetpoints4::standby, 16>,
                             Field<&RoomSetpoints4::economy, 16>, Field<&RoomSetpoints4::buildingProtection, 16>>;
};

struct DHWSetpoints4 {
    HVACTemperature legioProtect{};
    HVACTemperature normal{};
    HVACTemperature reduced{};
    HVACTemperature offFrostProtect{};
    bool operator==(const DHWSetpoints4&) const = default;
    using Layout = DptFields<DHWSetpoints4, Field<&DHWSetpoints4::legioProtect, 16>, Field<&DHWSetpoints4::normal, 16>,
                             Field<&DHWSetpoints4::reduced, 16>, Field<&DHWSetpoints4::offFrostProtect, 16>>;
};

struct PowerFlowWaterDemHPM {
    HVACTemperature flowTemperature{};
    uint8_t demandLimit{0};  ///< 0…100 %
    bool flowTemperatureValid{false};  ///< False is also "no demand"
    bool stage1Enabled{false};
    bool stage1Forced{false};
    bool stage2Enabled{false};
    bool stage2Forced{false};
    bool boilerEnabled{false};
    bool operator==(const PowerFlowWaterDemHPM&) const = default;
    using Layout = DptFields<PowerFlowWaterDemHPM, Field<&PowerFlowWaterDemHPM::flowTemperature, 16>,
                             Field<&PowerFlowWaterDemHPM::demandLimit, 8, 0, 100>, Reserved<2>,
                             Flag<&PowerFlowWaterDemHPM::boilerEnabled>, Flag<&PowerFlowWaterDemHPM::stage2Forced>,
                             Flag<&PowerFlowWaterDemHPM::stage2Enabled>, Flag<&PowerFlowWaterDemHPM::stage1Forced>,
                             Flag<&PowerFlowWaterDemHPM::stage1Enabled>,
                             Flag<&PowerFlowWaterDemHPM::flowTemperatureValid>>;
};

struct PowerFlowWaterDemCPM {
    HVACTemperature flowTemperature{};
    uint8_t demandLimit{0};  ///< 0…100 %
    bool flowTemperatureValid{false};  ///< False is also "no demand"
    bool demandLimitValid{false};
    bool chillerEnabled{false};
    bool operator==(const PowerFlowWaterDemCPM&) const = default;
    using Layout = DptFields<PowerFlowWaterDemCPM, Field<&PowerFlowWaterDemCPM::flowTemperature, 16>,
                             Field<&PowerFlowWaterDemCPM::demandLimit, 8, 0, 100>, Reserved<5>,
                             Flag<&PowerFlowWaterDemCPM::chillerEnabled>, Flag<&PowerFlowWaterDemCPM::demandLimitValid>,
                             Flag<&PowerFlowWaterDemCPM::flowTemperatureValid>>;
};

struct StatusBOC {
    HVACTemperature boilerTemperature{};
    uint8_t relativePower{0};  ///< 0…100 %
    bool boilerTemperatureValid{false};
    bool relativePowerValid{false};
    bool fault{false};
    bool summerMode{false};
    bool permanentlyOff{false};
    bool noHeatAvailable{false};
    bool stage1Enabled{false};
    bool stage2Enabled{false};
    bool requestNextStage{false};
    bool requestNextBoiler{false};
    bool reducedAvailability{false};
    bool chimneySweep{false};
    bool operator==(const StatusBOC&) const = default;
    using Layout = DptFields<StatusBOC, Field<&StatusBOC::boilerTemperature, 16>,
                             Field<&StatusBOC::relativePower, 8, 0, 100>, Reserved<4>, Flag<&StatusBOC::chimneySweep>,
                             Flag<&StatusBOC::reducedAvailability>, Flag<&StatusBOC::requestNextBoiler>,
                             Flag<&StatusBOC::requestNextStage>, Flag<&StatusBOC::stage2Enabled>,
                             Flag<&StatusBOC::stage1Enabled>, Flag<&StatusBOC::noHeatAvailable>,
                             Flag<&StatusBOC::permanentlyOff>, Flag<&StatusBOC::summerMode>, Flag<&StatusBOC::fault>,
                             Flag<&StatusBOC::relativePowerValid>, Flag<&StatusBOC::boilerTemperatureValid>>;
};

struct StatusCC {
    HVACTemperature chillerTemperature{};
    uint8_t relativePower{0};  ///< 0…100 %
    bool chillerTemperatureValid{false};
    bool relativePowerValid{false};
    bool running{false};
    bool fault{false};
    bool permanentlyOff{false};
    bool requestNextStage{false};
    bool requestNextChiller{false};
    bool reducedAvailability{false};
    bool operator==(const StatusCC&) const = default;
    using Layout = DptFields<StatusCC, Field<&StatusCC::chillerTemperature, 16>, Field<&StatusCC::relativePower, 8, 0, 100>,
                             Reserved<8>, Flag<&StatusCC::reducedAvailability>, Flag<&StatusCC::requestNextChiller>,
                             Flag<&StatusCC::requestNextStage>, Flag<&StatusCC::permanentlyOff>, Flag<&StatusCC::fault>,
                             Flag<&StatusCC::running>, Flag<&StatusCC::relativePowerValid>,
                             Flag<&StatusCC::chillerTemperatureValid>>;
};

struct SpecHeatProd {
    uint16_t nominalPowerKW{0};
    uint8_t baseStageLimit{100};  ///< 0…100 %
    BurnerType burnerType{BurnerType::None};
    bool oil{false};
    bool gas{false};
    bool solidState{false};
    bool operator==(const SpecHeatProd&) const = default;
    using Layout = DptFields<SpecHeatProd, Field<&SpecHeatProd::nominalPowerKW, 16>,
                             Field<&SpecHeatProd::baseStageLimit, 8, 0, 100>, Field<&SpecHeatProd::burnerType, 8, 0, 3>,
                             Reserved<5>, Flag<&SpecHeatProd::solidState>, Flag<&SpecHeatProd::gas>,
                             Flag<&SpecHeatProd::oil>>;
};

struct Version {
    uint8_t magic{0};     ///< 0…31
    uint8_t version{0};   ///< 0…31
    uint8_t revision{0};  ///< 0…63
    bool operator==(const Version&) const = default;
    using Layout = DptFields<Version, Field<&Version::magic, 5>, Field<&Version::version, 5>, Field<&Version::revision, 6>>;
};

struct AlarmInfo {
    uint8_t logNumber{0};
    Priority priority{Priority::Void};
    ApplicationArea applicationArea{ApplicationArea::NoFault};
    uint8_t errorClass{0};  ///< ErrorClassSystem or ErrorClassHVAC, by the application area
    bool acknowledgeSupported{false};
    bool timeStampSupported{false};
    bool alarmTextSupported{false};
    bool errorCodeSupported{false};
    bool inAlarm{false};
    bool unacknowledged{false};
    bool locked{false};
    bool operator==(const AlarmInfo&) const = default;
    using Layout = DptFields<AlarmInfo, Field<&AlarmInfo::logNumber, 8>, Field<&AlarmInfo::priority, 8, 0, 3>,
                             Field<&AlarmInfo::applicationArea, 8, 0, 50>, Code<&AlarmInfo::errorClass, 8>, Reserved<4>,
                             Flag<&AlarmInfo::errorCodeSupported>, Flag<&AlarmInfo::alarmTextSupported>,
                             Flag<&AlarmInfo::timeStampSupported>, Flag<&AlarmInfo::acknowledgeSupported>, Reserved<5>,
                             Flag<&AlarmInfo::locked>, Flag<&AlarmInfo::unacknowledged>, Flag<&AlarmInfo::inAlarm>>;
};

struct TempHVACAbsNext {
    uint16_t delayMinutes{0};  ///< 0 = there is no next temperature
    HVACTemperature temperature{};
    bool operator==(const TempHVACAbsNext&) const = default;
    using Layout = DptFields<TempHVACAbsNext, Field<&TempHVACAbsNext::delayMinutes, 16>,
                             Field<&TempHVACAbsNext::temperature, 16>>;
};

struct SerNum {
    uint16_t manufacturer{0};
    uint32_t number{0};
    bool operator==(const SerNum&) const = default;
    using Layout = DptFields<SerNum, Code<&SerNum::manufacturer, 16>, Field<&SerNum::number, 32>>;
};

/// 222: setpoints in °C, or shifts of them in K; NaN is "invalid data".
struct RoomSetpointsF3 {
    float comfort{0.0f};
    float standby{0.0f};
    float economy{0.0f};
    using Layout = DptFields<RoomSetpointsF3, Field<&RoomSetpointsF3::comfort, 16>, Field<&RoomSetpointsF3::standby, 16>,
                             Field<&RoomSetpointsF3::economy, 16>>;
};

/// 275: as 222, with the building protection setpoint.
struct RoomSetpointsF4 {
    float comfort{0.0f};
    float standby{0.0f};
    float economy{0.0f};
    float buildingProtection{0.0f};
    using Layout = DptFields<RoomSetpointsF4, Field<&RoomSetpointsF4::comfort, 16>, Field<&RoomSetpointsF4::standby, 16>,
                             Field<&RoomSetpointsF4::economy, 16>, Field<&RoomSetpointsF4::buildingProtection, 16>>;
};

struct EnergyDemAir {
    int8_t demand{0};  ///< −100 % = full heating … 100 % = full cooling
    HVACContrMode controllerMode{HVACContrMode::Auto};
    HVACEmergMode emergencyMode{HVACEmergMode::Normal};
    bool operator==(const EnergyDemAir&) const = default;
    using Layout = DptFields<EnergyDemAir, Field<&EnergyDemAir::demand, 8, -100, 100>,
                             Field<&EnergyDemAir::controllerMode, 8, 0, 20>, Field<&EnergyDemAir::emergencyMode, 8, 0, 5>>;
};

struct TempSupplyAirSetpSet {
    HVACTemperature cooling{};
    HVACTemperature heating{};
    HVACContrMode controllerMode{HVACContrMode::Auto};
    HVACEmergMode emergencyMode{HVACEmergMode::Normal};
    bool operator==(const TempSupplyAirSetpSet&) const = default;
    using Layout = DptFields<TempSupplyAirSetpSet, Field<&TempSupplyAirSetpSet::cooling, 16>,
                             Field<&TempSupplyAirSetpSet::heating, 16>,
                             Field<&TempSupplyAirSetpSet::controllerMode, 8, 0, 20>,
                             Field<&TempSupplyAirSetpSet::emergencyMode, 8, 0, 5>>;
};

// ─── DPT 225 … 239 ───────────────────────────────────────────────────────────

/// 225.001: a speed, @p percent in @p timePeriod.
struct ScalingSpeed {
    TimePeriod100Ms timePeriod{};
    Scaling percent{};
    bool operator==(const ScalingSpeed&) const = default;
    using Layout = DptFields<ScalingSpeed, Field<&ScalingSpeed::timePeriod, 16>, Field<&ScalingSpeed::percent, 8>>;
};

/// 225.002: the time of one step of 1/255, up to @p percent.
struct ScalingStepTime {
    uint16_t timePeriodMs{0};
    Scaling percent{};
    bool operator==(const ScalingStepTime&) const = default;
    using Layout = DptFields<ScalingStepTime, Field<&ScalingStepTime::timePeriodMs, 16>,
                             Field<&ScalingStepTime::percent, 8>>;
};

/// 225.003: both 0 = the next tariff is not known.
struct TariffNext {
    uint16_t delayMinutes{0};
    uint8_t tariff{0};  ///< 0…254
    bool operator==(const TariffNext&) const = default;
    using Layout = DptFields<TariffNext, Field<&TariffNext::delayMinutes, 16>, Field<&TariffNext::tariff, 8, 0, 254>>;
};

struct MeteringValue {
    int32_t count{0};
    uint8_t valueInformation{0};  ///< Unit and step of the count, as an M-Bus VIF (03/07/02 §3.45)
    StatusCommand z{};
    bool operator==(const MeteringValue&) const = default;
    using Layout = DptFields<MeteringValue, Field<&MeteringValue::count, 32>, Code<&MeteringValue::valueInformation, 8>,
                             FieldAs<'Z', Nested<&MeteringValue::z, StatusCommand::Layout>>>;
};

struct MBusAddress {
    uint16_t manufacturer{0};
    uint32_t identification{0};
    uint8_t version{0};
    uint8_t medium{0};  ///< As EN 13757-3
    bool operator==(const MBusAddress&) const = default;
    using Layout = DptFields<MBusAddress, Field<&MBusAddress::manufacturer, 16>, Field<&MBusAddress::identification, 32>,
                             Field<&MBusAddress::version, 8>, Code<&MBusAddress::medium, 8>>;
};

struct LocaleASCII {
    Text<2> language{};  ///< ISO 639-1, "en"
    Text<2> region{};    ///< ISO 3166-1, "GB"; "ZZ" = none
    bool operator==(const LocaleASCII&) const = default;
    using Layout = DptFields<LocaleASCII, TextField<&LocaleASCII::language, 2, true>, TextField<&LocaleASCII::region, 2, true>>;
};

struct ColourRGB {
    uint8_t red{0};
    uint8_t green{0};
    uint8_t blue{0};
    bool operator==(const ColourRGB&) const = default;
    using Layout = DptFields<ColourRGB, Field<&ColourRGB::red, 8>, Field<&ColourRGB::green, 8>, Field<&ColourRGB::blue, 8>>;
};

struct ColourHSV {
    Angle hue{};
    Scaling saturation{};
    Scaling brightness{};
    bool operator==(const ColourHSV&) const = default;
    using Layout = DptFields<ColourHSV, Field<&ColourHSV::hue, 8>, Field<&ColourHSV::saturation, 8>,
                             Field<&ColourHSV::brightness, 8>>;
};

struct TariffActiveEnergy {
    int32_t energyWh{0};
    uint8_t tariff{0};  ///< 0…254
    bool energyValid{true};
    bool tariffValid{true};
    bool operator==(const TariffActiveEnergy&) const = default;
    using Layout = DptFields<TariffActiveEnergy, Field<&TariffActiveEnergy::energyWh, 32>,
                             Field<&TariffActiveEnergy::tariff, 8, 0, 254>, Reserved<6>,
                             InvertedFlag<&TariffActiveEnergy::energyValid>,
                             InvertedFlag<&TariffActiveEnergy::tariffValid>>;
};

struct PrioritisedModeControl {
    bool deactivate{false};  ///< This priority level; the mode has no meaning then
    uint8_t priority{0};     ///< 0…7, 7 the highest
    uint8_t mode{0};         ///< 0…15, 0 = normal
    bool operator==(const PrioritisedModeControl&) const = default;
    using Layout = DptFields<PrioritisedModeControl, Flag<&PrioritisedModeControl::deactivate>,
                             Code<&PrioritisedModeControl::priority, 3>, Code<&PrioritisedModeControl::mode, 4>>;
};

struct DALIControlGearDiagnostic {
    bool converterError{false};
    bool ballastFailure{false};
    bool lampFailure{false};
    bool read{false};          ///< A request; else a response or a report
    bool groupAddress{false};  ///< The address is a group's
    uint8_t address{0};        ///< 0…63, a group's 0…15
    bool operator==(const DALIControlGearDiagnostic&) const = default;
    bool normalise() { return !groupAddress || address <= 15u; }
    using Layout = DptFields<DALIControlGearDiagnostic, Reserved<5>, Flag<&DALIControlGearDiagnostic::converterError>,
                             Flag<&DALIControlGearDiagnostic::ballastFailure>,
                             Flag<&DALIControlGearDiagnostic::lampFailure>, Flag<&DALIControlGearDiagnostic::read>,
                             Flag<&DALIControlGearDiagnostic::groupAddress>,
                             Field<&DALIControlGearDiagnostic::address, 6>>;
};

struct SceneConfig {
    uint8_t scene{0};           ///< 0…63
    bool active{true};
    bool storageEnabled{true};  ///< The scene may be learnt
    bool operator==(const SceneConfig&) const = default;
    using Layout = DptFields<SceneConfig, InvertedFlag<&SceneConfig::storageEnabled>, InvertedFlag<&SceneConfig::active>,
                             Field<&SceneConfig::scene, 6>>;
};

struct DALIDiagnostics {
    bool ballastFailure{false};
    bool lampFailure{false};
    uint8_t address{0};  ///< 0…63
    bool operator==(const DALIDiagnostics&) const = default;
    using Layout = DptFields<DALIDiagnostics, Flag<&DALIDiagnostics::ballastFailure>, Flag<&DALIDiagnostics::lampFailure>,
                             Field<&DALIDiagnostics::address, 6>>;
};

struct FlaggedScaling {
    Scaling value{};
    bool channelActive{false};
    bool operator==(const FlaggedScaling&) const = default;
    using Layout = DptFields<FlaggedScaling, Field<&FlaggedScaling::value, 8>, Reserved<7>,
                             Flag<&FlaggedScaling::channelActive>>;
};

// ─── DPT 240, 241: shutters and blinds ───────────────────────────────────────

struct CombinedPosition {
    Scaling height{};
    Scaling slats{};
    bool heightValid{false};
    bool slatsValid{false};
    bool operator==(const CombinedPosition&) const = default;
    using Layout = DptFields<CombinedPosition, Field<&CombinedPosition::height, 8>, Field<&CombinedPosition::slats, 8>,
                             Reserved<6>, Flag<&CombinedPosition::slatsValid>, Flag<&CombinedPosition::heightValid>>;
};

struct StatusSAB {
    Scaling height{};
    Scaling slats{};
    bool upperEndPosition{false};
    bool lowerEndPosition{false};
    bool lowerPredefinedPosition{false};
    bool targetReached{false};  ///< Else the drive is moving
    bool targetHeightRestricted{false};
    bool targetSlatsRestricted{false};
    bool weatherAlarm{false};
    bool forced{false};
    bool locked{false};
    bool localOverride{false};
    bool failure{false};
    bool heightValid{false};
    bool slatsValid{false};
    bool operator==(const StatusSAB&) const = default;
    using Layout = DptFields<StatusSAB, Field<&StatusSAB::height, 8>, Field<&StatusSAB::slats, 8>,
                             Flag<&StatusSAB::slatsValid>, Flag<&StatusSAB::heightValid>, Reserved<3>,
                             Flag<&StatusSAB::failure>, Flag<&StatusSAB::localOverride>, Flag<&StatusSAB::locked>,
                             Flag<&StatusSAB::forced>, Flag<&StatusSAB::weatherAlarm>,
                             Flag<&StatusSAB::targetSlatsRestricted>, Flag<&StatusSAB::targetHeightRestricted>,
                             Flag<&StatusSAB::targetReached>, Flag<&StatusSAB::lowerPredefinedPosition>,
                             Flag<&StatusSAB::lowerEndPosition>, Flag<&StatusSAB::upperEndPosition>>;
};

// ─── DPT 242 … 254, 272, 287, 288: lighting ──────────────────────────────────

struct ColourXyY {
    Chromaticity x{};
    Chromaticity y{};
    Scaling brightness{};
    bool colourValid{false};
    bool brightnessValid{false};
    bool operator==(const ColourXyY&) const = default;
    using Layout = DptFields<ColourXyY, Field<&ColourXyY::x, 16>, Field<&ColourXyY::y, 16>, Field<&ColourXyY::brightness, 8>,
                             Reserved<6>, Flag<&ColourXyY::colourValid>, Flag<&ColourXyY::brightnessValid>>;
};

/// The standard draws the octets of x and y in one order and lists them in the
/// other; this is the order of the list, and of DPT 242.
struct ColourTransitionXyY {
    TimePeriod100Ms timePeriod{};
    Chromaticity x{};
    Chromaticity y{};
    Scaling brightness{};
    bool colourValid{false};
    bool brightnessValid{false};
    bool operator==(const ColourTransitionXyY&) const = default;
    using Layout = DptFields<ColourTransitionXyY, Field<&ColourTransitionXyY::timePeriod, 16>,
                             Field<&ColourTransitionXyY::x, 16>, Field<&ColourTransitionXyY::y, 16>,
                             Field<&ColourTransitionXyY::brightness, 8>, Reserved<6>,
                             Flag<&ColourTransitionXyY::colourValid>, Flag<&ColourTransitionXyY::brightnessValid>>;
};

/// 244 … 248, 272: converters of emergency lights (DALI).
struct ConverterStatus {
    enum class Mode : uint8_t {
        Unknown = 0,
        Normal,
        Inhibit,
        HardwiredInhibit,
        Rest,
        Emergency,
        ExtendedEmergency,
        FunctionTest,
        DurationTest,
        PartialDurationTest,
    };
    enum class Test : uint8_t { Unknown = 0, NotPending, Pending };
    enum class Failure : uint8_t { Unknown = 0, NotDetected, Detected };

    Mode mode{Mode::Unknown};
    bool hardwiredInhibitActive{false};
    bool hardwiredSwitchOn{false};
    Test functionTest{Test::Unknown};
    Test durationTest{Test::Unknown};
    Test partialDurationTest{Test::Unknown};
    Failure failure{Failure::Unknown};
    bool operator==(const ConverterStatus&) const = default;
    using Layout = DptFields<ConverterStatus, Field<&ConverterStatus::mode, 4, 0, 9>, Reserved<2>,
                             Flag<&ConverterStatus::hardwiredSwitchOn>, Flag<&ConverterStatus::hardwiredInhibitActive>,
                             Field<&ConverterStatus::functionTest, 2, 0, 2>, Field<&ConverterStatus::durationTest, 2, 0, 2>,
                             Field<&ConverterStatus::partialDurationTest, 2, 0, 2>,
                             Field<&ConverterStatus::failure, 2, 0, 2>>;
};

struct ConverterTestResult {
    enum class Result : uint8_t {
        Unknown = 0,
        PassedInTime,
        PassedMaxDelayExceeded,
        FailedInTime,
        FailedMaxDelayExceeded,
        StoppedManually,
    };
    enum class Start : uint8_t { Unknown = 0, Automatic, ByGateway };

    Result functionTest{Result::Unknown};
    Result durationTest{Result::Unknown};
    Result partialDurationTest{Result::Unknown};
    Start functionTestStart{Start::Unknown};
    Start durationTestStart{Start::Unknown};
    Start partialDurationTestStart{Start::Unknown};
    uint16_t dischargeMinutes{0};       ///< Of the last duration test; 510 = 510 or longer
    uint8_t batteryChargeLevel{255};    ///< After the last partial duration test; 254 = full, 255 = unknown
    bool operator==(const ConverterTestResult&) const = default;
    using Layout =
        DptFields<ConverterTestResult, Field<&ConverterTestResult::functionTest, 4, 0, 5>,
                  Field<&ConverterTestResult::durationTest, 4, 0, 5>,
                  Field<&ConverterTestResult::partialDurationTest, 4, 0, 5>, Reserved<4>,
                  Field<&ConverterTestResult::functionTestStart, 2, 0, 2>,
                  Field<&ConverterTestResult::durationTestStart, 2, 0, 2>,
                  Field<&ConverterTestResult::partialDurationTestStart, 2, 0, 2>, Reserved<2>,
                  Field<&ConverterTestResult::dischargeMinutes, 16, 0, 510>,
                  Field<&ConverterTestResult::batteryChargeLevel, 8>>;
};

struct BatteryInfo {
    bool failure{false};
    bool durationFailure{false};
    bool fullyCharged{false};
    uint8_t chargeLevel{255};  ///< 0 = deep discharge … 254 = full, 255 = unknown
    bool operator==(const BatteryInfo&) const = default;
    using Layout = DptFields<BatteryInfo, Reserved<5>, Flag<&BatteryInfo::fullyCharged>, Flag<&BatteryInfo::durationFailure>,
                             Flag<&BatteryInfo::failure>, Field<&BatteryInfo::chargeLevel, 8>>;
};

struct ConverterTestInfo {
    DateTime lastTestStart{};
    uint16_t testIntervalHours{0};    ///< Of the automatic test; 0 = none
    uint16_t lastTestSeconds{0};
    bool operator==(const ConverterTestInfo&) const = default;
    using Layout = DptFields<ConverterTestInfo, Nested<&ConverterTestInfo::lastTestStart, DateTime::Layout>,
                             Field<&ConverterTestInfo::testIntervalHours, 16>,
                             Field<&ConverterTestInfo::lastTestSeconds, 16>>;
};

/// Whether the information about a converter holds.
enum class ConverterInfoValid : uint8_t { NoConverter = 0, Valid, Invalid };

struct ConverterInfoFix {
    ConverterInfoValid valid{ConverterInfoValid::NoConverter};
    uint8_t emergencyMinLevel{255};  ///< 255 = unknown, here and below
    uint8_t emergencyMaxLevel{255};
    uint8_t ratedDuration{255};      ///< As DALI command 249
    bool integralEmergency{false};
    bool maintained{false};
    bool switchedMaintained{false};
    bool autoTest{false};
    bool adjustableEmergencyLevel{false};
    bool hardwiredInhibit{false};
    bool physicalSelection{false};
    bool relightInRestMode{false};
    bool operator==(const ConverterInfoFix&) const = default;
    using Layout =
        DptFields<ConverterInfoFix, Field<&ConverterInfoFix::valid, 8, 0, 2>, Field<&ConverterInfoFix::emergencyMinLevel, 8>,
                  Field<&ConverterInfoFix::emergencyMaxLevel, 8>, Field<&ConverterInfoFix::ratedDuration, 8>,
                  Flag<&ConverterInfoFix::relightInRestMode>, Flag<&ConverterInfoFix::physicalSelection>,
                  Flag<&ConverterInfoFix::hardwiredInhibit>, Flag<&ConverterInfoFix::adjustableEmergencyLevel>,
                  Flag<&ConverterInfoFix::autoTest>, Flag<&ConverterInfoFix::switchedMaintained>,
                  Flag<&ConverterInfoFix::maintained>, Flag<&ConverterInfoFix::integralEmergency>>;
};

struct ConverterInfo {
    ConverterInfoValid valid{ConverterInfoValid::NoConverter};
    uint16_t emergencyHours{0};  ///< The lamp's time on the battery
    uint16_t operationHours{0};  ///< The lamp's time in total
    uint8_t emergencyLevel{255}; ///< 255 = unknown
    uint8_t shortAddress{0};     ///< DALI, 0…63
    bool operator==(const ConverterInfo&) const = default;
    using Layout = DptFields<ConverterInfo, Field<&ConverterInfo::valid, 8, 0, 2>, Field<&ConverterInfo::emergencyHours, 16>,
                             Field<&ConverterInfo::operationHours, 16>, Field<&ConverterInfo::emergencyLevel, 8>,
                             Field<&ConverterInfo::shortAddress, 8, 0, 63>>;
};

struct BrightnessColourTemperatureTransition {
    TimePeriod100Ms timePeriod{};
    uint16_t colourTemperature{0};  ///< K
    Scaling brightness{};
    bool timePeriodValid{false};
    bool colourTemperatureValid{false};
    bool brightnessValid{false};
    bool operator==(const BrightnessColourTemperatureTransition&) const = default;
    using Layout = DptFields<BrightnessColourTemperatureTransition,
                             Field<&BrightnessColourTemperatureTransition::timePeriod, 16>,
                             Field<&BrightnessColourTemperatureTransition::colourTemperature, 16>,
                             Field<&BrightnessColourTemperatureTransition::brightness, 8>, Reserved<5>,
                             Flag<&BrightnessColourTemperatureTransition::timePeriodValid>,
                             Flag<&BrightnessColourTemperatureTransition::colourTemperatureValid>,
                             Flag<&BrightnessColourTemperatureTransition::brightnessValid>>;
};

struct BrightnessColourTemperatureControl {
    ControlledStep colourTemperature{};
    ControlledStep brightness{};
    bool colourTemperatureValid{false};
    bool brightnessValid{false};
    bool operator==(const BrightnessColourTemperatureControl&) const = default;
    using Layout = DptFields<BrightnessColourTemperatureControl,
                             Nested<&BrightnessColourTemperatureControl::colourTemperature, ControlledStep::OctetLayout>,
                             Nested<&BrightnessColourTemperatureControl::brightness, ControlledStep::OctetLayout>,
                             Reserved<6>, Flag<&BrightnessColourTemperatureControl::colourTemperatureValid>,
                             Flag<&BrightnessColourTemperatureControl::brightnessValid>>;
};

struct ColourRGBW {
    Scaling red{};
    Scaling green{};
    Scaling blue{};
    Scaling white{};
    bool redValid{false};
    bool greenValid{false};
    bool blueValid{false};
    bool whiteValid{false};
    bool operator==(const ColourRGBW&) const = default;
    using Layout = DptFields<ColourRGBW, Field<&ColourRGBW::red, 8>, Field<&ColourRGBW::green, 8>,
                             Field<&ColourRGBW::blue, 8>, Field<&ColourRGBW::white, 8>, Reserved<8>, Reserved<4>,
                             Flag<&ColourRGBW::redValid>, Flag<&ColourRGBW::greenValid>, Flag<&ColourRGBW::blueValid>,
                             Flag<&ColourRGBW::whiteValid>>;
};

struct ColourHSVW {
    Angle hue{};
    Scaling saturation{};
    Scaling brightness{};
    Scaling white{};
    bool hueValid{false};
    bool saturationValid{false};
    bool brightnessValid{false};
    bool whiteValid{false};
    bool operator==(const ColourHSVW&) const = default;
    using Layout = DptFields<ColourHSVW, Field<&ColourHSVW::hue, 8>, Field<&ColourHSVW::saturation, 8>,
                             Field<&ColourHSVW::brightness, 8>, Field<&ColourHSVW::white, 8>, Reserved<8>, Reserved<4>,
                             Flag<&ColourHSVW::hueValid>, Flag<&ColourHSVW::saturationValid>,
                             Flag<&ColourHSVW::brightnessValid>, Flag<&ColourHSVW::whiteValid>>;
};

struct RelativeControlRGBW {
    ControlledStep red{};
    ControlledStep green{};
    ControlledStep blue{};
    ControlledStep white{};
    bool redValid{false};
    bool greenValid{false};
    bool blueValid{false};
    bool whiteValid{false};
    bool operator==(const RelativeControlRGBW&) const = default;
    using Layout = DptFields<RelativeControlRGBW, Nested<&RelativeControlRGBW::red, ControlledStep::OctetLayout>,
                             Nested<&RelativeControlRGBW::green, ControlledStep::OctetLayout>,
                             Nested<&RelativeControlRGBW::blue, ControlledStep::OctetLayout>,
                             Nested<&RelativeControlRGBW::white, ControlledStep::OctetLayout>, Reserved<4>,
                             Flag<&RelativeControlRGBW::redValid>, Flag<&RelativeControlRGBW::greenValid>,
                             Flag<&RelativeControlRGBW::blueValid>, Flag<&RelativeControlRGBW::whiteValid>>;
};

struct RelativeControlHSVW {
    ControlledStep hue{};
    ControlledStep saturation{};
    ControlledStep brightness{};
    ControlledStep white{};
    bool hueValid{false};
    bool saturationValid{false};
    bool brightnessValid{false};
    bool whiteValid{false};
    bool operator==(const RelativeControlHSVW&) const = default;
    using Layout = DptFields<RelativeControlHSVW, Nested<&RelativeControlHSVW::hue, ControlledStep::OctetLayout>,
                             Nested<&RelativeControlHSVW::saturation, ControlledStep::OctetLayout>,
                             Nested<&RelativeControlHSVW::brightness, ControlledStep::OctetLayout>,
                             Nested<&RelativeControlHSVW::white, ControlledStep::OctetLayout>, Reserved<4>,
                             Flag<&RelativeControlHSVW::hueValid>, Flag<&RelativeControlHSVW::saturationValid>,
                             Flag<&RelativeControlHSVW::brightnessValid>, Flag<&RelativeControlHSVW::whiteValid>>;
};

struct RelativeControlXyY {
    ControlledStep saturation{};  ///< control = away from the white point
    ControlledStep colour{};      ///< control = longer wave length
    ControlledStep brightness{};
    bool saturationValid{false};
    bool colourValid{false};
    bool brightnessValid{false};
    bool operator==(const RelativeControlXyY&) const = default;
    using Layout = DptFields<RelativeControlXyY, Nested<&RelativeControlXyY::saturation, ControlledStep::OctetLayout>,
                             Nested<&RelativeControlXyY::colour, ControlledStep::OctetLayout>,
                             Nested<&RelativeControlXyY::brightness, ControlledStep::OctetLayout>, Reserved<5>,
                             Flag<&RelativeControlXyY::saturationValid>, Flag<&RelativeControlXyY::colourValid>,
                             Flag<&RelativeControlXyY::brightnessValid>>;
};

struct RelativeControlRGB {
    ControlledStep red{};
    ControlledStep green{};
    ControlledStep blue{};
    bool operator==(const RelativeControlRGB&) const = default;
    using Layout = DptFields<RelativeControlRGB, Nested<&RelativeControlRGB::red, ControlledStep::OctetLayout>,
                             Nested<&RelativeControlRGB::green, ControlledStep::OctetLayout>,
                             Nested<&RelativeControlRGB::blue, ControlledStep::OctetLayout>>;
};

struct RelativeControlHSV {
    ControlledStep hue{};
    ControlledStep saturation{};
    ControlledStep brightness{};
    bool operator==(const RelativeControlHSV&) const = default;
    using Layout = DptFields<RelativeControlHSV, Nested<&RelativeControlHSV::hue, ControlledStep::OctetLayout>,
                             Nested<&RelativeControlHSV::saturation, ControlledStep::OctetLayout>,
                             Nested<&RelativeControlHSV::brightness, ControlledStep::OctetLayout>>;
};

struct ColourRGBColourTemperatureTransition {
    TimePeriod100Ms timePeriod{};
    uint16_t colourTemperature{0};  ///< K
    Scaling red{};
    Scaling green{};
    Scaling blue{};
    bool timePeriodValid{false};
    bool colourTemperatureValid{false};
    bool redValid{false};
    bool greenValid{false};
    bool blueValid{false};
    bool operator==(const ColourRGBColourTemperatureTransition&) const = default;
    using Layout = DptFields<ColourRGBColourTemperatureTransition,
                             Field<&ColourRGBColourTemperatureTransition::timePeriod, 16>,
                             Field<&ColourRGBColourTemperatureTransition::colourTemperature, 16>,
                             Field<&ColourRGBColourTemperatureTransition::red, 8>,
                             Field<&ColourRGBColourTemperatureTransition::green, 8>,
                             Field<&ColourRGBColourTemperatureTransition::blue, 8>, Reserved<3>,
                             Flag<&ColourRGBColourTemperatureTransition::timePeriodValid>,
                             Flag<&ColourRGBColourTemperatureTransition::colourTemperatureValid>,
                             Flag<&ColourRGBColourTemperatureTransition::redValid>,
                             Flag<&ColourRGBColourTemperatureTransition::greenValid>,
                             Flag<&ColourRGBColourTemperatureTransition::blueValid>>;
};

struct BrightnessColourRGBWTransition {
    TimePeriod100Ms timePeriod{};
    Scaling red{};
    Scaling green{};
    Scaling blue{};
    Scaling white{};
    Scaling brightness{};
    bool timePeriodValid{false};
    bool redValid{false};
    bool greenValid{false};
    bool blueValid{false};
    bool whiteValid{false};
    bool brightnessValid{false};
    bool operator==(const BrightnessColourRGBWTransition&) const = default;
    using Layout = DptFields<BrightnessColourRGBWTransition, Field<&BrightnessColourRGBWTransition::timePeriod, 16>,
                             Field<&BrightnessColourRGBWTransition::red, 8>, Field<&BrightnessColourRGBWTransition::green, 8>,
                             Field<&BrightnessColourRGBWTransition::blue, 8>, Field<&BrightnessColourRGBWTransition::white, 8>,
                             Field<&BrightnessColourRGBWTransition::brightness, 8>, Reserved<2>,
                             Flag<&BrightnessColourRGBWTransition::timePeriodValid>,
                             Flag<&BrightnessColourRGBWTransition::redValid>,
                             Flag<&BrightnessColourRGBWTransition::greenValid>,
                             Flag<&BrightnessColourRGBWTransition::blueValid>,
                             Flag<&BrightnessColourRGBWTransition::whiteValid>,
                             Flag<&BrightnessColourRGBWTransition::brightnessValid>>;
};

struct BrightnessColourHSVWTransition {
    TimePeriod100Ms timePeriod{};
    Angle hue{};
    Scaling saturation{};
    Scaling value{};  ///< The V of HSV
    Scaling white{};
    Scaling brightness{};
    bool timePeriodValid{false};
    bool hueValid{false};
    bool saturationValid{false};
    bool valueValid{false};
    bool whiteValid{false};
    bool brightnessValid{false};
    bool operator==(const BrightnessColourHSVWTransition&) const = default;
    using Layout = DptFields<BrightnessColourHSVWTransition, Field<&BrightnessColourHSVWTransition::timePeriod, 16>,
                             Field<&BrightnessColourHSVWTransition::hue, 8>, Field<&BrightnessColourHSVWTransition::saturation, 8>,
                             Field<&BrightnessColourHSVWTransition::value, 8>, Field<&BrightnessColourHSVWTransition::white, 8>,
                             Field<&BrightnessColourHSVWTransition::brightness, 8>, Reserved<2>,
                             Flag<&BrightnessColourHSVWTransition::timePeriodValid>,
                             Flag<&BrightnessColourHSVWTransition::hueValid>,
                             Flag<&BrightnessColourHSVWTransition::saturationValid>,
                             Flag<&BrightnessColourHSVWTransition::valueValid>,
                             Flag<&BrightnessColourHSVWTransition::whiteValid>,
                             Flag<&BrightnessColourHSVWTransition::brightnessValid>>;
};

// ─── DPT 255 … 285 ───────────────────────────────────────────────────────────

struct GeographicalLocation {
    float longitude{0.0f};  ///< Degrees
    float latitude{0.0f};
    using Layout = DptFields<GeographicalLocation, Field<&GeographicalLocation::longitude, 32>,
                             Field<&GeographicalLocation::latitude, 32>>;
};

struct DateTimePeriod {
    DateTime start{};
    DateTime stop{};
    bool operator==(const DateTimePeriod&) const = default;
    using Layout = DptFields<DateTimePeriod, Nested<&DateTimePeriod::start, DateTime::Layout>,
                             Nested<&DateTimePeriod::stop, DateTime::Layout>>;
};

/// DPT 257: a value of each phase.
struct ThreePhases {
    float phase1{0.0f};
    float phase2{0.0f};
    float phase3{0.0f};
    using Layout = DptFields<ThreePhases, Field<&ThreePhases::phase1, 32>, Field<&ThreePhases::phase2, 32>,
                             Field<&ThreePhases::phase3, 32>>;
};

/// DPT 265 … 270: a value and when it was taken.
template <typename T>
struct Stamped {
    DateTime at{};
    T value{};
};

/// The switching of a dry contact in a day profile.
enum class DryContact : uint8_t { NoSwitching = 0, ByTempoConfiguration, Open, Closed };

/// 271.1200: one item of a day profile.
struct TariffDayProfile {
    DayOfWeek day{DayOfWeek::Any};
    uint8_t hour{0};
    uint8_t minute{0};
    uint8_t second{0};
    uint8_t item{0};                 ///< Its number, 0…15
    uint8_t items{0};                ///< How many the profile has, 0…15
    uint8_t tariff{0};               ///< 0…254
    uint8_t dayProfile{0};           ///< 0…63
    DryContact dryContact{DryContact::NoSwitching};
    uint8_t virtualContactsClosed{0};  ///< Bit 0 is contact 1 … bit 6 contact 7
    bool operator==(const TariffDayProfile&) const = default;
    using Layout = DptFields<TariffDayProfile, Field<&TariffDayProfile::day, 3>, Field<&TariffDayProfile::hour, 5, 0, 23>,
                             Reserved<2>, Field<&TariffDayProfile::minute, 6, 0, 59>, Reserved<2>,
                             Field<&TariffDayProfile::second, 6, 0, 59>, Field<&TariffDayProfile::item, 4>,
                             Field<&TariffDayProfile::items, 4>, Field<&TariffDayProfile::tariff, 8, 0, 254>,
                             Field<&TariffDayProfile::dayProfile, 6>, Field<&TariffDayProfile::dryContact, 2>, Reserved<1>,
                             Mask<&TariffDayProfile::virtualContactsClosed, 7>>;
};

/// DPT 273: a weather forecast, for a value in the unit of the sub-type. One
/// whose maximum is below its minimum is ignored.
struct Forecast {
    uint16_t delayMinutes{0};  ///< When it begins to apply
    Scaling probability{};
    float maximum{0.0f};
    float minimum{0.0f};
    bool delayValid{false};
    bool probabilityValid{false};
    bool maximumValid{false};
    bool minimumValid{false};
    bool normalise() { return !maximumValid || !minimumValid || !(maximum < minimum); }
    using Layout = DptFields<Forecast, Reserved<4>, Flag<&Forecast::delayValid>, Flag<&Forecast::probabilityValid>,
                             Flag<&Forecast::maximumValid>, Flag<&Forecast::minimumValid>, Field<&Forecast::delayMinutes, 16>,
                             Field<&Forecast::probability, 8>, Field<&Forecast::maximum, 16>, Field<&Forecast::minimum, 16>>;
};

/// DPT 274.001: as DPT 273, for the direction the wind comes from; 0° = north.
struct ForecastWindDirection {
    uint16_t delayMinutes{0};
    Scaling probability{};
    Angle maximum{};
    Angle minimum{};
    bool delayValid{false};
    bool probabilityValid{false};
    bool maximumValid{false};
    bool minimumValid{false};
    bool operator==(const ForecastWindDirection&) const = default;
    bool normalise() { return !maximumValid || !minimumValid || !(maximum < minimum); }
    using Layout =
        DptFields<ForecastWindDirection, Reserved<4>, Flag<&ForecastWindDirection::delayValid>,
                  Flag<&ForecastWindDirection::probabilityValid>, Flag<&ForecastWindDirection::maximumValid>,
                  Flag<&ForecastWindDirection::minimumValid>, Field<&ForecastWindDirection::delayMinutes, 16>,
                  Field<&ForecastWindDirection::probability, 8>, Field<&ForecastWindDirection::maximum, 8>,
                  Field<&ForecastWindDirection::minimum, 8>>;
};

struct ERLStatus {
    Scaling dutyCycle1{};
    Scaling dutyCycle2{};
    Scaling dutyCycle3{};
    bool dutyCycleAlarm1{false};
    bool dutyCycleAlarm2{false};
    bool dutyCycleAlarm3{false};
    bool updateInProgress{false};
    bool ticAlarm{false};
    bool operator==(const ERLStatus&) const = default;
    using Layout = DptFields<ERLStatus, Field<&ERLStatus::dutyCycle1, 8>, Field<&ERLStatus::dutyCycle2, 8>,
                             Field<&ERLStatus::dutyCycle3, 8>, Reserved<3>, Flag<&ERLStatus::ticAlarm>,
                             Flag<&ERLStatus::updateInProgress>, Flag<&ERLStatus::dutyCycleAlarm3>,
                             Flag<&ERLStatus::dutyCycleAlarm2>, Flag<&ERLStatus::dutyCycleAlarm1>>;
};

/// DPT 277 … 280: @p Count registers of a meter.
template <size_t Count>
struct EnergyRegisters {
    Text<12> meter{};
    std::array<TariffActiveEnergy, Count> registers{};
    bool operator==(const EnergyRegisters&) const = default;
};

/// 285.001: in network byte order.
struct IPv6 {
    std::array<uint8_t, 16> octets{};
    bool operator==(const IPv6&) const = default;
    using Layout = DptFields<IPv6, NestedArray<&IPv6::octets, DptSingle<uint8_t, 8>>>;
};

/// 267.001: UTF-8 text of up to @p Capacity octets and when it was written.
template <size_t Capacity>
struct DateTimeText {
    DateTime at{};
    Text<Capacity> text{};
    bool operator==(const DateTimeText&) const = default;
};

} // namespace value

// ─── Codecs of the templates above ───────────────────────────────────────────

/// A date and time, and a value laid out as @p Codec in whole octets.
template <typename Codec>
struct DptStamped : DptFields<value::Stamped<typename Codec::Value>,
                              Nested<&value::Stamped<typename Codec::Value>::at, value::DateTime::Layout>,
                              Reserved<(8u - Codec::kBits % 8u) % 8u>,
                              Nested<&value::Stamped<typename Codec::Value>::value, Codec>> {};

/// DPT 16: text in @p Octets octets, NULs after its end.
template <unsigned Octets, bool Ascii>
struct DptText {
    static constexpr bool kFloat = false;

private:
    struct Holder { value::Text<Octets> text{}; };
    using Fields = DptFields<Holder, TextField<&Holder::text, Octets, Ascii>>;

public:
    using Value = value::Text<Octets>;
    static constexpr unsigned kBits = Fields::kBits;
    static constexpr DptFormat kFormat = Fields::kFormat;
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data)
    {
        return Fields::encode(Holder{value}, data);
    }
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value)
    {
        Holder holder;
        const auto result = Fields::decode(data, holder);
        if (result.isOk()) {
            value = holder.text;
        }
        return result;
    }
    static bool put(const Value& value, uint8_t* data, unsigned position) { return Fields::put(Holder{value}, data, position); }
    static bool get(const uint8_t* data, unsigned position, Value& value)
    {
        Holder holder;
        const bool ok = Fields::get(data, position, holder);
        value = holder.text;
        return ok;
    }
    static constexpr void notation(dpt_detail::Notation& out) { Fields::notation(out); }
};

/**
 * @brief DPT 24 and 28: text of any length up to @p Octets octets, the NUL that
 *        ends it included. Longer received text is cut.
 */
template <unsigned Octets, bool Utf8>
struct DptVariableText {
    using Value = value::Text<Octets - 1u>;
    static constexpr DptFormat kFormat{Octets * 8u, DptNumeric::VariableText};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data)
    {
        const size_t octets = value.size() + 1u;
        if (data.size() < octets) {
            return util::ErrorCode::BufferTooSmall;
        }
        dpt_detail::putText(data.data(), static_cast<unsigned>(octets), value);
        return octets;
    }
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value)
    {
        if (data.empty()) {
            return util::ErrorCode::SizeMismatch;
        }
        const std::string_view text(reinterpret_cast<const char*>(data.data()),
                                    dpt_detail::textLength(data.data(), static_cast<unsigned>(data.size())));
        value = Utf8 ? Value::utf8(text) : Value(text);
        return util::Result<void>::ok();
    }
};

/// DPT 267: a date and time, then UTF-8 text as in DPT 28; @p Octets in all.
template <unsigned Octets>
struct DptDateTimeText {
    using Value = value::DateTimeText<Octets - 9u>;
    static constexpr DptFormat kFormat{Octets * 8u, DptNumeric::DateTimeText};
    static util::Result<size_t> encode(const Value& value, std::span<uint8_t> data)
    {
        const auto at = value::DateTime::Layout::encode(value.at, data);
        if (at.isError()) {
            return at;
        }
        const auto text = Text::encode(value.text, data.subspan(8));
        return text.isError() ? text : util::Result<size_t>(text.value() + 8u);
    }
    static util::Result<void> decode(std::span<const uint8_t> data, Value& value)
    {
        if (data.size() < 9u) {
            return util::ErrorCode::SizeMismatch;
        }
        Value decoded;
        const auto at = value::DateTime::Layout::decode(data.first(8), decoded.at);
        if (at.isError()) {
            return at;
        }
        (void)Text::decode(data.subspan(8), decoded.text);  // any octets are a text
        value = decoded;
        return at;
    }

private:
    using Text = DptVariableText<Octets - 8u, true>;
};

template <size_t Count>
struct DptEnergyRegisters
    : DptFields<value::EnergyRegisters<Count>, TextField<&value::EnergyRegisters<Count>::meter, 12>,
                NestedArray<&value::EnergyRegisters<Count>::registers, value::TariffActiveEnergy::Layout>> {};

} // namespace application
} // namespace knx
