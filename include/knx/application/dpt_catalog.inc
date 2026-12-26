/*
 * The datapoint type catalogue: every type of 03/07/02 the stack has a codec
 * for, as an X-macro list. A consumer defines
 * KNX_DPT_CATALOG_ENTRY(symbol, mainNumber, subNumber, codecType, shortName,
 * description) and includes this file.
 *
 * An entry is a name for DptType<codecType, mainNumber, subNumber>, so a type
 * that is missing here needs no change of the stack (see dpt.hpp). Sub number 0
 * is the main type in general, for a value no sub-type describes. DPT 20 is an
 * octet whose meaning is the sub-type's, except 20.102; DPT 21 and 22 are sets
 * of bits, bit 0 the least significant.
 */

/* DPT 1 */
KNX_DPT_CATALOG_ENTRY(Bool, 1, 0, Dpt1, "DPT-1", "1-bit value")
KNX_DPT_CATALOG_ENTRY(Switch, 1, 1, Dpt1, "DPT-1.001", "Switch")
KNX_DPT_CATALOG_ENTRY(BoolValue, 1, 2, Dpt1, "DPT-1.002", "DPT_Bool")
KNX_DPT_CATALOG_ENTRY(Enable, 1, 3, Dpt1, "DPT-1.003", "Enable")
KNX_DPT_CATALOG_ENTRY(Ramp, 1, 4, Dpt1, "DPT-1.004", "Ramp")
KNX_DPT_CATALOG_ENTRY(Alarm, 1, 5, Dpt1, "DPT-1.005", "Alarm")
KNX_DPT_CATALOG_ENTRY(BinaryValue, 1, 6, Dpt1, "DPT-1.006", "Binary value")
KNX_DPT_CATALOG_ENTRY(Step, 1, 7, Dpt1, "DPT-1.007", "Step (up/down)")
KNX_DPT_CATALOG_ENTRY(UpDown, 1, 8, Dpt1, "DPT-1.008", "Up/Down")
KNX_DPT_CATALOG_ENTRY(OpenClose, 1, 9, Dpt1, "DPT-1.009", "Open/Close")
KNX_DPT_CATALOG_ENTRY(StartStop, 1, 10, Dpt1, "DPT-1.010", "Start/Stop")
KNX_DPT_CATALOG_ENTRY(State, 1, 11, Dpt1, "DPT-1.011", "State (active/inactive)")
KNX_DPT_CATALOG_ENTRY(Invert, 1, 12, Dpt1, "DPT-1.012", "Invert")
KNX_DPT_CATALOG_ENTRY(DimSendStyle, 1, 13, Dpt1, "DPT-1.013", "DPT_DimSendStyle")
KNX_DPT_CATALOG_ENTRY(InputSource, 1, 14, Dpt1, "DPT-1.014", "DPT_InputSource")
KNX_DPT_CATALOG_ENTRY(Reset, 1, 15, Dpt1, "DPT-1.015", "Reset")
KNX_DPT_CATALOG_ENTRY(AlarmAck, 1, 16, Dpt1, "DPT-1.016", "Acknowledge")
KNX_DPT_CATALOG_ENTRY(Trigger, 1, 17, Dpt1, "DPT-1.017", "Trigger")
KNX_DPT_CATALOG_ENTRY(Occupancy, 1, 18, Dpt1, "DPT-1.018", "Occupancy")
KNX_DPT_CATALOG_ENTRY(WindowDoor, 1, 19, Dpt1, "DPT-1.019", "Window/Door (0=closed, 1=open)")
KNX_DPT_CATALOG_ENTRY(LogicalFunction, 1, 21, Dpt1, "DPT-1.021", "DPT_LogicalFunction")
KNX_DPT_CATALOG_ENTRY(SceneAB, 1, 22, Dpt1, "DPT-1.022", "DPT_Scene_AB")
KNX_DPT_CATALOG_ENTRY(ShutterBlindsMode, 1, 23, Dpt1, "DPT-1.023", "DPT_ShutterBlinds_Mode")
KNX_DPT_CATALOG_ENTRY(DayNight, 1, 24, Dpt1, "DPT-1.024", "DPT_DayNight")
KNX_DPT_CATALOG_ENTRY(HeatCool, 1, 100, Dpt1, "DPT-1.100", "Heat/Cool (0=Cool, 1=Heat)")
KNX_DPT_CATALOG_ENTRY(ConsumerProducer, 1, 1200, Dpt1, "DPT-1.1200", "DPT_ConsumerProducer")
KNX_DPT_CATALOG_ENTRY(EnergyDirection, 1, 1201, Dpt1, "DPT-1.1201", "DPT_EnergyDirection")

/* DPT 2 */
KNX_DPT_CATALOG_ENTRY(Controlled1Bit, 2, 0, Dpt2, "DPT-2", "1-bit controlled value")
KNX_DPT_CATALOG_ENTRY(SwitchControl, 2, 1, Dpt2, "DPT-2.001", "DPT_Switch_Control")
KNX_DPT_CATALOG_ENTRY(BoolControl, 2, 2, Dpt2, "DPT-2.002", "DPT_Bool_Control")
KNX_DPT_CATALOG_ENTRY(EnableControl, 2, 3, Dpt2, "DPT-2.003", "DPT_Enable_Control")
KNX_DPT_CATALOG_ENTRY(RampControl, 2, 4, Dpt2, "DPT-2.004", "DPT_Ramp_Control")
KNX_DPT_CATALOG_ENTRY(AlarmControl, 2, 5, Dpt2, "DPT-2.005", "DPT_Alarm_Control")
KNX_DPT_CATALOG_ENTRY(BinaryValueControl, 2, 6, Dpt2, "DPT-2.006", "DPT_BinaryValue_Control")
KNX_DPT_CATALOG_ENTRY(StepControl, 2, 7, Dpt2, "DPT-2.007", "DPT_Step_Control")
KNX_DPT_CATALOG_ENTRY(Direction1Control, 2, 8, Dpt2, "DPT-2.008", "DPT_Direction1_Control")
KNX_DPT_CATALOG_ENTRY(Direction2Control, 2, 9, Dpt2, "DPT-2.009", "DPT_Direction2_Control")
KNX_DPT_CATALOG_ENTRY(StartControl, 2, 10, Dpt2, "DPT-2.010", "DPT_Start_Control")
KNX_DPT_CATALOG_ENTRY(StateControl, 2, 11, Dpt2, "DPT-2.011", "DPT_State_Control")
KNX_DPT_CATALOG_ENTRY(InvertControl, 2, 12, Dpt2, "DPT-2.012", "DPT_Invert_Control")

/* DPT 3 */
KNX_DPT_CATALOG_ENTRY(Controlled3Bit, 3, 0, Dpt3, "DPT-3", "3-bit controlled value")
KNX_DPT_CATALOG_ENTRY(Dimming, 3, 7, Dpt3, "DPT-3.007", "Dimming control (up/down + step code)")
KNX_DPT_CATALOG_ENTRY(ControlBlinds, 3, 8, Dpt3, "DPT-3.008", "DPT_Control_Blinds")

