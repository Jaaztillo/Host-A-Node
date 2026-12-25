# ValleyFlow Hardware (`valleyflow-hardware`)

ValleyFlow is an open-source flood-monitoring hardware movement built to prove we aren't limited by our resources or education. By gathering street-level water data and keeping the PCB, CAD, and firmware open, it aims to inspire the next generation—including my sibling aspiring to enter civil engineering—to tackle local flooding and drought.

- **Live Map & Website:** https://valleyflow-rgv.vercel.app
- **GoFundMe Campaign:** https://gofund.me/5453b62e2

## Why This Matters
Heavy rain turns the Rio Grande Valley's flat streets into dangerous flash floods in minutes, trapping cars before drivers even know which roads are underwater.

## What I'm Building (V2.1)
- **Live Flood Alerts:** Sealed, battery-powered nodes mount inside storm drains and send real-time water levels over **915 MHz LoRa** (Wio-SX1262 + XIAO ESP32-C3) to a gateway and public flood map.
- **~$75 vs. $1,000+:** Commercial city sensors can run $1,000+ per drain. ValleyFlow targets roughly **$75 per node** using a custom 2-layer KiCad PCB (`81.5 × 49.0 mm`), Onshape ASA magnetic enclosure, and C++ deep-sleep firmware.
- **Pilot Goal:** Fund and deploy the initial neighborhood pilot (**2 sensor nodes + 1 gateway**) to validate hardware, sealing, and telemetry in real RGV drains.

## Why I'm Doing This
- **Protect Drivers & Share Data:** Warn neighbors before streets flood and give local officials street-level data on which drains back up first.
- **Prove What RGV Students Can Build:** I'm a high school student who learned circuit board design, coding, and hardware from scratch after school. Keeping ValleyFlow open-source shows our community that resource limits don't stop real engineering.

Every donation or share helps move ValleyFlow off my desk and onto RGV streets.

## Repository Layout
- `node/pcb/` — KiCad V2.1 schematic, PCB layout, libraries, and Gerber/drill exports
- `node/cad/` — Onshape waterproof ASA enclosure & magnetic mount files
- `node/firmware/` — XIAO ESP32-C3 + Wio-SX1262 + A02YYUW C++ firmware
- `gateway/firmware/` — Home Wi-Fi LoRa receiver & telemetry forwarder
