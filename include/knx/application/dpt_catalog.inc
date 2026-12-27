/*
 * The datapoint type catalogue: every type of 03/07/02 v02.02.01 and the later
 * ones that ETS has, as an X-macro list. A consumer defines
 * KNX_DPT_CATALOG_ENTRY(symbol, mainNumber, subNumber, name, unit, codec...) and
 * includes this file. The codec comes last because it may contain commas.
 *
 * The symbol is the standard's name without DPT_, underscores and the like
 * (test_dpt_layout has the exact rule). An entry costs nothing until a product
 * names it. The unit is that of the value in memory. DptId::kAnySub is the main
 * type in general, for a value no sub-type describes.
 */

/* DPT 1 */
KNX_DPT_CATALOG_ENTRY(Bit, 1, DptId::kAnySub, "", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(Switch, 1, 1, "DPT_Switch", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(Bool, 1, 2, "DPT_Bool", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(Enable, 1, 3, "DPT_Enable", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(Ramp, 1, 4, "DPT_Ramp", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(Alarm, 1, 5, "DPT_Alarm", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(BinaryValue, 1, 6, "DPT_BinaryValue", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(Step, 1, 7, "DPT_Step", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(UpDown, 1, 8, "DPT_UpDown", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(OpenClose, 1, 9, "DPT_OpenClose", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(Start, 1, 10, "DPT_Start", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(State, 1, 11, "DPT_State", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(Invert, 1, 12, "DPT_Invert", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(DimSendStyle, 1, 13, "DPT_DimSendStyle", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(InputSource, 1, 14, "DPT_InputSource", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(Reset, 1, 15, "DPT_Reset", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(Ack, 1, 16, "DPT_Ack", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(Trigger, 1, 17, "DPT_Trigger", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(Occupancy, 1, 18, "DPT_Occupancy", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(WindowDoor, 1, 19, "DPT_Window_Door", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(LogicalFunction, 1, 21, "DPT_LogicalFunction", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(SceneAB, 1, 22, "DPT_Scene_AB", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(ShutterBlindsMode, 1, 23, "DPT_ShutterBlinds_Mode", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(DayNight, 1, 24, "DPT_DayNight", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(HeatCool, 1, 100, "DPT_Heat/Cool", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(ConsumerProducer, 1, 1200, "DPT_ConsumerProducer", "", Dpt1)
KNX_DPT_CATALOG_ENTRY(EnergyDirection, 1, 1201, "DPT_EnergyDirection", "", Dpt1)

/* DPT 2 */
KNX_DPT_CATALOG_ENTRY(Controlled1Bit, 2, DptId::kAnySub, "", "", value::Controlled::Layout)
KNX_DPT_CATALOG_ENTRY(SwitchControl, 2, 1, "DPT_Switch_Control", "", value::Controlled::Layout)
KNX_DPT_CATALOG_ENTRY(BoolControl, 2, 2, "DPT_Bool_Control", "", value::Controlled::Layout)
KNX_DPT_CATALOG_ENTRY(EnableControl, 2, 3, "DPT_Enable_Control", "", value::Controlled::Layout)
KNX_DPT_CATALOG_ENTRY(RampControl, 2, 4, "DPT_Ramp_Control", "", value::Controlled::Layout)
KNX_DPT_CATALOG_ENTRY(AlarmControl, 2, 5, "DPT_Alarm_Control", "", value::Controlled::Layout)
KNX_DPT_CATALOG_ENTRY(BinaryValueControl, 2, 6, "DPT_BinaryValue_Control", "", value::Controlled::Layout)
KNX_DPT_CATALOG_ENTRY(StepControl, 2, 7, "DPT_Step_Control", "", value::Controlled::Layout)
KNX_DPT_CATALOG_ENTRY(Direction1Control, 2, 8, "DPT_Direction1_Control", "", value::Controlled::Layout)
KNX_DPT_CATALOG_ENTRY(Direction2Control, 2, 9, "DPT_Direction2_Control", "", value::Controlled::Layout)
KNX_DPT_CATALOG_ENTRY(StartControl, 2, 10, "DPT_Start_Control", "", value::Controlled::Layout)
KNX_DPT_CATALOG_ENTRY(StateControl, 2, 11, "DPT_State_Control", "", value::Controlled::Layout)
KNX_DPT_CATALOG_ENTRY(InvertControl, 2, 12, "DPT_Invert_Control", "", value::Controlled::Layout)

/* DPT 3 */
KNX_DPT_CATALOG_ENTRY(Controlled3Bit, 3, DptId::kAnySub, "", "", value::ControlledStep::Layout)
KNX_DPT_CATALOG_ENTRY(ControlDimming, 3, 7, "DPT_Control_Dimming", "", value::ControlledStep::Layout)
KNX_DPT_CATALOG_ENTRY(ControlBlinds, 3, 8, "DPT_Control_Blinds", "", value::ControlledStep::Layout)

/* DPT 4 */
KNX_DPT_CATALOG_ENTRY(Character, 4, DptId::kAnySub, "", "", Dpt4)
KNX_DPT_CATALOG_ENTRY(CharASCII, 4, 1, "DPT_Char_ASCII", "", DptSingle<char, 8, DptNumeric::None, 0, 127>)
KNX_DPT_CATALOG_ENTRY(Char88591, 4, 2, "DPT_Char_8859_1", "", Dpt4)

/* DPT 5 */
KNX_DPT_CATALOG_ENTRY(Unsigned8, 5, DptId::kAnySub, "", "", Dpt5)
KNX_DPT_CATALOG_ENTRY(Scaling, 5, 1, "DPT_Scaling", "%", DptScaledCodec<value::Scaling>)
KNX_DPT_CATALOG_ENTRY(Angle, 5, 3, "DPT_Angle", "°", DptScaledCodec<value::Angle>)
KNX_DPT_CATALOG_ENTRY(PercentU8, 5, 4, "DPT_Percent_U8", "%", Dpt5)
KNX_DPT_CATALOG_ENTRY(DecimalFactor, 5, 5, "DPT_DecimalFactor", "", Dpt5)
KNX_DPT_CATALOG_ENTRY(Tariff, 5, 6, "DPT_Tariff", "", DptSingle<uint8_t, 8, DptNumeric::Unsigned, 0, 254>)
KNX_DPT_CATALOG_ENTRY(Value1Ucount, 5, 10, "DPT_Value_1_Ucount", "", Dpt5)
KNX_DPT_CATALOG_ENTRY(FanStage, 5, 100, "DPT_FanStage", "", Dpt5)

/* DPT 6 */
KNX_DPT_CATALOG_ENTRY(Signed8, 6, DptId::kAnySub, "", "", Dpt6)
KNX_DPT_CATALOG_ENTRY(PercentV8, 6, 1, "DPT_Percent_V8", "%", Dpt6)
KNX_DPT_CATALOG_ENTRY(Value1Count, 6, 10, "DPT_Value_1_Count", "", Dpt6)
KNX_DPT_CATALOG_ENTRY(StatusMode3, 6, 20, "DPT_Status_Mode3", "", value::StatusMode3::Layout)

/* DPT 7 */
KNX_DPT_CATALOG_ENTRY(Unsigned16, 7, DptId::kAnySub, "", "", Dpt7)
KNX_DPT_CATALOG_ENTRY(Value2Ucount, 7, 1, "DPT_Value_2_Ucount", "", Dpt7)
KNX_DPT_CATALOG_ENTRY(TimePeriodMsec, 7, 2, "DPT_TimePeriodMsec", "ms", Dpt7)
KNX_DPT_CATALOG_ENTRY(TimePeriod10MSec, 7, 3, "DPT_TimePeriod10MSec", "ms", DptScaledCodec<value::TimePeriod10Ms>)
KNX_DPT_CATALOG_ENTRY(TimePeriod100MSec, 7, 4, "DPT_TimePeriod100MSec", "ms", DptScaledCodec<value::TimePeriod100Ms>)
KNX_DPT_CATALOG_ENTRY(TimePeriodSec, 7, 5, "DPT_TimePeriodSec", "s", Dpt7)
KNX_DPT_CATALOG_ENTRY(TimePeriodMin, 7, 6, "DPT_TimePeriodMin", "min", Dpt7)
KNX_DPT_CATALOG_ENTRY(TimePeriodHrs, 7, 7, "DPT_TimePeriodHrs", "h", Dpt7)
KNX_DPT_CATALOG_ENTRY(PropDataType, 7, 10, "DPT_PropDataType", "", Dpt7)
KNX_DPT_CATALOG_ENTRY(LengthMm, 7, 11, "DPT_Length_mm", "mm", Dpt7)
KNX_DPT_CATALOG_ENTRY(UElCurrentmA, 7, 12, "DPT_UElCurrentmA", "mA", Dpt7)
KNX_DPT_CATALOG_ENTRY(Brightness, 7, 13, "DPT_Brightness", "lx", Dpt7)
KNX_DPT_CATALOG_ENTRY(AbsoluteColourTemperature, 7, 600, "DPT_Absolute_Colour_Temperature", "K", Dpt7)

/* DPT 8 */
KNX_DPT_CATALOG_ENTRY(Signed16, 8, DptId::kAnySub, "", "", Dpt8)
KNX_DPT_CATALOG_ENTRY(Value2Count, 8, 1, "DPT_Value_2_Count", "", Dpt8)
KNX_DPT_CATALOG_ENTRY(DeltaTimeMsec, 8, 2, "DPT_DeltaTimeMsec", "ms", Dpt8)
KNX_DPT_CATALOG_ENTRY(DeltaTime10MSec, 8, 3, "DPT_DeltaTime10MSec", "ms", DptScaledCodec<value::DeltaTime10Ms>)
KNX_DPT_CATALOG_ENTRY(DeltaTime100MSec, 8, 4, "DPT_DeltaTime100MSec", "ms", DptScaledCodec<value::DeltaTime100Ms>)
KNX_DPT_CATALOG_ENTRY(DeltaTimeSec, 8, 5, "DPT_DeltaTimeSec", "s", Dpt8)
KNX_DPT_CATALOG_ENTRY(DeltaTimeMin, 8, 6, "DPT_DeltaTimeMin", "min", Dpt8)
KNX_DPT_CATALOG_ENTRY(DeltaTimeHrs, 8, 7, "DPT_DeltaTimeHrs", "h", Dpt8)
KNX_DPT_CATALOG_ENTRY(PercentV16, 8, 10, "DPT_Percent_V16", "%", DptScaledCodec<value::PercentV16>)
KNX_DPT_CATALOG_ENTRY(RotationAngle, 8, 11, "DPT_Rotation_Angle", "°", Dpt8)
KNX_DPT_CATALOG_ENTRY(LengthM, 8, 12, "DPT_Length_m", "m", Dpt8)

/* DPT 9 */
KNX_DPT_CATALOG_ENTRY(Float16, 9, DptId::kAnySub, "", "", Dpt9)
KNX_DPT_CATALOG_ENTRY(ValueTemp, 9, 1, "DPT_Value_Temp", "°C", Dpt9)
KNX_DPT_CATALOG_ENTRY(ValueTempd, 9, 2, "DPT_Value_Tempd", "K", Dpt9)
KNX_DPT_CATALOG_ENTRY(ValueTempa, 9, 3, "DPT_Value_Tempa", "K/h", Dpt9)
KNX_DPT_CATALOG_ENTRY(ValueLux, 9, 4, "DPT_Value_Lux", "lx", Dpt9)
KNX_DPT_CATALOG_ENTRY(ValueWsp, 9, 5, "DPT_Value_Wsp", "m/s", Dpt9)
KNX_DPT_CATALOG_ENTRY(ValuePres, 9, 6, "DPT_Value_Pres", "Pa", Dpt9)
KNX_DPT_CATALOG_ENTRY(ValueHumidity, 9, 7, "DPT_Value_Humidity", "%", Dpt9)
KNX_DPT_CATALOG_ENTRY(ValueAirQuality, 9, 8, "DPT_Value_AirQuality", "ppm", Dpt9)
KNX_DPT_CATALOG_ENTRY(ValueAirFlow, 9, 9, "DPT_Value_AirFlow", "m³/h", Dpt9)
KNX_DPT_CATALOG_ENTRY(ValueTime1, 9, 10, "DPT_Value_Time1", "s", Dpt9)
KNX_DPT_CATALOG_ENTRY(ValueTime2, 9, 11, "DPT_Value_Time2", "ms", Dpt9)
KNX_DPT_CATALOG_ENTRY(ValueVolt, 9, 20, "DPT_Value_Volt", "mV", Dpt9)
KNX_DPT_CATALOG_ENTRY(ValueCurr, 9, 21, "DPT_Value_Curr", "mA", Dpt9)
KNX_DPT_CATALOG_ENTRY(PowerDensity, 9, 22, "DPT_PowerDensity", "W/m²", Dpt9)
KNX_DPT_CATALOG_ENTRY(KelvinPerPercent, 9, 23, "DPT_KelvinPerPercent", "K/%", Dpt9)
KNX_DPT_CATALOG_ENTRY(Power, 9, 24, "DPT_Power", "kW", Dpt9)
KNX_DPT_CATALOG_ENTRY(ValueVolumeFlow, 9, 25, "DPT_Value_Volume_Flow", "l/h", Dpt9)
KNX_DPT_CATALOG_ENTRY(RainAmount, 9, 26, "DPT_Rain_Amount", "l/m²", Dpt9)
KNX_DPT_CATALOG_ENTRY(ValueTempF, 9, 27, "DPT_Value_Temp_F", "°F", Dpt9)
KNX_DPT_CATALOG_ENTRY(ValueWspKmh, 9, 28, "DPT_Value_Wsp_kmh", "km/h", Dpt9)
KNX_DPT_CATALOG_ENTRY(ValueAbsoluteHumidity, 9, 29, "DPT_Value_Absolute_Humidity", "g/m³", Dpt9)
KNX_DPT_CATALOG_ENTRY(ConcentrationUgm3, 9, 30, "DPT_Concentration_µgm3", "µg/m³", Dpt9)
KNX_DPT_CATALOG_ENTRY(Coefficient, 9, 31, "DPT_Coefficient", "", Dpt9)

/* DPT 10 */
KNX_DPT_CATALOG_ENTRY(TimeOfDay, 10, 1, "DPT_TimeOfDay", "", value::TimeOfDay::Layout)

/* DPT 11 */
KNX_DPT_CATALOG_ENTRY(Date, 11, 1, "DPT_Date", "", value::Date::Layout)

/* DPT 12 */
KNX_DPT_CATALOG_ENTRY(Unsigned32, 12, DptId::kAnySub, "", "", Dpt12)
KNX_DPT_CATALOG_ENTRY(Value4Ucount, 12, 1, "DPT_Value_4_Ucount", "", Dpt12)
KNX_DPT_CATALOG_ENTRY(LongTimePeriodSec, 12, 100, "DPT_LongTimePeriod_Sec", "s", Dpt12)
KNX_DPT_CATALOG_ENTRY(LongTimePeriodMin, 12, 101, "DPT_LongTimePeriod_Min", "min", Dpt12)
KNX_DPT_CATALOG_ENTRY(LongTimePeriodHrs, 12, 102, "DPT_LongTimePeriod_Hrs", "h", Dpt12)
KNX_DPT_CATALOG_ENTRY(VolumeLiquidLitre, 12, 1200, "DPT_VolumeLiquid_Litre", "l", Dpt12)
KNX_DPT_CATALOG_ENTRY(VolumeM3, 12, 1201, "DPT_Volume_m3", "m³", Dpt12)

/* DPT 13 */
KNX_DPT_CATALOG_ENTRY(Signed32, 13, DptId::kAnySub, "", "", Dpt13)
KNX_DPT_CATALOG_ENTRY(Value4Count, 13, 1, "DPT_Value_4_Count", "", Dpt13)
KNX_DPT_CATALOG_ENTRY(FlowRateM3H, 13, 2, "DPT_FlowRate_m3/h", "m³/h", DptScaledCodec<value::FlowRate>)
KNX_DPT_CATALOG_ENTRY(ActiveEnergy, 13, 10, "DPT_ActiveEnergy", "Wh", Dpt13)
KNX_DPT_CATALOG_ENTRY(ApparentEnergy, 13, 11, "DPT_ApparantEnergy", "VAh", Dpt13)
KNX_DPT_CATALOG_ENTRY(ReactiveEnergy, 13, 12, "DPT_ReactiveEnergy", "VARh", Dpt13)
KNX_DPT_CATALOG_ENTRY(ActiveEnergyKWh, 13, 13, "DPT_ActiveEnergy_kWh", "kWh", Dpt13)
KNX_DPT_CATALOG_ENTRY(ApparentEnergyKVAh, 13, 14, "DPT_ApparantEnergy_kVAh", "kVAh", Dpt13)
KNX_DPT_CATALOG_ENTRY(ReactiveEnergyKVARh, 13, 15, "DPT_ReactiveEnergy_kVARh", "kVARh", Dpt13)
KNX_DPT_CATALOG_ENTRY(ActiveEnergyMWh, 13, 16, "DPT_ActiveEnergy_MWh", "MWh", Dpt13)
KNX_DPT_CATALOG_ENTRY(LongDeltaTimeSec, 13, 100, "DPT_LongDeltaTimeSec", "s", Dpt13)
KNX_DPT_CATALOG_ENTRY(DeltaVolumeLiquidLitre, 13, 1200, "DPT_DeltaVolumeLiquid_Litre", "l", Dpt13)
KNX_DPT_CATALOG_ENTRY(DeltaVolumeM3, 13, 1201, "DPT_DeltaVolume_m3", "m³", Dpt13)

/* DPT 14 */
KNX_DPT_CATALOG_ENTRY(Float32, 14, DptId::kAnySub, "", "", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueAcceleration, 14, 0, "DPT_Value_Acceleration", "m/s²", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueAccelerationAngular, 14, 1, "DPT_Value_Acceleration_Angular", "rad/s²", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueActivationEnergy, 14, 2, "DPT_Value_Activation_Energy", "J/mol", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueActivity, 14, 3, "DPT_Value_Activity", "1/s", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueMol, 14, 4, "DPT_Value_Mol", "mol", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueAmplitude, 14, 5, "DPT_Value_Amplitude", "", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueAngleRad, 14, 6, "DPT_Value_AngleRad", "rad", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueAngleDeg, 14, 7, "DPT_Value_AngleDeg", "°", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueAngularMomentum, 14, 8, "DPT_Value_Angular_Momentum", "J·s", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueAngularVelocity, 14, 9, "DPT_Value_Angular_Velocity", "rad/s", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueArea, 14, 10, "DPT_Value_Area", "m²", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueCapacitance, 14, 11, "DPT_Value_Capacitance", "F", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueChargeDensitySurface, 14, 12, "DPT_Value_Charge_DensitySurface", "C/m²", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueChargeDensityVolume, 14, 13, "DPT_Value_Charge_DensityVolume", "C/m³", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueCompressibility, 14, 14, "DPT_Value_Compressibility", "m²/N", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueConductance, 14, 15, "DPT_Value_Conductance", "S", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueElectricalConductivity, 14, 16, "DPT_Value_Electrical_Conductivity", "S/m", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueDensity, 14, 17, "DPT_Value_Density", "kg/m³", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueElectricCharge, 14, 18, "DPT_Value_Electric_Charge", "C", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueElectricCurrent, 14, 19, "DPT_Value_Electric_Current", "A", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueElectricCurrentDensity, 14, 20, "DPT_Value_Electric_CurrentDensity", "A/m²", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueElectricDipoleMoment, 14, 21, "DPT_Value_Electric_DipoleMoment", "C·m", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueElectricDisplacement, 14, 22, "DPT_Value_Electric_Displacement", "C/m²", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueElectricFieldStrength, 14, 23, "DPT_Value_Electric_FieldStrength", "V/m", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueElectricFlux, 14, 24, "DPT_Value_Electric_Flux", "C", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueElectricFluxDensity, 14, 25, "DPT_Value_Electric_FluxDensity", "C/m²", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueElectricPolarization, 14, 26, "DPT_Value_Electric_Polarization", "C/m²", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueElectricPotential, 14, 27, "DPT_Value_Electric_Potential", "V", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueElectricPotentialDifference, 14, 28, "DPT_Value_Electric_PotentialDifference", "V", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueElectromagneticMoment, 14, 29, "DPT_Value_ElectromagneticMoment", "A·m²", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueElectromotiveForce, 14, 30, "DPT_Value_Electromotive_Force", "V", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueEnergy, 14, 31, "DPT_Value_Energy", "J", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueForce, 14, 32, "DPT_Value_Force", "N", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueFrequency, 14, 33, "DPT_Value_Frequency", "Hz", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueAngularFrequency, 14, 34, "DPT_Value_Angular_Frequency", "rad/s", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueHeatCapacity, 14, 35, "DPT_Value_Heat_Capacity", "J/K", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueHeatFlowRate, 14, 36, "DPT_Value_Heat_FlowRate", "W", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueHeatQuantity, 14, 37, "DPT_Value_Heat_Quantity", "J", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueImpedance, 14, 38, "DPT_Value_Impedance", "Ω", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueLength, 14, 39, "DPT_Value_Length", "m", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueLightQuantity, 14, 40, "DPT_Value_Light_Quantity", "J", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueLuminance, 14, 41, "DPT_Value_Luminance", "cd/m²", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueLuminousFlux, 14, 42, "DPT_Value_Luminous_Flux", "lm", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueLuminousIntensity, 14, 43, "DPT_Value_Luminous_Intensity", "cd", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueMagneticFieldStrength, 14, 44, "DPT_Value_Magnetic_FieldStrength", "A/m", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueMagneticFlux, 14, 45, "DPT_Value_Magnetic_Flux", "Wb", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueMagneticFluxDensity, 14, 46, "DPT_Value_Magnetic_FluxDensity", "T", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueMagneticMoment, 14, 47, "DPT_Value_Magnetic_Moment", "A·m²", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueMagneticPolarization, 14, 48, "DPT_Value_Magnetic_Polarization", "T", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueMagnetization, 14, 49, "DPT_Value_Magnetization", "A/m", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueMagnetomotiveForce, 14, 50, "DPT_Value_MagnetomotiveForce", "A", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueMass, 14, 51, "DPT_Value_Mass", "kg", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueMassFlux, 14, 52, "DPT_Value_MassFlux", "kg/s", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueMomentum, 14, 53, "DPT_Value_Momentum", "N·s", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValuePhaseAngleRad, 14, 54, "DPT_Value_Phase_AngleRad", "rad", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValuePhaseAngleDeg, 14, 55, "DPT_Value_Phase_AngleDeg", "°", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValuePower, 14, 56, "DPT_Value_Power", "W", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValuePowerFactor, 14, 57, "DPT_Value_Power_Factor", "cos φ", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValuePressure, 14, 58, "DPT_Value_Pressure", "Pa", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueReactance, 14, 59, "DPT_Value_Reactance", "Ω", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueResistance, 14, 60, "DPT_Value_Resistance", "Ω", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueResistivity, 14, 61, "DPT_Value_Resistivity", "Ω·m", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueSelfInductance, 14, 62, "DPT_Value_SelfInductance", "H", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueSolidAngle, 14, 63, "DPT_Value_SolidAngle", "sr", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueSoundIntensity, 14, 64, "DPT_Value_Sound_Intensity", "W/m²", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueSpeed, 14, 65, "DPT_Value_Speed", "m/s", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueStress, 14, 66, "DPT_Value_Stress", "Pa", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueSurfaceTension, 14, 67, "DPT_Value_Surface_Tension", "N/m", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueCommonTemperature, 14, 68, "DPT_Value_Common_Temperature", "°C", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueAbsoluteTemperature, 14, 69, "DPT_Value_Absolute_Temperature", "K", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueTemperatureDifference, 14, 70, "DPT_Value_TemperatureDifference", "K", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueThermalCapacity, 14, 71, "DPT_Value_Thermal_Capacity", "J/K", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueThermalConductivity, 14, 72, "DPT_Value_Thermal_Conductivity", "W/(m·K)", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueThermoelectricPower, 14, 73, "DPT_Value_ThermoelectricPower", "V/K", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueTime, 14, 74, "DPT_Value_Time", "s", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueTorque, 14, 75, "DPT_Value_Torque", "N·m", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueVolume, 14, 76, "DPT_Value_Volume", "m³", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueVolumeFlux, 14, 77, "DPT_Value_Volume_Flux", "m³/s", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueWeight, 14, 78, "DPT_Value_Weight", "N", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueWork, 14, 79, "DPT_Value_Work", "J", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueApparentPower, 14, 80, "DPT_Value_ApparentPower", "VA", Dpt14)
KNX_DPT_CATALOG_ENTRY(ValueReactivePower, 14, 81, "DPT_Value_ReactivePower", "var", Dpt14)
KNX_DPT_CATALOG_ENTRY(VolumeFluxMeter, 14, 1200, "DPT_Volume_Flux_Meter", "m³/h", Dpt14)
KNX_DPT_CATALOG_ENTRY(VolumeFluxLs, 14, 1201, "DPT_Volume_Flux_ls", "l/s", Dpt14)

/* DPT 15 */
KNX_DPT_CATALOG_ENTRY(AccessData, 15, 0, "DPT_Access_Data", "", value::AccessData::Layout)

/* DPT 16 */
KNX_DPT_CATALOG_ENTRY(StringASCII, 16, 0, "DPT_String_ASCII", "", DptText<14, true>)
KNX_DPT_CATALOG_ENTRY(String88591, 16, 1, "DPT_String_8859_1", "", DptText<14, false>)

/* DPT 17 */
KNX_DPT_CATALOG_ENTRY(SceneNumber, 17, 1, "DPT_SceneNumber", "", value::SceneNumber::Layout)

/* DPT 18 */
KNX_DPT_CATALOG_ENTRY(SceneControl, 18, 1, "DPT_SceneControl", "", value::SceneControl::Layout)

/* DPT 19 */
KNX_DPT_CATALOG_ENTRY(DateTime, 19, 1, "DPT_DateTime", "", value::DateTime::Layout)

/* DPT 20 */
KNX_DPT_CATALOG_ENTRY(Enum8, 20, DptId::kAnySub, "", "", Dpt5)
KNX_DPT_CATALOG_ENTRY(SCLOMode, 20, 1, "DPT_SCLOMode", "", DptEnum<value::SCLOMode::Master>)
KNX_DPT_CATALOG_ENTRY(BuildingMode, 20, 2, "DPT_BuildingMode", "", DptEnum<value::BuildingMode::Protection>)
KNX_DPT_CATALOG_ENTRY(OccMode, 20, 3, "DPT_OccMode", "", DptEnum<value::OccMode::NotOccupied>)
KNX_DPT_CATALOG_ENTRY(Priority, 20, 4, "DPT_Priority", "", DptEnum<value::Priority::Void>)
KNX_DPT_CATALOG_ENTRY(LightApplicationMode, 20, 5, "DPT_LightApplicationMode", "", DptEnum<value::LightApplicationMode{255}>)
KNX_DPT_CATALOG_ENTRY(ApplicationArea, 20, 6, "DPT_ApplicationArea", "", DptEnum<value::ApplicationArea::ShuttersAndBlinds>)
KNX_DPT_CATALOG_ENTRY(AlarmClassType, 20, 7, "DPT_AlarmClassType", "", DptEnum<value::AlarmClassType::ExtendedAlarm>)
KNX_DPT_CATALOG_ENTRY(PSUMode, 20, 8, "DPT_PSUMode", "", DptEnum<value::PSUMode::Auto>)
KNX_DPT_CATALOG_ENTRY(ErrorClassSystem, 20, 11, "DPT_ErrorClass_System", "", DptEnum<value::ErrorClassSystem::GroupObjectTypeTooLong>)
KNX_DPT_CATALOG_ENTRY(ErrorClassHVAC, 20, 12, "DPT_ErrorClass_HVAC", "", DptEnum<value::ErrorClassHVAC::OtherFault>)
KNX_DPT_CATALOG_ENTRY(TimeDelay, 20, 13, "DPT_Time_Delay", "", DptEnum<value::TimeDelay::Hour24>)
KNX_DPT_CATALOG_ENTRY(BeaufortWindForceScale, 20, 14, "DPT_Beaufort_Wind_Force_Scale", "", DptEnum<value::BeaufortWindForceScale::Hurricane>)
KNX_DPT_CATALOG_ENTRY(SensorSelect, 20, 17, "DPT_SensorSelect", "", DptEnum<value::SensorSelect::TemperatureSensorInput>)
KNX_DPT_CATALOG_ENTRY(ActuatorConnectType, 20, 20, "DPT_ActuatorConnectType", "", DptEnum<value::ActuatorConnectType::ControllerConnection>)
KNX_DPT_CATALOG_ENTRY(CloudCover, 20, 21, "DPT_Cloud_Cover", "", DptEnum<value::CloudCover::SkyObstructed>)
KNX_DPT_CATALOG_ENTRY(PowerReturnMode, 20, 22, "DPT_PowerReturnMode", "", DptEnum<value::PowerReturnMode::SendIfChanged>)
KNX_DPT_CATALOG_ENTRY(FuelType, 20, 100, "DPT_FuelType", "", DptEnum<value::FuelType::SolidStateFuel>)
KNX_DPT_CATALOG_ENTRY(BurnerType, 20, 101, "DPT_BurnerType", "", DptEnum<value::BurnerType::Modulating>)
KNX_DPT_CATALOG_ENTRY(HVACMode, 20, 102, "DPT_HVACMode", "", DptEnum<value::HVACMode::BuildingProtection>)
KNX_DPT_CATALOG_ENTRY(DHWMode, 20, 103, "DPT_DHWMode", "", DptEnum<value::DHWMode::OffFrostProtect>)
KNX_DPT_CATALOG_ENTRY(LoadPriority, 20, 104, "DPT_LoadPriority", "", DptEnum<value::LoadPriority::AbsoluteLoadPriority>)
KNX_DPT_CATALOG_ENTRY(HVACContrMode, 20, 105, "DPT_HVACContrMode", "", DptEnum<value::HVACContrMode::NoDemand>)
KNX_DPT_CATALOG_ENTRY(HVACEmergMode, 20, 106, "DPT_HVACEmergMode", "", DptEnum<value::HVACEmergMode::Fire>)
KNX_DPT_CATALOG_ENTRY(ChangeoverMode, 20, 107, "DPT_ChangeoverMode", "", DptEnum<value::ChangeoverMode::HeatingOnly>)
KNX_DPT_CATALOG_ENTRY(ValveMode, 20, 108, "DPT_ValveMode", "", DptEnum<value::ValveMode::HeatCoolChangeover>)
KNX_DPT_CATALOG_ENTRY(DamperMode, 20, 109, "DPT_DamperMode", "", DptEnum<value::DamperMode::ExtractAir>)
KNX_DPT_CATALOG_ENTRY(HeaterMode, 20, 110, "DPT_HeaterMode", "", DptEnum<value::HeaterMode::HeatStageBProportional>)
KNX_DPT_CATALOG_ENTRY(FanMode, 20, 111, "DPT_FanMode", "", DptEnum<value::FanMode::RunningInIntervals>)
KNX_DPT_CATALOG_ENTRY(MasterSlaveMode, 20, 112, "DPT_MasterSlaveMode", "", DptEnum<value::MasterSlaveMode::Slave>)
KNX_DPT_CATALOG_ENTRY(StatusRoomSetp, 20, 113, "DPT_StatusRoomSetp", "", DptEnum<value::StatusRoomSetp::BuildingProtection>)
KNX_DPT_CATALOG_ENTRY(MeteringDeviceType, 20, 114, "DPT_Metering_DeviceType", "", DptEnum<value::MeteringDeviceType::Void>)
KNX_DPT_CATALOG_ENTRY(HumDehumMode, 20, 115, "DPT_HumDehumMode", "", DptEnum<value::HumDehumMode::Dehumidification>)
KNX_DPT_CATALOG_ENTRY(EnableHCStage, 20, 116, "DPT_EnableHCStage", "", DptEnum<value::EnableHCStage::BothStages>)
KNX_DPT_CATALOG_ENTRY(ADAType, 20, 120, "DPT_ADAType", "", DptEnum<value::ADAType::VAV>)
KNX_DPT_CATALOG_ENTRY(BackupMode, 20, 121, "DPT_BackupMode", "", DptEnum<value::BackupMode::KeepLastState>)
KNX_DPT_CATALOG_ENTRY(StartSynchronization, 20, 122, "DPT_StartSynchronization", "", DptEnum<value::StartSynchronization::SingleOpen>)
KNX_DPT_CATALOG_ENTRY(BehaviourLockUnlock, 20, 600, "DPT_Behaviour_Lock_Unlock", "", DptEnum<value::BehaviourLockUnlock::ValueBeforeLocking>)
KNX_DPT_CATALOG_ENTRY(BehaviourBusPowerUpDown, 20, 601, "DPT_Behaviour_Bus_Power_Up_Down", "", DptEnum<value::BehaviourBusPowerUpDown::LastValue>)
KNX_DPT_CATALOG_ENTRY(DALIFadeTime, 20, 602, "DPT_DALI_Fade_Time", "", DptEnum<value::DALIFadeTime::Ms90500>)
KNX_DPT_CATALOG_ENTRY(BlinkingMode, 20, 603, "DPT_BlinkingMode", "", DptEnum<value::BlinkingMode::WithAcknowledge>)
KNX_DPT_CATALOG_ENTRY(LightControlMode, 20, 604, "DPT_LightControlMode", "", DptEnum<value::LightControlMode::Manual>)
KNX_DPT_CATALOG_ENTRY(SwitchPBModel, 20, 605, "DPT_SwitchPBModel", "", DptEnum<value::SwitchPBModel::TwoInputs>)
KNX_DPT_CATALOG_ENTRY(PBAction, 20, 606, "DPT_PBAction", "", DptEnum<value::PBAction::InvertInfoOnOff>)
KNX_DPT_CATALOG_ENTRY(DimmPBModel, 20, 607, "DPT_DimmPBModel", "", DptEnum<value::DimmPBModel::TwoInputs>)
KNX_DPT_CATALOG_ENTRY(SwitchOnMode, 20, 608, "DPT_SwitchOnMode", "", DptEnum<value::SwitchOnMode::LastReceivedValue>)
KNX_DPT_CATALOG_ENTRY(LoadTypeSet, 20, 609, "DPT_LoadTypeSet", "", DptEnum<value::LoadTypeSet::LEDTrailing>)
KNX_DPT_CATALOG_ENTRY(LoadTypeDetected, 20, 610, "DPT_LoadTypeDetected", "", DptEnum<value::LoadTypeDetected::LEDTrailing>)
KNX_DPT_CATALOG_ENTRY(ConverterTestControl, 20, 611, "DPT_Converter_Test_Control", "", DptEnum<value::ConverterTestControl::ResetDurationTestDone>)
KNX_DPT_CATALOG_ENTRY(ConverterControl, 20, 612, "DPT_Converter_Control", "", DptEnum<value::ConverterControl::ResetLampTime>)
KNX_DPT_CATALOG_ENTRY(ConverterDataRequest, 20, 613, "DPT_Converter_Data_Request", "", DptEnum<value::ConverterDataRequest::InfoFix>)
KNX_DPT_CATALOG_ENTRY(SABExceptBehaviour, 20, 801, "DPT_SABExceptBehaviour", "", DptEnum<value::SABExceptBehaviour::Stop>)
KNX_DPT_CATALOG_ENTRY(SABBehaviourLockUnlock, 20, 802, "DPT_SABBehaviour_Lock_Unlock", "", DptEnum<value::SABBehaviourLockUnlock::ValueBeforeLocking>)
KNX_DPT_CATALOG_ENTRY(SSSBMode, 20, 803, "DPT_SSSBMode", "", DptEnum<value::SSSBMode::TwoInputs>)
KNX_DPT_CATALOG_ENTRY(BlindsControlMode, 20, 804, "DPT_BlindsControlMode", "", DptEnum<value::BlindsControlMode::Manual>)
KNX_DPT_CATALOG_ENTRY(CommMode, 20, 1000, "DPT_CommMode", "", DptEnum<value::CommMode::NoLayer>)
KNX_DPT_CATALOG_ENTRY(AddInfoTypes, 20, 1001, "DPT_AddInfoTypes", "", DptEnum<value::AddInfoTypes::Extension>)
KNX_DPT_CATALOG_ENTRY(RFModeSelect, 20, 1002, "DPT_RF_ModeSelect", "", DptEnum<value::RFModeSelect::AsynchronousBiBatSlave>)
KNX_DPT_CATALOG_ENTRY(RFFilterSelect, 20, 1003, "DPT_RF_FilterSelect", "", DptEnum<value::RFFilterSelect::DomainAddressAndSerialNumber>)
KNX_DPT_CATALOG_ENTRY(Medium, 20, 1004, "DPT_Medium", "", DptEnum<value::Medium::IP>)
KNX_DPT_CATALOG_ENTRY(PBFunction, 20, 1005, "DPT_PB_Function", "", DptEnum<value::PBFunction::SubDetector>)
KNX_DPT_CATALOG_ENTRY(MBusBreakerValveState, 20, 1200, "DPT_MBus_BreakerValve_State", "", DptEnum<value::MBusBreakerValveState::Invalid>)
KNX_DPT_CATALOG_ENTRY(GasMeasurementCondition, 20, 1202, "DPT_Gas_Measurement_Condition", "", DptEnum<value::GasMeasurementCondition::AtMeasurement>)
KNX_DPT_CATALOG_ENTRY(BreakerStatus, 20, 1203, "DPT_Breaker_Status", "", DptEnum<value::BreakerStatus::OpenOnOverheatBelowMaximumCurrent>)
KNX_DPT_CATALOG_ENTRY(EuridisCommunicationInterfaceStatus, 20, 1204, "DPT_Euridis_Communication_Interface_Status", "", DptEnum<value::EuridisCommunicationInterfaceStatus::ActivatedWithSecurity>)
KNX_DPT_CATALOG_ENTRY(PLCStatus, 20, 1205, "DPT_PLC_Status", "", DptEnum<value::PLCStatus::Registered>)
KNX_DPT_CATALOG_ENTRY(PeakEventNotice, 20, 1206, "DPT_Peak_Event_Notice", "", DptEnum<value::PeakEventNotice::PE3>)
KNX_DPT_CATALOG_ENTRY(PeakEvent, 20, 1207, "DPT_Peak_Event", "", DptEnum<value::PeakEvent::PE3>)
KNX_DPT_CATALOG_ENTRY(TICType, 20, 1208, "DPT_TIC_Type", "", DptEnum<value::TICType::Standard>)
KNX_DPT_CATALOG_ENTRY(TypeTICChannel, 20, 1209, "DPT_Type_TIC_Channel", "", DptEnum<value::TypeTICChannel::StandardThreePhase>)
KNX_DPT_CATALOG_ENTRY(HeatpumpMode, 20, 1217, "DPT_HeatpumpMode", "", DptEnum<value::HeatpumpMode::GridSupporting>)
KNX_DPT_CATALOG_ENTRY(EVSEMode1, 20, 1219, "DPT_EVSEMode_1", "", DptEnum<value::EVSEMode1::SuspendedEV>)
KNX_DPT_CATALOG_ENTRY(EVSEMode2, 20, 1220, "DPT_EVSEMode_2", "", DptEnum<value::EVSEMode2::Faulted>)
KNX_DPT_CATALOG_ENTRY(EVSEMode3, 20, 1221, "DPT_EVSEMode_3", "", DptEnum<value::EVSEMode3::NoError>)

/* DPT 21 */
KNX_DPT_CATALOG_ENTRY(StatusGen, 21, 1, "DPT_StatusGen", "", value::StatusGen::Layout)
KNX_DPT_CATALOG_ENTRY(DeviceControl, 21, 2, "DPT_Device_Control", "", value::DeviceControl::Layout)
KNX_DPT_CATALOG_ENTRY(ForceSign, 21, 100, "DPT_ForceSign", "", value::ForceSign::Layout)
KNX_DPT_CATALOG_ENTRY(ForceSignCool, 21, 101, "DPT_ForceSignCool", "", value::ForceSignCool::Layout)
KNX_DPT_CATALOG_ENTRY(StatusRHC, 21, 102, "DPT_StatusRHC", "", value::StatusRHC::Layout)
KNX_DPT_CATALOG_ENTRY(StatusSDHWC, 21, 103, "DPT_StatusSDHWC", "", value::StatusSDHWC::Layout)
KNX_DPT_CATALOG_ENTRY(FuelTypeSet, 21, 104, "DPT_FuelTypeSet", "", value::FuelTypeSet::Layout)
KNX_DPT_CATALOG_ENTRY(StatusRCC, 21, 105, "DPT_StatusRCC", "", value::StatusRCC::Layout)
KNX_DPT_CATALOG_ENTRY(StatusAHU, 21, 106, "DPT_StatusAHU", "", value::StatusAHU::Layout)
KNX_DPT_CATALOG_ENTRY(CombinedStatusRTSM, 21, 107, "DPT_CombinedStatus_RTSM", "", value::CombinedStatusRTSM::Layout)
KNX_DPT_CATALOG_ENTRY(LightActuatorErrorInfo, 21, 601, "DPT_LightActuatorErrorInfo", "", value::LightActuatorErrorInfo::Layout)
KNX_DPT_CATALOG_ENTRY(RFModeInfo, 21, 1000, "DPT_RF_ModeInfo", "", value::RFModeInfo::Layout)
KNX_DPT_CATALOG_ENTRY(RFFilterInfo, 21, 1001, "DPT_RF_FilterInfo", "", value::RFFilterInfo::Layout)
KNX_DPT_CATALOG_ENTRY(SecurityReport, 21, 1002, "DPT_Security_Report", "", value::SecurityReport::Layout)
KNX_DPT_CATALOG_ENTRY(ChannelActivation8, 21, 1010, "DPT_Channel_Activation_8", "", DptMask<uint8_t>)
KNX_DPT_CATALOG_ENTRY(VirtualDryContact, 21, 1200, "DPT_VirtualDryContact", "", DptMask<uint8_t>)
KNX_DPT_CATALOG_ENTRY(PhasesStatus, 21, 1201, "DPT_Phases_Status", "", value::PhasesStatus::Layout)

/* DPT 22 */
KNX_DPT_CATALOG_ENTRY(StatusDHWC, 22, 100, "DPT_StatusDHWC", "", value::StatusDHWC::Layout)
KNX_DPT_CATALOG_ENTRY(StatusRHCC, 22, 101, "DPT_StatusRHCC", "", value::StatusRHCC::Layout)
KNX_DPT_CATALOG_ENTRY(CombinedStatusHVA, 22, 102, "DPT_CombinedStatus_HVA", "", value::CombinedStatusHVA::Layout)
KNX_DPT_CATALOG_ENTRY(CombinedStatusRTC, 22, 103, "DPT_CombinedStatus_RTC", "", value::CombinedStatusRTC::Layout)
KNX_DPT_CATALOG_ENTRY(Media, 22, 1000, "DPT_Media", "", value::Media::Layout)
KNX_DPT_CATALOG_ENTRY(ChannelActivation16, 22, 1010, "DPT_Channel_Activation_16", "", DptMask<uint16_t>)

/* DPT 23 */
KNX_DPT_CATALOG_ENTRY(OnOffAction, 23, 1, "DPT_OnOff_Action", "", DptEnum<value::OnOffAction::OnOff, 2>)
KNX_DPT_CATALOG_ENTRY(AlarmReaction, 23, 2, "DPT_Alarm_Reaction", "", DptEnum<value::AlarmReaction::AlarmPositionDown, 2>)
KNX_DPT_CATALOG_ENTRY(UpDownAction, 23, 3, "DPT_UpDown_Action", "", DptEnum<value::UpDownAction::DownUp, 2>)
KNX_DPT_CATALOG_ENTRY(HVACPBAction, 23, 102, "DPT_HVAC_PB_Action", "", DptEnum<value::HVACPBAction::BuildingProtectionAuto, 2>)

/* DPT 24 */
KNX_DPT_CATALOG_ENTRY(VarString88591, 24, 1, "DPT_VarString_8859_1", "", DptVariableText<knx::config::MAX_GROUP_OBJECT_PAYLOAD_BYTES, false>)

/* DPT 25 */
KNX_DPT_CATALOG_ENTRY(DoubleNibble, 25, 1000, "DPT_DoubleNibble", "", value::DoubleNibble::Layout)

/* DPT 26 */
KNX_DPT_CATALOG_ENTRY(SceneInfo, 26, 1, "DPT_SceneInfo", "", value::SceneInfo::Layout)

/* DPT 27 */
KNX_DPT_CATALOG_ENTRY(CombinedInfoOnOff, 27, 1, "DPT_CombinedInfoOnOff", "", value::CombinedInfoOnOff::Layout)

/* DPT 28 */
KNX_DPT_CATALOG_ENTRY(UTF8, 28, 1, "DPT_UTF-8", "", DptVariableText<knx::config::MAX_GROUP_OBJECT_PAYLOAD_BYTES, true>)

/* DPT 29 */
KNX_DPT_CATALOG_ENTRY(ActiveEnergyV64, 29, 10, "DPT_ActiveEnergy_V64", "Wh", Dpt29)
KNX_DPT_CATALOG_ENTRY(ApparentEnergyV64, 29, 11, "DPT_ApparantEnergy_V64", "VAh", Dpt29)
KNX_DPT_CATALOG_ENTRY(ReactiveEnergyV64, 29, 12, "DPT_ReactiveEnergy_V64", "VARh", Dpt29)

/* DPT 30 */
KNX_DPT_CATALOG_ENTRY(ChannelActivation24, 30, 1010, "DPT_Channel_Activation_24", "", DptMask<uint32_t, 24>)

/* DPT 31 */
KNX_DPT_CATALOG_ENTRY(PBActionHVACExtended, 31, 101, "DPT_PB_Action_HVAC_Extended", "", DptEnum<value::PBActionHVACExtended::ComfortStandby, 3>)

/* DPT 200 */
KNX_DPT_CATALOG_ENTRY(HeatCoolZ, 200, 100, "DPT_Heat/Cool_Z", "", DptWithStatus<bool>)
KNX_DPT_CATALOG_ENTRY(BinaryValueZ, 200, 101, "DPT_BinaryValue_Z", "", DptWithStatus<bool>)

/* DPT 201 */
KNX_DPT_CATALOG_ENTRY(HVACModeZ, 201, 100, "DPT_HVACMode_Z", "", DptEnumWithStatus<value::HVACMode::BuildingProtection>)
KNX_DPT_CATALOG_ENTRY(DHWModeZ, 201, 102, "DPT_DHWMode_Z", "", DptEnumWithStatus<value::DHWMode::OffFrostProtect>)
KNX_DPT_CATALOG_ENTRY(HVACContrModeZ, 201, 104, "DPT_HVACContrMode_Z", "", DptEnumWithStatus<value::HVACContrMode::NoDemand>)
KNX_DPT_CATALOG_ENTRY(EnableHCstageZ, 201, 105, "DPT_EnableH/Cstage_Z", "", DptEnumWithStatus<value::EnableHCStage::BothStages>)
KNX_DPT_CATALOG_ENTRY(BuildingModeZ, 201, 107, "DPT_BuildingMode_Z", "", DptEnumWithStatus<value::BuildingMode::Protection>)
KNX_DPT_CATALOG_ENTRY(OccModeZ, 201, 108, "DPT_OccMode_Z", "", DptEnumWithStatus<value::OccMode::NotOccupied>)
KNX_DPT_CATALOG_ENTRY(HVACEmergModeZ, 201, 109, "DPT_HVACEmergMode_Z", "", DptEnumWithStatus<value::HVACEmergMode::Fire>)

/* DPT 202 */
KNX_DPT_CATALOG_ENTRY(RelValueZ, 202, 1, "DPT_RelValue_Z", "%", DptWithStatus<uint8_t>)
KNX_DPT_CATALOG_ENTRY(UCountValue8Z, 202, 2, "DPT_UCountValue8_Z", "", DptWithStatus<uint8_t>)

/* DPT 203 */
KNX_DPT_CATALOG_ENTRY(TimePeriodMsecZ, 203, 2, "DPT_TimePeriodMsec_Z", "ms", DptWithStatus<uint16_t>)
KNX_DPT_CATALOG_ENTRY(TimePeriod10MsecZ, 203, 3, "DPT_TimePeriod10Msec_Z", "ms", DptWithStatus<value::TimePeriod10Ms>)
KNX_DPT_CATALOG_ENTRY(TimePeriod100MsecZ, 203, 4, "DPT_TimePeriod100Msec_Z", "ms", DptWithStatus<value::TimePeriod100Ms>)
KNX_DPT_CATALOG_ENTRY(TimePeriodSecZ, 203, 5, "DPT_TimePeriodSec_Z", "s", DptWithStatus<uint16_t>)
KNX_DPT_CATALOG_ENTRY(TimePeriodMinZ, 203, 6, "DPT_TimePeriodMin_Z", "min", DptWithStatus<uint16_t>)
KNX_DPT_CATALOG_ENTRY(TimePeriodHrsZ, 203, 7, "DPT_TimePeriodHrs_Z", "h", DptWithStatus<uint16_t>)
KNX_DPT_CATALOG_ENTRY(UFlowRateLiterHZ, 203, 11, "DPT_UFlowRateLiter/h_Z", "l/h", DptWithStatus<value::Hundredths>)
KNX_DPT_CATALOG_ENTRY(UCountValue16Z, 203, 12, "DPT_UCountValue16_Z", "", DptWithStatus<uint16_t>)
KNX_DPT_CATALOG_ENTRY(UElCurrentAZ, 203, 13, "DPT_UElCurrentA_Z", "A", DptWithStatus<value::Hundredths>)
KNX_DPT_CATALOG_ENTRY(PowerKWZ, 203, 14, "DPT_PowerKW_Z", "kW", DptWithStatus<uint16_t>)
KNX_DPT_CATALOG_ENTRY(AtmPressureAbsZ, 203, 15, "DPT_AtmPressureAbs_Z", "mbar", DptWithStatus<value::Twentieths>)
KNX_DPT_CATALOG_ENTRY(PercentU16Z, 203, 17, "DPT_PercentU16_Z", "%", DptWithStatus<value::Hundredths>)
KNX_DPT_CATALOG_ENTRY(HVACAirQualZ, 203, 100, "DPT_HVACAirQual_Z", "ppm", DptWithStatus<uint16_t>)
KNX_DPT_CATALOG_ENTRY(WindSpeedZ, 203, 101, "DPT_WindSpeed_Z", "m/s", DptWithStatus<value::Hundredths>)
KNX_DPT_CATALOG_ENTRY(SunIntensityZ, 203, 102, "DPT_SunIntensity_Z", "W/m²", DptWithStatus<value::Twentieths>)
KNX_DPT_CATALOG_ENTRY(HVACAirFlowAbsZ, 203, 104, "DPT_HVACAirFlowAbs_Z", "m³/h", DptWithStatus<uint16_t>)

/* DPT 204 */
KNX_DPT_CATALOG_ENTRY(RelSignedValueZ, 204, 1, "DPT_RelSignedValue_Z", "%", DptWithStatus<int8_t, 8, -100, 100>)

/* DPT 205 */
KNX_DPT_CATALOG_ENTRY(DeltaTimeMsecZ, 205, 2, "DPT_DeltaTimeMsec_Z", "ms", DptWithStatus<int16_t>)
KNX_DPT_CATALOG_ENTRY(DeltaTime10MsecZ, 205, 3, "DPT_DeltaTime10Msec_Z", "ms", DptWithStatus<value::DeltaTime10Ms>)
KNX_DPT_CATALOG_ENTRY(DeltaTime100MsecZ, 205, 4, "DPT_DeltaTime100Msec_Z", "ms", DptWithStatus<value::DeltaTime100Ms>)
KNX_DPT_CATALOG_ENTRY(DeltaTimeSecZ, 205, 5, "DPT_DeltaTimeSec_Z", "s", DptWithStatus<int16_t>)
KNX_DPT_CATALOG_ENTRY(DeltaTimeMinZ, 205, 6, "DPT_DeltaTimeMin_Z", "min", DptWithStatus<int16_t>)
KNX_DPT_CATALOG_ENTRY(DeltaTimeHrsZ, 205, 7, "DPT_DeltaTimeHrs_Z", "h", DptWithStatus<int16_t>)
KNX_DPT_CATALOG_ENTRY(PercentV16Z, 205, 17, "DPT_Percent_V16_Z", "%", DptWithStatus<value::PercentV16>)
KNX_DPT_CATALOG_ENTRY(TempHVACAbsZ, 205, 100, "DPT_TempHVACAbs_Z", "°C", DptWithStatus<value::HVACTemperature>)
KNX_DPT_CATALOG_ENTRY(TempHVACRelZ, 205, 101, "DPT_TempHVACRel_Z", "K", DptWithStatus<value::HVACTemperature>)
KNX_DPT_CATALOG_ENTRY(HVACAirFlowRelZ, 205, 102, "DPT_HVACAirFlowRel_Z", "m³/h", DptWithStatus<int16_t>)
KNX_DPT_CATALOG_ENTRY(HVACAirQualRelZ, 205, 103, "DPT_HVACAirQualRel_Z", "ppm", DptWithStatus<int16_t>)

/* DPT 206 */
KNX_DPT_CATALOG_ENTRY(HVACModeNext, 206, 100, "DPT_HVACModeNext", "", DptModeNext<value::HVACMode::BuildingProtection>)
KNX_DPT_CATALOG_ENTRY(DHWModeNext, 206, 102, "DPT_DHWModeNext", "", DptModeNext<value::DHWMode::OffFrostProtect>)
KNX_DPT_CATALOG_ENTRY(OccModeNext, 206, 104, "DPT_OccModeNext", "", DptModeNext<value::OccMode::NotOccupied>)
KNX_DPT_CATALOG_ENTRY(BuildingModeNext, 206, 105, "DPT_BuildingModeNext", "", DptModeNext<value::BuildingMode::Protection>)

/* DPT 207 */
KNX_DPT_CATALOG_ENTRY(StatusBUC, 207, 100, "DPT_StatusBUC", "", value::StatusBUC::Layout)
KNX_DPT_CATALOG_ENTRY(LockSign, 207, 101, "DPT_LockSign", "", value::LockSign::Layout)
KNX_DPT_CATALOG_ENTRY(ValueDemBOC, 207, 102, "DPT_ValueDemBOC", "", value::ValueDemBOC::Layout)
KNX_DPT_CATALOG_ENTRY(ActPosDemAbs, 207, 104, "DPT_ActPosDemAbs", "", value::ActPosDemAbs::Layout)
KNX_DPT_CATALOG_ENTRY(StatusAct, 207, 105, "DPT_StatusAct", "", value::StatusAct::Layout)
KNX_DPT_CATALOG_ENTRY(StatusLightingActuator, 207, 600, "DPT_StatusLightingActuator", "", value::StatusLightingActuator::Layout)

/* DPT 209 */
KNX_DPT_CATALOG_ENTRY(StatusHPM, 209, 100, "DPT_StatusHPM", "", value::StatusHPM::Layout)
KNX_DPT_CATALOG_ENTRY(TempRoomDemAbs, 209, 101, "DPT_TempRoomDemAbs", "", value::TempRoomDemAbs::Layout)
KNX_DPT_CATALOG_ENTRY(StatusCPM, 209, 102, "DPT_StatusCPM", "", value::StatusCPM::Layout)
KNX_DPT_CATALOG_ENTRY(StatusWTC, 209, 103, "DPT_StatusWTC", "", value::StatusWTC::Layout)

/* DPT 210 */
KNX_DPT_CATALOG_ENTRY(TempFlowWaterDemAbs, 210, 100, "DPT_TempFlowWaterDemAbs", "", value::TempFlowWaterDemAbs::Layout)

/* DPT 211 */
KNX_DPT_CATALOG_ENTRY(EnergyDemWater, 211, 100, "DPT_EnergyDemWater", "", value::EnergyDemWater::Layout)

/* DPT 212 */
KNX_DPT_CATALOG_ENTRY(TempRoomSetpSetShift3, 212, 100, "DPT_TempRoomSetpSetShift[3]", "K", value::RoomSetpoints3::Layout)
KNX_DPT_CATALOG_ENTRY(TempRoomSetpSet3, 212, 101, "DPT_TempRoomSetpSet[3]", "°C", value::RoomSetpoints3::Layout)

/* DPT 213 */
KNX_DPT_CATALOG_ENTRY(TempRoomSetpSet4, 213, 100, "DPT_TempRoomSetpSet[4]", "°C", value::RoomSetpoints4::Layout)
KNX_DPT_CATALOG_ENTRY(TempDHWSetpSet4, 213, 101, "DPT_TempDHWSetpSet[4]", "°C", value::DHWSetpoints4::Layout)
KNX_DPT_CATALOG_ENTRY(TempRoomSetpSetShift4, 213, 102, "DPT_TempRoomSetpSetShift[4]", "K", value::RoomSetpoints4::Layout)

/* DPT 214 */
KNX_DPT_CATALOG_ENTRY(PowerFlowWaterDemHPM, 214, 100, "DPT_PowerFlowWaterDemHPM", "", value::PowerFlowWaterDemHPM::Layout)
KNX_DPT_CATALOG_ENTRY(PowerFlowWaterDemCPM, 214, 101, "DPT_PowerFlowWaterDemCPM", "", value::PowerFlowWaterDemCPM::Layout)

/* DPT 215 */
KNX_DPT_CATALOG_ENTRY(StatusBOC, 215, 100, "DPT_StatusBOC", "", value::StatusBOC::Layout)
KNX_DPT_CATALOG_ENTRY(StatusCC, 215, 101, "DPT_StatusCC", "", value::StatusCC::Layout)

/* DPT 216 */
KNX_DPT_CATALOG_ENTRY(SpecHeatProd, 216, 100, "DPT_SpecHeatProd", "", value::SpecHeatProd::Layout)

/* DPT 217 */
KNX_DPT_CATALOG_ENTRY(Version, 217, 1, "DPT_Version", "", value::Version::Layout)

/* DPT 218 */
KNX_DPT_CATALOG_ENTRY(VolumeLiterZ, 218, 1, "DPT_VolumeLiter_Z", "l", DptWithStatus<int32_t>)
KNX_DPT_CATALOG_ENTRY(FlowRateM3HZ, 218, 2, "DPT_FlowRate_m3/h_Z", "m³/h", DptWithStatus<value::FlowRate>)

/* DPT 219 */
KNX_DPT_CATALOG_ENTRY(AlarmInfo, 219, 1, "DPT_AlarmInfo", "", value::AlarmInfo::Layout)

/* DPT 220 */
KNX_DPT_CATALOG_ENTRY(TempHVACAbsNext, 220, 100, "DPT_TempHVACAbsNext", "°C", value::TempHVACAbsNext::Layout)

/* DPT 221 */
KNX_DPT_CATALOG_ENTRY(SerNum, 221, 1, "DPT_SerNum", "", value::SerNum::Layout)

/* DPT 222 */
KNX_DPT_CATALOG_ENTRY(TempRoomSetpSetF163, 222, 100, "DPT_TempRoomSetpSetF16[3]", "°C", value::RoomSetpointsF3::Layout)
KNX_DPT_CATALOG_ENTRY(TempRoomSetpSetShiftF163, 222, 101, "DPT_TempRoomSetpSetShiftF16[3]", "K", value::RoomSetpointsF3::Layout)

/* DPT 223 */
KNX_DPT_CATALOG_ENTRY(EnergyDemAir, 223, 100, "DPT_EnergyDemAir", "", value::EnergyDemAir::Layout)

/* DPT 224 */
KNX_DPT_CATALOG_ENTRY(TempSupplyAirSetpSet, 224, 100, "DPT_TempSupplyAirSetpSet", "", value::TempSupplyAirSetpSet::Layout)

/* DPT 225 */
KNX_DPT_CATALOG_ENTRY(ScalingSpeed, 225, 1, "DPT_ScalingSpeed", "", value::ScalingSpeed::Layout)
KNX_DPT_CATALOG_ENTRY(ScalingStepTime, 225, 2, "DPT_Scaling_Step_Time", "", value::ScalingStepTime::Layout)
KNX_DPT_CATALOG_ENTRY(TariffNext, 225, 3, "DPT_TariffNext", "", value::TariffNext::Layout)

/* DPT 229 */
KNX_DPT_CATALOG_ENTRY(MeteringValue, 229, 1, "DPT_MeteringValue", "", value::MeteringValue::Layout)

/* DPT 230 */
KNX_DPT_CATALOG_ENTRY(MBusAddress, 230, 1000, "DPT_MBus_Address", "", value::MBusAddress::Layout)

/* DPT 231 */
KNX_DPT_CATALOG_ENTRY(LocaleASCII, 231, 1, "DPT_Locale_ASCII", "", value::LocaleASCII::Layout)

/* DPT 232 */
KNX_DPT_CATALOG_ENTRY(ColourRGB, 232, 600, "DPT_Colour_RGB", "", value::ColourRGB::Layout)
KNX_DPT_CATALOG_ENTRY(ColourHSV, 232, 601, "DPT_Colour_HSV", "", value::ColourHSV::Layout)

/* DPT 234 */
KNX_DPT_CATALOG_ENTRY(LanguageCodeAlpha2ASCII, 234, 1, "DPT_LanguageCodeAlpha2_ASCII", "", DptText<2, true>)
KNX_DPT_CATALOG_ENTRY(RegionCodeAlpha2ASCII, 234, 2, "DPT_RegionCodeAlpha2_ASCII", "", DptText<2, true>)

/* DPT 235 */
KNX_DPT_CATALOG_ENTRY(TariffActiveEnergy, 235, 1, "DPT_Tariff_ActiveEnergy", "", value::TariffActiveEnergy::Layout)

/* DPT 236 */
KNX_DPT_CATALOG_ENTRY(PrioritisedModeControl, 236, 1, "DPT_Prioritised_Mode_Control", "", value::PrioritisedModeControl::Layout)

/* DPT 237 */
KNX_DPT_CATALOG_ENTRY(DALIControlGearDiagnostic, 237, 600, "DPT_DALI_Control_Gear_Diagnostic", "", value::DALIControlGearDiagnostic::Layout)

/* DPT 238 */
KNX_DPT_CATALOG_ENTRY(SceneConfig, 238, 1, "DPT_SceneConfig", "", value::SceneConfig::Layout)
KNX_DPT_CATALOG_ENTRY(DALIDiagnostics, 238, 600, "DPT_DALI_Diagnostics", "", value::DALIDiagnostics::Layout)

/* DPT 239 */
KNX_DPT_CATALOG_ENTRY(FlaggedScaling, 239, 1, "DPT_FlaggedScaling", "", value::FlaggedScaling::Layout)

/* DPT 240 */
KNX_DPT_CATALOG_ENTRY(CombinedPosition, 240, 800, "DPT_CombinedPosition", "", value::CombinedPosition::Layout)

/* DPT 241 */
KNX_DPT_CATALOG_ENTRY(StatusSAB, 241, 800, "DPT_StatusSAB", "", value::StatusSAB::Layout)

/* DPT 242 */
KNX_DPT_CATALOG_ENTRY(ColourXyY, 242, 600, "DPT_Colour_xyY", "", value::ColourXyY::Layout)

/* DPT 243 */
KNX_DPT_CATALOG_ENTRY(ColourTransitionXyY, 243, 600, "DPT_Colour_Transition_xyY", "", value::ColourTransitionXyY::Layout)

/* DPT 244 */
KNX_DPT_CATALOG_ENTRY(ConverterStatus, 244, 600, "DPT_Converter_Status", "", value::ConverterStatus::Layout)

/* DPT 245 */
KNX_DPT_CATALOG_ENTRY(ConverterTestResult, 245, 600, "DPT_Converter_Test_Result", "", value::ConverterTestResult::Layout)

/* DPT 246 */
KNX_DPT_CATALOG_ENTRY(BatteryInfo, 246, 600, "DPT_Battery_Info", "", value::BatteryInfo::Layout)

/* DPT 247 */
KNX_DPT_CATALOG_ENTRY(ConverterTestInfo, 247, 600, "DPT_Converter_Test_Info", "", value::ConverterTestInfo::Layout)

/* DPT 248 */
KNX_DPT_CATALOG_ENTRY(ConverterInfoFix, 248, 600, "DPT_Converter_Info_Fix", "", value::ConverterInfoFix::Layout)

/* DPT 249 */
KNX_DPT_CATALOG_ENTRY(BrightnessColourTemperatureTransition, 249, 600, "DPT_Brightness_Colour_Temperature_Transition", "", value::BrightnessColourTemperatureTransition::Layout)

/* DPT 250 */
KNX_DPT_CATALOG_ENTRY(BrightnessColourTemperatureControl, 250, 600, "DPT_Brightness_Colour_Temperature_Control", "", value::BrightnessColourTemperatureControl::Layout)

/* DPT 251 */
KNX_DPT_CATALOG_ENTRY(ColourRGBW, 251, 600, "DPT_Colour_RGBW", "", value::ColourRGBW::Layout)
KNX_DPT_CATALOG_ENTRY(ColourHSVW, 251, 601, "DPT_Colour_HSVW", "", value::ColourHSVW::Layout)

/* DPT 252 */
KNX_DPT_CATALOG_ENTRY(RelativeControlRGBW, 252, 600, "DPT_Relative_Control_RGBW", "", value::RelativeControlRGBW::Layout)
KNX_DPT_CATALOG_ENTRY(RelativeControlHSVW, 252, 601, "DPT_Relative_Control_HSVW", "", value::RelativeControlHSVW::Layout)

/* DPT 253 */
KNX_DPT_CATALOG_ENTRY(RelativeControlXyY, 253, 600, "DPT_Relative_Control_xyY", "", value::RelativeControlXyY::Layout)

/* DPT 254 */
KNX_DPT_CATALOG_ENTRY(RelativeControlRGB, 254, 600, "DPT_Relative_Control_RGB", "", value::RelativeControlRGB::Layout)
KNX_DPT_CATALOG_ENTRY(RelativeControlHSV, 254, 601, "DPT_Relative_Control_HSV", "", value::RelativeControlHSV::Layout)

/* DPT 255 */
KNX_DPT_CATALOG_ENTRY(GeographicalLocation, 255, 1, "DPT_GeographicalLocation", "°", value::GeographicalLocation::Layout)

/* DPT 256 */
KNX_DPT_CATALOG_ENTRY(DateTimePeriod, 256, 1, "DPT_DateTime_Period", "", value::DateTimePeriod::Layout)

/* DPT 257 */
KNX_DPT_CATALOG_ENTRY(ValueElectricCurrent3, 257, 1200, "DPT_Value_Electric_Current_3", "A", value::ThreePhases::Layout)
KNX_DPT_CATALOG_ENTRY(ValueElectricPotential3, 257, 1201, "DPT_Value_Electric_Potential_3", "V", value::ThreePhases::Layout)
KNX_DPT_CATALOG_ENTRY(ValueApparentPower3, 257, 1202, "DPT_Value_ApparentPower_3", "VA", value::ThreePhases::Layout)

/* DPT 265 */
KNX_DPT_CATALOG_ENTRY(DateTimeSwitch, 265, 1, "DPT_DateTime_Switch", "", DptStamped<DptSingle<bool, 1>>)
KNX_DPT_CATALOG_ENTRY(DateTimeAlarm, 265, 5, "DPT_DateTime_Alarm", "", DptStamped<DptSingle<bool, 1>>)
KNX_DPT_CATALOG_ENTRY(DateTimeOpenClose, 265, 9, "DPT_DateTime_OpenClose", "", DptStamped<DptSingle<bool, 1>>)
KNX_DPT_CATALOG_ENTRY(DateTimeState, 265, 11, "DPT_DateTime_State", "", DptStamped<DptSingle<bool, 1>>)
KNX_DPT_CATALOG_ENTRY(DateTimeInvert, 265, 12, "DPT_DateTime_Invert", "", DptStamped<DptSingle<bool, 1>>)
KNX_DPT_CATALOG_ENTRY(DateTimeConsumerProducer, 265, 1200, "DPT_DateTime_ConsumerProducer", "", DptStamped<DptSingle<bool, 1>>)
KNX_DPT_CATALOG_ENTRY(DateTimeEnergyDirection, 265, 1201, "DPT_DateTime_EnergyDirection", "", DptStamped<DptSingle<bool, 1>>)

/* DPT 266 */
KNX_DPT_CATALOG_ENTRY(DateTimeValueElectricPotential, 266, 27, "DPT_DateTime_Value_Electric_Potential", "V", DptStamped<Dpt14>)
KNX_DPT_CATALOG_ENTRY(DateTimeValuePower, 266, 56, "DPT_DateTime_Value_Power", "W", DptStamped<Dpt14>)
KNX_DPT_CATALOG_ENTRY(DateTimeValueApparentPower, 266, 80, "DPT_DateTime_Value_ApparentPower", "VA", DptStamped<Dpt14>)

/* DPT 267 */
KNX_DPT_CATALOG_ENTRY(DateTimeUTF8, 267, 1, "DPT_DateTime_UTF-8", "", DptDateTimeText<knx::config::MAX_GROUP_OBJECT_PAYLOAD_BYTES>)

/* DPT 268 */
KNX_DPT_CATALOG_ENTRY(DateTimeBreakerStatus, 268, 1203, "DPT_DateTime_Breaker_Status", "", DptStamped<DptEnum<value::BreakerStatus::OpenOnOverheatBelowMaximumCurrent>>)
KNX_DPT_CATALOG_ENTRY(DateTimeEuridisCommunicationInterfaceStatus, 268, 1204, "DPT_DateTime_Euridis_Communication_Interface_Status", "", DptStamped<DptEnum<value::EuridisCommunicationInterfaceStatus::ActivatedWithSecurity>>)
KNX_DPT_CATALOG_ENTRY(DateTimePLCStatus, 268, 1205, "DPT_DateTime_PLC_Status", "", DptStamped<DptEnum<value::PLCStatus::Registered>>)
KNX_DPT_CATALOG_ENTRY(DateTimePeakNotice, 268, 1206, "DPT_DateTime_Peak_Notice", "", DptStamped<DptEnum<value::PeakEventNotice::PE3>>)

/* DPT 269 */
KNX_DPT_CATALOG_ENTRY(DateTimeTariffActiveEnergy, 269, 1200, "DPT_DateTime_Tariff_ActiveEnergy", "", DptStamped<value::TariffActiveEnergy::Layout>)

/* DPT 270 */
KNX_DPT_CATALOG_ENTRY(DateTimeValueElectricCurrent3, 270, 1200, "DPT_DateTime_Value_Electric_Current_3", "A", DptStamped<value::ThreePhases::Layout>)
KNX_DPT_CATALOG_ENTRY(DateTimeValueElectricPotential3, 270, 1201, "DPT_DateTime_Value_Electric_Potential_3", "V", DptStamped<value::ThreePhases::Layout>)
KNX_DPT_CATALOG_ENTRY(DateTimeValueApparentPower3, 270, 1202, "DPT_DateTime_Value_ApparentPower_3", "VA", DptStamped<value::ThreePhases::Layout>)

/* DPT 271 */
KNX_DPT_CATALOG_ENTRY(TariffDayProfile, 271, 1200, "DPT_TariffDayProfile", "", value::TariffDayProfile::Layout)

/* DPT 272 */
KNX_DPT_CATALOG_ENTRY(ConverterInfo, 272, 600, "DPT_Converter_Info", "", value::ConverterInfo::Layout)

/* DPT 273 */
KNX_DPT_CATALOG_ENTRY(ForecastTemperature, 273, 1, "DPT_Forecast_Temperature", "°C", value::Forecast::Layout)
KNX_DPT_CATALOG_ENTRY(ForecastWindSpeed, 273, 2, "DPT_Forecast_WindSpeed", "m/s", value::Forecast::Layout)
KNX_DPT_CATALOG_ENTRY(ForecastRelativeHumidity, 273, 3, "DPT_Forecast_RelativeHumidity", "%", value::Forecast::Layout)
KNX_DPT_CATALOG_ENTRY(ForecastAbsoluteHumidity, 273, 4, "DPT_Forecast_AbsoluteHumidity", "g/m³", value::Forecast::Layout)
KNX_DPT_CATALOG_ENTRY(ForecastCO2, 273, 5, "DPT_Forecast_CO2", "ppm", value::Forecast::Layout)
KNX_DPT_CATALOG_ENTRY(ForecastAirPollutants, 273, 6, "DPT_Forecast_AirPollutants", "µg/m³", value::Forecast::Layout)
KNX_DPT_CATALOG_ENTRY(ForecastSunIntensity, 273, 7, "DPT_Forecast_SunIntensity", "W/m²", value::Forecast::Layout)

/* DPT 274 */
KNX_DPT_CATALOG_ENTRY(ForecastWindDirection, 274, 1, "DPT_Forecast_Wind_Direction", "°", value::ForecastWindDirection::Layout)

/* DPT 275 */
KNX_DPT_CATALOG_ENTRY(TempRoomSetpSetF164, 275, 100, "DPT_TempRoomSetpSetF16[4]", "°C", value::RoomSetpointsF4::Layout)
KNX_DPT_CATALOG_ENTRY(TempRoomSetpSetShiftF164, 275, 101, "DPT_TempRoomSetpSetShiftF16[4]", "K", value::RoomSetpointsF4::Layout)

/* DPT 276 */
KNX_DPT_CATALOG_ENTRY(ERLStatus, 276, 1200, "DPT_ERL_Status", "", value::ERLStatus::Layout)

/* DPT 277 */
KNX_DPT_CATALOG_ENTRY(EnergyRegisters4, 277, 1200, "DPT_4_EnergyRegisters", "", DptEnergyRegisters<4>)

/* DPT 278 */
KNX_DPT_CATALOG_ENTRY(EnergyRegisters5, 278, 1200, "DPT_5_EnergyRegisters", "", DptEnergyRegisters<5>)

/* DPT 279 */
KNX_DPT_CATALOG_ENTRY(EnergyRegisters6, 279, 1200, "DPT_6_EnergyRegisters", "", DptEnergyRegisters<6>)

/* DPT 280 */
KNX_DPT_CATALOG_ENTRY(EnergyRegisters11, 280, 1200, "DPT_11_EnergyRegisters", "", DptEnergyRegisters<11>)

/* DPT 281 */
KNX_DPT_CATALOG_ENTRY(DateTimeEnergyRegisters4, 281, 1200, "DPT_DateTime_4_EnergyRegisters", "", DptStamped<DptEnergyRegisters<4>>)

/* DPT 282 */
KNX_DPT_CATALOG_ENTRY(DateTimeEnergyRegisters5, 282, 1200, "DPT_DateTime_5_EnergyRegisters", "", DptStamped<DptEnergyRegisters<5>>)

/* DPT 283 */
KNX_DPT_CATALOG_ENTRY(DateTimeEnergyRegisters6, 283, 1200, "DPT_DateTime_6_EnergyRegisters", "", DptStamped<DptEnergyRegisters<6>>)

/* DPT 284 */
KNX_DPT_CATALOG_ENTRY(DateTimeEnergyRegisters11, 284, 1200, "DPT_DateTime_11_EnergyRegisters", "", DptStamped<DptEnergyRegisters<11>>)

/* DPT 285 */
KNX_DPT_CATALOG_ENTRY(IPv6, 285, 1, "DPT_ipv6", "", value::IPv6::Layout)

/* DPT 287 */
KNX_DPT_CATALOG_ENTRY(ColourRGBColourTemperatureTransition, 287, 600, "DPT_Colour_RGB_Colour_Temperature_Transition", "", value::ColourRGBColourTemperatureTransition::Layout)

/* DPT 288 */
KNX_DPT_CATALOG_ENTRY(BrightnessColourRGBWTransition, 288, 600, "DPT_Brightness_Colour_RGBW_Transition", "", value::BrightnessColourRGBWTransition::Layout)
KNX_DPT_CATALOG_ENTRY(BrightnessColourHSVWTransition, 288, 601, "DPT_Brightness_Colour_HSVW_Transition", "", value::BrightnessColourHSVWTransition::Layout)