/* DPT 4 */
KNX_DPT_CATALOG_ENTRY(Character, 4, 0, Dpt4, "DPT-4", "8-bit character")
KNX_DPT_CATALOG_ENTRY(CharASCII, 4, 1, Dpt4, "DPT-4.001", "DPT_Char_ASCII")
KNX_DPT_CATALOG_ENTRY(Char88591, 4, 2, Dpt4, "DPT-4.002", "DPT_Char_8859_1")

/* DPT 5 */
KNX_DPT_CATALOG_ENTRY(Unsigned8, 5, 0, Dpt5, "DPT-5", "8-bit unsigned value")
KNX_DPT_CATALOG_ENTRY(Percent, 5, 1, Dpt5, "DPT-5.001", "Percentage (0..255 = 0..100 %)")
KNX_DPT_CATALOG_ENTRY(AngleUnsigned, 5, 3, Dpt5, "DPT-5.003", "Angle (0..360 in 1.4118° steps)")
KNX_DPT_CATALOG_ENTRY(PercentU8, 5, 4, Dpt5, "DPT-5.004", "DPT_Percent_U8")
KNX_DPT_CATALOG_ENTRY(DecimalFactor, 5, 5, Dpt5, "DPT-5.005", "DPT_DecimalFactor")
KNX_DPT_CATALOG_ENTRY(Tariff, 5, 6, Dpt5, "DPT-5.006", "DPT_Tariff")
KNX_DPT_CATALOG_ENTRY(Level, 5, 10, Dpt5, "DPT-5.010", "Generic 8-bit count / level (0..255)")

/* DPT 6 */
KNX_DPT_CATALOG_ENTRY(Signed8, 6, 0, Dpt6, "DPT-6", "8-bit signed value")
KNX_DPT_CATALOG_ENTRY(PercentV8, 6, 1, Dpt6, "DPT-6.001", "DPT_Percent_V8")
KNX_DPT_CATALOG_ENTRY(CounterPulsesSigned, 6, 10, Dpt6, "DPT-6.010", "Signed counter pulses (setpoint shift steps)")

/* DPT 7 */
KNX_DPT_CATALOG_ENTRY(Unsigned16, 7, 0, Dpt7, "DPT-7", "16-bit unsigned value")
KNX_DPT_CATALOG_ENTRY(Counter16, 7, 1, Dpt7, "DPT-7.001", "Unsigned 16-bit counter")
KNX_DPT_CATALOG_ENTRY(TimeMs16, 7, 2, Dpt7, "DPT-7.002", "Time / period (ms)")
KNX_DPT_CATALOG_ENTRY(TimePeriod10MSec, 7, 3, Dpt7, "DPT-7.003", "DPT_TimePeriod10MSec")
KNX_DPT_CATALOG_ENTRY(TimePeriod100MSec, 7, 4, Dpt7, "DPT-7.004", "DPT_TimePeriod100MSec")
KNX_DPT_CATALOG_ENTRY(TimePeriodSec, 7, 5, Dpt7, "DPT-7.005", "DPT_TimePeriodSec")
KNX_DPT_CATALOG_ENTRY(TimePeriodMin, 7, 6, Dpt7, "DPT-7.006", "DPT_TimePeriodMin")
KNX_DPT_CATALOG_ENTRY(TimePeriodHrs, 7, 7, Dpt7, "DPT-7.007", "DPT_TimePeriodHrs")
KNX_DPT_CATALOG_ENTRY(PropDataType, 7, 10, Dpt7, "DPT-7.010", "DPT_PropDataType")
KNX_DPT_CATALOG_ENTRY(LengthMm, 7, 11, Dpt7, "DPT-7.011", "DPT_Length_mm")
KNX_DPT_CATALOG_ENTRY(UElCurrentmA, 7, 12, Dpt7, "DPT-7.012", "DPT_UElCurrentmA")
KNX_DPT_CATALOG_ENTRY(Brightness, 7, 13, Dpt7, "DPT-7.013", "DPT_Brightness")
KNX_DPT_CATALOG_ENTRY(ColorTemperature, 7, 600, Dpt7, "DPT-7.600", "Absolute colour temperature (K)")

/* DPT 8 */
KNX_DPT_CATALOG_ENTRY(Signed16, 8, 0, Dpt8, "DPT-8", "16-bit signed value")
KNX_DPT_CATALOG_ENTRY(Delta16, 8, 1, Dpt8, "DPT-8.001", "Signed 16-bit delta")
KNX_DPT_CATALOG_ENTRY(DeltaTimeMsec, 8, 2, Dpt8, "DPT-8.002", "DPT_DeltaTimeMsec")
KNX_DPT_CATALOG_ENTRY(DeltaTime10MSec, 8, 3, Dpt8, "DPT-8.003", "DPT_DeltaTime10MSec")
KNX_DPT_CATALOG_ENTRY(DeltaTime100MSec, 8, 4, Dpt8, "DPT-8.004", "DPT_DeltaTime100MSec")
KNX_DPT_CATALOG_ENTRY(DeltaTimeSec, 8, 5, Dpt8, "DPT-8.005", "DPT_DeltaTimeSec")
KNX_DPT_CATALOG_ENTRY(DeltaTimeMin, 8, 6, Dpt8, "DPT-8.006", "DPT_DeltaTimeMin")
KNX_DPT_CATALOG_ENTRY(DeltaTimeHrs, 8, 7, Dpt8, "DPT-8.007", "DPT_DeltaTimeHrs")
KNX_DPT_CATALOG_ENTRY(PercentV16, 8, 10, Dpt8, "DPT-8.010", "DPT_Percent_V16")
KNX_DPT_CATALOG_ENTRY(RotationAngle, 8, 11, Dpt8, "DPT-8.011", "DPT_Rotation_Angle")
KNX_DPT_CATALOG_ENTRY(LengthM, 8, 12, Dpt8, "DPT-8.012", "DPT_Length_m")

