# Automated Sanitation & Ammonia Control System for Poultry Farms

## Project Overview

An ESP32-based IoT automation system developed to monitor environmental conditions and support automated sanitation in poultry farms.

## Technologies Used

- ESP32 Microcontroller
- Arduino IDE (C++)
- MQ-137 Ammonia Sensor
- DHT11 Temperature and Humidity Sensor
- SSD1306 OLED Display
- Blynk IoT Platform
- DC Exhaust Fans
- Conveyor Belt Motor

## Main Features

- Ammonia sensor monitoring using raw ADC readings.
- Temperature and humidity monitoring.
- Automatic two-stage ventilation control.
- Automated conveyor belt operation.
- Manual and automatic control modes.
- OLED display for system status.
- Remote monitoring and control using Blynk IoT.

## System Operation

The ESP32 monitors environmental sensor readings and controls the ventilation fans and conveyor belt according to predefined control conditions.

## Programming

Developed using Arduino IDE and C++.

## Project Developer

Hasitha Rathnayaka

University College of Jaffna

Mechatronics Technology

## Note

MQ-137 readings in this demonstration firmware are raw ADC values and are not calibrated ammonia concentrations in PPM.        
