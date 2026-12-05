// Mantis - Wi-Fi and Bluetooth monitoring tool for ESP32 boards.
// https://github.com/SmartiLabIt/Mantis
//
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 SmartiLab
//
// This program is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, version 3.
// This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
// without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
// See the LICENSE file for details.
#include <Arduino.h>

#include "core/app.h"

void setup() { mantis::app::begin(); }

void loop() { mantis::app::loop(); }