/* DPT 9 */
KNX_DPT_CATALOG_ENTRY(Float2Byte, 9, 0, Dpt9, "DPT-9", "2-byte floating point value")
KNX_DPT_CATALOG_ENTRY(Temperature, 9, 1, Dpt9, "DPT-9.001", "Temperature (°C)")
KNX_DPT_CATALOG_ENTRY(TemperatureDelta, 9, 2, Dpt9, "DPT-9.002", "Temperature difference (K)")
KNX_DPT_CATALOG_ENTRY(ValueTempa, 9, 3, Dpt9, "DPT-9.003", "DPT_Value_Tempa")
KNX_DPT_CATALOG_ENTRY(Illuminance, 9, 4, Dpt9, "DPT-9.004", "Illuminance (lux)")
KNX_DPT_CATALOG_ENTRY(WindSpeed, 9, 5, Dpt9, "DPT-9.005", "Wind speed (m/s)")
KNX_DPT_CATALOG_ENTRY(Pressure, 9, 6, Dpt9, "DPT-9.006", "Pressure (Pa)")
KNX_DPT_CATALOG_ENTRY(Humidity, 9, 7, Dpt9, "DPT-9.007", "Relative humidity (%)")
KNX_DPT_CATALOG_ENTRY(CO2, 9, 8, Dpt9, "DPT-9.008", "CO2 / air quality (ppm)")
KNX_DPT_CATALOG_ENTRY(ValueAirFlow, 9, 9, Dpt9, "DPT-9.009", "DPT_Value_AirFlow")
KNX_DPT_CATALOG_ENTRY(TimeSeconds, 9, 10, Dpt9, "DPT-9.010", "Time (s)")
KNX_DPT_CATALOG_ENTRY(ValueTime2, 9, 11, Dpt9, "DPT-9.011", "DPT_Value_Time2")
KNX_DPT_CATALOG_ENTRY(Voltage, 9, 20, Dpt9, "DPT-9.020", "Voltage (mV)")
KNX_DPT_CATALOG_ENTRY(Current, 9, 21, Dpt9, "DPT-9.021", "Current (mA)")
KNX_DPT_CATALOG_ENTRY(PowerDensity, 9, 22, Dpt9, "DPT-9.022", "DPT_PowerDensity")
KNX_DPT_CATALOG_ENTRY(KelvinPerPercent, 9, 23, Dpt9, "DPT-9.023", "DPT_KelvinPerPercent")
KNX_DPT_CATALOG_ENTRY(Power, 9, 24, Dpt9, "DPT-9.024", "Active power (kW)")
KNX_DPT_CATALOG_ENTRY(VolumeFlow, 9, 25, Dpt9, "DPT-9.025", "Volume flow (l/h)")
KNX_DPT_CATALOG_ENTRY(RainAmount, 9, 26, Dpt9, "DPT-9.026", "DPT_Rain_Amount")
KNX_DPT_CATALOG_ENTRY(ValueTempF, 9, 27, Dpt9, "DPT-9.027", "DPT_Value_Temp_F")
KNX_DPT_CATALOG_ENTRY(ValueWspKmh, 9, 28, Dpt9, "DPT-9.028", "DPT_Value_Wsp_kmh")
KNX_DPT_CATALOG_ENTRY(AbsoluteHumidity, 9, 29, Dpt9, "DPT-9.029", "Absolute humidity (g/m³)")
KNX_DPT_CATALOG_ENTRY(ConcentrationMicrogramPerM3, 9, 30, Dpt9, "DPT-9.030", "DPT_Concentration_µgm3")

/* DPT 10 */
KNX_DPT_CATALOG_ENTRY(TimeOfDay, 10, 1, Dpt10, "DPT-10.001", "time of day")

/* DPT 11 */
KNX_DPT_CATALOG_ENTRY(Date, 11, 1, Dpt11, "DPT-11.001", "date")

/* DPT 12 */
KNX_DPT_CATALOG_ENTRY(Unsigned32, 12, 0, Dpt12, "DPT-12", "32-bit unsigned value")
KNX_DPT_CATALOG_ENTRY(Value4Ucount, 12, 1, Dpt12, "DPT-12.001", "DPT_Value_4_Ucount")
KNX_DPT_CATALOG_ENTRY(LongTimePeriodSec, 12, 100, Dpt12, "DPT-12.100", "DPT_LongTimePeriod_Sec")
KNX_DPT_CATALOG_ENTRY(LongTimePeriodMin, 12, 101, Dpt12, "DPT-12.101", "DPT_LongTimePeriod_Min")
KNX_DPT_CATALOG_ENTRY(LongTimePeriodHrs, 12, 102, Dpt12, "DPT-12.102", "DPT_LongTimePeriod_Hrs")
KNX_DPT_CATALOG_ENTRY(VolumeLiquidLitre, 12, 1200, Dpt12, "DPT-12.1200", "DPT_VolumeLiquid_Litre")
KNX_DPT_CATALOG_ENTRY(VolumeM3, 12, 1201, Dpt12, "DPT-12.1201", "DPT_Volume_m3")

/* DPT 13 */
KNX_DPT_CATALOG_ENTRY(Signed32, 13, 0, Dpt13, "DPT-13", "32-bit signed value")
KNX_DPT_CATALOG_ENTRY(Value4Count, 13, 1, Dpt13, "DPT-13.001", "DPT_Value_4_Count")
KNX_DPT_CATALOG_ENTRY(FlowRateM3PerHour, 13, 2, Dpt13, "DPT-13.002", "DPT_FlowRate_m3/h")
KNX_DPT_CATALOG_ENTRY(Energy, 13, 10, Dpt13, "DPT-13.010", "Active electrical energy (Wh)")
KNX_DPT_CATALOG_ENTRY(ApparentEnergy, 13, 11, Dpt13, "DPT-13.011", "DPT_ApparantEnergy")
KNX_DPT_CATALOG_ENTRY(ReactiveEnergy, 13, 12, Dpt13, "DPT-13.012", "DPT_ReactiveEnergy")
KNX_DPT_CATALOG_ENTRY(ActiveEnergyKWh, 13, 13, Dpt13, "DPT-13.013", "DPT_ActiveEnergy_kWh")
KNX_DPT_CATALOG_ENTRY(ApparentEnergyKVAh, 13, 14, Dpt13, "DPT-13.014", "DPT_ApparantEnergy_kVAh")
KNX_DPT_CATALOG_ENTRY(ReactiveEnergyKVARh, 13, 15, Dpt13, "DPT-13.015", "DPT_ReactiveEnergy_kVARh")
KNX_DPT_CATALOG_ENTRY(ActiveEnergyMWh, 13, 16, Dpt13, "DPT-13.016", "DPT_ActiveEnergy_MWh")
KNX_DPT_CATALOG_ENTRY(LongDeltaTimeSec, 13, 100, Dpt13, "DPT-13.100", "DPT_LongDeltaTimeSec")
KNX_DPT_CATALOG_ENTRY(DeltaVolumeLiquidLitre, 13, 1200, Dpt13, "DPT-13.1200", "DPT_DeltaVolumeLiquid_Litre")
KNX_DPT_CATALOG_ENTRY(DeltaVolumeM3, 13, 1201, Dpt13, "DPT-13.1201", "DPT_DeltaVolume_m3")

