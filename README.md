# H.A.R.S.H
H.A.R.S.H stands for Honda Automotive Real-time Sensor Hub, my first real electronics project with actual documentation!

After prototyping, I'll eventually link it with B.E.X - Bus Electronics eXplorer, a fun smart assistant that can give me real time shoutouts and respond to changes on the fly.

## Two-board CAN bench test

Open `H.A.R.S.H V1` in PlatformIO and upload to the dashboard ESP32 with the OLEDs.

```powershell
pio run -t upload
```

The standalone dummy ECU sketch lives in `H.A.R.S.H V1/src/(Dummy ECU) main.txt`. To flash the second ESP32, copy the sketch contents to `src/main.cpp` in a separate PlatformIO project configured for a DOIT ESP32 DevKit V1 with the Arduino framework.

With both boards powered on, open their serial monitors at 115200 baud. The dummy ECU should report `ACK seen=yes`, and the dashboard should report a steady `decoded/s` count with `missed total=0` and `overrun total=0`. Speed, RPM, and boost should sweep on the OLEDs. If the dashboard stops receiving supported telemetry, it shows `WAITING FOR CAN` after about one second.

The dummy ECU broadcasts simulated readings for the desk bench. The dashboard reads standard `0x7E8` Mode `0x41` responses and acknowledges CAN frames in normal mode. Live Accord telemetry requires a separate integration.
