# H.A.R.S.H
H.A.R.S.H stands for Honda Automotive Real-time Sensor Hub, my first real electronics project with actual documentation!

After prototyping, I'll eventually link it with B.E.X - Bus Electronics eXplorer, a fun smart assistant that can give me real time shoutouts and respond to changes on the fly.

## Two-board CAN bench test

Open `H.A.R.S.H V1` in PlatformIO and upload to the dashboard ESP32 with the OLEDs.

```powershell
pio run -t upload
```

The standalone dummy ECU sketch lives in `H.A.R.S.H V1/src/(Dummy ECU) main.txt`. To flash the second ESP32, copy the sketch contents to `src/main.cpp` in a separate PlatformIO project configured for a DOIT ESP32 DevKit V1 with the Arduino framework.

With both boards powered on, check the bottom of the speed/RPM OLED. `CAN OK` means all six readings are updating. `CAN PARTIAL 5/6` means five are current. A missing reading shows `--`, and `RX DROPS` appears when the dashboard recently lost frames. The gauges continue to show readings that are still current.

`WAITING FOR CAN` means no recent frames have arrived. `CAN RX NO OBD DATA` means the dashboard sees CAN traffic and has no recent supported OBD-II responses. These messages and CAN controller faults appear on all three OLEDs.

For optional bench diagnostics, open the serial monitor at 115200 baud. Send one character at a time to the dummy ECU. Use `1` for speed, `2` for RPM, `3` for boost, `4` for load, `5` for fuel, or `6` for voltage. The same key pauses and resumes that reading. Use `p` to pause or resume the whole stream, `r` to restore all readings, and `?` to show the controls and current settings.

Send `?` to the dashboard's serial monitor to see the six displayed readings and their ages. For a quick test, pause RPM with `2` on the dummy ECU. After about one second, the dashboard should show `--` for RPM while speed keeps changing. Send `2` again to resume RPM.

The dummy ECU broadcasts simulated readings for the desk bench. The dashboard reads standard `0x7E8` Mode `0x41` responses and acknowledges CAN frames in normal mode. Live Accord telemetry requires a separate integration.