/* DPT 14 */
KNX_DPT_CATALOG_ENTRY(Float4Byte, 14, 0, Dpt14, "DPT-14", "4-byte floating point value")
KNX_DPT_CATALOG_ENTRY(ValueAccelerationAngular, 14, 1, Dpt14, "DPT-14.001", "DPT_Value_Acceleration_Angular")
KNX_DPT_CATALOG_ENTRY(ValueActivationEnergy, 14, 2, Dpt14, "DPT-14.002", "DPT_Value_Activation_Energy")
KNX_DPT_CATALOG_ENTRY(ValueActivity, 14, 3, Dpt14, "DPT-14.003", "DPT_Value_Activity")
KNX_DPT_CATALOG_ENTRY(ValueMol, 14, 4, Dpt14, "DPT-14.004", "DPT_Value_Mol")
KNX_DPT_CATALOG_ENTRY(ValueAmplitude, 14, 5, Dpt14, "DPT-14.005", "DPT_Value_Amplitude")
KNX_DPT_CATALOG_ENTRY(ValueAngleRad, 14, 6, Dpt14, "DPT-14.006", "DPT_Value_AngleRad")
KNX_DPT_CATALOG_ENTRY(ValueAngleDeg, 14, 7, Dpt14, "DPT-14.007", "DPT_Value_AngleDeg")
KNX_DPT_CATALOG_ENTRY(ValueAngularMomentum, 14, 8, Dpt14, "DPT-14.008", "DPT_Value_Angular_Momentum")
KNX_DPT_CATALOG_ENTRY(ValueAngularVelocity, 14, 9, Dpt14, "DPT-14.009", "DPT_Value_Angular_Velocity")
KNX_DPT_CATALOG_ENTRY(ValueArea, 14, 10, Dpt14, "DPT-14.010", "DPT_Value_Area")
KNX_DPT_CATALOG_ENTRY(ValueCapacitance, 14, 11, Dpt14, "DPT-14.011", "DPT_Value_Capacitance")
KNX_DPT_CATALOG_ENTRY(ValueChargeDensitySurface, 14, 12, Dpt14, "DPT-14.012", "DPT_Value_Charge_DensitySurface")
KNX_DPT_CATALOG_ENTRY(ValueChargeDensityVolume, 14, 13, Dpt14, "DPT-14.013", "DPT_Value_Charge_DensityVolume")
KNX_DPT_CATALOG_ENTRY(ValueCompressibility, 14, 14, Dpt14, "DPT-14.014", "DPT_Value_Compressibility")
KNX_DPT_CATALOG_ENTRY(ValueConductance, 14, 15, Dpt14, "DPT-14.015", "DPT_Value_Conductance")
KNX_DPT_CATALOG_ENTRY(ValueElectricalConductivity, 14, 16, Dpt14, "DPT-14.016", "DPT_Value_Electrical_Conductivity")
KNX_DPT_CATALOG_ENTRY(ValueDensity, 14, 17, Dpt14, "DPT-14.017", "DPT_Value_Density")
KNX_DPT_CATALOG_ENTRY(ValueElectricCharge, 14, 18, Dpt14, "DPT-14.018", "DPT_Value_Electric_Charge")
KNX_DPT_CATALOG_ENTRY(ValueElectricCurrent, 14, 19, Dpt14, "DPT-14.019", "DPT_Value_Electric_Current")
KNX_DPT_CATALOG_ENTRY(ValueElectricCurrentDensity, 14, 20, Dpt14, "DPT-14.020", "DPT_Value_Electric_CurrentDensity")
KNX_DPT_CATALOG_ENTRY(ValueElectricDipoleMoment, 14, 21, Dpt14, "DPT-14.021", "DPT_Value_Electric_DipoleMoment")
KNX_DPT_CATALOG_ENTRY(ValueElectricDisplacement, 14, 22, Dpt14, "DPT-14.022", "DPT_Value_Electric_Displacement")
KNX_DPT_CATALOG_ENTRY(ValueElectricFieldStrength, 14, 23, Dpt14, "DPT-14.023", "DPT_Value_Electric_FieldStrength")
KNX_DPT_CATALOG_ENTRY(ValueElectricFlux, 14, 24, Dpt14, "DPT-14.024", "DPT_Value_Electric_Flux")
KNX_DPT_CATALOG_ENTRY(ValueElectricFluxDensity, 14, 25, Dpt14, "DPT-14.025", "DPT_Value_Electric_FluxDensity")
KNX_DPT_CATALOG_ENTRY(ValueElectricPolarization, 14, 26, Dpt14, "DPT-14.026", "DPT_Value_Electric_Polarization")
KNX_DPT_CATALOG_ENTRY(ValueElectricPotential, 14, 27, Dpt14, "DPT-14.027", "DPT_Value_Electric_Potential")
KNX_DPT_CATALOG_ENTRY(ValueElectricPotentialDifference, 14, 28, Dpt14, "DPT-14.028", "DPT_Value_Electric_PotentialDifference")
KNX_DPT_CATALOG_ENTRY(ValueElectromagneticMoment, 14, 29, Dpt14, "DPT-14.029", "DPT_Value_ElectromagneticMoment")
KNX_DPT_CATALOG_ENTRY(ValueElectromotiveForce, 14, 30, Dpt14, "DPT-14.030", "DPT_Value_Electromotive_Force")
KNX_DPT_CATALOG_ENTRY(ValueEnergy, 14, 31, Dpt14, "DPT-14.031", "DPT_Value_Energy")
KNX_DPT_CATALOG_ENTRY(ValueForce, 14, 32, Dpt14, "DPT-14.032", "DPT_Value_Force")
KNX_DPT_CATALOG_ENTRY(Frequency, 14, 33, Dpt14, "DPT-14.033", "Frequency (Hz)")
KNX_DPT_CATALOG_ENTRY(ValueAngularFrequency, 14, 34, Dpt14, "DPT-14.034", "DPT_Value_Angular_Frequency")
KNX_DPT_CATALOG_ENTRY(ValueHeatCapacity, 14, 35, Dpt14, "DPT-14.035", "DPT_Value_Heat_Capacity")
KNX_DPT_CATALOG_ENTRY(ValueHeatFlowRate, 14, 36, Dpt14, "DPT-14.036", "DPT_Value_Heat_FlowRate")
KNX_DPT_CATALOG_ENTRY(ValueHeatQuantity, 14, 37, Dpt14, "DPT-14.037", "DPT_Value_Heat_Quantity")
KNX_DPT_CATALOG_ENTRY(ValueImpedance, 14, 38, Dpt14, "DPT-14.038", "DPT_Value_Impedance")
KNX_DPT_CATALOG_ENTRY(ValueLength, 14, 39, Dpt14, "DPT-14.039", "DPT_Value_Length")
KNX_DPT_CATALOG_ENTRY(ValueLightQuantity, 14, 40, Dpt14, "DPT-14.040", "DPT_Value_Light_Quantity")
KNX_DPT_CATALOG_ENTRY(ValueLuminance, 14, 41, Dpt14, "DPT-14.041", "DPT_Value_Luminance")
KNX_DPT_CATALOG_ENTRY(ValueLuminousFlux, 14, 42, Dpt14, "DPT-14.042", "DPT_Value_Luminous_Flux")
KNX_DPT_CATALOG_ENTRY(ValueLuminousIntensity, 14, 43, Dpt14, "DPT-14.043", "DPT_Value_Luminous_Intensity")
KNX_DPT_CATALOG_ENTRY(ValueMagneticFieldStrength, 14, 44, Dpt14, "DPT-14.044", "DPT_Value_Magnetic_FieldStrength")
KNX_DPT_CATALOG_ENTRY(ValueMagneticFlux, 14, 45, Dpt14, "DPT-14.045", "DPT_Value_Magnetic_Flux")
KNX_DPT_CATALOG_ENTRY(ValueMagneticFluxDensity, 14, 46, Dpt14, "DPT-14.046", "DPT_Value_Magnetic_FluxDensity")
KNX_DPT_CATALOG_ENTRY(ValueMagneticMoment, 14, 47, Dpt14, "DPT-14.047", "DPT_Value_Magnetic_Moment")
KNX_DPT_CATALOG_ENTRY(ValueMagneticPolarization, 14, 48, Dpt14, "DPT-14.048", "DPT_Value_Magnetic_Polarization")
KNX_DPT_CATALOG_ENTRY(ValueMagnetization, 14, 49, Dpt14, "DPT-14.049", "DPT_Value_Magnetization")
KNX_DPT_CATALOG_ENTRY(ValueMagnetomotiveForce, 14, 50, Dpt14, "DPT-14.050", "DPT_Value_MagnetomotiveForce")
KNX_DPT_CATALOG_ENTRY(ValueMass, 14, 51, Dpt14, "DPT-14.051", "DPT_Value_Mass")
KNX_DPT_CATALOG_ENTRY(ValueMassFlux, 14, 52, Dpt14, "DPT-14.052", "DPT_Value_MassFlux")
KNX_DPT_CATALOG_ENTRY(ValueMomentum, 14, 53, Dpt14, "DPT-14.053", "DPT_Value_Momentum")
KNX_DPT_CATALOG_ENTRY(ValuePhaseAngleRad, 14, 54, Dpt14, "DPT-14.054", "DPT_Value_Phase_AngleRad")
KNX_DPT_CATALOG_ENTRY(ValuePhaseAngleDeg, 14, 55, Dpt14, "DPT-14.055", "DPT_Value_Phase_AngleDeg")
KNX_DPT_CATALOG_ENTRY(ValuePower, 14, 56, Dpt14, "DPT-14.056", "DPT_Value_Power")
KNX_DPT_CATALOG_ENTRY(PowerFactor, 14, 57, Dpt14, "DPT-14.057", "Power factor (cos φ)")
KNX_DPT_CATALOG_ENTRY(ValuePressure, 14, 58, Dpt14, "DPT-14.058", "DPT_Value_Pressure")
KNX_DPT_CATALOG_ENTRY(ValueReactance, 14, 59, Dpt14, "DPT-14.059", "DPT_Value_Reactance")
KNX_DPT_CATALOG_ENTRY(Resistance, 14, 60, Dpt14, "DPT-14.060", "Resistance (Ω)")
KNX_DPT_CATALOG_ENTRY(ValueResistivity, 14, 61, Dpt14, "DPT-14.061", "DPT_Value_Resistivity")
KNX_DPT_CATALOG_ENTRY(ValueSelfInductance, 14, 62, Dpt14, "DPT-14.062", "DPT_Value_SelfInductance")
KNX_DPT_CATALOG_ENTRY(ValueSolidAngle, 14, 63, Dpt14, "DPT-14.063", "DPT_Value_SolidAngle")
KNX_DPT_CATALOG_ENTRY(ValueSoundIntensity, 14, 64, Dpt14, "DPT-14.064", "DPT_Value_Sound_Intensity")
KNX_DPT_CATALOG_ENTRY(ValueSpeed, 14, 65, Dpt14, "DPT-14.065", "DPT_Value_Speed")
KNX_DPT_CATALOG_ENTRY(ValueStress, 14, 66, Dpt14, "DPT-14.066", "DPT_Value_Stress")
KNX_DPT_CATALOG_ENTRY(ValueSurfaceTension, 14, 67, Dpt14, "DPT-14.067", "DPT_Value_Surface_Tension")
KNX_DPT_CATALOG_ENTRY(Float4_Temperature, 14, 68, Dpt14, "DPT-14.068", "High-precision temperature (°C)")
KNX_DPT_CATALOG_ENTRY(ValueAbsoluteTemperature, 14, 69, Dpt14, "DPT-14.069", "DPT_Value_Absolute_Temperature")
KNX_DPT_CATALOG_ENTRY(ValueTemperatureDifference, 14, 70, Dpt14, "DPT-14.070", "DPT_Value_TemperatureDifference")
KNX_DPT_CATALOG_ENTRY(ValueThermalCapacity, 14, 71, Dpt14, "DPT-14.071", "DPT_Value_Thermal_Capacity")
KNX_DPT_CATALOG_ENTRY(ValueThermalConductivity, 14, 72, Dpt14, "DPT-14.072", "DPT_Value_Thermal_Conductivity")
KNX_DPT_CATALOG_ENTRY(ValueThermoelectricPower, 14, 73, Dpt14, "DPT-14.073", "DPT_Value_ThermoelectricPower")
KNX_DPT_CATALOG_ENTRY(ValueTime, 14, 74, Dpt14, "DPT-14.074", "DPT_Value_Time")
KNX_DPT_CATALOG_ENTRY(ValueTorque, 14, 75, Dpt14, "DPT-14.075", "DPT_Value_Torque")
KNX_DPT_CATALOG_ENTRY(ValueVolume, 14, 76, Dpt14, "DPT-14.076", "DPT_Value_Volume")
KNX_DPT_CATALOG_ENTRY(ValueVolumeFlux, 14, 77, Dpt14, "DPT-14.077", "DPT_Value_Volume_Flux")
KNX_DPT_CATALOG_ENTRY(ValueWeight, 14, 78, Dpt14, "DPT-14.078", "DPT_Value_Weight")
KNX_DPT_CATALOG_ENTRY(ValueWork, 14, 79, Dpt14, "DPT-14.079", "DPT_Value_Work")
KNX_DPT_CATALOG_ENTRY(ValueApparentPower, 14, 80, Dpt14, "DPT-14.080", "DPT_Value_ApparentPower")
KNX_DPT_CATALOG_ENTRY(VolumeFluxMeter, 14, 1200, Dpt14, "DPT-14.1200", "DPT_Volume_Flux_Meter")
KNX_DPT_CATALOG_ENTRY(VolumeFluxLs, 14, 1201, Dpt14, "DPT-14.1201", "DPT_Volume_Flux_ls")

