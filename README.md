# ValleyFlow Hardware (`valleyflow-hardware`)

ValleyFlow is an open-source, ~$75 storm-drain flood sensor network built to prove we aren't limited by our resources or education. By keeping the PCB, enclosure CAD, and firmware open, this project gathers real-time street-level water data for the Rio Grande Valley (RGV) and aims to inspire the next generation—including my sibling aspiring to enter civil engineering—to tackle local flooding and drought.

- **Live Map & Website:** https://valleyflow-rgv.vercel.app
- **Website Repo:** https://github.com/Jaaztillo/valleyflow-website
- **GoFundMe Campaign:** https://gofund.me/5453b62e2

## Hardware Stack (V2.1)
- **MCU & Radio:** Seeed Studio XIAO ESP32-C3 + Wio-SX1262 (915 MHz LoRa)
- **Sensor:** DFRobot A02YYUW IP67 ultrasonic sensor (power-gated via AO3401A P-MOSFET + 100 kΩ pull-up)
- **Power:** 3.7V 18650 Li-ion battery in an MPD `BK-18650-PC2` holder
- **PCB:** Custom 2-layer KiCad board (`81.5 × 49.0 mm`)
- **Enclosure:** Custom Onshape 3D-printed ASA waterproof magnetic housing

## Repository Layout
- `node/pcb/` — KiCad V2.1 schematic, PCB layout, libraries, and Gerber/drill exports
- `node/cad/` — Onshape waterproof ASA enclosure & magnetic mount files
- `node/firmware/` — XIAO ESP32-C3 + Wio-SX1262 + A02YYUW C++ deep-sleep firmware
- `gateway/firmware/` — Home Wi-Fi LoRa receiver & telemetry forwarder
