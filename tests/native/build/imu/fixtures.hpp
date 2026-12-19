#pragma once
inline constexpr Vec directions[]={{0,0,9.80665},{0,0,-9.80665},{9.80665,0,0},{-9.80665,0,0},{0,9.80665,0},{0,-9.80665,0}};
inline constexpr double kOracleStationaryResidual[]={0,0,0,0,0,0};
inline constexpr double kOracleRollResidual=3.264031412057543e-05;
inline constexpr unsigned kOracleChecks=11;
inline constexpr Vec kOracleLongitudinal={2,0,0};
inline constexpr Vec kOracleLateral={0,2,0};