/* DPT 15 */
KNX_DPT_CATALOG_ENTRY(AccessControl, 15, 0, Dpt15, "DPT-15", "access control")

/* DPT 16 */
KNX_DPT_CATALOG_ENTRY(String, 16, 0, Dpt16, "DPT-16", "string")
KNX_DPT_CATALOG_ENTRY(Label, 16, 1, Dpt16, "DPT-16.001", "Short label / name")

/* DPT 17 */
KNX_DPT_CATALOG_ENTRY(SceneNumber, 17, 1, Dpt17, "DPT-17.001", "scene number")

/* DPT 18 */
KNX_DPT_CATALOG_ENTRY(SceneControl, 18, 1, Dpt18, "DPT-18.001", "scene control")

/* DPT 19 */
KNX_DPT_CATALOG_ENTRY(DateTime, 19, 1, Dpt19, "DPT-19.001", "date and time")

/* DPT 20 */
KNX_DPT_CATALOG_ENTRY(Enum8, 20, 0, DptEnum8, "DPT-20", "8-bit enumeration")
KNX_DPT_CATALOG_ENTRY(SCLOMode, 20, 1, DptEnum8, "DPT-20.001", "DPT_SCLOMode")
KNX_DPT_CATALOG_ENTRY(BuildingMode, 20, 2, DptEnum8, "DPT-20.002", "DPT_BuildingMode")
KNX_DPT_CATALOG_ENTRY(OccMode, 20, 3, DptEnum8, "DPT-20.003", "DPT_OccMode")
KNX_DPT_CATALOG_ENTRY(Priority, 20, 4, DptEnum8, "DPT-20.004", "DPT_Priority")
KNX_DPT_CATALOG_ENTRY(LightApplicationMode, 20, 5, DptEnum8, "DPT-20.005", "DPT_LightApplicationMode")
KNX_DPT_CATALOG_ENTRY(ApplicationArea, 20, 6, DptEnum8, "DPT-20.006", "DPT_ApplicationArea")
KNX_DPT_CATALOG_ENTRY(AlarmClassType, 20, 7, DptEnum8, "DPT-20.007", "DPT_AlarmClassType")
KNX_DPT_CATALOG_ENTRY(PSUMode, 20, 8, DptEnum8, "DPT-20.008", "DPT_PSUMode")
KNX_DPT_CATALOG_ENTRY(ErrorClassSystem, 20, 11, DptEnum8, "DPT-20.011", "DPT_ErrorClass_System")
KNX_DPT_CATALOG_ENTRY(ErrorClassHVAC, 20, 12, DptEnum8, "DPT-20.012", "DPT_ErrorClass_HVAC")
KNX_DPT_CATALOG_ENTRY(TimeDelay, 20, 13, DptEnum8, "DPT-20.013", "DPT_Time_Delay")
KNX_DPT_CATALOG_ENTRY(BeaufortWindForceScale, 20, 14, DptEnum8, "DPT-20.014", "DPT_Beaufort_Wind_Force_Scale")
KNX_DPT_CATALOG_ENTRY(SensorSelect, 20, 17, DptEnum8, "DPT-20.017", "DPT_SensorSelect")
KNX_DPT_CATALOG_ENTRY(ActuatorConnectType, 20, 20, DptEnum8, "DPT-20.020", "DPT_ActuatorConnectType")
KNX_DPT_CATALOG_ENTRY(CloudCover, 20, 21, DptEnum8, "DPT-20.021", "DPT_Cloud_Cover")
KNX_DPT_CATALOG_ENTRY(PowerReturnMode, 20, 22, DptEnum8, "DPT-20.022", "DPT_PowerReturnMode")
KNX_DPT_CATALOG_ENTRY(FuelType, 20, 100, DptEnum8, "DPT-20.100", "DPT_FuelType")
KNX_DPT_CATALOG_ENTRY(BurnerType, 20, 101, DptEnum8, "DPT-20.101", "DPT_BurnerType")
KNX_DPT_CATALOG_ENTRY(HvacMode, 20, 102, Dpt20, "DPT-20.102", "HVAC mode")
KNX_DPT_CATALOG_ENTRY(HvacDhwMode, 20, 103, DptEnum8, "DPT-20.103", "DHW mode (0=Auto 1=LegioProtect 2=Normal 3=Reduced 4=Off/FrostProtect)")
KNX_DPT_CATALOG_ENTRY(HvacLoadPriority, 20, 104, DptEnum8, "DPT-20.104", "Load priority (0=None 1=ShiftLoadPriority 2=AbsoluteLoadPriority)")
KNX_DPT_CATALOG_ENTRY(HvacContrMode, 20, 105, DptEnum8, "DPT-20.105", "HVAC controller mode (0=Auto 1=Heat 2=MorningWarmup 3=Cool 4=NightPurge 5=Precool 6=Off 7=Test 8=EmergHeat 9=FanOnly 10=FreeCool 11=Ice 12=MaxHeat 13=EconHeatCool 14=Dehumid 15=Calib 16=EmergCool 17=EmergSteam 20=NoDemand)")
KNX_DPT_CATALOG_ENTRY(HvacEmergMode, 20, 106, DptEnum8, "DPT-20.106", "HVAC emergency mode (0=Normal 1=EmergPressure 2=EmergDepressure 3=EmergPurge 4=EmergShutdown 5=EmergFire)")
KNX_DPT_CATALOG_ENTRY(HvacChangeoverMode, 20, 107, DptEnum8, "DPT-20.107", "Heat/cool changeover mode (0=Auto 1=CoolingOnly 2=HeatingOnly)")
KNX_DPT_CATALOG_ENTRY(HvacValveMode, 20, 108, DptEnum8, "DPT-20.108", "Valve mode (1=HeatStageA 2=HeatStageB 3=CoolStageA 4=CoolStageB 5=Heat/Cool changeover)")
KNX_DPT_CATALOG_ENTRY(HvacDamperMode, 20, 109, DptEnum8, "DPT-20.109", "Damper mode (1=FreshAir 2=SupplyAir 3=ExtractAir 4=ExtractAir)")
KNX_DPT_CATALOG_ENTRY(HvacHeaterMode, 20, 110, DptEnum8, "DPT-20.110", "Heater mode (1=HeatStageA On/Off 2=HeatStageA Proportional 3=HeatStageB Proportional)")
KNX_DPT_CATALOG_ENTRY(HvacFanMode, 20, 111, DptEnum8, "DPT-20.111", "Fan mode (0=NotRunning 1=PermanentlyRunning 2=RunningInIntervals)")
KNX_DPT_CATALOG_ENTRY(HvacMasterSlaveMode, 20, 112, DptEnum8, "DPT-20.112", "Master/slave mode (0=Autonomous 1=Master 2=Slave)")
KNX_DPT_CATALOG_ENTRY(HvacStatusRoomSetp, 20, 113, DptEnum8, "DPT-20.113", "Room setpoint status (0=NormalSetpoint 1=AlternativeSetpoint 2=BuildingProtectionSetpoint)")
KNX_DPT_CATALOG_ENTRY(MeteringDeviceType, 20, 114, DptEnum8, "DPT-20.114", "DPT_Metering_DeviceType")
KNX_DPT_CATALOG_ENTRY(HumDehumMode, 20, 115, DptEnum8, "DPT-20.115", "DPT_HumDehumMode")
KNX_DPT_CATALOG_ENTRY(ADAType, 20, 120, DptEnum8, "DPT-20.120", "DPT_ADAType")
KNX_DPT_CATALOG_ENTRY(BackupMode, 20, 121, DptEnum8, "DPT-20.121", "DPT_BackupMode")
KNX_DPT_CATALOG_ENTRY(StartSynchronization, 20, 122, DptEnum8, "DPT-20.122", "DPT_StartSynchronization")
KNX_DPT_CATALOG_ENTRY(BehaviourLockUnlock, 20, 600, DptEnum8, "DPT-20.600", "DPT_Behaviour_Lock_Unlock")
KNX_DPT_CATALOG_ENTRY(BehaviourBusPowerUpDown, 20, 601, DptEnum8, "DPT-20.601", "DPT_Behaviour_Bus_Power_Up_Down")
KNX_DPT_CATALOG_ENTRY(DALIFadeTime, 20, 602, DptEnum8, "DPT-20.602", "DPT_DALI_Fade_Time")
KNX_DPT_CATALOG_ENTRY(BlinkingMode, 20, 603, DptEnum8, "DPT-20.603", "DPT_BlinkingMode")
KNX_DPT_CATALOG_ENTRY(LightControlMode, 20, 604, DptEnum8, "DPT-20.604", "DPT_LightControlMode")
KNX_DPT_CATALOG_ENTRY(SwitchPBModel, 20, 605, DptEnum8, "DPT-20.605", "DPT_SwitchPBModel")
KNX_DPT_CATALOG_ENTRY(PBAction, 20, 606, DptEnum8, "DPT-20.606", "DPT_PBAction")
KNX_DPT_CATALOG_ENTRY(DimmPBModel, 20, 607, DptEnum8, "DPT-20.607", "DPT_DimmPBModel")
KNX_DPT_CATALOG_ENTRY(SwitchOnMode, 20, 608, DptEnum8, "DPT-20.608", "DPT_SwitchOnMode")
KNX_DPT_CATALOG_ENTRY(LoadTypeSet, 20, 609, DptEnum8, "DPT-20.609", "DPT_LoadTypeSet")
KNX_DPT_CATALOG_ENTRY(LoadTypeDetected, 20, 610, DptEnum8, "DPT-20.610", "DPT_LoadTypeDetected")
KNX_DPT_CATALOG_ENTRY(ConverterTestControl, 20, 611, DptEnum8, "DPT-20.611", "DPT_Converter_Test_Control")
KNX_DPT_CATALOG_ENTRY(ConverterControl, 20, 612, DptEnum8, "DPT-20.612", "DPT_Converter_Control")
KNX_DPT_CATALOG_ENTRY(ConverterDataRequest, 20, 613, DptEnum8, "DPT-20.613", "DPT_Converter_Data_Request")
KNX_DPT_CATALOG_ENTRY(SABExceptBehaviour, 20, 801, DptEnum8, "DPT-20.801", "DPT_SABExceptBehaviour")
KNX_DPT_CATALOG_ENTRY(SABBehaviourLockUnlock, 20, 802, DptEnum8, "DPT-20.802", "DPT_SABBehaviour_Lock_Unlock")
KNX_DPT_CATALOG_ENTRY(SSSBMode, 20, 803, DptEnum8, "DPT-20.803", "DPT_SSSBMode")
KNX_DPT_CATALOG_ENTRY(BlindsControlMode, 20, 804, DptEnum8, "DPT-20.804", "DPT_BlindsControlMode")
KNX_DPT_CATALOG_ENTRY(CommMode, 20, 1000, DptEnum8, "DPT-20.1000", "DPT_CommMode")
KNX_DPT_CATALOG_ENTRY(AddInfoTypes, 20, 1001, DptEnum8, "DPT-20.1001", "DPT_AddInfoTypes")
KNX_DPT_CATALOG_ENTRY(RFModeSelect, 20, 1002, DptEnum8, "DPT-20.1002", "DPT_RF_ModeSelect")
KNX_DPT_CATALOG_ENTRY(RFFilterSelect, 20, 1003, DptEnum8, "DPT-20.1003", "DPT_RF_FilterSelect")
KNX_DPT_CATALOG_ENTRY(Medium, 20, 1004, DptEnum8, "DPT-20.1004", "DPT_Medium")
KNX_DPT_CATALOG_ENTRY(PBFunction, 20, 1005, DptEnum8, "DPT-20.1005", "DPT_PB_Function")
KNX_DPT_CATALOG_ENTRY(MBusBreakerValveState, 20, 1200, DptEnum8, "DPT-20.1200", "DPT_MBus_BreakerValve_State")
KNX_DPT_CATALOG_ENTRY(GasMeasurementCondition, 20, 1202, DptEnum8, "DPT-20.1202", "DPT_Gas_Measurement_Condition")
KNX_DPT_CATALOG_ENTRY(BreakerStatus, 20, 1203, DptEnum8, "DPT-20.1203", "DPT_Breaker_Status")
KNX_DPT_CATALOG_ENTRY(EuridisCommunicationInterfaceStatus, 20, 1204, DptEnum8, "DPT-20.1204", "DPT_Euridis_Communication_Interface_Status")
KNX_DPT_CATALOG_ENTRY(PLCStatus, 20, 1205, DptEnum8, "DPT-20.1205", "DPT_PLC_Status")
KNX_DPT_CATALOG_ENTRY(PeakEventNotice, 20, 1206, DptEnum8, "DPT-20.1206", "DPT_Peak_Event_Notice")
KNX_DPT_CATALOG_ENTRY(PeakEvent, 20, 1207, DptEnum8, "DPT-20.1207", "DPT_Peak_Event")
KNX_DPT_CATALOG_ENTRY(TICType, 20, 1208, DptEnum8, "DPT-20.1208", "DPT_TIC_Type")
KNX_DPT_CATALOG_ENTRY(TypeTICChannel, 20, 1209, DptEnum8, "DPT-20.1209", "DPT_Type_TIC_Channel")

