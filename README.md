# Calvin Pocket Diagnostics

An open-source, offline automotive and heavy-duty diagnostic reference application for Flipper Zero.

**Version:** 0.8.0  
**License:** MIT  
**Developer:** Jackson Thompson

## Features

- OBD-II diagnostic trouble code lookup
- Manufacturer-specific fault definitions
- J1939 SPN/FMI lookup
- J1587 MID/PID/SID/FMI lookup
- Persistent saved fault history
- Ten automotive calculators
- Diagnostic connector pinout references
- Custom user interface
- Offline operation

## Supported Connectors

- OBD-II J1962
- Deutsch 6-pin J1708
- Deutsch 9-pin Type I
- Deutsch 9-pin Type II

## Automotive Calculators

- Ohm's law
- Electrical power
- Voltage drop
- Engine RPM
- Vehicle speed
- Tire diameter
- Axle gear ratio
- Engine displacement

## Requirements

- Flipper Zero
- microSD card
- Compatible firmware

Developed and tested using official firmware 1.5.1 and API 88.2.

No additional hardware or custom firmware is required.

## Building From Source

Install the official Flipper Zero development toolkit:

```bash
python -m pip install ufbt
```

From the application source directory, build using:

```bash
ufbt
```

Connect your Flipper Zero via USB and install using:

```bash
ufbt launch
```

## Installing the OBD-II database

The expanded OBD-II lookup requires a separate database. From the repository directory, with Python 3 installed, run:

```bash
python tools/build_obd_database.py
```

An internet connection is required for this initial download. The builder creates `CalvinData/calvin_obd3.bin`. In qFlipper's file manager, copy this file to the root of the microSD card (the device path is `/ext/calvin_obd3.bin`). Keep the downloaded upstream license and source notice with the data.

Open Calvin Pocket and try P0300. Use Left/Right on a result to browse available manufacturer definitions. Heavy-duty lookup currently includes only a limited built-in reference, not the complete SAE or OEM databases.

The standalone builder still needs a clean-install test. See [third-party notices](THIRD_PARTY_NOTICES.md) for attribution and limitations.

## Why Calvin?

Calvin Pocket Diagnostics is named after my dog, Calvin.

This project began as an experiment to make my Flipper Zero more useful in the garage and developed into a dedicated automotive and heavy-duty diagnostic reference.

Calvin is also the namesake of a larger vehicle diagnostic software project currently in development.

I am making this project freely available so mechanics, technicians, students, and automotive enthusiasts can use it, improve it, and contribute to its future.

## Future Development

- Expanded heavy-duty diagnostic databases
- Vehicle profiles
- Electrical and mechanical references
- Advanced diagnostic assistance
- Calvin OS integration
- Official Flipper Apps Catalog distribution

## Disclaimer

This application is a diagnostic reference tool, not a replacement for a professional scan tool or manufacturer service information.

It does not directly communicate with vehicle control modules. Fault definitions, connector assignments, and calculated values should be independently verified before performing repairs.

## Contributing

Bug reports, feature suggestions, corrections, and contributions are welcome.

## License

The original application source code is released under the MIT License. Third-party diagnostic data may be subject to separate licensing requirements.