/* DPT 21 */
KNX_DPT_CATALOG_ENTRY(StatusGen, 21, 1, Dpt21, "DPT-21.001", "Generic Datapoint status (b0=OutOfService b1=Fault b2=Overridden b3=InAlarm b4=AlarmUnAck)")
KNX_DPT_CATALOG_ENTRY(DeviceControl, 21, 2, Dpt21, "DPT-21.002", "DPT_Device_Control")
KNX_DPT_CATALOG_ENTRY(ForceSign, 21, 100, Dpt21, "DPT-21.100", "DPT_ForceSign")
KNX_DPT_CATALOG_ENTRY(ForceSignCool, 21, 101, Dpt21, "DPT-21.101", "DPT_ForceSignCool")
KNX_DPT_CATALOG_ENTRY(StatusRHC, 21, 102, Dpt21, "DPT-21.102", "Room H/C controller status (b0=Fault b1=StatusECO b2=TempFlowLimit b3=TempReturnLimit b4=StatusMorningBoost b5=StatusStartOptim b6=StatusStopOptim b7=SummerMode)")
KNX_DPT_CATALOG_ENTRY(StatusSDHWC, 21, 103, Dpt21, "DPT-21.103", "DPT_StatusSDHWC")
KNX_DPT_CATALOG_ENTRY(FuelTypeSet, 21, 104, Dpt21, "DPT-21.104", "DPT_FuelTypeSet")
KNX_DPT_CATALOG_ENTRY(StatusRCC, 21, 105, Dpt21, "DPT-21.105", "DPT_StatusRCC")
KNX_DPT_CATALOG_ENTRY(StatusAHU, 21, 106, Dpt21, "DPT-21.106", "DPT_StatusAHU")
KNX_DPT_CATALOG_ENTRY(LightActuatorErrorInfo, 21, 601, Dpt21, "DPT-21.601", "DPT_LightActuatorErrorInfo")
KNX_DPT_CATALOG_ENTRY(RFModeInfo, 21, 1000, Dpt21, "DPT-21.1000", "DPT_RF_ModeInfo")
KNX_DPT_CATALOG_ENTRY(RFFilterInfo, 21, 1001, Dpt21, "DPT-21.1001", "DPT_RF_FilterInfo")
KNX_DPT_CATALOG_ENTRY(SecurityReport, 21, 1002, Dpt21, "DPT-21.1002", "DPT_Security_Report")
KNX_DPT_CATALOG_ENTRY(ChannelActivation8, 21, 1010, Dpt21, "DPT-21.1010", "DPT_Channel_Activation_8")
KNX_DPT_CATALOG_ENTRY(VirtualDryContact, 21, 1200, Dpt21, "DPT-21.1200", "DPT_VirtualDryContact")
KNX_DPT_CATALOG_ENTRY(PhasesStatus, 21, 1201, Dpt21, "DPT-21.1201", "DPT_Phases_Status")

/* DPT 22 */
KNX_DPT_CATALOG_ENTRY(StatusDHWC, 22, 100, Dpt22, "DPT-22.100", "DPT_StatusDHWC")
KNX_DPT_CATALOG_ENTRY(StatusRHCC, 22, 101, Dpt22, "DPT-22.101", "Room H/C controller status (b0=Fault b1=StatusEcoH b2=TempFlowLimit b3=TempReturnLimit b4=StatusMorningBoostH b5=StatusStartOptim b6=StatusStopOptim b7=HeatingDisabled b8=HeatCoolMode(1=heat) b9=StatusEcoC b10=StatusPreCool b11=CoolingDisabled b13=FrostAlarm b14=OverheatAlarm)")
KNX_DPT_CATALOG_ENTRY(Media, 22, 1000, Dpt22, "DPT-22.1000", "DPT_Media")
KNX_DPT_CATALOG_ENTRY(ChannelActivation16, 22, 1010, Dpt22, "DPT-22.1010", "DPT_Channel_Activation_16")

/* DPT 23 */
KNX_DPT_CATALOG_ENTRY(OnOffAction, 23, 1, Dpt23, "DPT-23.001", "DPT_OnOff_Action")
KNX_DPT_CATALOG_ENTRY(AlarmReaction, 23, 2, Dpt23, "DPT-23.002", "DPT_Alarm_Reaction")
KNX_DPT_CATALOG_ENTRY(UpDownAction, 23, 3, Dpt23, "DPT-23.003", "DPT_UpDown_Action")
KNX_DPT_CATALOG_ENTRY(HVACPBAction, 23, 102, Dpt23, "DPT-23.102", "DPT_HVAC_PB_Action")

/* DPT 25 */
KNX_DPT_CATALOG_ENTRY(DoubleNibble, 25, 1000, Dpt25, "DPT-25.1000", "DPT_DoubleNibble")

/* DPT 26 */
KNX_DPT_CATALOG_ENTRY(SceneInfo, 26, 1, Dpt26, "DPT-26.001", "DPT_SceneInfo")

/* DPT 27 */
KNX_DPT_CATALOG_ENTRY(CombinedInfoOnOff, 27, 1, Dpt27, "DPT-27.001", "DPT_CombinedInfoOnOff")

/* DPT 29 */
KNX_DPT_CATALOG_ENTRY(ActiveEnergyV64, 29, 10, Dpt29, "DPT-29.010", "DPT_ActiveEnergy_V64")
KNX_DPT_CATALOG_ENTRY(ApparentEnergyV64, 29, 11, Dpt29, "DPT-29.011", "DPT_ApparantEnergy_V64")
KNX_DPT_CATALOG_ENTRY(ReactiveEnergyV64, 29, 12, Dpt29, "DPT-29.012", "DPT_ReactiveEnergy_V64")

/* DPT 30 */
KNX_DPT_CATALOG_ENTRY(ChannelActivation24, 30, 1010, Dpt30, "DPT-30.1010", "DPT_Channel_Activation_24")

/* DPT 206 */
KNX_DPT_CATALOG_ENTRY(HVACModeNext, 206, 100, Dpt206, "DPT-206.100", "DPT_HVACModeNext")
KNX_DPT_CATALOG_ENTRY(DHWModeNext, 206, 102, Dpt206, "DPT-206.102", "DPT_DHWModeNext")
KNX_DPT_CATALOG_ENTRY(OccModeNext, 206, 104, Dpt206, "DPT-206.104", "DPT_OccModeNext")
KNX_DPT_CATALOG_ENTRY(BuildingModeNext, 206, 105, Dpt206, "DPT-206.105", "DPT_BuildingModeNext")

/* DPT 217 */
KNX_DPT_CATALOG_ENTRY(Version, 217, 1, Dpt217, "DPT-217.001", "DPT_Version")

/* DPT 219 */
KNX_DPT_CATALOG_ENTRY(AlarmInfo, 219, 1, Dpt219, "DPT-219.001", "DPT_AlarmInfo")

/* DPT 221 */
KNX_DPT_CATALOG_ENTRY(SerNum, 221, 1, Dpt221, "DPT-221.001", "DPT_SerNum")

/* DPT 222 */
KNX_DPT_CATALOG_ENTRY(TempRoomSetpSetF16, 222, 100, Dpt222, "DPT-222.100", "DPT_TempRoomSetpSetF16[3]")
KNX_DPT_CATALOG_ENTRY(TempRoomSetpSetShiftF16, 222, 101, Dpt222, "DPT-222.101", "DPT_TempRoomSetpSetShiftF16[3]")

/* DPT 225 */
KNX_DPT_CATALOG_ENTRY(ScalingSpeed, 225, 1, Dpt225, "DPT-225.001", "DPT_ScalingSpeed")
KNX_DPT_CATALOG_ENTRY(ScalingStepTime, 225, 2, Dpt225, "DPT-225.002", "DPT_Scaling_Step_Time")
KNX_DPT_CATALOG_ENTRY(TariffNext, 225, 3, Dpt225, "DPT-225.003", "DPT_TariffNext")

/* DPT 232 */
KNX_DPT_CATALOG_ENTRY(RgbColor, 232, 600, Dpt232, "DPT-232.600", "RGB color")

/* DPT 235 */
KNX_DPT_CATALOG_ENTRY(TariffActiveEnergy, 235, 1, Dpt235, "DPT-235.001", "DPT_Tariff_ActiveEnergy")

/* DPT 238 */
KNX_DPT_CATALOG_ENTRY(SceneConfig, 238, 1, Dpt238, "DPT-238.001", "DPT_SceneConfig")
KNX_DPT_CATALOG_ENTRY(DALIDiagnostics, 238, 600, Dpt238, "DPT-238.600", "DPT_DALI_Diagnostics")

/* DPT 242 */
KNX_DPT_CATALOG_ENTRY(XyYColor, 242, 600, Dpt242, "DPT-242.600", "xyY color")

/* DPT 243 */
KNX_DPT_CATALOG_ENTRY(ColourTransitionXyY, 243, 600, Dpt243, "DPT-243.600", "colour transition xyY")

/* DPT 244 */
KNX_DPT_CATALOG_ENTRY(ConverterStatus, 244, 600, Dpt244, "DPT-244.600", "converter status")

/* DPT 249 */
KNX_DPT_CATALOG_ENTRY(BrightnessColourTemperatureTransition, 249, 600, Dpt249, "DPT-249.600", "DPT_Brightness_Colour_Temperature_Transition")

/* DPT 250 */
KNX_DPT_CATALOG_ENTRY(BrightnessColourTemperatureControl, 250, 600, Dpt250, "DPT-250.600", "DPT_Brightness_Colour_Temperature_Control")

/* DPT 251 */
KNX_DPT_CATALOG_ENTRY(ColourRGBW, 251, 600, Dpt251, "DPT-251.600", "DPT_Colour_RGBW")

/* DPT 252 */
KNX_DPT_CATALOG_ENTRY(RelativeControlRGBW, 252, 600, Dpt252, "DPT-252.600", "DPT_Relative_Control_RGBW")

/* DPT 253 */
KNX_DPT_CATALOG_ENTRY(RelativeControlXyY, 253, 600, Dpt253, "DPT-253.600", "DPT_Relative_Control_xyY")

/* DPT 254 */
KNX_DPT_CATALOG_ENTRY(RelativeControlRGB, 254, 600, Dpt254, "DPT-254.600", "DPT_Relative_Control_RGB")

/* DPT 255 */
KNX_DPT_CATALOG_ENTRY(GeographicalLocation, 255, 1, Dpt255, "DPT-255.001", "DPT_GeographicalLocation")
